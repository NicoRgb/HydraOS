#include <stdint.h>
#include <stddef.h>

#include <kernel/vmm.h>
#include <kernel/kprintf.h>
#include <kernel/proc/task.h>
#include <kernel/string.h>
#include <kernel/dev/devm.h>
#include <kernel/isr.h>
#include <kernel/kmm.h>

#define SYSCALL_MAX_IO_SIZE (1024U * 1024U)
#define SYSCALL_MAX_VECTOR_COUNT 128U
#define SYSCALL_MAX_STRING_SIZE 4096U

extern page_table_t *kernel_pml4;

static int copy_user_bytes(process_t *proc, void *kernel_buffer, uintptr_t user_address, size_t size, bool to_user)
{
    if (!proc || (!kernel_buffer && size) || (!user_address && size)) return -RES_INVARG;
    if (size > UINTPTR_MAX - user_address) return -RES_OVERFLOW;
    size_t copied = 0;
    while (copied < size)
    {
        uintptr_t address = user_address + copied;
        size_t offset = address & (PAGE_SIZE - 1);
        size_t chunk = PAGE_SIZE - offset;
        if (chunk > size - copied) chunk = size - copied;
        if (!pml4_user_access(proc->pml4, (void *)address, to_user)) return -RES_ACCESS_DENIED;
        uint64_t physical = pml4_get_phys(proc->pml4, (void *)address, true);
        if (!physical) return -RES_ACCESS_DENIED;
        if (to_user)
            memcpy((void *)physical, (const uint8_t *)kernel_buffer + copied, chunk);
        else
            memcpy((uint8_t *)kernel_buffer + copied, (const void *)physical, chunk);
        copied += chunk;
    }
    return RES_SUCCESS;
}

static int copy_user_string(process_t *proc, uintptr_t user_address, char *kernel_buffer, size_t capacity)
{
    if (!proc || !user_address || !kernel_buffer || capacity == 0) return -RES_INVARG;
    for (size_t i = 0; i < capacity;)
    {
        uintptr_t address = user_address + i;
        if (address < user_address || !pml4_user_access(proc->pml4, (void *)address, false))
            return -RES_ACCESS_DENIED;
        uint64_t physical = pml4_get_phys(proc->pml4, (void *)address, true);
        if (!physical) return -RES_ACCESS_DENIED;
        size_t chunk = PAGE_SIZE - (address & (PAGE_SIZE - 1));
        if (chunk > capacity - i) chunk = capacity - i;
        const char *source = (const char *)physical;
        for (size_t j = 0; j < chunk; j++)
        {
            kernel_buffer[i++] = source[j];
            if (source[j] == '\0') return RES_SUCCESS;
        }
    }
    return -RES_OVERFLOW;
}

#define DRIVER_TYPE_CHARDEV 0
#define DRIVER_TYPE_INPUTDEV 1

int64_t syscall_read(process_t *proc, int64_t stream, int64_t data, int64_t size, int64_t, int64_t, int64_t, task_state_t *)
{
    if (stream < 0 || stream >= PROCESS_MAX_STREAMS || size < 0 || (uint64_t)size > SYSCALL_MAX_IO_SIZE)
        return -RES_INVARG;
    if (!proc->streams[stream]) return -RES_INVARG;
    if (size == 0) return 0;
    uint8_t *buf = kmalloc((size_t)size);
    if (!buf) return -RES_NOMEM;
    size_t bytes_read = 0;
    int res = stream_read(proc->streams[stream], buf, (size_t)size, &bytes_read);
    if (res < 0)
    {
        kfree(buf);
        return res;
    }
    res = copy_user_bytes(proc, buf, (uintptr_t)data, bytes_read, true);
    kfree(buf);
    if (res < 0) return res;
    return (int64_t)bytes_read;
}

int64_t syscall_write(process_t *proc, int64_t stream, int64_t data, int64_t size, int64_t, int64_t, int64_t, task_state_t *)
{
    if (stream < 0 || stream >= PROCESS_MAX_STREAMS || size < 0 || (uint64_t)size > SYSCALL_MAX_IO_SIZE)
        return -RES_INVARG;
    if (!proc->streams[stream]) return -RES_INVARG;
    if (size == 0) return 0;
    uint8_t *buf = kmalloc((size_t)size);
    if (!buf) return -RES_NOMEM;
    int copy_status = copy_user_bytes(proc, buf, (uintptr_t)data, (size_t)size, false);
    if (copy_status < 0)
    {
        kfree(buf);
        return copy_status;
    }
    size_t bytes_written = 0;
    int res = stream_write(proc->streams[stream], buf, (size_t)size, &bytes_written);
    kfree(buf);
    if (res < 0)
    {
        return res;
    }

    return (int64_t)bytes_written;
}

int64_t syscall_fork(process_t *proc, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    process_t *fork = process_clone(proc);
    if (!fork)
    {
        return -RES_NOMEM;
    }

    fork->task.state.rax = 0; // return value

    if (process_register(fork) < 0)
    {
        process_free(fork);
        return -RES_NOMEM;
    }

    return fork->pid;
}

int64_t syscall_exit(process_t *proc, int64_t code, int64_t, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    if (code != 0)
    {
        LOG_WARNING("process exited with code %i", code);
    }

    process_unregister(proc);
    process_free(proc);
    execute_next_process();

    PANIC("failed to execute process");

    return 0;
}

int64_t syscall_ping(process_t *, int64_t pid, int64_t, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    if (pid < 0) return 0;
    if (get_process_from_pid((uint64_t)pid) != NULL)
    {
        return pid;
    }

    return 0;
}

typedef struct
{
    const char **args;
    size_t num_args;
    
    const char **envars;
    size_t num_envars;

    uint64_t stdin_idx;
    uint64_t stdout_idx;
    uint64_t stderr_idx;
} __attribute__((packed)) process_create_info_t;

static void free_string_vector(char **values, size_t count)
{
    if (!values) return;
    for (size_t i = 0; i < count; i++)
        if (values[i]) kfree(values[i]);
    kfree(values);
}

int64_t syscall_exec(process_t *proc, int64_t _path, int64_t _create_info, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    if (!proc || _path <= 0 || _create_info <= 0) return -RES_INVARG;
    process_create_info_t info;
    int status = copy_user_bytes(proc, &info, (uintptr_t)_create_info, sizeof(info), false);
    if (status < 0) return status;
    if (info.num_args > SYSCALL_MAX_VECTOR_COUNT || info.num_envars > SYSCALL_MAX_VECTOR_COUNT ||
        (info.num_args && !info.args) || (info.num_envars && !info.envars) ||
        (info.num_args && (uintptr_t)info.args > UINTPTR_MAX - info.num_args * sizeof(uintptr_t)) ||
        (info.num_envars && (uintptr_t)info.envars > UINTPTR_MAX - info.num_envars * sizeof(uintptr_t)) ||
        info.stdin_idx >= PROCESS_MAX_STREAMS || info.stdout_idx >= PROCESS_MAX_STREAMS ||
        info.stderr_idx >= PROCESS_MAX_STREAMS || !proc->streams[info.stdin_idx] ||
        !proc->streams[info.stdout_idx] || !proc->streams[info.stderr_idx])
        return -RES_INVARG;

    char requested_path[MAX_PATH], resolved_path[MAX_PATH];
    status = copy_user_string(proc, (uintptr_t)_path, requested_path, sizeof(requested_path));
    if (status < 0) return status;
    status = vfs_resolve_path(proc->working_directory, requested_path, resolved_path, sizeof(resolved_path));
    if (status < 0) return status;

    char **arguments = info.num_args ? kmalloc(info.num_args * sizeof(*arguments)) : NULL;
    char **environment = info.num_envars ? kmalloc(info.num_envars * sizeof(*environment)) : NULL;
    if ((info.num_args && !arguments) || (info.num_envars && !environment))
    {
        kfree(arguments);
        kfree(environment);
        return -RES_NOMEM;
    }
    if (arguments) memset(arguments, 0, info.num_args * sizeof(*arguments));
    if (environment) memset(environment, 0, info.num_envars * sizeof(*environment));

    for (size_t i = 0; i < info.num_args; i++)
    {
        uintptr_t user_string;
        status = copy_user_bytes(proc, &user_string, (uintptr_t)info.args + i * sizeof(user_string), sizeof(user_string), false);
        if (status < 0 || !user_string) { status = status < 0 ? status : -RES_INVARG; goto exec_fail; }
        arguments[i] = kmalloc(SYSCALL_MAX_STRING_SIZE);
        if (!arguments[i]) { status = -RES_NOMEM; goto exec_fail; }
        status = copy_user_string(proc, user_string, arguments[i], SYSCALL_MAX_STRING_SIZE);
        if (status < 0) goto exec_fail;
    }
    for (size_t i = 0; i < info.num_envars; i++)
    {
        uintptr_t user_string;
        status = copy_user_bytes(proc, &user_string, (uintptr_t)info.envars + i * sizeof(user_string), sizeof(user_string), false);
        if (status < 0 || !user_string) { status = status < 0 ? status : -RES_INVARG; goto exec_fail; }
        environment[i] = kmalloc(SYSCALL_MAX_STRING_SIZE);
        if (!environment[i]) { status = -RES_NOMEM; goto exec_fail; }
        status = copy_user_string(proc, user_string, environment[i], SYSCALL_MAX_STRING_SIZE);
        if (status < 0) goto exec_fail;
    }

    process_t *exec = process_create(resolved_path);
    if (!exec) { status = -RES_UNAVAILABLE; goto exec_fail; }
    memcpy(exec->working_directory, proc->working_directory, MAX_PATH);
    if (process_set_args(exec, arguments, (uint16_t)info.num_args) < 0 ||
        process_set_envars(exec, environment, (uint16_t)info.num_envars) < 0 ||
        process_set_stdin(exec, proc->streams[info.stdin_idx]) < 0 ||
        process_set_stdout(exec, proc->streams[info.stdout_idx]) < 0 ||
        process_set_stderr(exec, proc->streams[info.stderr_idx]) < 0 ||
        setup_initial_stack(exec) < 0)
    {
        process_free(exec);
        return -RES_NOMEM;
    }
    arguments = NULL;
    environment = NULL;
    exec->pid = proc->pid;
    if (process_register(exec) < 0)
    {
        process_free(exec);
        return -RES_NOMEM;
    }
    if (process_unregister(proc) < 0)
    {
        process_unregister(exec);
        process_free(exec);
        return -RES_CORRUPT;
    }
    process_free(proc);
    if (execute_next_process() < 0) PANIC("failed to dispatch process after exec");
    PANIC("exec returned after dispatch");

exec_fail:
    free_string_vector(arguments, info.num_args);
    free_string_vector(environment, info.num_envars);
    return status;
}

int64_t syscall_alloc(process_t *proc, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    return (int64_t)process_allocate_page(proc);
}

int64_t syscall_tty_set_mode(process_t *proc, int64_t stream, int64_t mode, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    if (!proc || stream < 0 || stream >= PROCESS_MAX_STREAMS || !proc->streams[stream]) return -RES_INVARG;
    return tty_set_mode(proc->streams[stream], (uint32_t)mode);
}

int64_t syscall_open(process_t *proc, int64_t _path, int64_t _open_actions, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    if (!proc || _path <= 0 || _open_actions < 0 || _open_actions > UINT8_MAX) return -RES_INVARG;
    char path[MAX_PATH], absolute[MAX_PATH];
    int status = copy_user_string(proc, (uintptr_t)_path, path, sizeof(path));
    if (status < 0) return status;
    status = vfs_resolve_path(proc->working_directory, path, absolute, sizeof(absolute));
    if (status < 0) return status;
    return process_insert_file(proc, absolute, (uint8_t)_open_actions);
}

int64_t syscall_close(process_t *proc, int64_t stream, int64_t, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    if (!proc || stream < 0 || stream >= PROCESS_MAX_STREAMS) return -RES_INVARG;
    return process_remove_stream(proc, (size_t)stream);
}

int64_t syscall_video_get_display_rect(process_t *proc, int64_t display_id, int64_t _rect, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    video_rect_t rect;
    int status = copy_user_bytes(proc, &rect, (uintptr_t)_rect, sizeof(rect), false);
    if (status < 0) return status;

    device_t *dev = get_device_by_type(DEVICE_VIDEO, 0);
    if (!dev)
    {
        return -RES_INVARG;
    }

    if (display_id < 0) return -RES_INVARG;
    status = device_get_display_rect(&rect, (int)display_id, dev);
    if (status < 0) return status;
    return copy_user_bytes(proc, (void *)&rect, (uintptr_t)_rect, sizeof(rect), true);
}

int64_t syscall_video_create_framebuffer(process_t *proc, int64_t display_id, int64_t _rect, int64_t _vaddr, int64_t, int64_t, int64_t, task_state_t *)
{
    video_rect_t rect;
    int status = copy_user_bytes(proc, &rect, (uintptr_t)_rect, sizeof(rect), false);
    if (status < 0) return status;

    device_t *dev = get_device_by_type(DEVICE_VIDEO, 0);
    if (!dev)
    {
        return -RES_INVARG;
    }

    if (display_id < 0 || rect.width == 0 || rect.height == 0 || _vaddr < 0x900000 ||
        _vaddr >= 0x1000000 || ((uintptr_t)_vaddr & (PAGE_SIZE - 1))) return -RES_INVARG;
    uint64_t bytes = (uint64_t)rect.width * rect.height * sizeof(uint32_t);
    if (bytes > SIZE_MAX || bytes > 0x1000000ULL - (uint64_t)_vaddr || bytes > UINT64_MAX - (PAGE_SIZE - 1)) return -RES_OVERFLOW;
    size_t num_pages = (size_t)((bytes + PAGE_SIZE - 1) / PAGE_SIZE);

    for (size_t i = 0; i < num_pages; i++)
    {
        if (pml4_get_phys(proc->pml4, (void *)((uintptr_t)_vaddr + PAGE_SIZE * i), false) != 0)
        {
            return -RES_ACCESS_DENIED;
        }
    }

    uint32_t *fb = device_create_framebuffer(&rect, (int)display_id, dev);
    if (!fb) return -RES_EUNKNOWN;
    status = pml4_map_range(proc->pml4, (void *)_vaddr, fb, num_pages, PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER);

    return status;
}

int64_t syscall_video_update_display(process_t *proc, int64_t _fb, int64_t _rect, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    video_rect_t rect;
    int status = copy_user_bytes(proc, &rect, (uintptr_t)_rect, sizeof(rect), false);
    if (status < 0) return status;
    if (_fb <= 0 || rect.width == 0 || rect.height == 0) return -RES_INVARG;
    uint64_t bytes = (uint64_t)rect.width * rect.height * sizeof(uint32_t);
    if (bytes > SIZE_MAX || bytes > UINTPTR_MAX - (uintptr_t)_fb || bytes > UINT64_MAX - (PAGE_SIZE - 1)) return -RES_OVERFLOW;
    uintptr_t base = (uintptr_t)_fb;
    size_t pages = (size_t)((bytes + (base & (PAGE_SIZE - 1)) + PAGE_SIZE - 1) / PAGE_SIZE);
    if (pages > 0x1000000 / PAGE_SIZE) return -RES_ACCESS_DENIED;
    uint64_t first = pml4_get_phys(proc->pml4, (void *)base, true);
    if (!first || !pml4_user_access(proc->pml4, (void *)base, false)) return -RES_ACCESS_DENIED;
    uintptr_t first_page = base & ~(uintptr_t)(PAGE_SIZE - 1);
    uint64_t first_page_phys = pml4_get_phys(proc->pml4, (void *)first_page, true);
    for (size_t i = 0; i < pages; i++)
    {
        uintptr_t va = first_page + i * PAGE_SIZE;
        uint64_t pa = pml4_get_phys(proc->pml4, (void *)va, true);
        if (!pa || !pml4_user_access(proc->pml4, (void *)va, false) || pa != first_page_phys + i * PAGE_SIZE)
            return -RES_ACCESS_DENIED;
    }

    device_t *dev = get_device_by_type(DEVICE_VIDEO, 0);
    if (!dev)
    {
        return -RES_INVARG;
    }

    return device_update_display(&rect, (void *)first, dev);
}

int64_t syscall_pipe(process_t *proc, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    stream_t *stream = stream_create_bidirectional(0);
    if (!stream)
    {
        return -RES_NOMEM;
    }
    int64_t index = process_insert_stream(proc, stream);
    if (index < 0) stream_free(stream);
    return index;
}

int64_t syscall_lseek(process_t *proc, int64_t stream, int64_t offset, int64_t action, int64_t, int64_t, int64_t, task_state_t *)
{
    if (!proc || stream < 0 || stream >= PROCESS_MAX_STREAMS || offset < 0 || action < SEEK_TYPE_SET || action > SEEK_TYPE_END)
        return -RES_INVARG;
    stream_t *s = proc->streams[stream];
    if (!s || s->type != STREAM_TYPE_FILE || !s->node) return -RES_INVARG;
    int status = vfs_seek(s, (size_t)offset, (uint8_t)action);
    return status < 0 ? status : (int64_t)s->node->offset;
}

int64_t syscall_chdir(process_t *proc, int64_t _path, int64_t, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    if (!proc || _path <= 0) return -RES_INVARG;
    char path[MAX_PATH], absolute[MAX_PATH];
    int status = copy_user_string(proc, (uintptr_t)_path, path, sizeof(path));
    if (status < 0) return status;
    status = vfs_resolve_path(proc->working_directory, path, absolute, sizeof(absolute));
    if (status < 0) return status;
    status = vfs_is_directory(absolute);
    if (status < 0) return status;
    strcpy(proc->working_directory, absolute);
    return RES_SUCCESS;
}

int64_t syscall_getcwd(process_t *proc, int64_t _buffer, int64_t _size, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    if (!proc || _buffer <= 0 || _size <= 0) return -RES_INVARG;
    size_t length = strlen(proc->working_directory) + 1;
    if ((uint64_t)_size < length) return -RES_OVERFLOW;
    int status = copy_user_bytes(proc, proc->working_directory, (uintptr_t)_buffer, length, true);
    return status < 0 ? status : (int64_t)(length - 1);
}

int64_t syscall_suspend(process_t *proc, int64_t _buffer, int64_t _size, int64_t, int64_t, int64_t, int64_t, task_state_t *)
{
    execute_next_other_process(proc);
    return 0;
}

int64_t syscall_handler(uint64_t num, int64_t arg0, int64_t arg1, int64_t arg2, int64_t arg3, int64_t arg4, int64_t arg5, task_state_t *state)
{
    if (pml4_switch(kernel_pml4) < 0)
    {
        PANIC("failed to switch pml4");
        while (1);
    }

    process_t *proc = get_current_process();
    if (!proc)
    {
        PANIC("failed get current process");
        while (1);
    }

    memcpy(&proc->task.state, state, sizeof(task_state_t));

    int64_t res = -1;
    switch (num)
    {
    case 0:
        res = syscall_read(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 1:
        res = syscall_write(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 2:
        res = syscall_fork(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 3:
        res = syscall_exit(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 4:
        res = syscall_ping(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 5:
        res = syscall_exec(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 6:
        res = syscall_alloc(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 7:
        res = syscall_open(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 8:
        res = syscall_close(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;

        // TODO: this is a temporary api -> it will be replaced by a /dev directory with one syscall that can interact with mounted devices
    case 9:
        res = syscall_video_get_display_rect(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 10:
        res = syscall_video_create_framebuffer(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 11:
        res = syscall_video_update_display(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
        
    case 12:
        res = syscall_pipe(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 13:
        res = syscall_lseek(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 14:
        res = syscall_chdir(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 15:
        res = syscall_getcwd(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 16:
        res = syscall_tty_set_mode(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;
    case 17:
        res = syscall_suspend(proc, arg0, arg1, arg2, arg3, arg4, arg5, state);
        break;

    default:
        break;
    }

    if (pml4_switch(proc->pml4) < 0)
    {
        PANIC("failed to switch pml4");
    }

    return res;
}

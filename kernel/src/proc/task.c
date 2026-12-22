#include <kernel/proc/task.h>
#include <kernel/kmm.h>
#include <kernel/string.h>
#include <kernel/kprintf.h>
#include <kernel/pmm.h>

extern int __kernel_start;
extern int __kernel_end;

void *memset_new(void *dest, register int val, register size_t len)
{
    register unsigned char *ptr = (unsigned char *)dest;
    while (len-- > 0)
    {
        *ptr++ = val;
    }
    return dest;
}

static uint64_t current_pid = 0;
process_t *process_create(const char *path)
{
    if (!path || !*path || strlen(path) >= MAX_PATH)
    {
        return NULL;
    }
    process_t *proc = kmalloc(sizeof(process_t));
    if (!proc)
    {
        return NULL;
    }

    memset_new(proc, 0, sizeof(process_t));

    strcpy(proc->working_directory, "/");

    proc->elf = elf_load(path);
    if (!proc->elf)
    {
        process_free(proc);
        return NULL;
    }

    memset(&proc->task.state, 0, sizeof(task_state_t));
    proc->task.state.rip = elf_entry(proc->elf);

    strcpy(proc->path, path);
    proc->pml4 = pmm_alloc();
    if (!proc->pml4)
    {
        process_free(proc);
        return NULL;
    }
    memset(proc->pml4, 0, PAGE_SIZE);

    for (uintptr_t i = (uintptr_t)&__kernel_start; i < (uintptr_t)&__kernel_end; i += PAGE_SIZE)
    {
        if (pml4_map(proc->pml4, (void *)i, (void *)i, PAGE_PRESENT | PAGE_WRITABLE) < 0)
        {
            process_free(proc);
            return NULL;
        }
    }

    proc->task.num_stack_pages = PROCESS_STACK_SIZE / PAGE_SIZE;
    proc->task.stack_pages = kmalloc(proc->task.num_stack_pages * sizeof(void *));
    if (!proc->task.stack_pages)
    {
        process_free(proc);
        return NULL;
    }
    memset(proc->task.stack_pages, 0, proc->task.num_stack_pages * sizeof(void *));

    void *stack_base = pmm_alloc_contiguous(proc->task.num_stack_pages);
    if (!stack_base)
    {
        process_free(proc);
        return NULL;
    }
    for (size_t i = 0; i < proc->task.num_stack_pages; i++)
    {
        proc->task.stack_pages[i] = (void *)((uintptr_t)stack_base +
                                             (proc->task.num_stack_pages - 1 - i) * PAGE_SIZE);
    }
    for (size_t i = 0; i < proc->task.num_stack_pages; i++)
    {
        if (pml4_map(proc->pml4, (void *)(PROCESS_STACK_VADDR_BASE + PROCESS_STACK_SIZE - PAGE_SIZE - i * PAGE_SIZE), proc->task.stack_pages[i], PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER) < 0)
        {
            process_free(proc);
            return NULL;
        }
    }

    if (elf_load_and_map(proc, proc->elf) < 0)
    {
        process_free(proc);
        return NULL;
    }

    memset(proc->streams, 0, PROCESS_MAX_STREAMS * sizeof(stream_t *));

    proc->task.state.rsp = PROCESS_STACK_VADDR_BASE + PROCESS_STACK_SIZE - 16;
    proc->next = NULL;

    proc->pid = current_pid++;

    elf_free(proc->elf);
    proc->elf = NULL;

    return proc;
}

process_t *process_clone(process_t *_proc)
{
    process_t *proc = kmalloc(sizeof(process_t));
    if (!proc)
    {
        return NULL;
    }

    memset(proc, 0, sizeof(process_t));
    proc->num_heap_pages = _proc->num_heap_pages;

    memcpy(proc->working_directory, _proc->working_directory, MAX_PATH);

    proc->elf = elf_load(_proc->path);
    if (!proc->elf)
    {
        process_free(proc);
        return NULL;
    }

    memcpy(&proc->task.state, &_proc->task.state, sizeof(task_state_t));

    strncpy(proc->path, _proc->path, MAX_PATH);
    proc->pml4 = pmm_alloc();
    if (!proc->pml4)
    {
        process_free(proc);
        return NULL;
    }
    memset(proc->pml4, 0, PAGE_SIZE);

    for (uintptr_t i = (uintptr_t)&__kernel_start; i < (uintptr_t)&__kernel_end; i += PAGE_SIZE)
    {
        if (pml4_map(proc->pml4, (void *)i, (void *)i, PAGE_PRESENT | PAGE_WRITABLE) < 0)
        {
            process_free(proc);
            return NULL;
        }
    }

    proc->task.num_stack_pages = _proc->task.num_stack_pages;
    proc->task.stack_pages = kmalloc(proc->task.num_stack_pages * sizeof(void *));
    if (!proc->task.stack_pages)
    {
        process_free(proc);
        return NULL;
    }
    memset(proc->task.stack_pages, 0, proc->task.num_stack_pages * sizeof(void *));

    void *stack_base = pmm_alloc_contiguous(proc->task.num_stack_pages);
    if (!stack_base)
    {
        process_free(proc);
        return NULL;
    }
    for (size_t i = 0; i < proc->task.num_stack_pages; i++)
    {
        proc->task.stack_pages[i] = (void *)((uintptr_t)stack_base +
                                             (proc->task.num_stack_pages - 1 - i) * PAGE_SIZE);
    }
    for (size_t i = 0; i < proc->task.num_stack_pages; i++)
    {

        memcpy(proc->task.stack_pages[i], _proc->task.stack_pages[i], PAGE_SIZE);

        if (pml4_map(proc->pml4, (void *)(PROCESS_STACK_VADDR_BASE + PROCESS_STACK_SIZE - PAGE_SIZE - i * PAGE_SIZE), proc->task.stack_pages[i], PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER) < 0)
        {
            process_free(proc);
            return NULL;
        }
    }

    proc->num_heap_pages = 0;
    for (size_t i = 0; i < _proc->num_heap_pages; i++)
    {
        void *heap_page = pmm_alloc();
        if (!heap_page)
        {
            process_free(proc);
            return NULL;
        }

        proc->heap_pages[i] = heap_page;
        memcpy(heap_page, _proc->heap_pages[i], PAGE_SIZE);

        if (pml4_map(proc->pml4, (void *)(PROCESS_HEAP_VADDR_BASE + (i * PAGE_SIZE)), heap_page, PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER) < 0)
        {
            process_free(proc);
            return NULL;
        }
        proc->num_heap_pages++;
    }

    if (elf_load_and_map_copy(proc, proc->elf, _proc) < 0)
    {
        process_free(proc);
        return NULL;
    }

    memset(proc->streams, 0, PROCESS_MAX_STREAMS * sizeof(stream_t *));
    for (uint64_t i = 0; i < PROCESS_MAX_STREAMS; i++)
    {
        if (_proc->streams[i] != NULL)
        {
            proc->streams[i] = stream_clone(_proc->streams[i]);
            if (!proc->streams[i])
            {
                process_free(proc);
                return NULL;
            }
        }
    }

    proc->next = NULL;
    proc->pid = current_pid++;

    elf_free(proc->elf);
    proc->elf = NULL;

    return proc;
}

int process_set_args(process_t *proc, char **args, uint16_t num_args)
{
    if (!proc || (num_args && !args) || proc->arguments) return -RES_INVARG;
    proc->num_arguments = num_args;
    proc->arguments = args;

    return RES_SUCCESS;
}

int process_set_envars(process_t *proc, char **envars, uint16_t num_envars)
{
    if (!proc || (num_envars && !envars) || proc->envars) return -RES_INVARG;
    proc->num_envars = num_envars;
    proc->envars = envars;

    return RES_SUCCESS;
}

int process_set_stdin(process_t *proc, stream_t *stdin)
{
    if (!proc || !stdin)
    {
        return -RES_INVARG;
    }
    if (proc->streams[0] != NULL)
    {
        return -RES_EUNKNOWN;
    }

    proc->streams[0] = stream_clone(stdin);
    if (!proc->streams[0])
    {
        return -RES_NOMEM;
    }
    return RES_SUCCESS;
}

int process_set_stdout(process_t *proc, stream_t *stdout)
{
    if (!proc || !stdout)
    {
        return -RES_INVARG;
    }
    if (proc->streams[1] != NULL)
    {
        return -RES_EUNKNOWN;
    }

    proc->streams[1] = stream_clone(stdout);
    if (!proc->streams[1])
    {
        return -RES_NOMEM;
    }
    return RES_SUCCESS;
}

int process_set_stderr(process_t *proc, stream_t *stderr)
{
    if (!proc || !stderr)
    {
        return -RES_INVARG;
    }
    if (proc->streams[2] != NULL)
    {
        return -RES_EUNKNOWN;
    }

    proc->streams[2] = stream_clone(stderr);
    if (!proc->streams[2])
    {
        return -RES_NOMEM;
    }
    return RES_SUCCESS;
}

int setup_initial_stack(process_t *proc)
{
    uint8_t *stack_top = (uint8_t *)pml4_get_phys(proc->pml4, (void *)proc->task.state.rsp, true);
    if (!stack_top)
    {
        return -RES_INVARG;
    }
    uint8_t *sp = stack_top;

    char **argv_pointers = (char **)kmalloc(proc->num_arguments * sizeof(char *));
    if (!argv_pointers)
    {
        return -RES_NOMEM;
    }

    for (int i = proc->num_arguments - 1; i >= 0; i--)
    {
        size_t len = strlen(proc->arguments[i]) + 1;
        sp -= len;
        sp = (uint8_t *)((uintptr_t)sp & ~0xF);
        memcpy(sp, proc->arguments[i], len);
        argv_pointers[i] = (char *)(proc->task.state.rsp - ((uint64_t)stack_top - (uint64_t)sp));
    }

    char **envar_pointers = (char **)kmalloc(proc->num_envars * sizeof(char *));
    if (!envar_pointers)
    {
        kfree(argv_pointers);
        return -RES_NOMEM;
    }

    for (int i = proc->num_envars - 1; i >= 0; i--)
    {
        size_t len = strlen(proc->envars[i]) + 1;
        sp -= len;
        sp = (uint8_t *)((uintptr_t)sp & ~0xF);
        memcpy(sp, proc->envars[i], len);
        envar_pointers[i] = (char *)(proc->task.state.rsp - ((uint64_t)stack_top - (uint64_t)sp));
    }

    sp -= sizeof(int);
    *(int *)sp = proc->num_arguments;

    for (int i = proc->num_arguments - 1; i >= 0; i--)
    {
        sp -= sizeof(char *);
        *(char **)sp = argv_pointers[i];
    }

    char **argv_start = (char **)(proc->task.state.rsp - ((uint64_t)stack_top - (uint64_t)sp));

    sp -= sizeof(char *);
    *(char **)sp = NULL;

    for (int i = proc->num_envars - 1; i >= 0; i--)
    {
        sp -= sizeof(char *);
        *(char **)sp = envar_pointers[i];
    }

    char **envp_start = (char **)(proc->task.state.rsp - ((uint64_t)stack_top - (uint64_t)sp));

    sp -= sizeof(char *);
    *(char **)sp = NULL;

    // The ELF entry point follows the x86-64 ABI and may use aligned SIMD
    // stack accesses before it makes its first call.
    proc->task.state.rsp -= (uint64_t)stack_top - (uint64_t)sp;
    proc->task.state.rsp &= ~(uint64_t)0xF;
    proc->task.state.rdi = proc->num_arguments;
    proc->task.state.rsi = (uint64_t)argv_start;
    proc->task.state.rdx = proc->num_envars;
    proc->task.state.rcx = (uint64_t)envp_start;

    kfree(argv_pointers);
    kfree(envar_pointers);

    return RES_SUCCESS;
}

void *process_allocate_page(process_t *proc)
{
    if (!proc || proc->num_heap_pages >= PROCESS_MAX_HEAP_PAGES)
    {
        return NULL;
    }
    size_t index = proc->num_heap_pages;
    void *virt = (void *)(PROCESS_HEAP_VADDR_BASE + (index * PAGE_SIZE));

    void *page = pmm_alloc();
    if (!page)
    {
        return NULL;
    }

    if (pml4_map(proc->pml4, virt, page, PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER) < 0)
    {
        pmm_free(page);
        return NULL;
    }

    proc->heap_pages[index] = page;
    proc->num_heap_pages++;
    return virt;
}

int64_t process_insert_stream(process_t *proc, stream_t *stream)
{
    if (!proc || !stream)
    {
        return -RES_INVARG;
    }

    for (size_t i = 0; i < PROCESS_MAX_STREAMS; i++)
    {
        if (proc->streams[i] == NULL)
        {
            proc->streams[i] = stream;
            return i;
        }
    }

    return -RES_OVERFLOW;
}

int64_t process_insert_file(process_t *proc, const char *path, uint8_t open_action)
{
    if (!proc || !path)
    {
        return -RES_INVARG;
    }
    for (size_t i = 0; i < PROCESS_MAX_STREAMS; i++)
    {
        if (proc->streams[i] == NULL)
        {
            proc->streams[i] = vfs_open(path, open_action);
            if (!proc->streams[i])
            {
                return -RES_UNAVAILABLE;
            }
            return i;
        }
    }

    return -RES_OVERFLOW;
}

int process_remove_stream(process_t *proc, size_t index)
{
    if (!proc || index >= PROCESS_MAX_STREAMS || !proc->streams[index])
    {
        return -RES_INVARG;
    }
    stream_free(proc->streams[index]);
    proc->streams[index] = NULL;
    return RES_SUCCESS;
}

void process_free(process_t *proc)
{
    if (!proc)
    {
        return;
    }

    if (proc->arguments != NULL)
    {
        for (uint16_t i = 0; i < proc->num_arguments; i++)
        {
            kfree(proc->arguments[i]);
        }
        kfree(proc->arguments);
    }

    if (proc->elf)
    {
        elf_free(proc->elf);
    }
    if (proc->pml4)
    {
        pml4_destroy(proc->pml4);
    }
    if (proc->data_pages)
    {
        for (size_t i = 0; i < proc->num_data_pages; i++)
        {
            pmm_free(proc->data_pages[i]);
        }
        kfree(proc->data_pages);
    }
    if (proc->task.stack_pages)
    {
        for (size_t i = 0; i < proc->task.num_stack_pages; i++)
        {
            pmm_free(proc->task.stack_pages[i]);
        }
        kfree(proc->task.stack_pages);
    }
    for (size_t i = 0; i < proc->num_heap_pages; i++)
    {
        if (proc->heap_pages[i])
        {
            pmm_free(proc->heap_pages[i]);
        }
    }

    if (proc->envars)
    {
        for (uint16_t i = 0; i < proc->num_envars; i++)
        {
            kfree(proc->envars[i]);
        }
        kfree(proc->envars);
    }

    for (int i = 0; i < PROCESS_MAX_STREAMS; i++)
    {
        if (proc->streams[i] != NULL)
        {
            stream_free(proc->streams[i]);
        }
    }

    kfree(proc);
}

process_t *proc_head = NULL;
process_t *current_proc = NULL;

int process_register(process_t *proc)
{
    if (!proc) return -RES_INVARG;
    proc->next = NULL;
    if (!proc_head)
    {
        proc_head = proc;
        return 0;
    }

    process_t *tail = NULL;
    for (tail = proc_head; tail->next != NULL; tail = tail->next)
        ;
    if (!tail)
    {
        return -RES_CORRUPT;
    }

    tail->next = proc;

    return 0;
}

int process_unregister(process_t *proc)
{
    if (!proc_head)
    {
        return -RES_CORRUPT;
    }

    if (current_proc == proc)
    {
        current_proc = proc_head;
        if (proc_head == proc)
        {
            current_proc = proc_head->next;
        }
    }

    if (proc_head == proc)
    {
        proc_head = proc->next;
        return 0;
    }

    for (process_t *tail = proc_head; tail->next != NULL; tail = tail->next)
    {
        if (tail->next == proc)
        {
            if (proc_head == proc)
            {
                proc_head = tail;
            }

            tail->next = proc->next;
            if (tail->next == tail)
            {
                tail->next = NULL;
            }
            return 0;
        }
    }

    if (proc_head == proc)
    {
        proc_head = proc->next;
    }

    if (!proc_head)
    {
        PANIC("no process running");
    }

    return -RES_INVARG; // not found
}

void task_execute(uint64_t rip, uint64_t rsp, uint64_t eflags, task_state_t *state);

static int execute_process(process_t *proc)
{
    if (!proc || !proc->pml4) return -RES_INVARG;
    current_proc = proc;
    task_state_t state = proc->task.state;
    int status = pml4_switch(proc->pml4);
    if (status < 0)
    {
        return status;
    }

    // TODO: execute global constructors
    task_execute(state.rip, state.rsp, 0x202, &state);

    return 0; // never executed
}

int execute_next_other_process(process_t *proc)
{
    if (!proc_head) return proc ? execute_process(proc) : -RES_CORRUPT;

    process_t *start = current_proc && current_proc->next ? current_proc->next : proc_head;
    for (process_t *candidate = start; candidate; candidate = candidate->next)
        if (candidate != proc) return execute_process(candidate);

    for (process_t *candidate = proc_head; candidate && candidate != start; candidate = candidate->next)
        if (candidate != proc) return execute_process(candidate);

    return proc ? execute_process(proc) : execute_next_process();
}

int execute_next_process(void)
{
    if (!proc_head)
    {
        return -RES_CORRUPT;
    }

    if (!current_proc)
    {
        current_proc = proc_head;
    }
    else
    {
        current_proc = current_proc->next;
        if (!current_proc)
        {
            current_proc = proc_head;
        }
    }

    return execute_process(current_proc);
}

process_t *get_current_process(void)
{
    return current_proc;
}

process_t *get_process_from_pid(uint64_t pid)
{
    for (process_t *proc = proc_head; proc != NULL; proc = proc->next)
    {
        if (proc->pid == pid)
        {
            return proc;
        }
    }

    return NULL;
}

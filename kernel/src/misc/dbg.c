#include <kernel/log.h>
#include <kernel/dbg.h>
#include <kernel/kernel.h>
#include <kernel/proc/elf.h>

// STACK SMASH PROTECTOR

uint64_t __stack_chk_guard = 0x00; // gets randomized by bootstrap.asm

void __stack_chk_fail(void)
{
    PANIC_MINIMAL("detected stack smash");
}

// STACK TRACE

struct stackframe
{
    struct stackframe *rbp;
    uint64_t rip;
};

const char *resolve_function_name(uintptr_t addr, const Elf64_Sym *symbols, size_t num_symbols, const char *strtab)
{
    for (size_t i = 0; i < num_symbols; i++)
    {
        uintptr_t sym_start = symbols[i].st_value;
        if (symbols[i].st_size > UINTPTR_MAX - sym_start)
        {
            continue;
        }
        uintptr_t sym_end = sym_start + symbols[i].st_size;

        if (addr >= sym_start && addr < sym_end)
        {
            return &strtab[symbols[i].st_name];
        }
    }

    return NULL;
}

void trace_stack(uint32_t max_frames, void *stackframe)
{
    struct stackframe *stack;
    if (!stackframe)
    {
        __asm__ volatile("movq %%rbp,%0" : "=r"(stack)::);
    }
    else
    {
        stack = stackframe;
    }

    uintptr_t previous_frame = 0;
    for (uint32_t frame = 0; stack && frame < max_frames; frame++)
    {
        uintptr_t frame_address = (uintptr_t)stack;
        if ((frame_address & (sizeof(uintptr_t) - 1)) != 0 ||
            (previous_frame && (frame_address <= previous_frame ||
                                frame_address - previous_frame > 1024 * 1024)))
        {
            klog_raw(LOG_LEVEL_ERROR, " - stack trace stopped: invalid frame link at %p\n", stack);
            break;
        }

        const char *symbol_name = NULL;
        if (boot_info.symtabndx != (uint32_t)-1 && boot_info.num_elf_sections > 0)
        {
            const Elf64_Shdr *symtab = &boot_info.elf_sections[boot_info.symtabndx];
            if (symtab->sh_link < boot_info.num_elf_sections && symtab->sh_entsize != 0)
            {
                const Elf64_Shdr *strings = &boot_info.elf_sections[symtab->sh_link];
                if (strings->sh_addr && symtab->sh_addr &&
                    symtab->sh_size / symtab->sh_entsize <= SIZE_MAX)
                {
                    const char *strtab = (const char *)strings->sh_addr;
                    symbol_name = resolve_function_name(stack->rip,
                        (const Elf64_Sym *)symtab->sh_addr,
                        (size_t)(symtab->sh_size / symtab->sh_entsize), strtab);
                }
            }
        }

        if (!symbol_name)
        {
            symbol_name = "unknown";
        }
        
        klog_raw(LOG_LEVEL_ERROR, " - addr: %p (%s)\n", stack->rip, symbol_name);
        previous_frame = frame_address;
        stack = stack->rbp;
    }
}

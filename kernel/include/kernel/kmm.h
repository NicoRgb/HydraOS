#ifndef _KERNEL_KMM_H
#define _KERNEL_KMM_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include <kernel/status.h>
#include <kernel/vmm.h>

int allocator_init(void);
void *kmalloc(size_t s);
void kfree(void *p);
void *krealloc(void *p, size_t s);

#endif
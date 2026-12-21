#ifndef _KERNEL_VEC_H
#define _KERNEL_VEC_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include <kernel/status.h>

int allocator_init(void);
void *kmalloc(size_t s);
void kfree(void *p);
void *krealloc(void *p, size_t s);

#define CVECTOR NULL

#define cvector(type) type *

#define _VEC_CAPACITY_INCREASAE 8

typedef struct
{
    size_t size;
    size_t capacity;
} vector_metadata_t;

#define _vec_get_metadata(vec) \
    (((vector_metadata_t *)(vec)) - 1)

#define cvector_init(vec_ptr)                                                                                         \
    do                                                                                                                \
    {                                                                                                                 \
        vector_metadata_t *_vec_metadata =                                                                            \
            (vector_metadata_t *)kmalloc(sizeof(vector_metadata_t) + sizeof((vec_ptr)[0]) * _VEC_CAPACITY_INCREASAE); \
        if (_vec_metadata)                                                                                            \
        {                                                                                                             \
            _vec_metadata->size = 0;                                                                                  \
            _vec_metadata->capacity = _VEC_CAPACITY_INCREASAE;                                                        \
            (vec_ptr) = (void *)(_vec_metadata + 1);                                                                  \
            memset((vec_ptr), 0, sizeof((vec_ptr)[0]) * _VEC_CAPACITY_INCREASAE);                                     \
        }                                                                                                             \
        else                                                                                                          \
        {                                                                                                             \
            (vec_ptr) = NULL;                                                                                         \
        }                                                                                                             \
    } while (0)

#define cvector_push(vec_ptr, elem)                                                                                          \
    do                                                                                                                       \
    {                                                                                                                        \
        if ((vec_ptr) == CVECTOR)                                                                                            \
        {                                                                                                                    \
            cvector_init(vec_ptr);                                                                                           \
        }                                                                                                                    \
        if ((vec_ptr) == CVECTOR)                                                                                            \
        {                                                                                                                    \
            break;                                                                                                           \
        }                                                                                                                    \
        vector_metadata_t *_vec_metadata = _vec_get_metadata(vec_ptr);                                                       \
        if (_vec_metadata->capacity < _vec_metadata->size + 1)                                                              \
        {                                                                                                                    \
            size_t _vec_new_capacity = _vec_metadata->capacity + _VEC_CAPACITY_INCREASAE;                                    \
            vector_metadata_t *_vec_new_metadata = (vector_metadata_t *)krealloc(                                           \
                _vec_metadata, sizeof(vector_metadata_t) + sizeof((vec_ptr)[0]) * _vec_new_capacity);                        \
            if (!_vec_new_metadata)                                                                                          \
            {                                                                                                                \
                break;                                                                                                       \
            }                                                                                                                \
            _vec_metadata = _vec_new_metadata;                                                                               \
            _vec_metadata->capacity = _vec_new_capacity;                                                                     \
            (vec_ptr) = (void *)(_vec_metadata + 1);                                                                         \
        }                                                                                                                    \
        (vec_ptr)[_vec_metadata->size++] = (elem);                                                                           \
    } while (0)

#define cvector_size(vec_ptr) \
    ((vec_ptr) ? _vec_get_metadata(vec_ptr)->size : 0)

#endif

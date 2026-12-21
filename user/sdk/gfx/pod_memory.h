/* How much of its RAM a Pod is using. */
#ifndef EMBRIN_POD_MEMORY_H
#define EMBRIN_POD_MEMORY_H

#include <stdint.h>

/* All in bytes. The Pod's RAM is its stack, variables and heap, at most 256 KB together. */
typedef struct {
    uint32_t ram_max;    /* the most a Pod may have */
    uint32_t ram_used;   /* what this Pod was built with: stack + variables + heap */
    uint32_t heap_size;  /* HEAP of the build */
    uint32_t heap_free;  /* still to be had from malloc */
    uint32_t stack_size; /* STACK of the build */
    uint32_t stack_free; /* never used so far */
} pod_memory_t;

/* Measures now. */
void pod_memory(pod_memory_t *out);

#endif

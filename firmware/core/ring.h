/*
 * ring.h - single-producer, single-consumer byte ring buffer.
 *
 * The UART receive interrupt is the only producer and the main loop the only
 * consumer, so no lock is needed: each side writes only its own index, and a
 * memory barrier orders the data write before the index write.
 */
#ifndef SYSTOLE_RING_H
#define SYSTOLE_RING_H

#include <stdint.h>

#ifndef RING_SIZE
#define RING_SIZE 1024u                         /* must be a power of two */
#endif
#if (RING_SIZE & (RING_SIZE - 1u)) != 0
#error "RING_SIZE must be a power of two"
#endif

#if defined(__ARM_ARCH)
#define RING_BARRIER() __asm volatile("dmb" ::: "memory")
#else
#define RING_BARRIER() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif

typedef struct {
    uint8_t data[RING_SIZE];
    volatile uint32_t head;                     /* written by the producer */
    volatile uint32_t tail;                     /* written by the consumer */
    volatile uint32_t overruns;                 /* bytes dropped because the ring was full */
} ring_t;

static inline void ring_init(ring_t *r) { r->head = r->tail = r->overruns = 0; }

static inline uint32_t ring_count(const ring_t *r) { return r->head - r->tail; }

static inline int ring_push(ring_t *r, uint8_t b)
{
    uint32_t h = r->head;
    if (h - r->tail >= RING_SIZE) {
        r->overruns++;
        return 0;
    }
    r->data[h & (RING_SIZE - 1u)] = b;
    RING_BARRIER();
    r->head = h + 1u;
    return 1;
}

static inline int ring_pop(ring_t *r, uint8_t *b)
{
    uint32_t t = r->tail;
    if (t == r->head)
        return 0;
    RING_BARRIER();
    *b = r->data[t & (RING_SIZE - 1u)];
    RING_BARRIER();
    r->tail = t + 1u;
    return 1;
}

#endif

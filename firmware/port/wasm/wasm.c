/*
 * wasm.c - the detector compiled to WebAssembly for the browser console.
 *
 * The page writes raw samples into `samples`, calls sys_push(n), and reads
 * back the beats found plus, for drawing, each sample's band-passed value,
 * integrator value and detection threshold. qrs.c is the same file the
 * firmware is built from.
 */
#include <stddef.h>
#include <stdint.h>

#include "qrs.h"

#define CHUNK 4096
#define EXPORT(name) __attribute__((export_name(#name)))

void *memset(void *dst, int c, size_t n)
{
    uint8_t *d = dst;
    while (n--)
        *d++ = (uint8_t)c;
    return dst;
}

void *memcpy(void *restrict dst, const void *restrict src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    while (n--)
        *d++ = *s++;
    return dst;
}

static qrs_t q;
int16_t samples[CHUNK];
int32_t trace_bp[CHUNK];
uint32_t trace_mwi[CHUNK];
uint32_t trace_thr[CHUNK];
uint32_t beat_sample[CHUNK];
uint32_t beat_rr[CHUNK];
uint8_t beat_flags[CHUNK];

EXPORT(sys_init) void sys_init(void) { qrs_init(&q); }
EXPORT(sys_samples) int16_t *sys_samples(void) { return samples; }
EXPORT(sys_trace_bp) int32_t *sys_trace_bp(void) { return trace_bp; }
EXPORT(sys_trace_mwi) uint32_t *sys_trace_mwi(void) { return trace_mwi; }
EXPORT(sys_trace_thr) uint32_t *sys_trace_thr(void) { return trace_thr; }
EXPORT(sys_beat_sample) uint32_t *sys_beat_sample(void) { return beat_sample; }
EXPORT(sys_beat_rr) uint32_t *sys_beat_rr(void) { return beat_rr; }
EXPORT(sys_beat_flags) uint8_t *sys_beat_flags(void) { return beat_flags; }
EXPORT(sys_heart_rate_x10) uint32_t sys_heart_rate_x10(void) { return qrs_heart_rate_x10(&q); }
EXPORT(sys_state_bytes) uint32_t sys_state_bytes(void) { return (uint32_t)sizeof q; }

/* Process n samples (n <= CHUNK); returns the number of beats found. */
EXPORT(sys_push) uint32_t sys_push(uint32_t n)
{
    uint32_t beats = 0;
    qrs_beat_t b;
    for (uint32_t i = 0; i < n && i < CHUNK; i++) {
        qrs_step(&q, samples[i]);
        trace_bp[i] = q.bp[(q.n - 1u) % QRS_BP_HIST];
        trace_mwi[i] = q.mwi_sum;
        trace_thr[i] = q.learning ? 0u : q.thr1;
        while (qrs_next(&q, &b) && beats < CHUNK) {
            beat_sample[beats] = b.sample;
            beat_rr[beats] = b.rr;
            beat_flags[beats] = b.flags;
            beats++;
        }
    }
    return beats;
}

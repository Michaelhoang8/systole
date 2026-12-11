/* The detector on synthetic signals whose right answer is known. */
#include <math.h>
#include <stdint.h>

#include "check.h"
#include "qrs.h"

/* A rough QRS: a narrow positive spike between two small dips, ~90 ms wide. */
static double qrs_shape(double t_ms)
{
    return 1.0 * exp(-pow(t_ms / 12.0, 2)) - 0.25 * exp(-pow((t_ms + 25) / 10.0, 2))
         - 0.3 * exp(-pow((t_ms - 25) / 10.0, 2));
}

/* T wave: broad and low, 250 ms after the R peak. */
static double t_shape(double t_ms) { return 0.25 * exp(-pow((t_ms - 250) / 60.0, 2)); }

typedef struct {
    uint32_t beats[512];
    uint8_t flags[512];
    unsigned n;
} result_t;

static void run(int16_t (*signal)(uint32_t), uint32_t samples, result_t *r)
{
    static qrs_t q;
    qrs_init(&q);
    r->n = 0;
    qrs_beat_t b;
    for (uint32_t i = 0; i < samples; i++) {
        qrs_step(&q, signal(i));
        while (qrs_next(&q, &b))
            if (r->n < 512) {
                r->flags[r->n] = b.flags;
                r->beats[r->n++] = b.sample;
            }
    }
}

#define RR 288u          /* 0.8 s: 75 beats per minute */
#define FIRST 100u

static double beat_train(uint32_t i, double amp_mv, int skip_amp_beat)
{
    double v = 0;
    for (int k = -1; k <= 1; k++) {
        long nearest = (long)((i + RR / 2) / RR) + k;
        long c = (long)FIRST + nearest * (long)RR;
        if (c < 0)
            continue;
        double t = ((double)i - (double)c) * 1000.0 / QRS_FS;
        double a = (skip_amp_beat >= 0 && nearest == skip_amp_beat) ? 0.4 * amp_mv : amp_mv;
        v += a * qrs_shape(t) + amp_mv * t_shape(t);
    }
    return v;
}

static int16_t steady(uint32_t i) { return (int16_t)(1024 + 200.0 * beat_train(i, 1.0, -1)); }
static int16_t one_weak_beat(uint32_t i) { return (int16_t)(1024 + 200.0 * beat_train(i, 1.0, 40)); }
static int16_t flat(uint32_t i) { (void)i; return 1500; }
static int16_t clipped(uint32_t i) { return (i / 97u) % 2u ? 2047 : -2048; }
static int16_t wandering(uint32_t i)
{
    /* the steady train on a 0.3 Hz baseline swing of 2 mV */
    return (int16_t)(1024 + 400.0 * sin(2 * M_PI * 0.3 * i / QRS_FS) + 200.0 * beat_train(i, 1.0, -1));
}

static unsigned found_within(const result_t *r, uint32_t center, uint32_t tol)
{
    for (unsigned k = 0; k < r->n; k++)
        if (r->beats[k] + tol >= center && r->beats[k] <= center + tol)
            return 1;
    return 0;
}

void test_steady_rhythm_every_beat_found(void)
{
    static result_t r;
    const uint32_t n = 60u * QRS_FS;                      /* one minute */
    run(steady, n, &r);
    unsigned expected = (n - FIRST) / RR + 1u, hits = 0;
    for (unsigned k = 0; k < expected; k++)
        hits += found_within(&r, FIRST + k * RR, QRS_MS(50));
    CHECK_EQ(hits, expected);
    CHECK_EQ(r.n, expected);                               /* and no T waves counted */
}

void test_heart_rate_reads_75(void)
{
    static qrs_t q;
    qrs_init(&q);
    qrs_beat_t b;
    for (uint32_t i = 0; i < 30u * QRS_FS; i++) {
        qrs_step(&q, steady(i));
        while (qrs_next(&q, &b))
            ;
    }
    CHECK_EQ(qrs_heart_rate_x10(&q), 750);                /* 75.0 bpm */
}

void test_weak_beat_recovered_by_search_back(void)
{
    static result_t r;
    run(one_weak_beat, 60u * QRS_FS, &r);
    /* a beat at 40% of the usual height is still found (directly or by search-back) */
    CHECK(found_within(&r, FIRST + 40u * RR, QRS_MS(50)));
    CHECK_EQ(r.n, (60u * QRS_FS - FIRST) / RR + 1u);
}

void test_flat_line_reports_nothing(void)
{
    static result_t r;
    run(flat, 30u * QRS_FS, &r);
    CHECK_EQ(r.n, 0);
}

void test_baseline_wander_does_not_break_detection(void)
{
    static result_t r;
    run(wandering, 60u * QRS_FS, &r);
    unsigned expected = (60u * QRS_FS - FIRST) / RR + 1u, hits = 0;
    for (unsigned k = 0; k < expected; k++)
        hits += found_within(&r, FIRST + k * RR, QRS_MS(50));
    CHECK_EQ(hits, expected);
}

void test_full_scale_input_is_safe(void)
{
    /* rail-to-rail square wave: the clamped square keeps the integrator from
     * overflowing; the sanitizers in "make unit" catch any undefined behaviour */
    static result_t r;
    run(clipped, 60u * QRS_FS, &r);
    CHECK(r.n < 512);
}

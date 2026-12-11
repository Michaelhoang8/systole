/*
 * qrs.h - streaming QRS (heartbeat) detector for a single ECG lead at 360 Hz.
 *
 * Integer arithmetic only, no heap, fixed memory (sizeof(qrs_t)), constant
 * work per sample. The design follows Pan & Tompkins (1985): band-pass,
 * derivative, squaring, moving-window integration, then adaptive thresholds
 * with a refractory period, T-wave rejection and search-back for missed beats.
 */
#ifndef SYSTOLE_QRS_H
#define SYSTOLE_QRS_H

#include <stdint.h>

#define QRS_FS            360u                 /* samples per second */
#define QRS_MS(ms)        ((uint32_t)(ms) * QRS_FS / 1000u)

/* Filter geometry (in samples) */
#define QRS_LP_M          11u                  /* low-pass notch spacing: ~11 Hz cut-off   */
#define QRS_HP_N          32u                  /* high-pass moving-average length: ~5 Hz  */
#define QRS_MWI_N         54u                  /* integration window: 150 ms               */
#define QRS_BP_HIST       128u                 /* band-passed history kept for locating R  */
#define QRS_LEARN_PEAKS   16u

/* Delay from a raw sample to the same feature in the band-passed signal */
#define QRS_BP_DELAY      ((QRS_LP_M - 1u) + (QRS_HP_N / 2u))

enum {
    QRS_FLAG_SEARCHBACK = 1u << 0,  /* found by looking back after a long gap      */
    QRS_FLAG_IRREGULAR  = 1u << 1,  /* recent RR intervals are irregular           */
    QRS_FLAG_LEARNING   = 1u << 2,  /* found while thresholds were still learning  */
};

typedef struct {
    uint32_t sample;   /* index of the R peak, counted from the first sample */
    uint32_t rr;       /* samples since the previous beat (0 for the first)  */
    uint8_t  flags;
} qrs_beat_t;

typedef struct {
    uint32_t value;
    uint32_t time;     /* sample index of the integrator peak */
    int32_t  slope;    /* steepest band-passed slope near the peak */
    uint32_t r_time;   /* estimated R-peak sample index */
} qrs_peak_t;

typedef struct {
    /* --- filters --- */
    int16_t  x[2u * QRS_LP_M + 1u];   uint8_t xi;    /* raw input history        */
    int32_t  lp1, lp2;                                /* low-pass y[n-1], y[n-2]  */
    int32_t  hp_hist[QRS_HP_N];       uint8_t hi;    /* low-passed history       */
    int32_t  hp_sum;
    int32_t  bp[QRS_BP_HIST];         uint8_t bi;    /* band-passed history      */
    int32_t  d1, d2, d3, d4;                         /* derivative history       */
    uint32_t mwi_hist[QRS_MWI_N];     uint8_t mi;
    uint32_t mwi_sum;

    /* --- peak finding on the integrator output --- */
    uint32_t cand_value, cand_time;
    uint32_t prev_mwi;
    uint8_t  rising;

    /* --- adaptive thresholds (integrator units) --- */
    uint32_t spki, npki, thr1, thr2;
    int32_t  last_slope;              /* slope of the previous QRS */

    /* --- rhythm --- */
    uint32_t rr_recent[8];  uint8_t rr_n, rr_i;
    uint32_t rr_regular[8]; uint8_t rg_n, rg_i;
    uint32_t rr_avg1, rr_avg2;
    uint32_t last_qrs;                /* integrator-peak time of the last QRS */
    uint32_t last_r;                  /* R-peak sample of the last beat       */
    uint8_t  have_qrs;
    uint8_t  irregular;

    /* --- search-back: the strongest rejected peak since the last QRS --- */
    qrs_peak_t best_noise;
    uint8_t  have_noise;

    /* --- start-up learning --- */
    uint8_t  learning;
    uint32_t learn_max, learn_sum, learn_count, learn_start;
    qrs_peak_t learn[QRS_LEARN_PEAKS]; uint8_t learn_n;

    /* --- output queue (learning can release several beats at once) --- */
    qrs_beat_t out[QRS_LEARN_PEAKS]; uint8_t out_head, out_tail;

    uint32_t n;                       /* samples processed */
} qrs_t;

void qrs_init(qrs_t *q);

/* Feed one raw ECG sample (ADC counts, any baseline). */
void qrs_step(qrs_t *q, int16_t sample);

/* Take the next detected beat, if any. Returns 1 when *beat was filled. */
int qrs_next(qrs_t *q, qrs_beat_t *beat);

/* Heart rate in tenths of a beat per minute, from the median of recent RR intervals (0 if unknown). */
uint32_t qrs_heart_rate_x10(const qrs_t *q);

#endif

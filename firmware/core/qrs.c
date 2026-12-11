/*
 * qrs.c - streaming QRS detector. See qrs.h for the outline.
 *
 * Signal path, per sample:
 *   raw ──▶ low-pass ──▶ high-pass ──▶ derivative ──▶ square ──▶ moving-window
 *          (~11 Hz)      (~5 Hz)                       (clamped)  integration (150 ms)
 *
 * The integrator output has one smooth hump per QRS complex. Each hump's peak
 * is compared with two adaptive levels (signal SPKI and noise NPKI); peaks in
 * the 200 ms after a beat are ignored, low-slope peaks soon after a beat are
 * treated as T waves, and if no beat arrives within 166% of the usual RR
 * interval the strongest rejected peak is taken after all (search-back).
 */
#include "qrs.h"

#include "mem.h"

#define REFRACTORY       QRS_MS(200)
#define T_WAVE_WINDOW    QRS_MS(360)
#define PEAK_HOLD        QRS_MS(95)
#define LEARN_SAMPLES    (2u * QRS_FS)
#define RELEARN_AFTER    (8u * QRS_FS)  /* no beat for 8 s: start learning again */
#define SQUARE_SHIFT     4
#define SQUARE_MAX       (1u << 24)     /* 54 clamped squares cannot overflow 32 bits */

static uint32_t abs32(int32_t v) { return v < 0 ? (uint32_t)(-v) : (uint32_t)v; }

static void set_thresholds(qrs_t *q)
{
    uint32_t span = q->spki > q->npki ? q->spki - q->npki : 0;
    q->thr1 = q->npki + span / 4u;
    if (q->irregular)
        q->thr1 /= 2u;
    q->thr2 = q->thr1 / 2u;
}

/* Inspect the band-passed history around an integrator peak: the steepest
 * slope (for T-wave rejection) and the largest excursion (the R peak). */
static void describe(const qrs_t *q, qrs_peak_t *p)
{
    uint32_t from = p->time > QRS_MWI_N + 4u ? p->time - QRS_MWI_N - 4u : 1u;
    uint32_t best_amp = 0, best_k = p->time;
    int32_t best_slope = 0;
    for (uint32_t k = from; k <= p->time; k++) {
        int32_t v = q->bp[k % QRS_BP_HIST];
        int32_t prev = q->bp[(k - 1u) % QRS_BP_HIST];
        uint32_t s = abs32(v - prev);
        if ((int32_t)s > best_slope)
            best_slope = (int32_t)s;
        if (abs32(v) > best_amp) {
            best_amp = abs32(v);
            best_k = k;
        }
    }
    p->slope = best_slope;
    p->r_time = best_k > QRS_BP_DELAY ? best_k - QRS_BP_DELAY : 0u;
}

static void push_out(qrs_t *q, const qrs_beat_t *b)
{
    uint8_t next = (uint8_t)((q->out_head + 1u) % QRS_LEARN_PEAKS);
    if (next == q->out_tail)            /* full: drop the oldest */
        q->out_tail = (uint8_t)((q->out_tail + 1u) % QRS_LEARN_PEAKS);
    q->out[q->out_head] = *b;
    q->out_head = next;
}

static uint32_t mean8(const uint32_t *v, uint8_t n)
{
    uint32_t s = 0;
    for (uint8_t i = 0; i < n; i++)
        s += v[i];
    return n ? s / n : 0;
}

static void note_rr(qrs_t *q, uint32_t rr)
{
    q->rr_recent[q->rr_i] = rr;
    q->rr_i = (uint8_t)((q->rr_i + 1u) & 7u);
    if (q->rr_n < 8u)
        q->rr_n++;
    q->rr_avg1 = mean8(q->rr_recent, q->rr_n);

    /* "regular" intervals: within 92-116% of the regular average */
    if (q->rg_n < 8u || (rr * 100u >= q->rr_avg2 * 92u && rr * 100u <= q->rr_avg2 * 116u)) {
        q->rr_regular[q->rg_i] = rr;
        q->rg_i = (uint8_t)((q->rg_i + 1u) & 7u);
        if (q->rg_n < 8u)
            q->rg_n++;
        q->rr_avg2 = mean8(q->rr_regular, q->rg_n);
    }
    q->irregular = q->rg_n >= 8u &&
                   (q->rr_avg1 * 100u < q->rr_avg2 * 92u || q->rr_avg1 * 100u > q->rr_avg2 * 116u);
}

static void accept(qrs_t *q, const qrs_peak_t *p, uint8_t flags)
{
    qrs_beat_t b;
    uint32_t r = p->r_time;
    if (q->have_qrs && r <= q->last_r)
        r = q->last_r + 1u;
    b.sample = r;
    b.rr = q->have_qrs ? r - q->last_r : 0u;
    if (q->have_qrs)
        note_rr(q, b.rr);
    b.flags = (uint8_t)(flags | (q->irregular ? QRS_FLAG_IRREGULAR : 0u));

    if (flags & QRS_FLAG_SEARCHBACK)
        q->spki = p->value / 4u + q->spki - q->spki / 4u;
    else
        q->spki = p->value / 8u + q->spki - q->spki / 8u;
    set_thresholds(q);

    q->last_qrs = p->time;
    q->last_r = r;
    q->last_slope = p->slope;
    q->have_qrs = 1;
    q->have_noise = 0;
    push_out(q, &b);
}

static void reject(qrs_t *q, const qrs_peak_t *p)
{
    q->npki = p->value / 8u + q->npki - q->npki / 8u;
    set_thresholds(q);
    if (q->have_qrs && p->time - q->last_qrs > T_WAVE_WINDOW &&
        (!q->have_noise || p->value > q->best_noise.value)) {
        q->best_noise = *p;
        q->have_noise = 1;
    }
}

static void classify(qrs_t *q, const qrs_peak_t *p, uint8_t flags)
{
    uint32_t since = q->have_qrs ? p->time - q->last_qrs : UINT32_MAX;
    if (since < REFRACTORY)
        return;                                          /* inside the refractory period */
    if (p->value >= q->thr1) {
        if (since < T_WAVE_WINDOW && p->slope < q->last_slope / 2) {
            reject(q, p);                                /* a T wave, not a beat */
            return;
        }
        accept(q, p, flags);
    } else {
        reject(q, p);
    }
}

static void finish_learning(qrs_t *q)
{
    /* learn_sum holds integrator values / 64, so it cannot overflow in 2 s */
    uint32_t mean = q->learn_count ? (q->learn_sum / q->learn_count) * 64u : 0;
    q->spki = q->learn_max / 2u;
    q->npki = mean / 2u;
    set_thresholds(q);
    q->learning = 0;
    for (uint8_t i = 0; i < q->learn_n; i++)
        classify(q, &q->learn[i], QRS_FLAG_LEARNING);
}

static void on_peak(qrs_t *q, uint32_t value, uint32_t time)
{
    qrs_peak_t p = {value, time, 0, 0};
    describe(q, &p);
    if (q->learning) {
        if (value > q->learn_max)
            q->learn_max = value;
        if (q->learn_n < QRS_LEARN_PEAKS)
            q->learn[q->learn_n++] = p;
        return;
    }
    classify(q, &p, 0);
}

void qrs_init(qrs_t *q)
{
    memset(q, 0, sizeof *q);
    q->learning = 1;
}

/* Fill the filter histories as if the first sample had always been there,
 * so the electrode's DC offset does not ring through the filters as a fake beat. */
static void prime(qrs_t *q, int16_t first)
{
    for (unsigned i = 0; i < sizeof q->x / sizeof q->x[0]; i++)
        q->x[i] = first;
    int32_t settled = (int32_t)(QRS_LP_M * QRS_LP_M) * first;
    q->lp1 = q->lp2 = settled;
    for (unsigned i = 0; i < QRS_HP_N; i++)
        q->hp_hist[i] = settled;
    q->hp_sum = (int32_t)QRS_HP_N * settled;
}

static void relearn(qrs_t *q)
{
    q->learning = 1;
    q->learn_max = q->learn_sum = q->learn_count = 0;
    q->learn_n = 0;
    q->learn_start = q->n;
    q->have_noise = 0;
}

void qrs_step(qrs_t *q, int16_t sample)
{
    uint32_t n = q->n;
    if (n == 0)
        prime(q, sample);

    /* low-pass: y[n] = 2y[n-1] - y[n-2] + x[n] - 2x[n-M] + x[n-2M]  (gain M^2 = 121) */
    const uint8_t L = 2u * QRS_LP_M + 1u;
    q->x[q->xi] = sample;
    int32_t xm  = q->x[(q->xi + L - QRS_LP_M) % L];
    int32_t x2m = q->x[(q->xi + 1u) % L];
    q->xi = (uint8_t)((q->xi + 1u) % L);
    int32_t lp = 2 * q->lp1 - q->lp2 + sample - 2 * xm + x2m;
    q->lp2 = q->lp1;
    q->lp1 = lp;

    /* high-pass: the low-passed value from N/2 samples ago minus the N-sample mean */
    int32_t oldest = q->hp_hist[q->hi];
    int32_t mid = q->hp_hist[(q->hi + QRS_HP_N / 2u) % QRS_HP_N];
    q->hp_sum += lp - oldest;
    q->hp_hist[q->hi] = lp;
    q->hi = (uint8_t)((q->hi + 1u) % QRS_HP_N);
    int32_t bp = (int32_t)(QRS_HP_N) * mid - q->hp_sum;
    bp /= (int32_t)QRS_HP_N;
    q->bp[n % QRS_BP_HIST] = bp;

    /* five-point derivative, then a clamped square */
    int32_t d = (2 * bp + q->d1 - q->d3 - 2 * q->d4) / 8;
    q->d4 = q->d3; q->d3 = q->d2; q->d2 = q->d1; q->d1 = bp;
    int32_t ds = d / (1 << SQUARE_SHIFT);
    uint32_t sq = (uint32_t)(ds * ds);
    if (abs32(ds) > 4096u || sq > SQUARE_MAX)
        sq = SQUARE_MAX;

    /* moving-window integration over 150 ms */
    q->mwi_sum += sq - q->mwi_hist[q->mi];
    q->mwi_hist[q->mi] = sq;
    q->mi = (uint8_t)((q->mi + 1u) % QRS_MWI_N);
    uint32_t mwi = q->mwi_sum;

    if (q->learning) {
        q->learn_sum += mwi / 64u;
        q->learn_count++;
    }

    /* peak finding: hold the highest point until the hump falls to half or 95 ms pass */
    if (mwi > q->prev_mwi && !q->rising) {
        q->rising = 1;
        q->cand_value = 0;
    }
    if (q->rising) {
        if (mwi > q->cand_value) {
            q->cand_value = mwi;
            q->cand_time = n;
        } else if (mwi < q->cand_value / 2u || n - q->cand_time >= PEAK_HOLD) {
            q->rising = 0;
            if (q->cand_value > 0)
                on_peak(q, q->cand_value, q->cand_time);
        }
    }
    q->prev_mwi = mwi;

    if (q->learning && n + 1u >= q->learn_start + LEARN_SAMPLES)
        finish_learning(q);

    /* search-back: a long gap means a beat was probably missed */
    uint32_t expected = q->rr_avg2 ? q->rr_avg2 : QRS_FS;
    if (!q->learning && q->have_qrs && q->have_noise &&
        n - q->last_qrs > expected * 166u / 100u &&
        q->best_noise.value >= q->thr2) {
        qrs_peak_t p = q->best_noise;
        q->have_noise = 0;
        accept(q, &p, QRS_FLAG_SEARCHBACK);
    }
    if (!q->learning && n - (q->have_qrs ? q->last_qrs : q->learn_start) > RELEARN_AFTER)
        relearn(q);

    q->n = n + 1u;
}

int qrs_next(qrs_t *q, qrs_beat_t *beat)
{
    if (q->out_tail == q->out_head)
        return 0;
    *beat = q->out[q->out_tail];
    q->out_tail = (uint8_t)((q->out_tail + 1u) % QRS_LEARN_PEAKS);
    return 1;
}

uint32_t qrs_heart_rate_x10(const qrs_t *q)
{
    if (q->rr_n == 0)
        return 0;
    uint32_t v[8];
    uint8_t n = q->rr_n;
    memcpy(v, q->rr_recent, sizeof v);
    for (uint8_t i = 1; i < n; i++)                       /* insertion sort, n <= 8 */
        for (uint8_t j = i; j > 0 && v[j - 1u] > v[j]; j--) {
            uint32_t t = v[j]; v[j] = v[j - 1u]; v[j - 1u] = t;
        }
    uint32_t med = (n & 1u) ? v[n / 2u] : (v[n / 2u - 1u] + v[n / 2u]) / 2u;
    return med ? (600u * QRS_FS + med / 2u) / med : 0;
}

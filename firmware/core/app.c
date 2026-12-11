#include "app.h"

#include "mem.h"

#include "crc16.h"

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, (uint16_t)v); put16(p + 2, (uint16_t)(v >> 16)); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static void send(app_t *a, uint8_t type, const uint8_t *payload, size_t len)
{
    uint8_t raw[PROTO_MAX_FRAME];
    uint8_t wire[COBS_MAX(PROTO_MAX_FRAME) + 1u];
    raw[0] = type;
    put16(raw + 1, a->tx_seq++);
    memcpy(raw + 3, payload, len);
    put16(raw + 3 + len, crc16(raw, 3 + len));
    size_t n = cobs_encode(raw, 5 + len, wire);
    wire[n++] = 0;
    a->port.tx(wire, n, a->port.ctx);
}

static void send_status(app_t *a)
{
    uint8_t p[24];
    a->st.stack_free = a->port.stack_free ? a->port.stack_free(a->port.ctx) : 0;
    a->st.tick_scale = a->port.tick_scale;
    a->st.overruns = a->port.overruns ? a->port.overruns(a->port.ctx) : 0;
    put32(p, a->st.samples);
    put32(p + 4, a->st.beats);
    put16(p + 8, a->st.bad_frames);
    put16(p + 10, a->st.lost_frames);
    put16(p + 12, a->st.overruns);
    put16(p + 14, a->st.stack_free);
    put32(p + 16, a->st.work_ticks);
    put32(p + 20, a->st.tick_scale);
    send(a, PROTO_STATUS, p, sizeof p);
}

static void report_beats(app_t *a)
{
    qrs_beat_t b;
    while (qrs_next(&a->qrs, &b)) {
        uint8_t p[9];
        uint32_t rr = b.rr > 0xFFFFu ? 0xFFFFu : b.rr;
        uint32_t hr = qrs_heart_rate_x10(&a->qrs);
        put32(p, b.sample);
        put16(p + 4, (uint16_t)rr);
        put16(p + 6, (uint16_t)(hr > 0xFFFFu ? 0xFFFFu : hr));
        p[8] = b.flags;
        send(a, PROTO_BEAT, p, sizeof p);
        a->st.beats++;
    }
}

static void handle(app_t *a, const uint8_t *f, size_t len)
{
    if (len < 5 || get16(f + len - 2) != crc16(f, len - 2)) {
        a->st.bad_frames++;
        return;
    }
    uint16_t seq = get16(f + 1);
    if (a->seq_known && seq != a->next_seq)
        a->st.lost_frames++;
    a->next_seq = (uint16_t)(seq + 1u);
    a->seq_known = 1;

    const uint8_t *p = f + 3;
    size_t plen = len - 5;
    switch (f[0]) {
    case PROTO_SAMPLES:
        for (size_t i = 0; i + 1 < plen; i += 2) {
            uint32_t t0 = a->port.ticks ? a->port.ticks(a->port.ctx) : 0;
            qrs_step(&a->qrs, (int16_t)get16(p + i));
            if (a->port.ticks)
                a->st.work_ticks += a->port.ticks(a->port.ctx) - t0;
            a->st.samples++;
            report_beats(a);
        }
        break;
    case PROTO_RESET:
        qrs_init(&a->qrs);
        memset(&a->st, 0, sizeof a->st);
        a->seq_known = 0;
        break;
    case PROTO_END:
        send_status(a);
        if (a->port.stop)
            a->port.stop(a->port.ctx);
        break;
    default:
        a->st.bad_frames++;
    }
}

void app_init(app_t *a, const app_port_t *port)
{
    memset(a, 0, sizeof *a);
    a->port = *port;
    qrs_init(&a->qrs);
    uint8_t hello[2] = {PROTO_VERSION, (uint8_t)(QRS_FS / 10u)};
    send(a, PROTO_HELLO, hello, sizeof hello);
}

void app_rx_byte(app_t *a, uint8_t b)
{
    if (b != 0) {
        if (a->rx_len < sizeof a->rx)
            a->rx[a->rx_len++] = b;
        else
            a->rx_overflow = 1;
        return;
    }
    if (a->rx_len && !a->rx_overflow) {
        uint8_t frame[PROTO_MAX_FRAME];
        size_t n = cobs_decode(a->rx, a->rx_len, frame, sizeof frame);
        if (n)
            handle(a, frame, n);
        else
            a->st.bad_frames++;
    } else if (a->rx_overflow) {
        a->st.bad_frames++;
    }
    a->rx_len = 0;
    a->rx_overflow = 0;
}

/* The protocol handler: frames in, frames out. */
#include <stdint.h>
#include <string.h>

#include "app.h"
#include "check.h"
#include "cobs.h"
#include "crc16.h"

static uint8_t out[1 << 16];
static size_t out_len;
static int stopped;
static void tx(const uint8_t *b, size_t n, void *ctx) { (void)ctx; memcpy(out + out_len, b, n); out_len += n; }
static void stop(void *ctx) { (void)ctx; stopped = 1; }

static void send_frame(app_t *a, uint8_t type, uint16_t seq, const uint8_t *p, size_t n, int corrupt)
{
    uint8_t raw[PROTO_MAX_FRAME], wire[COBS_MAX(PROTO_MAX_FRAME) + 1];
    raw[0] = type; raw[1] = (uint8_t)seq; raw[2] = (uint8_t)(seq >> 8);
    if (n)
        memcpy(raw + 3, p, n);
    uint16_t c = crc16(raw, 3 + n);
    raw[3 + n] = (uint8_t)c; raw[4 + n] = (uint8_t)(c >> 8);
    if (corrupt)
        raw[3] ^= 0x40;
    size_t w = cobs_encode(raw, 5 + n, wire);
    for (size_t i = 0; i < w; i++)
        app_rx_byte(a, wire[i]);
    app_rx_byte(a, 0);
}

/* Decode the frames written so far; returns how many have the given type. */
static unsigned count_type(uint8_t type, proto_status_t *st)
{
    unsigned n = 0;
    size_t start = 0;
    for (size_t i = 0; i < out_len; i++) {
        if (out[i] != 0)
            continue;
        uint8_t f[PROTO_MAX_FRAME];
        size_t len = cobs_decode(out + start, i - start, f, sizeof f);
        start = i + 1;
        if (len < 5 || crc16(f, len - 2) != (uint16_t)(f[len - 2] | (f[len - 1] << 8)))
            continue;
        if (f[0] == type) {
            n++;
            if (st && type == PROTO_STATUS) {
                memcpy(&st->samples, f + 3, 4);
                memcpy(&st->beats, f + 7, 4);
                memcpy(&st->bad_frames, f + 11, 2);
                memcpy(&st->lost_frames, f + 13, 2);
            }
        }
    }
    return n;
}

static app_t app;
static void start(void)
{
    out_len = 0;
    stopped = 0;
    app_port_t port = {tx, NULL, NULL, NULL, stop, NULL, 0};
    app_init(&app, &port);
}

void test_hello_on_start(void)
{
    start();
    CHECK_EQ(count_type(PROTO_HELLO, NULL), 1);
}

void test_samples_counted_and_end_reports(void)
{
    start();
    uint8_t p[128] = {0};
    for (uint16_t s = 0; s < 10; s++)
        send_frame(&app, PROTO_SAMPLES, s, p, sizeof p, 0);
    send_frame(&app, PROTO_END, 10, NULL, 0, 0);
    proto_status_t st = {0};
    CHECK_EQ(count_type(PROTO_STATUS, &st), 1);
    CHECK_EQ(st.samples, 640);
    CHECK_EQ(st.bad_frames, 0);
    CHECK_EQ(st.lost_frames, 0);
    CHECK(stopped);
}

void test_corrupt_and_missing_frames_are_counted(void)
{
    start();
    uint8_t p[128] = {0};
    send_frame(&app, PROTO_SAMPLES, 0, p, sizeof p, 0);
    send_frame(&app, PROTO_SAMPLES, 1, p, sizeof p, 1);   /* bad CRC: dropped */
    send_frame(&app, PROTO_SAMPLES, 3, p, sizeof p, 0);   /* 1 was dropped, 2 never came */
    for (int i = 0; i < 5; i++)
        app_rx_byte(&app, 0x07);                          /* garbage, then a delimiter */
    app_rx_byte(&app, 0);
    send_frame(&app, PROTO_END, 4, NULL, 0, 0);
    proto_status_t st = {0};
    CHECK_EQ(count_type(PROTO_STATUS, &st), 1);
    CHECK_EQ(st.samples, 128);
    CHECK_EQ(st.bad_frames, 2);
    CHECK_EQ(st.lost_frames, 1);
}

void test_oversized_frame_is_dropped(void)
{
    start();
    for (int i = 0; i < 1000; i++)
        app_rx_byte(&app, 0x11);
    app_rx_byte(&app, 0);
    send_frame(&app, PROTO_END, 0, NULL, 0, 0);
    proto_status_t st = {0};
    count_type(PROTO_STATUS, &st);
    CHECK_EQ(st.bad_frames, 1);
}

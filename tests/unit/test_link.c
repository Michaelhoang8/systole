/* CRC-16, COBS framing and the receive ring. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "cobs.h"
#include "crc16.h"
#define RING_SIZE 16u
#include "ring.h"

void test_crc16_check_value(void)
{
    /* the standard check value for CRC-16/CCITT-FALSE */
    CHECK_EQ(crc16((const uint8_t *)"123456789", 9), 0x29B1);
    CHECK_EQ(crc16(NULL, 0), 0xFFFF);
}

void test_cobs_round_trip(void)
{
    static uint8_t in[700], enc[COBS_MAX(700)], dec[700];
    srand(7);
    for (size_t len = 0; len <= 600; len += (len < 300 ? 1 : 37)) {
        for (size_t i = 0; i < len; i++)
            in[i] = (rand() % 4 == 0) ? 0 : (uint8_t)(rand() % 256);
        size_t n = cobs_encode(in, len, enc);
        CHECK(n <= COBS_MAX(len));
        CHECK(memchr(enc, 0, n) == NULL);                 /* no zero bytes on the wire */
        CHECK_EQ(cobs_decode(enc, n, dec, sizeof dec), len ? len : 0);
        CHECK(memcmp(in, dec, len) == 0);
    }
}

void test_cobs_long_runs(void)
{
    /* runs of exactly 253, 254 and 255 non-zero bytes exercise the 0xFF code */
    static uint8_t in[600], enc[COBS_MAX(600)], dec[600];
    for (size_t run = 253; run <= 255; run++) {
        memset(in, 0x55, run);
        size_t n = cobs_encode(in, run, enc);
        CHECK(memchr(enc, 0, n) == NULL);
        CHECK_EQ(cobs_decode(enc, n, dec, sizeof dec), run);
        CHECK(memcmp(in, dec, run) == 0);
    }
}

void test_cobs_rejects_bad_input(void)
{
    uint8_t dec[8];
    const uint8_t zero_inside[] = {3, 1, 0};
    const uint8_t runs_past_end[] = {5, 1, 2};
    const uint8_t too_big[] = {10, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    CHECK_EQ(cobs_decode(zero_inside, sizeof zero_inside, dec, sizeof dec), 0);
    CHECK_EQ(cobs_decode(runs_past_end, sizeof runs_past_end, dec, sizeof dec), 0);
    CHECK_EQ(cobs_decode(too_big, sizeof too_big, dec, 4), 0);
}

void test_ring_order_and_overrun(void)
{
    static ring_t r;
    ring_init(&r);
    uint8_t b;
    CHECK(!ring_pop(&r, &b));
    for (unsigned round = 0; round < 5; round++) {      /* indices wrap several times */
        for (unsigned i = 0; i < 16; i++)
            CHECK(ring_push(&r, (uint8_t)(round * 16 + i)));
        CHECK(!ring_push(&r, 0xEE));                     /* full: dropped and counted */
        CHECK_EQ(ring_count(&r), 16);
        for (unsigned i = 0; i < 16; i++) {
            CHECK(ring_pop(&r, &b));
            CHECK_EQ(b, round * 16 + i);
        }
    }
    CHECK_EQ(r.overruns, 5);
}

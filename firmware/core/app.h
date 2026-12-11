/*
 * app.h - the monitor's behaviour, independent of any hardware.
 *
 * Bytes from the link go in through app_rx_byte(); frames for the host come
 * out through the tx callback. A port supplies the link and, optionally, a
 * timer and a stack gauge; the same code runs on the microcontroller, on the
 * build machine and in the browser.
 */
#ifndef SYSTOLE_APP_H
#define SYSTOLE_APP_H

#include <stddef.h>
#include <stdint.h>

#include "cobs.h"
#include "proto.h"
#include "qrs.h"

typedef struct {
    void     (*tx)(const uint8_t *bytes, size_t len, void *ctx);  /* write raw bytes to the link */
    uint32_t (*ticks)(void *ctx);                                   /* free-running up-counter, may be NULL */
    uint16_t (*stack_free)(void *ctx);                              /* may be NULL */
    uint16_t (*overruns)(void *ctx);                                /* receive bytes lost, may be NULL */
    void     (*stop)(void *ctx);                                    /* called after END is answered */
    void      *ctx;
    uint32_t   tick_scale;                                          /* ticks per million instructions */
} app_port_t;

typedef struct {
    app_port_t port;
    qrs_t      qrs;
    uint8_t    rx[COBS_MAX(PROTO_MAX_FRAME) + 2u];
    size_t     rx_len;
    uint8_t    rx_overflow;
    uint16_t   tx_seq;
    uint16_t   next_seq;
    uint8_t    seq_known;
    proto_status_t st;
} app_t;

void app_init(app_t *a, const app_port_t *port);
void app_rx_byte(app_t *a, uint8_t b);

#endif

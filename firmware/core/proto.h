/*
 * proto.h - the serial protocol between the monitor and its host.
 *
 * Every frame on the wire is COBS-encoded and ends with 0x00. Decoded, it is
 *     type (1) | sequence (2, LE) | payload (0-130) | CRC-16 of everything before (2, LE)
 *
 * Host -> device                         Device -> host
 *   0x01 SAMPLES  up to 64 int16 LE        0x81 BEAT    u32 sample, u16 rr, u16 bpm x10, u8 flags
 *   0x02 RESET    restart the detector     0x82 STATUS  see proto_status_t
 *   0x03 END      report and stop          0x83 HELLO   u8 protocol version, u8 sample rate / 10
 */
#ifndef SYSTOLE_PROTO_H
#define SYSTOLE_PROTO_H
#include <stdint.h>

#define PROTO_VERSION      1u
#define PROTO_MAX_SAMPLES  64u
#define PROTO_MAX_PAYLOAD  (2u * PROTO_MAX_SAMPLES + 2u)
#define PROTO_MAX_FRAME    (3u + PROTO_MAX_PAYLOAD + 2u)

enum {
    PROTO_SAMPLES = 0x01,
    PROTO_RESET   = 0x02,
    PROTO_END     = 0x03,
    PROTO_BEAT    = 0x81,
    PROTO_STATUS  = 0x82,
    PROTO_HELLO   = 0x83,
};

typedef struct {
    uint32_t samples;        /* samples processed                         */
    uint32_t beats;          /* beats reported                            */
    uint16_t bad_frames;     /* frames dropped: bad CRC or COBS           */
    uint16_t lost_frames;    /* gaps in the host's sequence numbers       */
    uint16_t overruns;       /* bytes dropped by a full receive buffer    */
    uint16_t stack_free;     /* bytes of stack never touched since boot   */
    uint32_t work_ticks;     /* timer ticks spent in the detector         */
    uint32_t tick_scale;     /* timer ticks per million instructions (0 = n/a) */
} proto_status_t;

#endif

/*
 * cobs.h - Consistent Overhead Byte Stuffing.
 *
 * Encodes a packet so that it contains no zero bytes; a single 0x00 then marks
 * the end of each frame on the wire, so a receiver that joins mid-stream or
 * loses bytes re-synchronises at the next zero.
 */
#ifndef SYSTOLE_COBS_H
#define SYSTOLE_COBS_H
#include <stddef.h>
#include <stdint.h>

/* Worst-case encoded size for n input bytes (without the trailing 0x00). */
#define COBS_MAX(n) ((n) + (n) / 254u + 1u)

/* Returns the encoded length; out must hold COBS_MAX(len) bytes. */
size_t cobs_encode(const uint8_t *in, size_t len, uint8_t *out);

/* Returns the decoded length, or 0 if the input is malformed or does not fit. */
size_t cobs_decode(const uint8_t *in, size_t len, uint8_t *out, size_t cap);
#endif

/* crc16.h - CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF), table-free. */
#ifndef SYSTOLE_CRC16_H
#define SYSTOLE_CRC16_H
#include <stddef.h>
#include <stdint.h>
uint16_t crc16(const uint8_t *data, size_t len);
#endif

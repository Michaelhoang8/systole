/*
 * detect - run the detector over a raw record on the build machine.
 *
 *     detect RECORD.ecg > RECORD.det     one line per beat: sample rr flags
 *
 * The input is little-endian int16 samples at 360 Hz (see tools/mitdb.py).
 */
#include <stdio.h>
#include <stdlib.h>

#include "qrs.h"

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s RECORD.ecg\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        perror(argv[1]);
        return 1;
    }
    static qrs_t q;
    qrs_init(&q);
    int16_t buf[4096];
    size_t got;
    qrs_beat_t b;
    while ((got = fread(buf, sizeof buf[0], sizeof buf / sizeof buf[0], f)) > 0) {
        for (size_t i = 0; i < got; i++) {
            qrs_step(&q, buf[i]);
            while (qrs_next(&q, &b))
                printf("%u %u %u\n", b.sample, b.rr, b.flags);
        }
    }
    fclose(f);
    return 0;
}

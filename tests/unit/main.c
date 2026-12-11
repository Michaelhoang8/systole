#include <stdio.h>

#include "check.h"

int check_failures;

#define TESTS(X) \
    X(test_crc16_check_value) X(test_cobs_round_trip) X(test_cobs_long_runs) X(test_cobs_rejects_bad_input) \
    X(test_ring_order_and_overrun) \
    X(test_steady_rhythm_every_beat_found) X(test_heart_rate_reads_75) X(test_weak_beat_recovered_by_search_back) \
    X(test_flat_line_reports_nothing) X(test_baseline_wander_does_not_break_detection) X(test_full_scale_input_is_safe) \
    X(test_hello_on_start) X(test_samples_counted_and_end_reports) X(test_corrupt_and_missing_frames_are_counted) \
    X(test_oversized_frame_is_dropped)

#define DECLARE(name) void name(void);
TESTS(DECLARE)

int main(void)
{
    int failed = 0, total = 0;
#define RUN(name) do { int before = check_failures; name(); total++; \
        if (check_failures != before) { failed++; printf("FAIL %s\n", #name); } else printf("ok   %s\n", #name); } while (0);
    TESTS(RUN)
    printf("%d of %d tests passed\n", total - failed, total);
    return failed != 0;
}

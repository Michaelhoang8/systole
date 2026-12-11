/*
 * device - the whole monitor (protocol + detector) on the build machine,
 * speaking the serial protocol over stdin/stdout. Used to check that the
 * Cortex-M3 firmware in QEMU produces byte-identical replies.
 */
#include <stdio.h>
#include <stdlib.h>

#include "app.h"

static void tx(const uint8_t *b, size_t n, void *ctx) { (void)ctx; fwrite(b, 1, n, stdout); }
static void stop(void *ctx) { (void)ctx; fflush(stdout); exit(0); }

int main(void)
{
    static app_t app;
    app_port_t port = {tx, NULL, NULL, NULL, stop, NULL, 0};
    app_init(&app, &port);
    int c;
    while ((c = getchar()) != EOF)
        app_rx_byte(&app, (uint8_t)c);
    fflush(stdout);
    return 0;
}

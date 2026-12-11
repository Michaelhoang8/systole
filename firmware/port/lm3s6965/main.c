/*
 * main.c - the monitor on a Stellaris LM3S6965 (Cortex-M3).
 *
 * UART0 carries the protocol at 115200 baud. Each received byte raises an
 * interrupt that stores it in a lock-free ring; the main loop drains the ring
 * into the protocol handler and sleeps (WFI) whenever there is nothing to do.
 * SysTick interrupts at about 1 kHz: it bounds how long a byte can wait if it
 * lands between the "ring empty?" check and the WFI, and it extends the
 * 24-bit counter into a 32-bit clock for measuring the detector.
 *
 * Built with -DLINK_SEMIHOST (the emulator image), the same protocol bytes are
 * read from and written to files on the host through semihosting instead of
 * UART0, in 512-byte blocks: QEMU's model of this UART accepts one byte per
 * turn of its event loop, far too slow to stream half-hour recordings.
 */
#include <stdint.h>

#include "app.h"
#include "ring.h"

#define REG(addr) (*(volatile uint32_t *)(addr))

/* System control */
#define SYSCTL_RCGC1   REG(0x400FE104u)
#define SYSCTL_RCGC2   REG(0x400FE108u)
/* UART0 (PL011-compatible) */
#define UART0          0x4000C000u
#define UART_DR        REG(UART0 + 0x000u)
#define UART_FR        REG(UART0 + 0x018u)
#define UART_IBRD      REG(UART0 + 0x024u)
#define UART_FBRD      REG(UART0 + 0x028u)
#define UART_LCRH      REG(UART0 + 0x02Cu)
#define UART_CTL       REG(UART0 + 0x030u)
#define UART_IM        REG(UART0 + 0x038u)
#define UART_ICR       REG(UART0 + 0x044u)
#define FR_TXFF        (1u << 5)
#define FR_RXFE        (1u << 4)
#define IM_RX          (1u << 4)
#define IM_RT          (1u << 6)
/* Core peripherals */
#define NVIC_ISER0     REG(0xE000E100u)
#define SYST_CSR       REG(0xE000E010u)
#define SYST_RVR       REG(0xE000E014u)
#define SYST_CVR       REG(0xE000E018u)
#define SCB_ICSR       REG(0xE000ED04u)
#define ICSR_PENDSTSET (1u << 26)
/* Semihosting (debugger / emulator calls) */
#define SYS_OPEN       0x01u
#define SYS_WRITE      0x05u
#define SYS_READ       0x06u
#define SYS_EXIT       0x18u
#define ADP_STOPPED_APPLICATION_EXIT 0x20026u

uint16_t stack_free_bytes(void);

static ring_t rx;
static app_t app;

void uart0_irq(void)
{
    while (!(UART_FR & FR_RXFE))
        ring_push(&rx, (uint8_t)UART_DR);
    UART_ICR = IM_RX | IM_RT;
}

static void uart_init(void)
{
    SYSCTL_RCGC1 |= 1u;                 /* clock UART0 */
    SYSCTL_RCGC2 |= 1u;                 /* clock GPIO A (UART pins) */
    UART_CTL = 0;
    UART_IBRD = 27;                     /* 50 MHz / (16 x 115200) = 27.13 */
    UART_FBRD = 8;
    UART_LCRH = (3u << 5) | (1u << 4);  /* 8 data bits, FIFOs on */
    UART_IM = IM_RX | IM_RT;
    UART_CTL = (1u << 0) | (1u << 8) | (1u << 9);  /* enable, TX, RX */
    NVIC_ISER0 = 1u << 5;               /* IRQ 5: UART0 */
}

__attribute__((unused)) static void link_tx(const uint8_t *b, size_t n, void *ctx)
{
    (void)ctx;
    while (n--) {
        while (UART_FR & FR_TXFF)
            ;
        UART_DR = *b++;
    }
}

#define SYSTICK_RELOAD 49999u           /* 1 kHz at the board's 50 MHz */
static volatile uint32_t systick_wraps;
void systick_irq(void) { systick_wraps++; }

/* A 32-bit up-counting clock from SysTick's 24-bit down-counter.
 * If the counter has just reloaded but its interrupt has not run yet, the
 * wrap is not counted in systick_wraps; the pending flag reveals it. */
static uint32_t clock_now(void)
{
    uint32_t w, v1, v2, pending;
    do {
        w = systick_wraps;
        v1 = SYST_CVR;
        pending = SCB_ICSR & ICSR_PENDSTSET;
        v2 = SYST_CVR;
    } while (w != systick_wraps);
    if (pending) {              /* a wrap happened before v2 was read */
        w++;
        v1 = v2;
    }
    return w * (SYSTICK_RELOAD + 1u) + (SYSTICK_RELOAD - v1);
}

static uint32_t ticks(void *ctx) { (void)ctx; return clock_now(); }
static uint16_t stack_free(void *ctx) { (void)ctx; return stack_free_bytes(); }
static uint16_t overruns(void *ctx) { (void)ctx; return (uint16_t)rx.overruns; }

static uint32_t semihost(uint32_t op, const void *args)
{
    register uint32_t r0 __asm("r0") = op;
    register const void *r1 __asm("r1") = args;
    __asm volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory");
    return r0;
}

static void semihost_exit(void) { semihost(SYS_EXIT, (const void *)ADP_STOPPED_APPLICATION_EXIT); }

#ifdef LINK_SEMIHOST
static uint32_t in_fd, out_fd;

static uint32_t sh_open(const char *name, uint32_t mode)
{
    uint32_t len = 0;
    while (name[len])
        len++;
    const uint32_t args[3] = {(uint32_t)name, mode, len};
    return semihost(SYS_OPEN, args);
}

static void link_tx_semihost(const uint8_t *b, size_t n, void *ctx)
{
    (void)ctx;
    const uint32_t args[3] = {out_fd, (uint32_t)b, (uint32_t)n};
    semihost(SYS_WRITE, args);
}
#endif

static volatile int stopping;
static void stop(void *ctx) { (void)ctx; stopping = 1; }

/* Timer ticks per million instructions, from a loop of known length, so the
 * detector's tick count can be turned into instructions. */
static uint32_t calibrate(void)
{
    uint32_t n = 500000u, t0 = clock_now();   /* 2 instructions per pass: 1,000,000 */
    __asm volatile(
        "1: subs %0, %0, #1 \n"
        "   bne 1b          \n" : "+r"(n) : : "cc");
    return clock_now() - t0;
}

int main(void)
{
    SYST_RVR = SYSTICK_RELOAD;
    SYST_CVR = 0;
    SYST_CSR = (1u << 2) | (1u << 1) | 1u;   /* core clock, interrupt, enabled */
    while (SYST_CVR == 0)                      /* wait for the first reload */
        ;
    __asm volatile("cpsie i");                 /* the clock needs SysTick's interrupt */
    const uint32_t scale = calibrate();

    ring_init(&rx);
    uart_init();
#ifdef LINK_SEMIHOST
    in_fd = sh_open("systole.in", 1);        /* "rb" */
    out_fd = sh_open("systole.out", 5);      /* "wb" */
    app_port_t port = {link_tx_semihost, ticks, stack_free, overruns, stop, 0, scale};
    app_init(&app, &port);
    static uint8_t block[512];
    for (;;) {
        const uint32_t args[3] = {in_fd, (uint32_t)block, sizeof block};
        uint32_t got = sizeof block - semihost(SYS_READ, args);   /* returns bytes NOT read */
        for (uint32_t i = 0; i < got; i++)
            app_rx_byte(&app, block[i]);
        if (stopping || got == 0)
            semihost_exit();
    }
#else
    app_port_t port = {link_tx, ticks, stack_free, overruns, stop, 0, scale};
    app_init(&app, &port);

    for (;;) {
        uint8_t b;
        int got = 0;
        while (ring_pop(&rx, &b)) {
            app_rx_byte(&app, b);
            got = 1;
        }
        if (stopping) {
            while (!(UART_FR & (1u << 7)))  /* wait for the transmit FIFO to drain */
                ;
            semihost_exit();
        }
        /* Sleep until the next interrupt: a UART byte or, at most 1 ms
         * later, SysTick. (The tighter "cpsid i; check; wfi; cpsie i" idiom
         * does not wake under QEMU's Cortex-M model.) */
        if (!got && ring_count(&rx) == 0)
            __asm volatile("wfi");
    }
#endif
}

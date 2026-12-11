/*
 * startup.c - vector table and reset handler for the LM3S6965.
 *
 * On reset: copy initialised data from flash to RAM, zero .bss, paint the
 * stack with a known pattern (so the deepest use can be measured later),
 * then call main().
 */
#include <stdint.h>

extern uint32_t _etext[], _sdata[], _edata[], _sbss[], _ebss[], _sstack[], _estack[];
extern int main(void);
void uart0_irq(void);
void systick_irq(void);

#define STACK_PAINT 0x5AFE5AFEu

static void spin(void) { for (;;) __asm volatile("wfi"); }
void default_handler(void) { spin(); }
void hardfault_handler(void) { spin(); }

void reset_handler(void)
{
    uint32_t *src = _etext, *dst = _sdata;
    while (dst < _edata)
        *dst++ = *src++;
    for (dst = _sbss; dst < _ebss; )
        *dst++ = 0;
    /* paint all but the top 64 bytes, which this function is using */
    uintptr_t top = (uintptr_t)_estack - 64u;
    for (dst = _sstack; (uintptr_t)dst < top; )
        *dst++ = STACK_PAINT;
    main();
    spin();
}

uint16_t stack_free_bytes(void)
{
    const uint32_t *p = _sstack;
    while ((uintptr_t)p < (uintptr_t)_estack && *p == STACK_PAINT)
        p++;
    return (uint16_t)((uintptr_t)p - (uintptr_t)_sstack);
}

__attribute__((section(".vectors"), used))
void (*const vectors[16 + 8])(void) = {
    (void (*)(void))_estack,    /*  0 initial stack pointer */
    reset_handler,              /*  1 reset                 */
    default_handler,            /*  2 NMI                   */
    hardfault_handler,          /*  3 hard fault            */
    default_handler,            /*  4 memory management     */
    default_handler,            /*  5 bus fault             */
    default_handler,            /*  6 usage fault           */
    0, 0, 0, 0,                 /*  7-10 reserved           */
    default_handler,            /* 11 SVCall                */
    default_handler,            /* 12 debug monitor         */
    0,                          /* 13 reserved              */
    default_handler,            /* 14 PendSV                */
    systick_irq,                /* 15 SysTick               */
    default_handler,            /* IRQ 0 GPIO A             */
    default_handler,            /* IRQ 1 GPIO B             */
    default_handler,            /* IRQ 2 GPIO C             */
    default_handler,            /* IRQ 3 GPIO D             */
    default_handler,            /* IRQ 4 GPIO E             */
    uart0_irq,                  /* IRQ 5 UART0              */
    default_handler,            /* IRQ 6 UART1              */
    default_handler,            /* IRQ 7 SSI0               */
};

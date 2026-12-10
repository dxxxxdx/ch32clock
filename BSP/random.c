//
// Created by dxxdx on 2026/12/10.
//

#include "random.h"
#include "ch32v20x.h"

/* CH32V203 SysTick is memory mapped; cycle/mcycle CSR is not implemented. */
#define SYSTICK_CNTLR (*(volatile uint32_t *)(uintptr_t)0xE000F008u)

uint32_t HSERandom;

void HSERandom_MeasureStart(void)
{
    SysTick->CTLR = 0u;    /* Stop any previous use of the counter. */
    SysTick->CTLR = 0x20u; /* INIT: reset the up-counter to zero. */
    SysTick->SR = 0u;
    SysTick->CTLR = 0x05u; /* HCLK source, interrupt disabled, start. */
}

uint32_t HSERandom_MeasureStop(void)
{
    SysTick->CTLR = 0u;
    return SYSTICK_CNTLR;
}

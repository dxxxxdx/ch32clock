//
// Created by dxxdx on 2026/12/10.
//

#ifndef CH32CLOCK_RANDOM_H
#define CH32CLOCK_RANDOM_H
#include <stdint.h>

extern uint32_t HSERandom;

/* Measure the clock-startup path with the core SysTick counter. */
void HSERandom_MeasureStart(void);
uint32_t HSERandom_MeasureStop(void);

#endif //CH32CLOCK_RANDOM_H

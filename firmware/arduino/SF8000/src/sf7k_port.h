/*
 * SF-8000 - platform adaptation.
 * On the RP2350 the functions used during bus cycles must live in RAM
 * (XIP flash, with the cache busy with core 0, can cost hundreds of ns),
 * and logging is removed entirely. On the PC the macros do nothing.
 */
#ifndef SF7K_PORT_H
#define SF7K_PORT_H

#if defined(ARDUINO_ARCH_RP2040) || defined(PICO_ON_DEVICE)
#define SF7K_RAMFUNC(name) __attribute__((section(".time_critical." #name))) name
#define SF7K_NO_LOG 1
/* data read during bus cycles: forced into RAM (the compiler moves even non-const
   tables into flash if they are never modified) */
#define SF7K_RAMDATA __attribute__((section(".data.sf7k_ram")))
#else
#define SF7K_RAMFUNC(name) name
#define SF7K_RAMDATA
#endif

#endif

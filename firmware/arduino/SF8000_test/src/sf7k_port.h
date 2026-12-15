/*
 * SF-8000 – adattamento alla piattaforma.
 * Sull'RP2350 le funzioni usate durante i cicli di bus devono stare in RAM
 * (la flash XIP con la cache occupata dal core 0 può costare centinaia di ns),
 * e il log viene eliminato del tutto. Sul PC le macro non fanno nulla.
 */
#ifndef SF7K_PORT_H
#define SF7K_PORT_H

#if defined(ARDUINO_ARCH_RP2040) || defined(PICO_ON_DEVICE)
#define SF7K_RAMFUNC(name) __attribute__((section(".time_critical." #name))) name
#define SF7K_NO_LOG 1
/* dati letti durante i cicli di bus: forzati in RAM (il compilatore sposta in flash
   anche le tabelle non const se non vengono mai modificate) */
#define SF7K_RAMDATA __attribute__((section(".data.sf7k_ram")))
#else
#define SF7K_RAMFUNC(name) name
#define SF7K_RAMDATA
#endif

#endif

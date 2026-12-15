#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#define F_CPU 250000000
#define __not_in_flash_func(x) x
#define OUTPUT 1
#define HIGH 1
#define LOW 0
uint32_t millis(void); void delay(uint32_t);
static inline void noInterrupts(void) {}
static inline void pinMode(int, int) {}
static inline void digitalWrite(int, int) {}
struct SerialMock { void begin(int) {} int available() { return 0; } int read() { return -1; }
  void printf(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); }
  void println(const char *s = "") { puts(s); } };
extern SerialMock Serial;
#define __no_inline_not_in_flash_func(x) x

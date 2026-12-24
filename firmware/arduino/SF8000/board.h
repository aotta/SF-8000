/*
 * SF-8000 - PCB selection and pin map.
 *   SF8000_PCB 4 : PCB v0.4 (the first one, with D3-D7 on GPIO 40-44 and the buttons)
 *   SF8000_PCB 5 : PCB v0.5 (bus on GPIO 4-8 / 16-39, serial on GPIO 0-3, no buttons)
 * Change it here, or from the command line with -DSF8000_PCB=5.
 */
#pragma once
#ifndef SF8000_PCB
#define SF8000_PCB 5
#endif

#if SF8000_PCB == 4
#define PIN_MEMR   16
#define PIN_MEMW   17
#define PIN_IOR    18
#define PIN_IOW    19
#define PIN_WREQ   20
#define PIN_A0     21      /* A0-A15 = GPIO 21-36 */
#define PIN_D0     37      /* D0-D7  = GPIO 37-44 (GPIO 40-44 are not 5 V tolerant!) */
#define ADDR_OF(lo, hi) (((lo) >> 21) | (((hi) & 0x1Fu) << 11))
#define PIN_SD_MISO 0
#define PIN_SD_CS   1
#define PIN_SD_SCK  2
#define PIN_SD_MOSI 3
#define PIN_SD_CD   4
#define SD_SPI      SPI
#define PIN_LED_MOTOR 6
#define PIN_LED_DISK  7
#define HAS_BUTTONS 1
#define PIN_BTN_PREV  12
#define PIN_BTN_ACT   13
#define PIN_BTN_NEXT  14
#define PIN_BTN_RESET 15
#define SER          Serial2   /* UART1 */
#define PIN_UART_TX  8         /* J3 pin 7 */
#define PIN_UART_RX  9         /* J3 pin 8 */
#define PIN_UART_CTS 10        /* J3 pin 9 */
#define PIN_UART_RTS 11        /* J3 pin 10 */
#define SER_PINS "J3: 7 TX, 8 RX, 9 CTS, 10 RTS"
#define PIN_BUZZER  -1      /* GPIO 10 is the UART CTS on v0.4 */
#define PCB_NAME "v0.4"

#elif SF8000_PCB == 5
#define PIN_MEMR   4
#define PIN_MEMW   5
#define PIN_IOR    6
#define PIN_IOW    7
#define PIN_WREQ   8
#define PIN_A0     16      /* A0-A15 = GPIO 16-31: address = gpio_in >> 16 */
#define PIN_D0     32      /* D0-D7  = GPIO 32-39: bits 0-7 of gpio_hi */
#define ADDR_OF(lo, hi) ((lo) >> 16)
#define PIN_SD_CD   11
#define PIN_SD_MISO 12     /* SPI1 */
#define PIN_SD_CS   13
#define PIN_SD_SCK  14
#define PIN_SD_MOSI 15
#define SD_SPI      SPI1
#define PIN_LED_MOTOR 44
#define PIN_LED_DISK  45
#define HAS_BUTTONS 0
#define SER          Serial1   /* UART0 */
#define PIN_UART_TX  0         /* J3 (FTDI) pin 5 "RXD" */
#define PIN_UART_RX  1         /* J3 pin 4 "TXD" */
#define PIN_UART_CTS 2         /* J3 pin 6 "RTS" */
#define PIN_UART_RTS 3         /* J3 pin 2 "CTS" */
#define SER_PINS "J3 FTDI: TXD, RXD, CTS, RTS, GND"
#define PIN_BUZZER  10      /* J5, next to GND: active buzzer + here, - to GND (floppy step sound) */
#define PCB_NAME "v0.5"
#else
#error "SF8000_PCB must be 4 or 5"
#endif

#define PIN_SDA 46
#define PIN_SCL 47

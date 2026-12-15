#pragma once
struct sio_mock { volatile uint32_t gpio_in, gpio_hi_in, gpio_hi_set, gpio_hi_clr, gpio_hi_oe_set, gpio_hi_oe_clr; };
extern sio_mock *sio_hw;

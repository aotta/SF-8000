#pragma once
#define GPIO_DRIVE_STRENGTH_12MA 3
#define GPIO_SLEW_RATE_FAST 1
static inline void gpio_init(int){} static inline void gpio_set_dir(int,bool){} static inline void gpio_pull_up(int){}
static inline void gpio_pull_down(int){} static inline void gpio_disable_pulls(int){} static inline void gpio_set_drive_strength(int,int){} static inline void gpio_set_slew_rate(int,int){}

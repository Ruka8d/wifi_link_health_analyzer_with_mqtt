#ifndef HOSTTEST_DRIVER_GPIO_H_
#define HOSTTEST_DRIVER_GPIO_H_
// Only needed so #include "driver/gpio.h" resolves. The GPIO_NUM_* macros in
// app_config.h are not expanded by the host tests, but we define them anyway.
typedef int gpio_num_t;
#define GPIO_NUM_0 0
#define GPIO_NUM_4 4
#define GPIO_NUM_5 5
#define GPIO_NUM_18 18
#define GPIO_NUM_19 19
#define GPIO_NUM_23 23
#define GPIO_NUM_25 25
#define GPIO_NUM_26 26
#define GPIO_NUM_27 27
#endif  // HOSTTEST_DRIVER_GPIO_H_

#pragma once

#include "gpio.h"

static const GpioPin MODULE_POWER = {2, 7};
static const GpioPin UART_PIN_A = {2, 16};
static const GpioPin UART_PIN_B = {2, 17};
#ifdef BOARD_BLUETOOTH_ROUTE_PIN
static const GpioPin BT_OUTPUT = {2, BOARD_BLUETOOTH_ROUTE_PIN};
#endif

static inline void pins_off(void)
{
    gpio_configure(MODULE_POWER, 0);
    gpio_configure(UART_PIN_B, 0);
    gpio_configure(UART_PIN_A, 0);
}

// Compile-time checks of the pin settings in Kconfig / boards/*.defaults, so a
// wrong combination fails the build instead of misbehaving on the board.
// ESP32-C6: GPIO12/13 are USB D-/D+ (console and flashing), GPIO24-30 are
// the SPI flash. On the XIAO ESP32-C6, GPIO3 and GPIO14 switch the antenna.
#pragma once

#include <sdkconfig.h>

namespace pin_check {

constexpr bool reserved(int gpio)
{
    return gpio == 12 || gpio == 13 || (gpio >= 24 && gpio <= 30)
#if CONFIG_HAN_XIAO_ANTENNA_INTERNAL || CONFIG_HAN_XIAO_ANTENNA_EXTERNAL
           || gpio == 3 || gpio == 14
#endif
        ;
}
constexpr bool valid(int gpio) { return gpio >= 0 && gpio <= 30 && !reserved(gpio); }
constexpr bool clash(int a, int b) { return a >= 0 && b >= 0 && a == b; }

static_assert(valid(CONFIG_HAN_UART_RX_GPIO),
              "HAN_UART_RX_GPIO is not a usable GPIO (USB, flash or XIAO antenna pin?)");
static_assert(CONFIG_HAN_LED_GPIO < 0 || valid(CONFIG_HAN_LED_GPIO),
              "HAN_LED_GPIO is not a usable GPIO (USB, flash or XIAO antenna pin?)");
static_assert(CONFIG_HAN_RESET_BUTTON_GPIO < 0 || valid(CONFIG_HAN_RESET_BUTTON_GPIO),
              "HAN_RESET_BUTTON_GPIO is not a usable GPIO (USB, flash or XIAO antenna pin?)");
static_assert(!clash(CONFIG_HAN_LED_GPIO, CONFIG_HAN_UART_RX_GPIO), "HAN_LED_GPIO is the same pin as HAN_UART_RX_GPIO");
static_assert(!clash(CONFIG_HAN_RESET_BUTTON_GPIO, CONFIG_HAN_UART_RX_GPIO),
              "HAN_RESET_BUTTON_GPIO is the same pin as HAN_UART_RX_GPIO");
static_assert(!clash(CONFIG_HAN_LED_GPIO, CONFIG_HAN_RESET_BUTTON_GPIO),
              "HAN_LED_GPIO is the same pin as HAN_RESET_BUTTON_GPIO");

} // namespace pin_check

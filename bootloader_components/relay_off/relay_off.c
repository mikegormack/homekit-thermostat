#include "hal/gpio_ll.h"
#include "soc/gpio_sig_map.h"
#include "soc/io_mux_reg.h"
#include "esp_rom_gpio.h"
#include "relay_pins.h"

// Makes the linker keep this file: the hook below is a weak symbol in the bootloader.
void bootloader_hooks_include(void)
{
}

static void drive_low(int pin)
{
    gpio_ll_pullup_dis(&GPIO, pin);
    gpio_ll_set_level(&GPIO, pin, 0);
    esp_rom_gpio_connect_out_signal(pin, SIG_GPIO_OUT_IDX, false, false);
    gpio_ll_output_enable(&GPIO, pin);
    gpio_ll_func_sel(&GPIO, pin, PIN_FUNC_GPIO);  // last: takes RELAY1 away from UART0
}

// The first thing the bootloader does: the app only starts much later. Nothing is initialized yet, so
// registers only.
void bootloader_before_init(void)
{
    drive_low(RELAY1_GPIO);
    drive_low(RELAY2_GPIO);
}

#pragma once

// Relay outputs of the thermostat board, active high. Also used by the bootloader (bootloader_components).
// RELAY1 is on the pin that UART0 sends on after a reset, so the console must not use UART0: see app_main.cpp.
#define RELAY1_GPIO 43
#define RELAY2_GPIO 38

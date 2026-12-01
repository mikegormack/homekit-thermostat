#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Shared by HomeKit and the settings menu.

typedef enum {
    HOMEKIT_NO_WIFI = 0,  // starts when Wi-Fi is connected
    HOMEKIT_STARTING,
    HOMEKIT_UNPAIRED,
    HOMEKIT_PAIRED,
    HOMEKIT_REMOVING,  // the pairing is being removed, then the thermostat restarts
    HOMEKIT_FAILED,
} homekit_state_t;

typedef struct {
    homekit_state_t state;
    const uint8_t  *qr;        // qrcodegen buffer, NULL if it could not be made. Valid from HOMEKIT_UNPAIRED on
    char            code[12];  // setup code, "123-45-678"
} homekit_status_t;

#ifdef __cplusplus
}
#endif

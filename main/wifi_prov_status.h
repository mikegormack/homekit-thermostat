#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Types shared by the Wi-Fi handler and the screens.

// State of the Wi-Fi setup (BLE provisioning) session
typedef enum {
    PROV_IDLE = 0,
    PROV_STARTING,
    PROV_READY,             // advertising, waiting for the phone
    PROV_CONNECTING,        // credentials received, trying them
    PROV_FAILED_AUTH,       // wrong password
    PROV_FAILED_NOT_FOUND,  // network not found
    PROV_FAILED_OTHER,      // see reason
    PROV_SUCCESS,
    PROV_START_FAILED,
} wifi_prov_state_t;

typedef struct {
    wifi_prov_state_t state;
    const uint8_t    *qr;        // qrcodegen buffer, NULL if it could not be made. Valid from PROV_READY on
    char              name[16];  // BLE device name
    char              code[12];  // proof of possession
    char              ssid[33];  // network being joined
    char              ip[16];    // address, set when connected
    uint8_t           reason;    // wifi_err_reason_t of the last failure
} wifi_prov_status_t;

// Current connection
typedef struct {
    bool              connected;  // associated and has an address
    char              ssid[33];   // network in use or being tried; empty if none has been set up
    char              ip[16];
    int               rssi;       // dBm, 0 = not known
    wifi_prov_state_t failure;    // why it is not connected: PROV_FAILED_..., or PROV_IDLE if not known
    uint8_t           reason;     // wifi_err_reason_t of the failure
} wifi_info_t;

#ifdef __cplusplus
}
#endif

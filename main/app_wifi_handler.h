/*
   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/
#pragma once
#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include "wifi_prov_status.h"

#ifdef __cplusplus
extern "C"
{
#endif

	bool      app_wifi_handler_init(void);
	esp_err_t app_wifi_handler_start(TickType_t ticks_to_wait);
	bool      wifi_handler_is_connected(void);
	void      wifi_handler_get_info(wifi_info_t* out);  // from a cache, never blocks
	void      wifi_handler_on_time_sync(void (*cb)(void));  // NTP has set the clock; called from its task. Set it before the start
	void      wifi_handler_update_rssi(void);           // refreshes the signal strength in it; may block

	// Wi-Fi setup (BLE provisioning). These return at once; follow the progress with wifi_prov_get_status().
	void wifi_prov_start(void);
	void wifi_prov_retry(void);   // after a failure: new session
	void wifi_prov_cancel(void);  // back to the previous network, if any
	void wifi_prov_get_status(wifi_prov_status_t* out);

#ifdef __cplusplus
}
#endif

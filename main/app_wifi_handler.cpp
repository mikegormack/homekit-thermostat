/*
 * This supports 3 ways of connecting to the Wi-Fi Network
 * 1. Hard coded credentials
 * 2. Unified Provisioning
 * 3. Apple Wi-Fi Accessory Configuration (WAC. Available only on MFi variant of the SDK)
 *
 * Unified Provisioning has 2 options
 * 1. BLE Provisioning
 * 2. SoftAP Provisioning
 *
 * Unified and WAC Provisioning can co-exist.
 * If the SoftAP Unified Provisioning is being used, the same SoftAP interface
 * will be used for WAC. However, if BLE Unified Provisioning is used, the HAP
 * Helper functions for softAP start/stop will be used
 */

#include <atomic>
#include <ctime>
#include <memory>

#include <string.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/event_groups.h>
#include <freertos/queue.h>
#include <esp_wifi.h>
#include <esp_event.h>
#include <esp_log.h>
#include <esp_idf_version.h>

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(4, 1, 0)
// Features supported in 4.1+
#define ESP_NETIF_SUPPORTED
#endif

#ifdef ESP_NETIF_SUPPORTED
#include <esp_netif.h>
#else
#include <tcpip_adapter.h>
#endif

#include <wifi_provisioning/manager.h>

#ifdef CONFIG_APP_WIFI_USE_UNIFIED_PROVISIONING

#include <wifi_provisioning/scheme_ble.h>
#include <qrcodegen.h>
#endif /* CONFIG_APP_WIFI_USE_UNIFIED_PROVISIONING */

#include <nvs.h>
#include <nvs_flash.h>
#include <esp_sntp.h>
#include <app_wifi_handler.h>

static const char*        TAG = "app_wifi_handler";

static const int          WIFI_CONNECTED_EVENT = BIT0;
static EventGroupHandle_t wifi_event_group;
static esp_netif_t*       s_wifi_netif = nullptr;
static wifi_config_t      s_saved_wifi_cfg = {};  // network to go back to if the setup is cancelled

// Provisioning session. Commands run in prov_task, events arrive in the event loop task, and the
// screen reads the status from the LVGL task.
static std::atomic<bool> s_prov_mgr_init{false};
static std::atomic<bool> s_prov_running{false};     // started, and WIFI_PROV_END not handled yet
static std::atomic<bool> s_prov_restarting{false};  // the session is being stopped only to start a new one
static std::atomic<bool> s_prov_success{false};
static std::atomic<bool> s_prov_owns_wifi{false};   // the provisioning manager connects, so we must not
static uint8_t           s_disconnect_reason = 0;

static portMUX_TYPE       s_status_lock = portMUX_INITIALIZER_UNLOCKED;
static wifi_prov_status_t s_status = {};
static wifi_info_t        s_info = {};  // also guarded by s_status_lock

static constexpr int PROV_CONN_ATTEMPTS = 3;

// Moves to `to` if the current state is one of `from`, so that late events cannot disturb a newer session.
static bool prov_transition(wifi_prov_state_t to, std::initializer_list<wifi_prov_state_t> from)
{
	bool ok = false;
	portENTER_CRITICAL(&s_status_lock);
	for (wifi_prov_state_t f : from)
		ok = ok || s_status.state == f;
	if (ok)
		s_status.state = to;
	portEXIT_CRITICAL(&s_status_lock);
	return ok;
}

static void prov_set_state(wifi_prov_state_t state)
{
	portENTER_CRITICAL(&s_status_lock);
	s_status.state = state;
	portEXIT_CRITICAL(&s_status_lock);
}

static wifi_prov_state_t prov_failure(uint8_t reason)
{
	switch (reason)
	{
		case WIFI_REASON_MIC_FAILURE:
		case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
		case WIFI_REASON_AUTH_FAIL:
		case WIFI_REASON_HANDSHAKE_TIMEOUT:
			return PROV_FAILED_AUTH;
		case WIFI_REASON_NO_AP_FOUND:
			return PROV_FAILED_NOT_FOUND;
		default:
			return PROV_FAILED_OTHER;
	}
}

// The driver does not terminate an SSID that has the full 32 bytes.
static void info_set_network(const uint8_t* ssid)
{
	portENTER_CRITICAL(&s_status_lock);
	memset(s_info.ssid, 0, sizeof(s_info.ssid));
	memcpy(s_info.ssid, ssid, strnlen((const char*)ssid, sizeof(s_info.ssid) - 1));
	s_info.failure = PROV_IDLE;
	s_info.reason = 0;
	portEXIT_CRITICAL(&s_status_lock);
}

// ip = nullptr: not connected
static void set_connected(const char* ip)
{
	portENTER_CRITICAL(&s_status_lock);
	s_info.connected = ip != nullptr;
	memset(s_info.ip, 0, sizeof(s_info.ip));
	if (ip)
		memcpy(s_info.ip, ip, strnlen(ip, sizeof(s_info.ip) - 1));
	s_info.rssi = 0;
	portEXIT_CRITICAL(&s_status_lock);

	if (ip)
		xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_EVENT);
	else
		xEventGroupClearBits(wifi_event_group, WIFI_CONNECTED_EVENT);
}

#ifdef CONFIG_APP_WIFI_USE_UNIFIED_PROVISIONING
#define PROV_QR_VERSION "v1"

#define MAX_QRCODE_VERSION 4

#define PROV_TRANSPORT_SOFTAP "softap"
#define PROV_TRANSPORT_BLE    "ble"
#define QRCODE_BASE_URL       "https://espressif.github.io/esp-jumpstart/qrcode.html"

#define CREDENTIALS_NAMESPACE "rmaker_creds"
#define RANDOM_NVS_KEY        "random"

static void (*s_time_sync_cb)(void) = nullptr;

void wifi_handler_on_time_sync(void (*cb)(void))
{
	s_time_sync_cb = cb;
}

static void ntp_sync_cb(struct timeval *tv)
{
	if (s_time_sync_cb)
		s_time_sync_cb();

	char buf[32];
	time_t now = tv->tv_sec;
	std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
	ESP_LOGI(TAG, "NTP sync: %s", buf);
}

static void ntp_start(void)
{
	static bool s_ntp_started = false;
	if (s_ntp_started)
		return;
	s_ntp_started = true;

	esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
	esp_sntp_setservername(0, CONFIG_NTP_SERVER);
	esp_sntp_set_time_sync_notification_cb(ntp_sync_cb);
	esp_sntp_init();
	ESP_LOGI(TAG, "NTP started: server=%s tz=%s", CONFIG_NTP_SERVER, CONFIG_NTP_TIMEZONE);
}

static std::unique_ptr<uint8_t[]> gen_qr_code(const char* name, const char* pop, const char* transport)
{
	if (!name || !pop || !transport)
	{
		ESP_LOGE(TAG, "Cannot generate QR code payload. Data missing.");
		return nullptr;
	}

	char payload[150];
	snprintf(payload, sizeof(payload),
	         "{\"ver\":\"%s\",\"name\":\"%s\""
	         ",\"pop\":\"%s\",\"transport\":\"%s\"}",
	         PROV_QR_VERSION, name, pop, transport);

	// The payload holds the proof of possession, so it is not logged (see /logs)
	ESP_LOGI(TAG, "Generated QR code for %s", name);

	enum qrcodegen_Ecc         errCorLvl = qrcodegen_Ecc_LOW;
	const int                  buf_len = qrcodegen_BUFFER_LEN_FOR_VERSION(MAX_QRCODE_VERSION);
	std::unique_ptr<uint8_t[]> qrcode(new (std::nothrow) uint8_t[buf_len]);
	std::unique_ptr<uint8_t[]> temp(new (std::nothrow) uint8_t[buf_len]);
	if (!qrcode || !temp)
	{
		ESP_LOGE(TAG, "Failed to allocate QR buffers");
		return nullptr;
	}
	memset(qrcode.get(), 0, buf_len);
	memset(temp.get(), 0, buf_len);

	// Make and print the QR Code symbol
	bool ok = qrcodegen_encodeText(payload, temp.get(), qrcode.get(), errCorLvl, qrcodegen_VERSION_MIN,
	                               MAX_QRCODE_VERSION, qrcodegen_Mask_AUTO, true);
	if (!ok)
	{
		ESP_LOGE(TAG, "qrcodegen_encodeText failed");
		return nullptr;
	}

	// Generate QR code
	return qrcode;
}

static void get_device_service_name(char* service_name, size_t max)
{
	uint8_t     eth_mac[6];
	const char* ssid_prefix = "PROV_";
	esp_wifi_get_mac(WIFI_IF_STA, eth_mac);
	snprintf(service_name, max, "%s%02X%02X%02X", ssid_prefix, eth_mac[3], eth_mac[4], eth_mac[5]);
}

static esp_err_t get_device_pop(char* pop, size_t max)
{
	if (!pop || !max)
	{
		return ESP_ERR_INVALID_ARG;
	}

	uint8_t   eth_mac[6];
	esp_err_t err = esp_wifi_get_mac(WIFI_IF_STA, eth_mac);
	if (err == ESP_OK)
	{
		snprintf(pop, max, "%02x%02x%02x%02x", eth_mac[2], eth_mac[3], eth_mac[4], eth_mac[5]);
		return ESP_OK;
	}
	else
	{
		return err;
	}
}
#endif /* #ifdef CONFIG_APP_WIFI_USE_UNIFIED_PROVISIONING */

#ifdef CONFIG_APP_WIFI_USE_UNIFIED_PROVISIONING
// Back to the network from before the setup (none, if there was none).
static void wifi_restore(void)
{
	s_prov_owns_wifi = false;
	esp_err_t err = esp_wifi_stop();
	ESP_LOGI(TAG, "esp_wifi_stop: %s", esp_err_to_name(err));
	err = esp_wifi_set_mode(WIFI_MODE_STA);
	ESP_LOGI(TAG, "esp_wifi_set_mode STA: %s", esp_err_to_name(err));
	err = esp_wifi_set_config(WIFI_IF_STA, &s_saved_wifi_cfg);
	ESP_LOGI(TAG, "esp_wifi_set_config (restore): %s", esp_err_to_name(err));
	info_set_network(s_saved_wifi_cfg.sta.ssid);
	err = esp_wifi_start();
	ESP_LOGI(TAG, "esp_wifi_start: %s", esp_err_to_name(err));
}
#endif

/* Event handler for catching system events */
static void event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data)
{
	if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START)
	{
		if (!s_prov_owns_wifi)
		{
			esp_err_t err = esp_wifi_connect();
			ESP_LOGI(TAG, "STA start - esp_wifi_connect: %s", esp_err_to_name(err));
		}
	}
	else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_STOP)
	{
		set_connected(nullptr);
	}
	else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_LOST_IP)
	{
		set_connected(nullptr);
	}
	else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_CONNECTED)
	{
		info_set_network(((wifi_event_sta_connected_t*)event_data)->ssid);
		esp_netif_create_ip6_linklocal((esp_netif_t*)arg);
	}
	else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP)
	{
		ip_event_got_ip_t* event = (ip_event_got_ip_t*)event_data;
		ESP_LOGI(TAG, "Connected with IP Address:" IPSTR, IP2STR(&event->ip_info.ip));
		ntp_start();
		char ip[16];
		snprintf(ip, sizeof(ip), IPSTR, IP2STR(&event->ip_info.ip));
		portENTER_CRITICAL(&s_status_lock);
		memcpy(s_status.ip, ip, sizeof(ip));
		portEXIT_CRITICAL(&s_status_lock);
		set_connected(ip);
	}
	else if (event_base == IP_EVENT && event_id == IP_EVENT_GOT_IP6)
	{
		ip_event_got_ip6_t* event = (ip_event_got_ip6_t*)event_data;
		ESP_LOGI(TAG, "Connected with IPv6 Address:" IPV6STR, IPV62STR(event->ip6_info.ip));
	}
	else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED)
	{
		wifi_event_sta_disconnected_t* event = (wifi_event_sta_disconnected_t*)event_data;
		s_disconnect_reason = event->reason;
		set_connected(nullptr);
		// Not for the setup's attempts, nor for a disconnect we asked for: neither says anything about the network
		if (!s_prov_owns_wifi && event->reason != WIFI_REASON_ASSOC_LEAVE)
		{
			info_set_network(event->ssid);
			portENTER_CRITICAL(&s_status_lock);
			s_info.failure = prov_failure(event->reason);
			s_info.reason = event->reason;
			portEXIT_CRITICAL(&s_status_lock);
		}
		if (s_prov_owns_wifi)
		{
			ESP_LOGI(TAG, "Disconnected (reason %d) during setup", s_disconnect_reason);
		}
		else
		{
			ESP_LOGI(TAG, "Disconnected. Connecting to the AP again...");
			esp_wifi_connect();
		}
	}
#ifdef CONFIG_APP_WIFI_USE_UNIFIED_PROVISIONING
	else if (event_base == WIFI_PROV_EVENT)
	{
		switch (event_id)
		{
			case WIFI_PROV_START:
				ESP_LOGI(TAG, "Provisioning started");
				break;
			case WIFI_PROV_CRED_RECV:
			{
				wifi_sta_config_t* wifi_sta_cfg = (wifi_sta_config_t*)event_data;
				// The password is not logged: the console output is readable on the /logs web page
				ESP_LOGI(TAG, "Received Wi-Fi credentials, SSID: %.32s", (const char*)wifi_sta_cfg->ssid);
				portENTER_CRITICAL(&s_status_lock);
				memcpy(s_status.ssid, wifi_sta_cfg->ssid, sizeof(wifi_sta_cfg->ssid));
				s_status.ssid[sizeof(s_status.ssid) - 1] = '\0';
				portEXIT_CRITICAL(&s_status_lock);
				prov_transition(PROV_CONNECTING, {PROV_READY});
				break;
			}
			case WIFI_PROV_CRED_FAIL:
			{
				// Not taken from event_data: ESP-IDF 5.4 fills that in before it has looked at the new reason
				uint8_t reason = s_disconnect_reason;
				ESP_LOGE(TAG, "Provisioning failed, disconnect reason %d", reason);
				portENTER_CRITICAL(&s_status_lock);
				s_status.reason = reason;
				portEXIT_CRITICAL(&s_status_lock);
				prov_transition(prov_failure(reason), {PROV_CONNECTING});
				break;
			}
			case WIFI_PROV_CRED_SUCCESS:
				ESP_LOGI(TAG, "Provisioning successful");
				s_prov_success   = true;
				s_prov_owns_wifi = false;  // reconnect by ourselves from here on
				prov_transition(PROV_SUCCESS, {PROV_CONNECTING, PROV_FAILED_AUTH, PROV_FAILED_NOT_FOUND, PROV_FAILED_OTHER});
				break;
			case WIFI_PROV_END:
			{
				ESP_LOGI(TAG, "Provisioning end");
				wifi_prov_mgr_deinit();
				s_prov_mgr_init = false;
				// After a success the new network is already connected and stored: leave it alone
				if (!s_prov_restarting && !s_prov_success)
				{
					wifi_restore();
					prov_transition(PROV_IDLE, {PROV_READY, PROV_CONNECTING, PROV_FAILED_AUTH, PROV_FAILED_NOT_FOUND, PROV_FAILED_OTHER});
				}
				s_prov_running = false;
				break;
			}
			default:
				break;
		}
	}
#endif /* CONFIG_APP_WIFI_USE_UNIFIED_PROVISIONING */
}

static esp_err_t prov_mgr_reinit(void)
{
	wifi_prov_mgr_config_t config = {.scheme               = wifi_prov_scheme_ble,
	                                 .scheme_event_handler = WIFI_PROV_EVENT_HANDLER_NONE,
	                                 .app_event_handler    = {.event_cb = NULL, .user_data = NULL},
	                                 .wifi_prov_conn_cfg   = {.wifi_conn_attempts = PROV_CONN_ATTEMPTS}};
	esp_err_t err = wifi_prov_mgr_init(config);
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "Failed to initialize provisioning manager: %s", esp_err_to_name(err));
		return err;
	}
	s_prov_mgr_init = true;
	return ESP_OK;
}

bool app_wifi_handler_init(void)
{
	esp_err_t err;
	err = esp_netif_init();
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "Failed to initialize netif: %s", esp_err_to_name(err));
		return false;
	}

	err = esp_event_loop_create_default();
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "Failed to create event loop: %s", esp_err_to_name(err));
		return false;
	}
	wifi_event_group = xEventGroupCreate();

	s_wifi_netif = esp_netif_create_default_wifi_sta();

	// Register our event handler for Wi-Fi, IP and Provisioning related events
	err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &event_handler, s_wifi_netif);
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "Failed to register Wi-Fi event handler: %s", esp_err_to_name(err));
		return false;
	}

	err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &event_handler, NULL);
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "Failed to register IP_EVENT_STA_GOT_IP event handler: %s", esp_err_to_name(err));
		return false;
	}

	err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, &event_handler, NULL);
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "Failed to register IP_EVENT_STA_LOST_IP event handler: %s", esp_err_to_name(err));
		return false;
	}

	err = esp_event_handler_register(IP_EVENT, IP_EVENT_GOT_IP6, &event_handler, NULL);
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "Failed to register IP_EVENT_GOT_IP6 event handler: %s", esp_err_to_name(err));
		return false;
	}

	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	err = esp_wifi_init(&cfg);
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "Failed to initialize Wi-Fi: %s", esp_err_to_name(err));
		return false;
	}
	ESP_LOGI(TAG, "Wi-Fi initialized successfully");

#ifdef CONFIG_APP_WIFI_USE_UNIFIED_PROVISIONING
	if (prov_mgr_reinit() != ESP_OK)
		return false;

	err = esp_event_handler_register(WIFI_PROV_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL);
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "Failed to register WIFI_PROV_EVENT handler: %s", esp_err_to_name(err));
		return false;
	}

	// If already provisioned, skip the manager and connect directly
	bool provisioned = false;
	wifi_prov_mgr_is_provisioned(&provisioned);
	if (provisioned)
	{
		ESP_LOGI(TAG, "Already provisioned — starting Wi-Fi STA");
		s_prov_mgr_init = false;
		wifi_prov_mgr_deinit();
		esp_wifi_set_mode(WIFI_MODE_STA);
		wifi_config_t saved = {};
		if (esp_wifi_get_config(WIFI_IF_STA, &saved) == ESP_OK)
			info_set_network(saved.sta.ssid);
		esp_wifi_start(); // WIFI_EVENT_STA_START handler calls esp_wifi_connect()
	}
#endif /* CONFIG_APP_WIFI_USE_UNIFIED_PROVISIONING */

	return true;
}

#ifdef CONFIG_APP_WIFI_USE_HARDCODED
#define APP_WIFI_SSID CONFIG_APP_WIFI_SSID
#define APP_WIFI_PASS CONFIG_APP_WIFI_PASSWORD

esp_err_t app_wifi_handler_start(TickType_t ticks_to_wait)
{
	wifi_config_t wifi_config = {
	    .sta =
	        {
	            .ssid = APP_WIFI_SSID,
	            .password = APP_WIFI_PASS,
	            /* Setting a password implies station will connect to all security modes including WEP/WPA.
	             * However these modes are deprecated and not advisable to be used. Incase your Access point
	             * doesn't support WPA2, these mode can be enabled by commenting below line */
	            .threshold.authmode = WIFI_AUTH_WPA2_PSK,

	            .pmf_cfg = {.capable = true, .required = false},
	        },
	};
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_set_config(ESP_IF_WIFI_STA, &wifi_config));
	ESP_ERROR_CHECK(esp_wifi_start());
	/* Wait for Wi-Fi connection */
	xEventGroupWaitBits(wifi_event_group, WIFI_CONNECTED_EVENT, false, true, ticks_to_wait);
	return ESP_OK;
	return ESP_OK;
}
#endif


enum class ProvCmd : uint8_t
{
	START,
	RETRY,
	CANCEL
};
static QueueHandle_t s_prov_queue = nullptr;

// Stops a running session, if any, and waits until WIFI_PROV_END has been handled.
static bool prov_stop_and_wait(void)
{
	if (s_prov_running)
		wifi_prov_mgr_stop_provisioning();  // does nothing if it is stopping already
	for (int i = 0; i < 100 && s_prov_running; i++)
		vTaskDelay(pdMS_TO_TICKS(100));
	return !s_prov_running;
}

static bool prov_begin(bool restart)
{
	if (!wifi_event_group)
		return false;  // Wi-Fi could not be initialised

	s_prov_restarting = restart;
	bool stopped = prov_stop_and_wait();
	s_prov_restarting = false;
	if (!stopped)
	{
		ESP_LOGE(TAG, "Previous provisioning session did not stop");
		return false;
	}

	s_prov_owns_wifi = true;
	s_prov_success = false;
	set_connected(nullptr);

	// Provisioning wipes the active config. Keep it, so that cancelling can bring it back; after a
	// failed attempt it holds the rejected credentials, so keep what was saved before that.
	if (!restart)
	{
		wifi_config_t cfg = {};
		if (esp_wifi_get_config(WIFI_IF_STA, &cfg) != ESP_OK)
			cfg = {};
		s_saved_wifi_cfg = cfg;
	}

	if (!s_prov_mgr_init && prov_mgr_reinit() != ESP_OK)
		return false;

	char service_name[12];
	char pop[9];
	get_device_service_name(service_name, sizeof(service_name));
	esp_err_t err = get_device_pop(pop, sizeof(pop));
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "Failed to get the proof of possession: %s", esp_err_to_name(err));
		return false;
	}

	uint8_t custom_service_uuid[] = {
	    // This is a random uuid. This can be modified if you want to change the BLE uuid.
	    0xb4, 0xdf, 0x5a, 0x1c, 0x3f, 0x6b, 0xf4, 0xbf, 0xea, 0x4a, 0x82, 0x03, 0x04, 0x90, 0x1a, 0x02,
	};
	err = wifi_prov_scheme_ble_set_service_uuid(custom_service_uuid);
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "wifi_prov_scheme_ble_set_service_uuid failed %d", err);
		return false;
	}

	// The manager cannot set its config while the station is in the middle of connecting, e.g. to a saved
	// network that is out of reach. Abort that and give it a moment to take effect.
	for (int attempt = 0; attempt < 5; attempt++)
	{
		esp_wifi_disconnect();
		vTaskDelay(pdMS_TO_TICKS(attempt ? 300 : 50));
		err = wifi_prov_mgr_start_provisioning(WIFI_PROV_SECURITY_1, pop, service_name, nullptr);
		if (err == ESP_OK)
			break;
		ESP_LOGW(TAG, "Starting provisioning failed: %s", esp_err_to_name(err));
	}
	if (err != ESP_OK)
		return false;
	s_prov_running = true;

	static uint8_t             s_qr[qrcodegen_BUFFER_LEN_FOR_VERSION(MAX_QRCODE_VERSION)];
	std::unique_ptr<uint8_t[]> qr = gen_qr_code(service_name, pop, PROV_TRANSPORT_BLE);
	if (qr)
		memcpy(s_qr, qr.get(), sizeof(s_qr));

	portENTER_CRITICAL(&s_status_lock);
	s_status.qr = qr ? s_qr : nullptr;
	memcpy(s_status.name, service_name, sizeof(service_name));
	memcpy(s_status.code, pop, sizeof(pop));
	s_status.ssid[0] = '\0';
	s_status.ip[0] = '\0';
	portEXIT_CRITICAL(&s_status_lock);
	prov_transition(PROV_READY, {PROV_STARTING});
	return true;
}

static void prov_task(void* arg)
{
	ProvCmd cmd;
	while (true)
	{
		if (xQueueReceive(s_prov_queue, &cmd, portMAX_DELAY) != pdTRUE)
			continue;
		if (cmd == ProvCmd::CANCEL)
		{
			if (s_prov_running)
				wifi_prov_mgr_stop_provisioning();  // WIFI_PROV_END restores the previous network
			else
				wifi_restore();
		}
		else if (!prov_begin(cmd == ProvCmd::RETRY))
		{
			prov_transition(PROV_START_FAILED, {PROV_STARTING});
		}
	}
}

static bool prov_send(ProvCmd cmd)
{
	if (!s_prov_queue)
	{
		s_prov_queue = xQueueCreate(4, sizeof(ProvCmd));
		if (!s_prov_queue || xTaskCreate(prov_task, "wifi_prov", 6144, nullptr, 3, nullptr) != pdPASS)
		{
			ESP_LOGE(TAG, "Cannot create the provisioning task");
			return false;
		}
	}
	return xQueueSend(s_prov_queue, &cmd, 0) == pdTRUE;
}

void wifi_prov_start(void)
{
	prov_set_state(PROV_STARTING);
	if (!prov_send(ProvCmd::START))
		prov_set_state(PROV_START_FAILED);
}

void wifi_prov_retry(void)
{
	prov_set_state(PROV_STARTING);
	if (!prov_send(ProvCmd::RETRY))
		prov_set_state(PROV_START_FAILED);
}

void wifi_prov_cancel(void)
{
	prov_set_state(PROV_IDLE);
	prov_send(ProvCmd::CANCEL);
}

void wifi_prov_get_status(wifi_prov_status_t* out)
{
	portENTER_CRITICAL(&s_status_lock);
	*out = s_status;
	portEXIT_CRITICAL(&s_status_lock);
}

bool wifi_handler_is_connected(void)
{
	if (wifi_event_group == NULL)
		return false;
	return (xEventGroupGetBits(wifi_event_group) & WIFI_CONNECTED_EVENT) != 0;
}

void wifi_handler_get_info(wifi_info_t* out)
{
	portENTER_CRITICAL(&s_status_lock);
	*out = s_info;
	portEXIT_CRITICAL(&s_status_lock);
}

void wifi_handler_update_rssi(void)
{
	int rssi = 0;
	if (!wifi_handler_is_connected() || esp_wifi_sta_get_rssi(&rssi) != ESP_OK)
		return;
	portENTER_CRITICAL(&s_status_lock);
	if (s_info.connected)
		s_info.rssi = rssi;
	portEXIT_CRITICAL(&s_status_lock);
}

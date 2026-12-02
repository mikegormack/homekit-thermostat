"""A stand-in for the parts of ESP-IDF that the Wi-Fi code uses."""
import common
F = {}
F['fake.h'] = r'''#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <vector>
#include <thread>
#include <chrono>
#include <functional>
#define CONFIG_APP_WIFI_USE_UNIFIED_PROVISIONING 1
#define CONFIG_NTP_SERVER "x"
#define CONFIG_NTP_TIMEZONE "UTC0"
typedef int esp_err_t; typedef uint32_t TickType_t; typedef int BaseType_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_WIFI_STATE 0x3006
#define ESP_ERR_WIFI_SSID 0x300a
inline const char *esp_err_to_name(int e){ static thread_local char b[12]; snprintf(b,12,"0x%x",e); return b; }
#define ESP_IDF_VERSION 5
#define ESP_IDF_VERSION_VAL(a,b,c) 4
#define BIT0 1
#define portMAX_DELAY 0xffffffffu
#define pdTRUE 1
#define pdPASS 1
#define pdMS_TO_TICKS(x) ((TickType_t)(x))
#define portTICK_PERIOD_MS 1
// 20x speed
inline void vTaskDelay(TickType_t t){ std::this_thread::sleep_for(std::chrono::microseconds(t*50)); }
inline int xTaskCreate(void(*f)(void*),const char*,int,void*a,int,void*){ std::thread(f,a).detach(); return 1; }
struct portMUX_TYPE { std::recursive_mutex m; };
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(x) (x)->m.lock()
#define portEXIT_CRITICAL(x) (x)->m.unlock()
struct HostQ{size_t n,sz;std::mutex m;std::condition_variable c;std::deque<std::vector<char>> q;};
typedef HostQ* QueueHandle_t;
inline QueueHandle_t xQueueCreate(size_t n,size_t sz){auto q=new HostQ;q->n=n;q->sz=sz;return q;}
inline int xQueueSend(QueueHandle_t q,const void*p,TickType_t){std::lock_guard<std::mutex> l(q->m);if(q->q.size()>=q->n)return 0;q->q.emplace_back((const char*)p,(const char*)p+q->sz);q->c.notify_one();return 1;}
inline int xQueueReceive(QueueHandle_t q,void*p,TickType_t){std::unique_lock<std::mutex> l(q->m);q->c.wait(l,[&]{return !q->q.empty();});memcpy(p,q->q.front().data(),q->sz);q->q.pop_front();return 1;}
struct EG{std::mutex m;uint32_t b=0;}; typedef EG* EventGroupHandle_t;
inline EventGroupHandle_t xEventGroupCreate(){return new EG;}
inline uint32_t xEventGroupGetBits(EventGroupHandle_t e){std::lock_guard<std::mutex>l(e->m);return e->b;}
inline void xEventGroupSetBits(EventGroupHandle_t e,uint32_t b){std::lock_guard<std::mutex>l(e->m);e->b|=b;}
inline void xEventGroupClearBits(EventGroupHandle_t e,uint32_t b){std::lock_guard<std::mutex>l(e->m);e->b&=~b;}
void host_log(const char*,const char*,...);
#define ESP_LOGI(t,...) host_log(t,__VA_ARGS__)
#define ESP_LOGW ESP_LOGI
#define ESP_LOGE ESP_LOGI
typedef const char* esp_event_base_t; typedef void(*esp_event_handler_t)(void*,esp_event_base_t,int32_t,void*);
extern esp_event_base_t WIFI_EVENT, IP_EVENT, WIFI_PROV_EVENT;
#define ESP_EVENT_ANY_ID -1
enum {WIFI_EVENT_STA_START=2,WIFI_EVENT_STA_STOP=3,WIFI_EVENT_STA_CONNECTED=4,WIFI_EVENT_STA_DISCONNECTED=5};
enum {IP_EVENT_STA_GOT_IP=0,IP_EVENT_STA_LOST_IP=1,IP_EVENT_GOT_IP6=3};
enum {WIFI_PROV_START=1,WIFI_PROV_CRED_RECV,WIFI_PROV_CRED_FAIL,WIFI_PROV_CRED_SUCCESS,WIFI_PROV_END};
enum {WIFI_REASON_ASSOC_LEAVE=8,WIFI_REASON_AUTH_EXPIRE=2,WIFI_REASON_MIC_FAILURE=14,WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT=15,WIFI_REASON_NO_AP_FOUND=201,WIFI_REASON_AUTH_FAIL=202,WIFI_REASON_HANDSHAKE_TIMEOUT=204};
esp_err_t esp_event_loop_create_default(); esp_err_t esp_event_handler_register(esp_event_base_t,int32_t,esp_event_handler_t,void*);
struct esp_netif_t{}; struct esp_ip4{uint32_t addr;}; struct esp_netif_ip_info_t{esp_ip4 ip;}; struct esp_ip6{int x;}; struct esp_netif_ip6_info_t{esp_ip6 ip;};
struct ip_event_got_ip_t{esp_netif_ip_info_t ip_info;}; struct ip_event_got_ip6_t{esp_netif_ip6_info_t ip6_info;};
#define IPSTR "%d.%d.%d.%d"
#define IP2STR(p) (int)((p)->addr>>24),(int)((p)->addr>>16&255),(int)((p)->addr>>8&255),(int)((p)->addr&255)
#define IPV6STR "%d"
#define IPV62STR(p) (p).x
inline esp_err_t esp_netif_init(){return 0;} inline esp_netif_t*esp_netif_create_default_wifi_sta(){static esp_netif_t n;return&n;} inline void esp_netif_create_ip6_linklocal(esp_netif_t*){} inline esp_err_t esp_netif_get_ip_info(esp_netif_t*,esp_netif_ip_info_t*){return 0;}
struct wifi_sta_config_t{uint8_t ssid[32];uint8_t password[64];}; struct wifi_config_t{wifi_sta_config_t sta;}; struct wifi_ap_record_t{uint8_t ssid[33];};
struct wifi_event_sta_disconnected_t{uint8_t ssid[32];uint8_t ssid_len;uint8_t bssid[6];uint8_t reason;}; struct wifi_event_sta_connected_t{uint8_t ssid[32];uint8_t ssid_len;}; esp_err_t esp_wifi_sta_get_rssi(int*); struct wifi_init_config_t{};
#define WIFI_INIT_CONFIG_DEFAULT() {}
enum {WIFI_IF_STA=0,WIFI_MODE_STA=1};
inline esp_err_t esp_wifi_init(wifi_init_config_t*){return 0;} inline esp_err_t esp_wifi_set_mode(int){return 0;} inline esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t*){return -1;}
inline esp_err_t esp_wifi_get_mac(int,uint8_t*m){uint8_t a[6]={0x34,0x85,0x18,0xa1,0xb2,0xc3};memcpy(m,a,6);return 0;}
esp_err_t esp_wifi_connect(); esp_err_t esp_wifi_disconnect(); esp_err_t esp_wifi_start(); esp_err_t esp_wifi_stop(); esp_err_t esp_wifi_set_config(int,wifi_config_t*); esp_err_t esp_wifi_get_config(int,wifi_config_t*);
enum wifi_prov_sta_fail_reason_t{WIFI_PROV_STA_AUTH_ERROR,WIFI_PROV_STA_AP_NOT_FOUND};
enum wifi_prov_security_t{WIFI_PROV_SECURITY_1=1}; struct wifi_prov_scheme_t{};
extern wifi_prov_scheme_t wifi_prov_scheme_ble; struct wifi_prov_event_handler_t{void*event_cb;void*user_data;};
#define WIFI_PROV_EVENT_HANDLER_NONE {nullptr,nullptr}
struct wifi_prov_conn_cfg_t{uint32_t wifi_conn_attempts;};
struct wifi_prov_mgr_config_t{wifi_prov_scheme_t scheme;wifi_prov_event_handler_t scheme_event_handler,app_event_handler;wifi_prov_conn_cfg_t wifi_prov_conn_cfg;};
esp_err_t wifi_prov_mgr_init(wifi_prov_mgr_config_t); void wifi_prov_mgr_deinit(); esp_err_t wifi_prov_mgr_is_provisioned(bool*); esp_err_t wifi_prov_mgr_start_provisioning(wifi_prov_security_t,const void*,const char*,const char*); void wifi_prov_mgr_stop_provisioning();
inline esp_err_t wifi_prov_scheme_ble_set_service_uuid(uint8_t*){return 0;}
#define SNTP_OPMODE_POLL 0
struct timeval; inline void(*g_sntp_cb)(struct timeval*)=nullptr;
inline void esp_sntp_setoperatingmode(int){} inline void esp_sntp_setservername(int,const char*){} inline void esp_sntp_set_time_sync_notification_cb(void(*f)(struct timeval*)){g_sntp_cb=f;} inline void esp_sntp_init(){}
'''
for n in ('freertos/FreeRTOS.h freertos/task.h freertos/event_groups.h freertos/queue.h esp_wifi.h esp_event.h esp_log.h esp_err.h esp_idf_version.h esp_netif.h '
          'wifi_provisioning/manager.h wifi_provisioning/scheme_ble.h nvs.h nvs_flash.h esp_sntp.h').split():
    F[n] = '#pragma once\n#include "fake.h"\n' + ('#include <sys/time.h>\n#include <ctime>\n' if 'sntp' in n else '')


def make():
    for p, s in F.items():
        common.write(common.out('wifi') + '/stub/' + p, s)

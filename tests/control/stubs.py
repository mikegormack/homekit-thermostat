"""Stand-ins for FreeRTOS, ESP-IDF and the HomeKit SDK, as far as the thermostat uses them."""
import common
B = common.out('control') + '/stub'
F = {}
F['freertos/FreeRTOS.h'] = r'''#pragma once
#include <cstdint>
#include <cstddef>
#include <cassert>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <vector>
#include <thread>
#include <chrono>
#include <cstring>
typedef uint32_t TickType_t; typedef int BaseType_t;
#define portMAX_DELAY 0xffffffffu
#define pdTRUE 1
#define pdFALSE 0
#define pdMS_TO_TICKS(x) ((TickType_t)(x))
TickType_t xTaskGetTickCount();
'''
F['freertos/semphr.h'] = r'''#pragma once
#include "FreeRTOS.h"
typedef std::mutex* SemaphoreHandle_t;
inline SemaphoreHandle_t xSemaphoreCreateMutex(){return new std::mutex;}
inline int xSemaphoreTake(SemaphoreHandle_t m,TickType_t){m->lock();return 1;}
inline int xSemaphoreGive(SemaphoreHandle_t m){m->unlock();return 1;}
inline void vSemaphoreDelete(SemaphoreHandle_t m){delete m;}
'''
F['freertos/queue.h'] = r'''#pragma once
#include "FreeRTOS.h"
struct HostQ{size_t n,sz;std::mutex m;std::condition_variable c;std::deque<std::vector<char>> q;};
typedef HostQ* QueueHandle_t;
inline QueueHandle_t xQueueCreate(size_t n,size_t sz){auto q=new HostQ;q->n=n;q->sz=sz;return q;}
inline int xQueueSend(QueueHandle_t q,const void*p,TickType_t){std::lock_guard<std::mutex> l(q->m);if(q->q.size()>=q->n)return 0;q->q.emplace_back((const char*)p,(const char*)p+q->sz);q->c.notify_one();return 1;}
inline int xQueueReceive(QueueHandle_t q,void*p,TickType_t t){std::unique_lock<std::mutex> l(q->m);q->c.wait_for(l,std::chrono::milliseconds(t/20),[&]{return !q->q.empty();});if(q->q.empty())return 0;memcpy(p,q->q.front().data(),q->sz);q->q.pop_front();return 1;}
'''
F['freertos/task.h'] = r'''#pragma once
#include "FreeRTOS.h"
inline int xTaskCreate(void(*f)(void*),const char*,int,void*a,int,void*){std::thread(f,a).detach();return 1;}
'''
F['freertos/task.h'] += '#define pdPASS 1\ninline void vTaskDelete(void*){}\ninline void vTaskDelay(TickType_t t){std::this_thread::sleep_for(std::chrono::microseconds(t*50));}\n'
F['esp_err.h'] = r'''#pragma once
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NVS_NOT_FOUND 0x1102
inline const char* esp_err_to_name(int){return "err";}
'''
F['esp_log.h'] = r'''#pragma once
#include <cstdio>
#define ESP_LOGI(t,f,...) fprintf(stderr,"%s: " f "\n",t,##__VA_ARGS__)
#define ESP_LOGW ESP_LOGI
#define ESP_LOGE ESP_LOGI
'''
F['esp_check.h'] = r'''#pragma once
#define ESP_RETURN_ON_ERROR(x,t,m) do{int e_=(x);if(e_)return e_;}while(0)
'''
F['esp_timer.h'] = '#pragma once\n#include <cstdint>\nint64_t esp_timer_get_time();\n'
F['nvs.h'] = r'''#pragma once
#include <cstdint>
#include <cstddef>
#include "esp_err.h"
typedef int nvs_handle_t;
#define NVS_READONLY 0
#define NVS_READWRITE 1
int nvs_open(const char*,int,nvs_handle_t*);
int nvs_get_blob(nvs_handle_t,const char*,void*,size_t*);
int nvs_set_blob(nvs_handle_t,const char*,const void*,size_t);
int nvs_get_i32(nvs_handle_t,const char*,int32_t*);
int nvs_set_i32(nvs_handle_t,const char*,int32_t);
int nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);
'''
F['nvs.h'] += 'int nvs_get_str(nvs_handle_t,const char*,char*,size_t*);\nint nvs_set_str(nvs_handle_t,const char*,const char*);\n'
F['nvs_flash.h'] = '#include "nvs.h"\n'
F['esp_partition.h'] = r'''#pragma once
#include <cstdint>
#include <cstddef>
#include "esp_err.h"
typedef enum { ESP_PARTITION_TYPE_APP = 0, ESP_PARTITION_TYPE_DATA = 1 } esp_partition_type_t;
typedef enum { ESP_PARTITION_SUBTYPE_ANY = 0xff } esp_partition_subtype_t;
typedef struct { uint32_t size; } esp_partition_t;
const esp_partition_t *esp_partition_find_first(esp_partition_type_t, esp_partition_subtype_t, const char *);
esp_err_t esp_partition_read(const esp_partition_t *, size_t, void *, size_t);
esp_err_t esp_partition_write(const esp_partition_t *, size_t, const void *, size_t);
esp_err_t esp_partition_erase_range(const esp_partition_t *, size_t, size_t);
'''
F['driver/i2c_master.h'] = '#pragma once\ntypedef void* i2c_master_bus_handle_t;\n'
F['esp_http_server.h'] = r'''#pragma once
#include <cstddef>
#include <cstring>
#include <string>
#include "esp_err.h"
#include <sys/types.h>
typedef void* httpd_handle_t;
enum httpd_method_t{HTTP_GET,HTTP_POST};
enum httpd_err_code_t{HTTPD_400_BAD_REQUEST=400,HTTPD_500_INTERNAL_SERVER_ERROR=500};
struct httpd_req_t{size_t content_len=0;void*user_ctx=nullptr;std::string body,query,hdrs;bool chunked=false,ended=false;int chunks=0;size_t pos=0;int code=200;std::string type="text/html",out;};
struct httpd_uri_t{const char*uri;httpd_method_t method;esp_err_t(*handler)(httpd_req_t*);void*user_ctx;};
int httpd_register_uri_handler(httpd_handle_t,const httpd_uri_t*);
inline int httpd_resp_set_type(httpd_req_t*r,const char*t){r->type=t;return 0;}
inline int httpd_resp_set_hdr(httpd_req_t*r,const char*k,const char*v){r->hdrs+=std::string(k)+": "+v+"\n";return 0;}
extern int g_chunk_fail;
inline int httpd_resp_send_chunk(httpd_req_t*r,const char*b,ssize_t n){r->chunked=true;if(++r->chunks==g_chunk_fail)return -1;if(!b||!n){r->ended=true;return 0;}r->out.append(b,n);return 0;}
inline int httpd_resp_sendstr(httpd_req_t*r,const char*s){r->out=s;return 0;}
inline int httpd_resp_send(httpd_req_t*r,const char*s,long n){r->out.assign(s,n);return 0;}
inline int httpd_resp_send_err(httpd_req_t*r,httpd_err_code_t c,const char*m){r->code=c;r->out=m;r->type="text/plain";return 0;}
inline int httpd_resp_send_500(httpd_req_t*r){return httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"500");}
inline int httpd_req_get_url_query_str(httpd_req_t*r,char*b,size_t n){if(r->query.empty())return 0x105;if(r->query.size()+1>n)return -1;strcpy(b,r->query.c_str());return 0;}
inline int httpd_query_key_value(const char*q,const char*k,char*v,size_t n){std::string s=std::string("&")+q,f=std::string("&")+k+"=";auto p=s.find(f);if(p==std::string::npos)return 0x105;p+=f.size();auto e=s.find('&',p);s=s.substr(p,e==std::string::npos?e:e-p);if(s.size()+1>n)return -1;strcpy(v,s.c_str());return 0;}
// hands the body out in small pieces, like a slow client
inline int httpd_req_recv(httpd_req_t*r,char*b,size_t n){size_t k=r->body.size()-r->pos;if(k>n)k=n;if(k>37)k=37;memcpy(b,r->body.data()+r->pos,k);r->pos+=k;return (int)k;}
'''

# ---- the HomeKit SDK
F['hap.h'] = r'''#pragma once
#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <vector>
#define HAP_SUCCESS 0
#define HAP_FAIL -1
typedef size_t hap_char_t; typedef size_t hap_serv_t; typedef size_t hap_acc_t;
typedef enum { HAP_STATUS_SUCCESS = 0, HAP_STATUS_COMM_ERR = -70402, HAP_STATUS_RES_BUSY = -70403, HAP_STATUS_VAL_INVALID = -70410 } hap_status_t;
typedef enum { HAP_CID_THERMOSTAT = 9 } hap_cid_t;
typedef enum { HAP_TRANSPORT_WIFI = 1 } hap_transport_t;
typedef enum { UNIQUE_NONE, UNIQUE_SSID, UNIQUE_NAME } hap_unique_param_t;
typedef union { bool b; uint32_t u; int i; uint64_t i64; float f; char *s; } hap_val_t;
typedef int (*hap_identify_routine_t)(hap_acc_t *);
typedef struct { char *name, *model, *manufacturer, *serial_num, *fw_rev, *hw_rev, *pv; hap_cid_t cid; hap_identify_routine_t identify_routine; } hap_acc_cfg_t;
typedef struct { uint32_t task_stack_size; uint8_t task_priority, max_event_notif_chars; hap_unique_param_t unique_param; } hap_cfg_t;
typedef struct { uint8_t *data; int len; } hap_auth_data_t;
typedef struct { hap_char_t *hc; hap_val_t val; hap_auth_data_t auth_data; bool remote, write_response; hap_status_t *status; } hap_write_data_t;
typedef int (*hap_serv_write_t)(hap_write_data_t[], int, void *, void *);
typedef int (*hap_serv_read_t)(hap_char_t *, hap_status_t *, void *, void *);
typedef enum { HAP_EVENT_CTRL_PAIRED = 1, HAP_EVENT_CTRL_UNPAIRED, HAP_EVENT_CTRL_CONNECTED } hap_event_t;
typedef void (*hap_event_handler_t)(hap_event_t, void *);
struct FChar { std::string type; char fmt; hap_val_t val{}; bool lim = false; float lo = 0, hi = 0; std::vector<uint8_t> valid; int changes = 0, rejected = 0; };
struct FServ { std::string type; std::vector<FChar *> chars; void *priv = nullptr; hap_serv_write_t w = nullptr; hap_serv_read_t r = nullptr; bool primary = false; };
extern std::vector<FServ *> g_servs; extern std::string g_hap_log;
int hap_get_config(hap_cfg_t *); int hap_set_config(const hap_cfg_t *); int hap_init(hap_transport_t); int hap_start(void);
hap_acc_t *hap_acc_create(hap_acc_cfg_t *); int hap_acc_add_serv(hap_acc_t *, hap_serv_t *); void hap_add_accessory(hap_acc_t *);
int hap_serv_add_char(hap_serv_t *, hap_char_t *); hap_char_t *hap_serv_get_char_by_uuid(hap_serv_t *, const char *);
void hap_serv_set_priv(hap_serv_t *, void *); void hap_serv_set_write_cb(hap_serv_t *, hap_serv_write_t); void hap_serv_set_read_cb(hap_serv_t *, hap_serv_read_t); void hap_serv_mark_primary(hap_serv_t *);
void hap_char_add_valid_vals(hap_char_t *, const uint8_t *, size_t); void hap_char_int_set_constraints(hap_char_t *, int, int, int); void hap_char_float_set_constraints(hap_char_t *, float, float, float);
int hap_char_update_val(hap_char_t *, hap_val_t *); const hap_val_t *hap_char_get_val(hap_char_t *); const char *hap_char_get_type_uuid(hap_char_t *);
void hap_set_setup_code(const char *); int hap_set_setup_id(const char *); void hap_register_event_handler(hap_event_handler_t); int hap_get_paired_controller_count();
int hap_reset_pairings(); void hap_pair_setup_re_enable(void); int hap_update_config_number();
extern "C" char *esp_hap_get_setup_payload(char *, char *, bool, hap_cid_t);
'''
F['hap_apple_chars.h'] = r'''#pragma once
#include "hap.h"
#define HAP_CHAR_UUID_CURRENT_HEATING_COOLING_STATE "F"
#define HAP_CHAR_UUID_CURRENT_RELATIVE_HUMIDITY "10"
#define HAP_CHAR_UUID_CURRENT_TEMPERATURE "11"
#define HAP_CHAR_UUID_ON "25"
#define HAP_CHAR_UUID_TARGET_HEATING_COOLING_STATE "33"
#define HAP_CHAR_UUID_TARGET_TEMPERATURE "35"
#define HAP_CHAR_UUID_TEMPERATURE_DISPLAY_UNITS "36"
#define HAP_CHAR_UUID_CURRENT_FAN_STATE "AF"
#define HAP_CHAR_UUID_ACTIVE "B0"
#define HAP_CHAR_UUID_TARGET_FAN_STATE "BF"
hap_char_t *hap_char_target_fan_state_create(uint8_t); hap_char_t *hap_char_current_fan_state_create(uint8_t);
hap_char_t *hap_char_current_relative_humidity_create(float); hap_char_t *hap_char_name_create(char *);
'''
F['hap_apple_servs.h'] = '#pragma once\n#include "hap.h"\nhap_serv_t *hap_serv_thermostat_create(uint8_t, uint8_t, float, float, uint8_t); hap_serv_t *hap_serv_switch_create(bool); hap_serv_t *hap_serv_fan_v2_create(uint8_t);\n'
F['mdns.h'] = '#pragma once\nint mdns_hostname_set(const char *);\n'
F['esp_app_desc.h'] = '#pragma once\nstruct esp_app_desc_t { char version[32]; };\nconst esp_app_desc_t *esp_app_get_description();\n'
F['esp_heap_caps.h'] = '#pragma once\n#define MALLOC_CAP_INTERNAL 1\ninline unsigned heap_caps_get_free_size(int) { return 1; }\ninline unsigned heap_caps_get_largest_free_block(int) { return 1; }\n'
F['esp_mac.h'] = '#pragma once\n#include <cstdint>\n#define ESP_MAC_WIFI_STA 0\nint esp_read_mac(uint8_t *, int);\n'
F['esp_random.h'] = '#pragma once\n#include <cstdint>\nuint32_t esp_random();\n'
F['hapsdk/hap.h'] = '#pragma once\n#include <stdint.h>\n#include <stdbool.h>\n#include <stdlib.h>\ntypedef int hap_cid_t;\n'
F['hapsdk/esp_err.h'] = '#pragma once\n'
F['hapsdk/esp_log.h'] = '#pragma once\n#define ESP_LOGE(...) ((void)0)\n'

# ---- put in front of every source file
PRE = r'''#include <ctime>
#include <chrono>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <stdlib.h>
#include <time.h>
#include <cmath>
#include <cstring>
#include <string>
// Windows has no POSIX TZ rules, so the harness runs in UTC
inline int setenv(const char*,const char*,int){return 0;}
inline void host_tzset(){}
time_t host_time(time_t*);
inline struct tm* host_localtime_r(const time_t*t,struct tm*o){*o=*gmtime(t);return o;}
#define localtime_r host_localtime_r
#define tzset host_tzset
#define time(x) host_time(x)
'''


def make():
    for p, s in F.items():
        common.write(B + '/' + p, s)
    common.write(B + '/../pre.h', PRE)

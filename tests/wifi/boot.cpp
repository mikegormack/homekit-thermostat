#include <sys/time.h>
// Runs the real app_wifi_handler.cpp against a fake Wi-Fi driver, event loop and provisioning manager.
// The fake manager copies the ESP-IDF 5.4.1 behaviour that matters (src/manager.c):
//   - start fails while the station is connecting; wipes the RAM config; storage -> RAM
//   - attempt counter never reset within one init; CRED_FAIL carries the previous reason
//   - stop is asynchronous, then WIFI_PROV_END; after success it stops by itself
#include "fake.h"
#include <cstdarg>
#include <atomic>
#include <string>
#include "app_wifi_handler.h"

esp_event_base_t   WIFI_EVENT = "W", IP_EVENT = "I", WIFI_PROV_EVENT = "P";
wifi_prov_scheme_t wifi_prov_scheme_ble;
static std::string g_log; static std::mutex g_lm;
void host_log(const char *t, const char *f, ...)
{
    char b[300]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
    std::lock_guard<std::mutex> l(g_lm); g_log += std::string(t) + ": " + b + "\n";
}
static void ms(int n) { std::this_thread::sleep_for(std::chrono::microseconds(n * 50)); }

// ---- event loop
struct Ev { esp_event_base_t b; int32_t id; std::vector<char> d; };
static std::mutex em; static std::condition_variable ec; static std::deque<Ev> eq;
struct H { esp_event_base_t b; int32_t id; esp_event_handler_t f; void *a; };
static std::vector<H> hs;
static void mgr_event(const Ev &e);
static void post(esp_event_base_t b, int32_t id, const void *d = nullptr, size_t n = 0)
{
    std::lock_guard<std::mutex> l(em); eq.push_back({b, id, std::vector<char>((const char *)d, (const char *)d + n)}); ec.notify_one();
}
esp_err_t esp_event_loop_create_default()
{
    std::thread([] { for (;;) { Ev e; { std::unique_lock<std::mutex> l(em); ec.wait(l, [] { return !eq.empty(); }); e = eq.front(); eq.pop_front(); }
        for (auto &h : hs) if (h.b == e.b && (h.id == -1 || h.id == e.id)) h.f(h.a, e.b, e.id, e.d.data());
        mgr_event(e); } }).detach();
    return 0;
}
esp_err_t esp_event_handler_register(esp_event_base_t b, int32_t id, esp_event_handler_t f, void *a) { hs.push_back({b, id, f, a}); return 0; }

// ---- Wi-Fi driver
static std::recursive_mutex wm;
static bool w_started, w_connecting, w_connected, st_flash = true; static int w_gen, n_connect, n_setcfg_busy;
static std::string ram_s, ram_p, fl_s, fl_p;
static std::string air_s = "Home", air_p = "secret12"; static int fail_reason = 15; static bool ap_up = true, no_dhcp;
static wifi_event_sta_disconnected_t dis(int r) { wifi_event_sta_disconnected_t e = {}; memcpy(e.ssid, ram_s.data(), ram_s.size()); e.ssid_len = ram_s.size(); e.reason = r; return e; }
static int air_rssi = -61; esp_err_t esp_wifi_sta_get_rssi(int *r) { std::lock_guard<std::recursive_mutex> l(wm); if (!w_connected) return -1; *r = air_rssi; return 0; }
esp_err_t esp_wifi_connect()
{
    std::lock_guard<std::recursive_mutex> l(wm); n_connect++;
    if (!w_started) return 0x3002;
    if (ram_s.empty()) return ESP_ERR_WIFI_SSID;
    if (w_connecting) return 0x3007;
    w_connecting = true; int g = ++w_gen;
    std::thread([g] { ms(300); std::unique_lock<std::recursive_mutex> l(wm); if (g != w_gen) return; w_connecting = false;
        if (ap_up && ram_s == air_s && ram_p == air_p) { w_connected = true; if (!no_dhcp) { ip_event_got_ip_t e{{{0xC0A80163}}}; wifi_event_sta_connected_t c = {}; memcpy(c.ssid, ram_s.data(), ram_s.size()); c.ssid_len = ram_s.size(); post(WIFI_EVENT, WIFI_EVENT_STA_CONNECTED, &c, sizeof c); post(IP_EVENT, IP_EVENT_STA_GOT_IP, &e, sizeof e); } }
        else { wifi_event_sta_disconnected_t e = dis(!ap_up || ram_s != air_s ? 201 : fail_reason); post(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &e, sizeof e); } }).detach();
    return 0;
}
esp_err_t esp_wifi_disconnect() { std::lock_guard<std::recursive_mutex> l(wm); if (w_connecting || w_connected) { w_gen++; w_connecting = w_connected = false; wifi_event_sta_disconnected_t e = dis(8); post(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &e, sizeof e); } return 0; }
esp_err_t esp_wifi_start() { std::lock_guard<std::recursive_mutex> l(wm); if (!w_started) { w_started = true; post(WIFI_EVENT, WIFI_EVENT_STA_START); } return 0; }
esp_err_t esp_wifi_stop() { std::lock_guard<std::recursive_mutex> l(wm); esp_wifi_disconnect(); if (w_started) post(WIFI_EVENT, WIFI_EVENT_STA_STOP); w_started = false; return 0; }
esp_err_t esp_wifi_set_config(int, wifi_config_t *c)
{
    std::lock_guard<std::recursive_mutex> l(wm); if (w_connecting) { n_setcfg_busy++; return ESP_ERR_WIFI_STATE; }
    ram_s = std::string((char *)c->sta.ssid, strnlen((char *)c->sta.ssid, 32)); ram_p = (char *)c->sta.password; if (st_flash) { fl_s = ram_s; fl_p = ram_p; } return 0;
}
esp_err_t esp_wifi_get_config(int, wifi_config_t *c) { std::lock_guard<std::recursive_mutex> l(wm); *c = {}; memcpy(c->sta.ssid, ram_s.data(), ram_s.size()); strcpy((char *)c->sta.password, ram_p.c_str()); return 0; }

// ---- provisioning manager
enum { IDLE, STARTED, RECV, FAIL, SUCCESS, STOPPING };
static std::recursive_mutex pm; static bool p_init; static int p_state, p_attempts, p_max, p_lastreason, n_inits, n_starts; static bool fail_start; static std::string p_pop, p_name; static int p_gen;
esp_err_t wifi_prov_mgr_init(wifi_prov_mgr_config_t c) { std::lock_guard<std::recursive_mutex> l(pm); if (p_init) return ESP_ERR_INVALID_STATE; p_init = true; p_state = IDLE; p_attempts = p_lastreason = 0; p_max = c.wifi_prov_conn_cfg.wifi_conn_attempts; n_inits++; return 0; }
void wifi_prov_mgr_deinit() { std::lock_guard<std::recursive_mutex> l(pm); p_init = false; }
esp_err_t wifi_prov_mgr_is_provisioned(bool *b) { *b = !fl_s.empty(); return 0; }
esp_err_t wifi_prov_mgr_start_provisioning(wifi_prov_security_t, const void *pop, const char *name, const char *)
{
    std::lock_guard<std::recursive_mutex> l(pm); if (!p_init || p_state != IDLE) return ESP_ERR_INVALID_STATE;
    if (fail_start) return ESP_FAIL;
    esp_wifi_start(); st_flash = false; wifi_config_t e = {};
    if (esp_err_t r = esp_wifi_set_config(0, &e)) { st_flash = true; return r; }
    esp_wifi_disconnect(); p_state = STARTED; p_pop = (const char *)pop; p_name = name; n_starts++; post(WIFI_PROV_EVENT, WIFI_PROV_START); return 0;
}
void wifi_prov_mgr_stop_provisioning()
{
    std::lock_guard<std::recursive_mutex> l(pm); if (!p_init || p_state == IDLE || p_state == STOPPING) return;
    p_state = STOPPING; ++p_gen; std::thread([] { ms(1000); std::lock_guard<std::recursive_mutex> l(pm); p_state = IDLE; post(WIFI_PROV_EVENT, WIFI_PROV_END); }).detach();
}
static void mgr_event(const Ev &e)
{
    std::lock_guard<std::recursive_mutex> l(pm); if (!p_init || p_state < RECV || p_state == STOPPING) return;
    if (e.b == IP_EVENT) { p_state = SUCCESS; post(WIFI_PROV_EVENT, WIFI_PROV_CRED_SUCCESS); int g = ++p_gen; std::thread([g] { ms(4000); if (g == p_gen) wifi_prov_mgr_stop_provisioning(); }).detach(); }
    else if (e.b == WIFI_EVENT && e.id == WIFI_EVENT_STA_DISCONNECTED) {
        if (++p_attempts < p_max) { esp_wifi_connect(); return; }
        p_state = FAIL; wifi_prov_sta_fail_reason_t r = (wifi_prov_sta_fail_reason_t)p_lastreason; uint8_t w = ((const wifi_event_sta_disconnected_t *)e.d.data())->reason;
        if (w == 15 || w == 202 || w == 204) p_lastreason = 0; else if (w == 201) p_lastreason = 1;
        post(WIFI_PROV_EVENT, WIFI_PROV_CRED_FAIL, &r, sizeof r);
    }
}
static bool phone(const char *s, const char *p)  // the app sends credentials
{
    std::lock_guard<std::recursive_mutex> l(pm); if (!p_init || p_state >= RECV || p_state == IDLE) return false;
    st_flash = true; wifi_config_t c = {}; memcpy(c.sta.ssid, s, strlen(s)); strcpy((char *)c.sta.password, p); if (esp_wifi_set_config(0, &c)) return false;
    p_state = RECV; post(WIFI_PROV_EVENT, WIFI_PROV_CRED_RECV, &c.sta, sizeof c.sta); std::thread([] { ms(1000); esp_wifi_connect(); }).detach(); return true;
}

// ---- tests
static int np, nf;
static void ck(const char *n, bool c) { c ? np++ : nf++; auto s = [] { wifi_prov_status_t t; wifi_prov_get_status(&t); return t; }(); printf("%s %s", c ? "ok  " : "FAIL", n); if (!c) printf("   [state %d reason %d ram '%s' flash '%s' conn %d]", s.state, s.reason, ram_s.c_str(), fl_s.c_str(), w_connected); printf("\n"); }
static wifi_prov_status_t S() { wifi_prov_status_t t; wifi_prov_get_status(&t); return t; }
static bool wait(wifi_prov_state_t st, int t = 20000) { for (int i = 0; i < t; i += 20) { if (S().state == st) return true; ms(20); } return false; }
template <class F> static bool until(F f, int t = 30000) { for (int i = 0; i < t; i += 100) { if (f()) return true; ms(100); } return f(); }
static bool ended() { return until([] { return !p_init; }); }  // the session is completely over
static wifi_info_t I() { wifi_info_t t; wifi_handler_get_info(&t); return t; }
static bool online(int t = 8000) { for (int i = 0; i < t; i += 20) { if (w_connected) return true; ms(20); } return false; }


int main(int argc, char **)
{
    if (argc > 1) { wifi_prov_start(); ck("Wi-Fi never initialised: setup fails, no crash", wait(PROV_START_FAILED)); wifi_prov_cancel(); ms(500); ck("cancel: no crash", S().state == PROV_IDLE && !wifi_handler_is_connected()); wifi_handler_update_rssi(); }
    else { fl_s = ram_s = "Home"; fl_p = ram_p = "secret12"; ap_up = false; ck("init provisioned", app_wifi_handler_init()); ck("info: names the saved network at once", !strcmp(I().ssid, "Home") && !I().connected); ap_up = true; ck("connects", until([] { return I().connected; })); }
    if (argc <= 1) {  // NTP
        static int synced = 0; struct timeval tv = {1796199912, 0};
        for (int i = 0; i < 100 && !g_sntp_cb; i++) ms(100);
        ck("NTP: started when online", g_sntp_cb != nullptr);
        if (g_sntp_cb) { g_sntp_cb(&tv); ck("NTP: nobody to tell, no crash", synced == 0); wifi_handler_on_time_sync([]() { synced++; }); g_sntp_cb(&tv); g_sntp_cb(&tv); ck("NTP: told every time", synced == 2); }
    }
    printf("%d passed, %d failed\n", np, nf); fflush(stdout); _Exit(nf ? 1 : 0);
}

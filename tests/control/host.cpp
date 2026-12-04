// Real Thermostat/ThermostatControl/ControlServer/EventLog/Timezones behind a line protocol:
//   METHOD URI LEN\n<body>   ->  CODE TYPE LEN\n<body>     plus TEMP/CLOCK/ADV/FAIL/KNOB/BTN/SPAM controls.
#include <atomic>
#include <iostream>
#include <map>
#include <fcntl.h>
#include <io.h>
#include "ControlServer.h"
#include "Timezones.h"
#include "nvs.h"
#include "HomeKit.h"
#include "qrcodegen.h"
#include "TrendLog.h"
#include "FanControl.h"
#include "flash.h"
std::string hap_put(const char *), hap_get(), hap_info(); void hap_event(int, int); extern std::atomic<int> g_slow; static std::atomic<bool> g_wifi{false};

static std::atomic<int64_t> g_adv{0}, g_clock{0};
static std::atomic<bool>    g_fail{false};
static std::atomic<float>   g_temp{18.5f}, g_floor{23.25f}, g_hum{52};
static std::atomic<int>     g_ffail{0}, g_reads{0};
static auto                 t0 = std::chrono::steady_clock::now();
static int64_t              real_us()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
}
int64_t    esp_timer_get_time() { return real_us() + g_adv; }
TickType_t xTaskGetTickCount() { return (TickType_t)(real_us() / 1000 * 20); } // task runs at 20x speed
time_t     host_time(time_t *) { return (time_t)(g_clock + esp_timer_get_time() / 1000000); }

static std::map<std::string, std::string> g_nvs;
static std::mutex                         g_nm;
int nvs_open(const char *, int, nvs_handle_t *) { return 0; }
int nvs_get_blob(nvs_handle_t, const char *k, void *p, size_t *n)
{
    std::lock_guard<std::mutex> l(g_nm);
    auto                        i = g_nvs.find(k);
    if (i == g_nvs.end())
        return 0x1102;
    memcpy(p, i->second.data(), i->second.size());
    *n = i->second.size();
    return 0;
}
int nvs_set_blob(nvs_handle_t, const char *k, const void *p, size_t n)
{
    std::lock_guard<std::mutex> l(g_nm);
    g_nvs[k] = std::string((const char *)p, n);
    return 0;
}
int nvs_get_i32(nvs_handle_t, const char *k, int32_t *v)
{
    std::lock_guard<std::mutex> l(g_nm);
    auto                        i = g_nvs.find(k);
    if (i == g_nvs.end())
        return 0x1102;
    *v = std::stoi(i->second);
    return 0;
}
int nvs_set_i32(nvs_handle_t, const char *k, int32_t v)
{
    std::lock_guard<std::mutex> l(g_nm);
    g_nvs[k] = std::to_string(v);
    return 0;
}
static std::atomic<int> g_nvs_fail{0};
int nvs_get_str(nvs_handle_t, const char *k, char *p, size_t *n) { std::lock_guard<std::mutex> l(g_nm); auto i = g_nvs.find(k); if (i == g_nvs.end() || i->second.size() + 1 > *n) return 0x1102; strcpy(p, i->second.c_str()); *n = i->second.size() + 1; return 0; }
int nvs_set_str(nvs_handle_t, const char *k, const char *v) { std::lock_guard<std::mutex> l(g_nm); g_nvs[k] = v; return 0; }
 static std::atomic<int> g_commits{0};
int  nvs_commit(nvs_handle_t) { if (g_nvs_fail) return -1; g_commits++; return 0; }
void nvs_close(nvs_handle_t) {}

extern "C" esp_err_t bme280_read(bme280_handle_t, bme280_data_t *d)
{
    if (g_fail)
        return -1;
    d->temperature = g_temp;
    d->humidity    = g_hum;
    d->pressure    = 1013;
    return 0;
}

extern "C" esp_err_t floor_sensor_read(floor_sensor_handle_t, float *t)
{
    g_reads++;
    if (g_ffail == 1)
        return -1;
    if (g_ffail > 1)  // fails every second / third ... time
        if (g_reads % g_ffail)
            return -1;
    *t = g_floor;
    return 0;
}

static std::map<std::string, httpd_uri_t> g_uris;
int httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t *u)
{
    g_uris[std::string(u->method ? "POST " : "GET ") + u->uri] = *u;
    return 0;
}

int g_chunk_fail = 0;
static std::string g_hdrs;
int main()
{
    _setmode(_fileno(stdin), _O_BINARY);
    setvbuf(stderr, nullptr, _IONBF, 0);
    _setmode(_fileno(stdout), _O_BINARY);
    static EventLog          log;
    static Thermostat        th;
    static ThermostatControl c(th, log);
    static ControlServer     s;
    if (getenv("STORED")) nvs_set_i32(0, "primary", atoi(getenv("STORED")));
    log.load();
    log.add(LogSrc::SYSTEM, LogEvt::BOOT, 1);
    timezone_init();
    if (getenv("MODE")) nvs_set_i32(0, "mode", atoi(getenv("MODE")));
    if (getenv("FROST")) nvs_set_i32(0, "frost", atoi(getenv("FROST")));
    static std::atomic<bool> g_cb{false}; static std::atomic<int> g_cbs{0};
    th.set_heating_callback([](bool on) { g_cb = on; g_cbs++; });
    static std::atomic<int> g_stall{0};
    static std::atomic<bool> g_seed{false}, g_oom{false}; g_flash.there = !getenv("NOTREND"); g_flash.make(32); static TrendLog tr; tr.load();
    static HomeKit hk(c); static std::atomic<int> g_hkstall{0};
    for (const char *k : {"code", "id"}) if (getenv(k[0] == 'c' ? "HKCODE" : "HKID")) nvs_set_str(0, k, getenv(k[0] == 'c' ? "HKCODE" : "HKID"));
    if (getenv("HKDB")) nvs_set_i32(0, "db", atoi(getenv("HKDB")));
    if (getenv("HKNVSFAIL")) g_nvs_fail = 1;
    c.on_update = [](const ThermostatControl::Status &st) { if (g_hkstall == 1) { g_hkstall = 2; while (g_hkstall) std::this_thread::yield(); } hk.update(st); if (!g_seed) tr.update(st); if (g_stall == 1) { g_stall = 2; while (g_stall) std::this_thread::yield(); } };
    th.load();
    c.load();
    if (getenv("FANMODE")) nvs_set_i32(0, "fan_mode", atoi(getenv("FANMODE")));
    if (getenv("FANLIMIT")) nvs_set_i32(0, "fan_limit", atoi(getenv("FANLIMIT")));
    if (getenv("FANMIN")) nvs_set_i32(0, "fan_min", atoi(getenv("FANMIN")));
    static FanControl fan(log); fan.load(); c.set_fan(&fan);
    static std::atomic<int> g_relay{0}, g_relays{0};  // the fan relay, and how often it was switched
    fan.set_output([](bool on) { g_relay = on; g_relays++; });
    s.fan_set = [](int mode, int limit, int minutes) { bool ok = true; if (limit) ok = fan.set_settings(LogSrc::WEB, limit, minutes); if (mode >= 0) ok = fan.set_mode(LogSrc::WEB, (FanControl::Mode)mode) && ok; c.request_refresh(); return ok; };
    static std::atomic<bool> g_rtc{false};
    s.status         = [] { return c.status(); };
    s.time_from_rtc  = [] { return (bool)g_rtc; };
    s.override_set   = [](float a, float h) { c.request_override(LogSrc::WEB, a, h); };
    s.override_clear = [] { c.request_clear(LogSrc::WEB); };
    s.sched_get      = [](int d, int i) { return th.get_window((Thermostat::DayType)d, i); };
    s.sched_set      = [](const ControlServer::Week &w) {
        for (int d = 0; d < 2; d++)
            for (int i = 0; i < 2; i++)
                th.set_window((Thermostat::DayType)d, i, w[d][i]);
        bool ok = th.save() == 0;
        log.add(LogSrc::WEB, LogEvt::SCHED_SAVED);
        c.request_refresh();
        return ok;
    };
    s.tz_get    = [] { return timezone_load(); };
    s.tz_set    = [](int i) {
        timezone_apply(i);
        log.add(LogSrc::WEB, LogEvt::TIMEZONE, i);
        c.request_refresh();
    };
    s.log_get   = [](char *b, int n) { return log.toJson(b, n); };
    s.log_clear = [] { log.clear(); };
    s.trend_get = [](int hours, size_t *n) { return g_oom ? nullptr : tr.json(hours, n); };
    s.trend_csv = [](int hours, const std::function<bool(const char *, size_t)> &send) { return !g_oom && tr.csv(hours, send); };
    s.trend_clear = [] { tr.clear(); };
    s.start((void *)1);
    s.mode_set = [](Thermostat::Mode m) { bool ok = c.set_mode(LogSrc::WEB, m); c.request_refresh(); return ok; };
    s.frost_set = [](bool on) { bool ok = c.set_frost(LogSrc::WEB, on); c.request_refresh(); return ok; };
    s.sensor_set = [](int i) { bool ok = c.set_primary(LogSrc::WEB, (ThermostatControl::Sensor)i); c.request_refresh(); return ok; };
    c.start(getenv("NOBME") ? nullptr : (bme280_handle_t)1, getenv("NOFLOOR") ? nullptr : (floor_sensor_handle_t)1);

    auto settle = [](int ms) { for (int i = 0; i < 1000 && c.busy(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(1)); std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };  // until it has been handled
    std::string line;
    while (std::getline(std::cin, line))
    {
        char        m[16], u[128];
        size_t      n    = 0;
        std::string out  = "ok", type = "text/plain";
        int         code = 200;
        if (sscanf(line.c_str(), "%15s %127s %zu", m, u, &n) < 2)
            continue;
        std::string M = m;
        if (M == "TEMP") g_temp = strtof(u, 0);
        else if (M == "CLOCK") g_clock = strtoll(u, 0, 10) - esp_timer_get_time() / 1000000;
        else if (M == "ADV") g_adv += strtoll(u, 0, 10) * 1000000;
        else if (M == "FAIL") g_fail = atoi(u);
        else if (M == "MMAN") { float sp; int min; sscanf(u, "%f,%d", &sp, &min); c.request_override(LogSrc::KNOB, sp, min / 60.0f); }
        else if (M == "MSTOP") c.request_clear(LogSrc::KNOB);
        else if (M == "MMODE") c.request_mode(LogSrc::KNOB, (Thermostat::Mode)atoi(u));
        else if (M == "MFROST") c.request_frost(LogSrc::KNOB, atoi(u));
        else if (M == "RACE") { float sp; int kind, k; sscanf(u, "%d,%d", &kind, &k); sp = 25; int bad = 0;  // off right after a manual request, k times
            for (int i = 0; i < k; i++) {
                c.set_mode(LogSrc::WEB, Thermostat::Mode::SCHEDULE); c.request_override(LogSrc::KNOB, sp, 2);
                if (i % 3 == 1) { std::this_thread::yield(); }
                if (i % 3 == 2) std::this_thread::sleep_for(std::chrono::microseconds(i % 300));
                if (kind) c.request_mode(LogSrc::KNOB, Thermostat::Mode::OFF); else c.set_mode(LogSrc::WEB, Thermostat::Mode::OFF);
                c.request_refresh(); settle(3);
                auto st = c.status(); if (!st.th.off || st.th.override_active) bad++;
            }
            out = std::to_string(bad); }
        else if (M == "RACE2") { int k = atoi(u), bad = 0;  // a manual request right after a mode must not get lost
            for (int i = 0; i < k; i++) { c.request_mode(LogSrc::KNOB, i % 2 ? Thermostat::Mode::OFF : Thermostat::Mode::AWAY); c.request_override(LogSrc::WEB, 25, 2); settle(5); if (!c.status().th.override_active) bad++; }
            out = std::to_string(bad); }
        else if (M == "STALL") {  // manual request that waits in the queue while the mode is changed
            g_stall = 1; c.request_refresh(); while (g_stall != 2) std::this_thread::yield();
            c.request_override(LogSrc::KNOB, 25, 2); c.set_mode(LogSrc::WEB, (Thermostat::Mode)atoi(u)); g_stall = 0; }
        else if (M == "NVM") { int32_t v = -1, w = -1; nvs_get_i32(0, "mode", &v); nvs_get_i32(0, "frost", &w); out = std::to_string(v) + " " + std::to_string(w); }
        else if (M == "WIFI") g_wifi = atoi(u);
        else if (M == "HKSTART") hk.start([]() { return (bool)g_wifi; });
        else if (M == "HKPUT") out = hap_put(u);
        else if (M == "HKGET") out = hap_get();
        else if (M == "HKINFO") out = hap_info();
        else if (M == "HKLOG") { out = g_hap_log; g_hap_log.clear(); }
        else if (M == "HKEV") { int e, k; sscanf(u, "%d,%d", &e, &k); hap_event(e, k); }
        else if (M == "HKOPEN") hk.open_pairing();
        else if (M == "HKREMOVE") hk.remove_pairing();
        else if (M == "HKSTAT") { homekit_status_t s; hk.status(&s); out = std::to_string((int)s.state) + " '" + s.code + "' " + (s.qr ? std::to_string(qrcodegen_getSize(s.qr)) : "-"); }
        else if (M == "HKQR") { homekit_status_t s; hk.status(&s); out = ""; if (s.qr) for (int y = 0; y < qrcodegen_getSize(s.qr); y++) { for (int x = 0; x < qrcodegen_getSize(s.qr); x++) out += qrcodegen_getModule(s.qr, x, y) ? '1' : '0'; out += "\n"; } }
        else if (M == "HKSTALL") {  // a write from the Home app while the control task is about to report the state from before it
            g_hkstall = 1; c.request_refresh(); while (g_hkstall != 2) std::this_thread::yield(); g_hap_log.clear(); hap_put(u); g_hkstall = 0; }
        else if (M == "HKOFF") {  // off on the web page while a write from the Home app waits in the queue
            g_stall = 1; c.request_refresh(); while (g_stall != 2) std::this_thread::yield(); hap_put(u); c.set_mode(LogSrc::WEB, Thermostat::Mode::OFF); g_stall = 0; }
        else if (M == "HKPRE") {  // something else happens just before a write from the Home app, which does not show it yet
            char w[32]; int kind; sscanf(u, "%d;%31s", &kind, w); g_stall = 1; c.request_refresh(); while (g_stall != 2) std::this_thread::yield();
            if (kind == 0) c.request_override(LogSrc::KNOB, 23, 1); else if (kind == 1) c.request_clear(LogSrc::KNOB); else c.set_mode(LogSrc::WEB, Thermostat::Mode::OFF);
            hap_put(w); g_stall = 0; }
        else if (M == "STOREDSP") { static Thermostat t2; t2.load(); out = ""; for (int d = 0; d < 2; d++) for (int i = 0; i < 2; i++) out += std::to_string(t2.get_window((Thermostat::DayType)d, i).setpoint) + " "; }
        else if (M == "COMMITS") out = std::to_string(g_commits.load());
        else if (M == "HKMODE") {  // another mode on the web page while a write from the Home app waits
            char w[32]; int md; sscanf(u, "%31[^;];%d", w, &md); g_stall = 1; c.request_refresh(); while (g_stall != 2) std::this_thread::yield(); hap_put(w); c.set_mode(LogSrc::WEB, (Thermostat::Mode)md); g_stall = 0; }
        else if (M == "HKSLOW") {  // a write from the Home app while the state is just being reported
            g_slow = 1; g_hap_log.clear(); c.request_refresh(); while (g_slow != 2) std::this_thread::yield(); hap_put(u); g_slow = 0; }
        else if (M == "HKFLOOD") { g_stall = 1; c.request_refresh(); while (g_stall != 2) std::this_thread::yield(); for (int i = 0; i < 16; i++) c.request_refresh(); out = hap_put(u); g_stall = 0; }
        else if (M == "HKSEQ") {  // several writes one after the other, without a pause
            std::string t = u; while (!t.empty()) { size_t e = t.find(';'); hap_put(t.substr(0, e).c_str()); t = e == std::string::npos ? "" : t.substr(e + 1); } }
        else if (M == "CB") { out = std::to_string((int)g_cb) + " " + std::to_string(g_cbs.load()); }
        else if (M == "NVSFAIL") g_nvs_fail = atoi(u);
        else if (M == "MWIN") { int d, i, en, a, b, e, f; float sp; sscanf(u, "%d,%d,%d,%d,%d,%d,%d,%f", &d, &i, &en, &a, &b, &e, &f, &sp); Thermostat::TimeWindow w = {}; w.enabled = en; w.start_h = a; w.start_min = b; w.end_h = e; w.end_min = f; w.setpoint = sp; c.request_window(LogSrc::KNOB, d, i, w); }
        else if (M == "FTEMP") g_floor = strtof(u, 0);
        else if (M == "HUM") g_hum = strtof(u, 0);
        else if (M == "RELAY") out = std::to_string(g_relay.load()) + " " + std::to_string(g_relays.load());
        else if (M == "MFAN") c.request_fan_mode(LogSrc::KNOB, (FanControl::Mode)atoi(u));
        else if (M == "FANNVM") { int32_t a = -1, b = -1, d = -1; nvs_get_i32(0, "fan_mode", &a); nvs_get_i32(0, "fan_limit", &b); nvs_get_i32(0, "fan_min", &d); out = std::to_string(a) + " " + std::to_string(b) + " " + std::to_string(d); }
        else if (M == "FFAIL") { g_ffail = atoi(u); g_reads = 0; }
        else if (M == "MSENS") c.request_primary(LogSrc::KNOB, (ThermostatControl::Sensor)atoi(u));
        else if (M == "PRIM") { int32_t v = -1; nvs_get_i32(0, "primary", &v); auto st = c.status(); out = std::to_string((int)c.primary()) + " " + std::to_string(v) + " " + std::to_string((int)st.primary) + " " + std::to_string(st.main().ok) + std::to_string(st.other().ok); }
        else if (M == "MTZ") c.request_timezone(LogSrc::KNOB, atoi(u));
        else if (M == "FLOOD") { out = "never"; for (int i = 0; i < 1000000; i++) { c.request_timezone(LogSrc::KNOB, 10); if (c.save_state() == ThermostatControl::SaveState::FAILED) { out = "2"; break; } } }
        else if (M == "SAVE") out = std::to_string((int)c.save_state()) + " " + std::to_string(timezone_current()) + " " + std::to_string(timezone_load());
        else if (M == "RTC") g_rtc = atoi(u);
        else if (M == "URIS") out = std::to_string(g_uris.size());
        else if (M == "HDRS") out = g_hdrs;
        else if (M == "CHUNKFAIL") g_chunk_fail = atoi(u);
        else if (M == "OOM") g_oom = atoi(u);
        else if (M == "SEED") {  // that many days of made-up trends, with two gaps, up to now
            g_seed = true; int64_t end = host_time(nullptr), adv = g_adv; float a = 18, f = 19, hu = 55; bool heat = false;
            for (int64_t t = end - atoi(u) * 86400LL; t < end; t += 60) {
                g_adv += 60000000; g_clock = t - esp_timer_get_time() / 1000000; double day = (t % 86400) / 86400.0; bool home = day > .27 && day < .93;
                float sp = home ? 20.5f : 16; if (a > sp) heat = false; else if (a < sp - .5f) heat = true;
                f += heat ? .09f : (a - f) * .012f; a += (f - a) * .006f - (a - 8 - 4 * (float)sin(day * 6.28 - 2)) * .0011f; hu += (float)(50 + 9 * sin(t / 30000.0) + 4 * sin(t / 5000.0) - hu) * .01f;
                ThermostatControl::Status st; st.th.time_valid = !(end - t > 33000 && end - t < 37000); st.th.heating = heat; st.reading[0] = {true, a}; st.reading[1] = {!(end - t > 60000 && end - t < 64000), f}; st.humidity = hu; tr.update(st); }
            g_adv = adv; g_clock = end - esp_timer_get_time() / 1000000; g_seed = false; }
        else if (M == "SPAM") for (int i = 0; i < atoi(u); i++) log.add(LogSrc::SYSTEM, LogEvt::HEAT_ON, 65535);
        else
        {
            httpd_req_t r;
            r.content_len = n;
            r.body.resize(n);
            if (n)
                std::cin.read(&r.body[0], n);
            std::string path = u; size_t q = path.find('?'); if (q != std::string::npos) { r.query = path.substr(q + 1); path.resize(q); }
            auto i = g_uris.find(M + " " + path);
            if (i == g_uris.end())
            {
                code = 404;
                out  = "not found";
            }
            else
            {
                r.user_ctx = i->second.user_ctx;
                int ret = i->second.handler(&r); g_hdrs = r.hdrs + "returned " + std::to_string(ret) + (r.chunked && !r.ended ? " unfinished" : "");
                code = r.code;
                out  = r.out;
                type = r.type;
            }
        }
        std::cout << code << " " << type << " " << out.size() << "\n" << out << std::flush;
    }
    std::_Exit(0);
}

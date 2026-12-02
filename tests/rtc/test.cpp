// The RTC driver and SystemClock with a simulated RV-3028-C7 (application manual, revision 1.4).
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <sys/time.h>
#include "SystemClock.h"
#include "esp_log.h"
#include "freertos/task.h"

static int n_pass, n_fail;
static void ck(const std::string &name, bool ok, const std::string &info = "")
{
    ok ? n_pass++ : n_fail++;
    if (!ok) printf("FAIL rtc: %s %s\n", name.c_str(), info.c_str());
}
static void is(const std::string &name, long long got, long long want) { ck(name, got == want, std::to_string(got) + ", not " + std::to_string(want)); }

// ---- the chip
static int64_t g_ms = 5000;  // real time that passes
static std::string g_log;
static int bcd(int v) { return v / 10 << 4 | v % 10; }
static int unbcd(int v) { return (v >> 4) * 10 + (v & 15); }
struct Chip
{
    uint8_t reg[64], ee[64];
    int64_t secs, base;      // time of the counters, and since when
    int64_t busy_from = 0, busy_to = 0;
    uint8_t cmd = 0xFF;
    bool    present = true, stuck = false, loading = false, broken_ee = false, once = false, busy_on_eerd = false;
    int     ee_writes = 0, violations = 0, time_writes = 0, partial = 0, fail_at = 0, n = 0, porf_early = 0;
    long    cap_ms = 0;      // how long the supercap lasts

    static int64_t civil(int y, int m, int d) { struct tm t = {}; t.tm_year = y - 1900; t.tm_mon = m - 1; t.tm_mday = d; return _mkgmtime(&t); }
    void delivered(uint8_t ee37)
    {
        memset(this->ee, 0, sizeof(ee)); ee[0x35] = 0xC0; ee[0x36] = 0x5A; ee[0x37] = ee37; ee[0x2B] = 0x77;
        present = true; stuck = broken_ee = once = busy_on_eerd = false; ee_writes = violations = time_writes = partial = fail_at = n = porf_early = 0; cap_ms = 0; por();
    }
    void por()
    {
        memset(reg, 0, sizeof(reg)); reg[0x0E] = 0x11; reg[0x37] = 0x10;
        secs = civil(2000, 1, 1); base = g_ms; busy_from = g_ms; busy_to = g_ms + 66; loading = true; cmd = 0xFF;
    }
    bool busy() const { return stuck || (g_ms >= busy_from && g_ms < busy_to); }
    void mirror() { for (int i = 0x30; i < 0x38; i++) reg[i] = ee[i]; reg[0x2B] = ee[0x2B]; }
    int64_t now() const { return secs + (g_ms - base) / 1000; }
    int64_t seen_day = -1;
    void run()
    {
        if (loading && g_ms >= busy_to) { loading = false; mirror(); }
        int64_t day = now() / 86400;
        if (seen_day >= 0 && day != seen_day && !(reg[0x0F] & 8)) mirror();  // automatic refresh at midnight
        seen_day = day;
    }
    int bsm() const { return reg[0x37] >> 2 & 3; }
    void power_cut(long ms)
    {
        run(); bool holds = bsm() == 1 && ms < cap_ms;
        if (!holds) { g_ms += ms; por(); seen_day = -1; return; }
        g_ms += ms; run(); reg[0x0E] |= 0x20;
    }
    uint8_t read(int a)
    {
        if (a < 7) { time_t t = now(); struct tm tm; gmtime_r(&t, &tm); int v[] = {bcd(tm.tm_sec), bcd(tm.tm_min), bcd(tm.tm_hour), tm.tm_wday, bcd(tm.tm_mday), bcd(tm.tm_mon + 1), bcd(tm.tm_year - 100)};
            return override_time[a] >= 0 ? override_time[a] : v[a]; }
        if (a == 0x0E) return reg[a] | (busy() ? 0x80 : 0);
        return reg[a & 63];
    }
    int override_time[7] = {-1, -1, -1, -1, -1, -1, -1};
    void write(const uint8_t *p, size_t k)
    {
        int a = p[0];
        if (a < 7) {
            if (a != 0 || k != 8) { partial++; return; }
            time_writes++; secs = civil(2000 + unbcd(p[7]), unbcd(p[6]), unbcd(p[5])) + unbcd(p[3]) * 3600 + unbcd(p[2]) * 60 + unbcd(p[1]); base = g_ms; seen_day = secs / 86400;
            struct tm tm; time_t t = secs; gmtime_r(&t, &tm); if (p[4] != tm.tm_wday) violations++;
            for (int i = 1; i < 8; i++) if ((p[i] & 15) > 9) violations++;
            return;
        }
        for (size_t i = 1; i < k; i++, a++) {
            uint8_t v = p[i];
            if (a == 0x0E) { if ((reg[a] & 1) && !(v & 1) && !time_writes) porf_early++; reg[a] &= v | 0x80; }
            else if (a == 0x27) command(v);
            else if (a >= 0x28 && a < 0x30) violations++;
            else { if (a >= 0x30 && loading) violations++; if (a == 0x0F && (v & 8) && !(reg[a] & 8) && busy_on_eerd) { busy_from = g_ms; busy_to = g_ms + 4; } reg[a & 63] = v; }
        }
    }
    void command(uint8_t v)
    {
        if (v == 0) { cmd = 0; return; }
        uint8_t first = cmd; cmd = 0xFF;
        if (first != 0 || busy() || g_ms < busy_from || !(reg[0x0F] & 8) || bsm() == 1 || bsm() == 3) { violations++; return; }
        if (v == 0x21) { if (reg[0x25] != 0x37) violations++; if (!broken_ee) ee[reg[0x25] & 63] = reg[0x26]; ee_writes++; busy_from = g_ms + 2; busy_to = g_ms + 16; }
        else if (v == 0x22) { reg[0x26] = ee[reg[0x25] & 63]; busy_from = g_ms; busy_to = g_ms + 2; }
        else violations++;
    }
};
static Chip C;

struct i2c_dev { int addr; uint32_t hz; };
static int g_devs, g_timeout_max, g_add_fail; static uint32_t g_hz; static esp_log_level_t g_level = ESP_LOG_INFO; static int g_bus_errors;
extern "C" {
void vTaskDelay(TickType_t t) { g_ms += (t - 1) * 10 + 1; C.run(); }  // a tick may be nearly over
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t b, const i2c_device_config_t *c, i2c_master_dev_handle_t *o)
{
    if (b != (void *)0x1234 || c->dev_addr_length || g_add_fail) return ESP_FAIL;
    *o = new i2c_dev{c->device_address, c->scl_speed_hz}; g_hz = c->scl_speed_hz; g_devs++; return ESP_OK;
}
esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t d) { delete d; g_devs--; return ESP_OK; }
static bool ok(i2c_master_dev_handle_t d, int timeout)
{
    if (timeout > g_timeout_max) g_timeout_max = timeout;
    if (timeout <= 0) g_timeout_max = 99999;
    C.n++; C.run();
    if (d->addr == 0x52 && C.present && !(C.fail_at && (C.once ? C.n == C.fail_at : C.n >= C.fail_at))) return true;
    if (g_level >= ESP_LOG_ERROR) g_bus_errors++;
    return false;
}
esp_err_t i2c_master_transmit(i2c_master_dev_handle_t d, const uint8_t *p, size_t n, int t) { if (!ok(d, t)) return ESP_FAIL; C.write(p, n); return ESP_OK; }
esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t d, const uint8_t *p, size_t n, uint8_t *r, size_t k, int t)
{
    if (n != 1 || !ok(d, t)) return ESP_FAIL;
    if (p[0] < 7 && (p[0] || k != 7)) C.partial++;
    for (size_t i = 0; i < k; i++) r[i] = C.read(p[0] + i);
    return ESP_OK;
}
void host_log(char l, const char *tag, const char *f, ...) { char b[200]; va_list a; va_start(a, f); vsnprintf(b, sizeof(b), f, a); va_end(a); g_log += std::string(1, l) + " " + tag + ": " + b + "\n"; }
esp_log_level_t esp_log_level_get(const char *) { return g_level; }
void esp_log_level_set(const char *t, esp_log_level_t l) { if (!strcmp(t, "i2c.master")) g_level = l; }
static int64_t g_sys_us, g_sys_at; static int g_sets;  // the system clock
int host_settimeofday(const struct timeval *tv, const void *) { g_sys_us = (int64_t)tv->tv_sec * 1000000 + tv->tv_usec; g_sys_at = g_ms; g_sets++; return 0; }
int host_gettimeofday(struct timeval *tv, void *) { int64_t us = g_sys_us + (g_ms - g_sys_at) * 1000; tv->tv_sec = us / 1000000; tv->tv_usec = us % 1000000; return 0; }
}
static double sys() { struct timeval tv; host_gettimeofday(&tv, nullptr); return tv.tv_sec + tv.tv_usec / 1e6; }
static void reset_sys() { g_sys_us = 0; g_sys_at = g_ms; g_sets = 0; }

static rv3028_handle_t H; static bool g_backup;
static esp_err_t init() { H = nullptr; g_backup = false; g_log.clear(); g_level = ESP_LOG_INFO; return rv3028_init((void *)0x1234, &H, &g_backup); }
static void del() { if (H) rv3028_delete(H); H = nullptr; }
static const int64_t T0 = 1796199912;  // 2026-12-02 08:25:12 UTC
static void pass(long ms) { while (ms > 0) { long k = std::min(ms, 3600000L); g_ms += k; ms -= k; C.run(); } }
static bool has(const char *s) { return g_log.find(s) != std::string::npos; }

static void setup()
{
    for (int bit : {0, 0x80}) {
        std::string s = bit ? " (calibration 1)" : " (calibration 0)";
        C.delivered(0x10 | bit); is("starts" + s, init(), ESP_OK); ck("backup reported" + s, g_backup); is("address and speed", g_hz, 400000);
        is("stored: direct switching, no trickle charger, calibration kept" + s, C.ee[0x37], 0x14 | bit); is("in use" + s, C.reg[0x37], 0x14 | bit); is("one write" + s, C.ee_writes, 1); is("as the manual says" + s, C.violations, 0);
        is("automatic refresh is on again" + s, C.reg[0x0F], 0); is("the other settings are untouched" + s, C.ee[0x35] * 65536 + C.ee[0x36] * 256 + C.ee[0x2B], 0xC05A77); del(); is("deleted" + s, g_devs, 0);
        init(); ck("the second time it is all right" + s, g_backup); is("not written again" + s, C.ee_writes, 1); del();
        C.power_cut(1000); is("power lost: loads it again" + s, init(), ESP_OK); is("not written again after that" + s, C.ee_writes, 1); ck("backup after that" + s, g_backup && C.reg[0x37] == (0x14 | bit)); del();
    }
    for (int old : {0x00, 0x1C, 0x0C, 0x18, 0x34, 0x37, 0x54, 0x04, 0xBF, 0xFF}) { C.delivered(old); pass(1000); init(); ck("changed from " + std::to_string(old), g_backup && C.ee[0x37] == (0x14 | (old & 0x80)) && C.reg[0x37] == C.ee[0x37] && C.violations == 0 && C.ee_writes == 1 && C.reg[0x0F] == 0, std::to_string(C.ee[0x37]) + " v" + std::to_string(C.violations)); del(); }
    C.delivered(0x10); C.reg[0x0F] = 0x28; pass(100); init(); is("its other control bits stay", C.reg[0x0F], 0x20); del();
    C.delivered(0x14); pass(100); C.reg[0x0F] = 0x08; init(); is("refresh left off by a reset: on again", C.reg[0x0F], 0); ck("and that is all", C.ee_writes == 0 && g_backup); del();
    C.delivered(0x14); pass(100); C.reg[0x0F] = 0x20; { int k = C.n; init(); is("nothing to do: nothing written", C.reg[0x0F], 0x20); ck("few accesses", C.n - k <= 4, std::to_string(C.n - k)); } del();
    // the automatic refresh does not undo it
    C.delivered(0x10); init(); rv3028_set_time(H, T0); pass(3 * 86400000L); is("still set after three midnights", C.reg[0x37], 0x14); del();
    // failures
    C.delivered(0x10); C.present = false; is("not there", init(), ESP_ERR_NOT_FOUND); ck("not there: no handle, nothing left", !H && !g_devs && !g_backup); is("not there: no error in the log", g_bus_errors, 0); is("not there: errors are shown again after it", g_level, ESP_LOG_INFO);
    C.delivered(0x10); g_add_fail = 1; ck("bus error", init() != ESP_OK && !H && !g_devs); g_add_fail = 0;
    C.delivered(0x10); C.stuck = true; { int64_t t = g_ms; is("EEPROM always busy: the clock can be used", init(), ESP_OK); ck("EEPROM always busy: no backup, said so", !g_backup && has("W rv3028")); ck("EEPROM always busy: does not wait for ever", g_ms - t < 1000 && g_ms - t > 100); is("EEPROM always busy: nothing changed", C.ee_writes + C.reg[0x0F], 0); is("EEPROM always busy: left alone", C.violations, 0); } del();
    C.delivered(0x10); C.broken_ee = true; pass(100); is("EEPROM cannot be written: the clock can be used", init(), ESP_OK); ck("EEPROM cannot be written: noticed", !g_backup); is("EEPROM cannot be written: refresh is on again", C.reg[0x0F], 0); del(); C.broken_ee = false; init(); ck("EEPROM cannot be written: tried again at the next start", g_backup && C.ee[0x37] == 0x14); del();
    C.delivered(0x14); C.broken_ee = true; pass(100); C.reg[0x37] = 0x10; C.ee[0x37] = 0xEB; init(); ck("reads back something else: noticed", !g_backup); del();
    C.delivered(0x10); pass(100); C.busy_on_eerd = true; init(); ck("the refresh is just running: waits for it", g_backup && C.violations == 0 && C.ee[0x37] == 0x14, std::to_string(C.violations)); del();
    C.delivered(0xFF); C.broken_ee = true; pass(100); init(); ck("not stored: the rest of the register is as it was", !g_backup && C.reg[0x37] == 0xF3, std::to_string(C.reg[0x37])); del();
    C.delivered(0x14); pass(100); C.reg[0x0E] = 0x31; init(); is("time lost and run on the supercap: only the second flag is reset", C.reg[0x0E], 0x11); { time_t t; is("the time is still known to be wrong", rv3028_get_time(H, &t), ESP_ERR_INVALID_STATE); } del();
    int worst = 0; for (int q = 0; q < 80; q++) { const int k = 1 + q % 40; C.delivered(0x10); C.once = q >= 40; pass(100); C.n = 0; C.fail_at = k; esp_err_t e = init(); bool done = g_backup; if (e == ESP_OK && done && C.n >= k) worst++; if (e != ESP_OK && H) worst++; C.fail_at = 0; del(); init(); if (!g_backup || C.ee[0x37] != 0x14 || C.reg[0x37] != 0x14 || C.reg[0x0F] || C.violations) worst++; del(); }
    is("the bus fails at any point: noticed, and put right at the next start", worst, 0); is("no handle leaks", g_devs, 0); ck("timeouts below what the chip allows", g_timeout_max <= 900, std::to_string(g_timeout_max));
}

static void times()
{
    time_t t = 77; C.delivered(0x14); init(); is("never set: no time", rv3028_get_time(H, &t), ESP_ERR_INVALID_STATE); is("never set: not changed", t, 77);
    is("set", rv3028_set_time(H, T0), ESP_OK); is("read back", rv3028_get_time(H, &t), ESP_OK); is("the same", t, T0); is("in one go", C.partial, 0); is("time before the flag", C.porf_early, 0); is("flag cleared", C.reg[0x0E] & 1, 0); is("the others are left alone", C.reg[0x0E], 0x10); is("right weekday and digits", C.violations, 0);
    pass(12345678); rv3028_get_time(H, &t); is("it goes on", t, T0 + 12345); rv3028_set_time(H, T0 + 5); rv3028_get_time(H, &t); is("set again", t, T0 + 5);
    int bad = 0, n = 0; for (int64_t d = 946684800; d < 4102444800LL; d += 86400) { int64_t x = d + (d / 86400 * 7919) % 86400; if (rv3028_set_time(H, x) || rv3028_get_time(H, &t) || t != x) bad++; n++; } is("every day from 2000 to 2099", bad, 0); is("that many", n, 36525);
    bad = 0; for (int s = 0; s < 86400; s += 7) { rv3028_set_time(H, T0 - T0 % 86400 + s); rv3028_get_time(H, &t); if (t != T0 - T0 % 86400 + s) bad++; } is("every time of day", bad, 0); is("always right", C.violations, 0);
    for (int64_t x : {946684799LL, 0LL, -5LL, 4102444800LL, 99999999999LL}) { int w = C.time_writes; is("out of range: " + std::to_string(x), rv3028_set_time(H, x), ESP_ERR_INVALID_ARG); is("out of range: not written", C.time_writes, w); }
    // over the end of February
    for (int y : {2026, 2028, 2000}) { int64_t x = Chip::civil(y, 2, 28) + 86399; rv3028_set_time(H, x); pass(1000); rv3028_get_time(H, &t); is("day after 28 February " + std::to_string(y), t, x + 1); }
    // nonsense in the registers
    rv3028_set_time(H, T0); struct { int r, v; const char *n; } nonsense[] = {{0, 0x60, "second 60"}, {0, 0x5A, "second 5A"}, {1, 0x60, "minute 60"}, {1, 0xFF, "minute FF"}, {2, 0x24, "hour 24"}, {2, 0x1F, "hour 1F"}, {4, 0x00, "day 0"}, {4, 0x32, "day 32"}, {4, 0x2B, "day 2B"}, {5, 0x00, "month 0"}, {5, 0x13, "month 13"}, {5, 0x0C, "month 0C"}, {6, 0xA0, "year A0"}, {6, 0x9A, "year 9A"}};
    for (auto &x : nonsense) { C.override_time[x.r] = x.v; t = 77; is(std::string(x.n), rv3028_get_time(H, &t), ESP_ERR_INVALID_RESPONSE); is(std::string(x.n) + ": not changed", t, 77); C.override_time[x.r] = -1; }
    auto date = [&](int y, int m, int d) { C.override_time[6] = y; C.override_time[5] = m; C.override_time[4] = d; return rv3028_get_time(H, &t); };
    is("30 February", date(0x28, 2, 0x30), ESP_ERR_INVALID_RESPONSE); is("29 February 2026", date(0x26, 2, 0x29), ESP_ERR_INVALID_RESPONSE); is("29 February 2028", date(0x28, 2, 0x29), ESP_OK); is("31 April", date(0x26, 4, 0x31), ESP_ERR_INVALID_RESPONSE); is("31 December", date(0x26, 0x12, 0x31), ESP_OK); for (int &x : C.override_time) x = -1;
    { C.override_time[0] = 0x59; C.override_time[1] = 0x59; C.override_time[2] = 0x23; is("the last second of a day", rv3028_get_time(H, &t), ESP_OK); is("the last second", t % 86400, 86399); for (int &x : C.override_time) x = -1; }
    // 12 hour mode
    C.reg[0x10] = 0x02; is("12 hour mode: not understood", rv3028_get_time(H, &t), ESP_ERR_INVALID_RESPONSE); C.reg[0x10] = 0x86; rv3028_set_time(H, T0); is("12 hour mode: ended by setting the time", C.reg[0x10], 0x84); is("12 hour mode: then all right", rv3028_get_time(H, &t), ESP_OK); C.reg[0x10] = 0x80; { int k = C.n; rv3028_set_time(H, T0); is("24 hour mode: not written", C.n - k, 3); is("24 hour mode: left alone", C.reg[0x10], 0x80); }
    // the bus fails
    int worst = 0; for (int q = 0; q < 24; q++) { const int k = 1 + q % 12; C.delivered(0x14); C.once = q >= 12; pass(100); C.reg[0x10] = 2; C.n = 0; C.fail_at = k; esp_err_t e = rv3028_set_time(H, T0); bool hit = C.n >= k; C.fail_at = 0; if (hit != (e != ESP_OK)) worst++; if (e != ESP_OK && rv3028_get_time(H, &t) == ESP_OK && t / 100 != T0 / 100) worst++; rv3028_set_time(H, T0); C.n = 0; C.fail_at = k; t = 77; e = rv3028_get_time(H, &t); if ((C.n >= k) != (e != ESP_OK) || (e != ESP_OK && t != 77)) worst++; C.fail_at = 0; } is("the bus fails: noticed, and a half set time is not used", worst, 0); del();
}

static void power_cuts()
{
    time_t t;
    C.delivered(0x10); init(); rv3028_set_time(H, T0); C.cap_ms = 5 * 86400000L; del(); C.power_cut(86400000L); ck("a day without power: goes on", init() == ESP_OK && rv3028_get_time(H, &t) == ESP_OK && t == T0 + 86400, std::to_string(t - T0)); ck("a day without power: in the log", has("I rv3028: Has run on the backup supply")); is("a day without power: flag reset", C.reg[0x0E] & 0x20, 0); del(); init(); ck("only once", !has("backup supply")); del();
    C.power_cut(6 * 86400000L); init(); ck("too long: the time is lost, and that is known", rv3028_get_time(H, &t) == ESP_ERR_INVALID_STATE && g_backup); del();
    C.delivered(0x10); pass(100); init(); rv3028_set_time(H, T0); C.reg[0x37] = 0x10; C.cap_ms = 99999999; C.power_cut(1000); init(); is("not switched over: lost", rv3028_get_time(H, &t), ESP_ERR_INVALID_STATE); del();
}

static void system_clock()
{
    { SystemClock s; reset_sys(); g_log.clear(); s.begin(nullptr, false); ck("no chip", s.rtc() == SystemClock::Rtc::MISSING && s.source() == SystemClock::Source::NONE && !s.backup() && g_sets == 0 && has("W SystemClock")); struct timeval tv = {(long)T0, 0}; host_settimeofday(&tv, nullptr); s.on_ntp_sync(); ck("no chip: NTP", s.source() == SystemClock::Source::NTP); s.update(); ck("no chip: no crash", s.rtc() == SystemClock::Rtc::MISSING); }
    C.delivered(0x10); init();
    { SystemClock s; reset_sys(); s.begin(H, g_backup); ck("new chip", s.rtc() == SystemClock::Rtc::LOST && s.source() == SystemClock::Source::NONE && s.backup() && g_sets == 0); s.update(); is("nothing to pass on yet", C.time_writes, 0);
      struct timeval tv = {(long)T0, 300000}; host_settimeofday(&tv, nullptr); s.on_ntp_sync(); ck("NTP", s.source() == SystemClock::Source::NTP); is("NTP: not in that task", C.time_writes, 0); ck("NTP: not yet", s.rtc() == SystemClock::Rtc::LOST); s.update(); is("NTP: passed on", C.now(), T0); ck("NTP: known", s.rtc() == SystemClock::Rtc::OK && s.source() == SystemClock::Source::NTP); s.update(); s.update(); is("NTP: once", C.time_writes, 1);
      pass(3600000); tv = {(long)T0 + 4000, 500000}; host_settimeofday(&tv, nullptr); s.on_ntp_sync(); s.update(); is("NTP again, rounded", C.now(), T0 + 4001); pass(2499); s.on_ntp_sync(); s.update(); is("passed on later: the time then", C.now(), T0 + 4003); }
    // restart, without a network
    C.cap_ms = 99999999; { int64_t want = C.now() + 3600; del(); C.power_cut(3600000); init(); SystemClock s; reset_sys(); g_log.clear(); s.begin(H, g_backup); ck("after a power cut: the time is there", g_sets == 1 && std::abs(sys() - want - .5) < 1.5 && s.source() == SystemClock::Source::RTC && s.rtc() == SystemClock::Rtc::OK && has("I SystemClock"), std::to_string(sys() - want)); double f = sys(); ck("half a second: on average right", f - (long long)f > .49 && f - (long long)f < .51); int w = C.time_writes; s.update(); is("it is not written back", C.time_writes, w); s.on_ntp_sync(); ck("then NTP", s.source() == SystemClock::Source::NTP); }
    del(); C.power_cut(999999999); init(); { SystemClock s; reset_sys(); s.begin(H, g_backup); ck("supercap empty: waits for NTP", s.rtc() == SystemClock::Rtc::LOST && s.source() == SystemClock::Source::NONE && g_sets == 0); }
    rv3028_set_time(H, 1699999999); { SystemClock s; s.begin(H, true); ck("too early to be true", s.rtc() == SystemClock::Rtc::LOST && g_sets == 0 && s.source() == SystemClock::Source::NONE); }
    rv3028_set_time(H, 1700000000); { SystemClock s; s.begin(H, false); ck("early enough; no backup", s.rtc() == SystemClock::Rtc::OK && g_sets == 1 && !s.backup()); } reset_sys();
    C.override_time[5] = 0x13; { SystemClock s; s.begin(H, true); ck("nonsense in it", s.rtc() == SystemClock::Rtc::LOST && g_sets == 0); } C.override_time[5] = -1;
    C.present = false; { SystemClock s; s.begin(H, true); ck("does not answer", s.rtc() == SystemClock::Rtc::MISSING && g_sets == 0); } C.present = true;
    { SystemClock s; reset_sys(); g_log.clear(); s.begin(H, true); reset_sys(); int w = C.time_writes; s.on_ntp_sync(); s.update(); is("NTP without a time: not passed on", C.time_writes, w); struct timeval tv = {(long)T0, 0}; host_settimeofday(&tv, nullptr); g_log.clear(); C.present = false; s.on_ntp_sync(); for (int i = 0; i < 5; i++) s.update(); is("cannot be set: one line in the log", std::string::npos != g_log.find("W SystemClock") && g_log.find("W SystemClock") == g_log.rfind("W SystemClock"), 1); C.present = true; pass(7000); s.update(); is("cannot be set: later, with the time then", C.now(), T0 + 7); s.update(); is("cannot be set: then once", C.time_writes, w + 1); g_log.clear(); C.present = false; s.on_ntp_sync(); s.update(); ck("the next failure is in the log too", has("W SystemClock")); C.present = true; }
    del();
}

int main()
{
    setup(); times(); power_cuts(); system_clock();
    printf("%d passed, %d failed\n", n_pass, n_fail);
    return n_fail != 0;
}

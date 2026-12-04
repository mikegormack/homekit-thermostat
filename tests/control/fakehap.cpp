// The parts of the HomeKit SDK that HomeKit.cpp uses, behaving like the real ones (see esp_hap_char.c, esp_hap_ip_services.c)
#include <math.h>
#include "hap.h"
#include "hap_apple_chars.h"
#include "hap_apple_servs.h"
#include "mdns.h"
#include "esp_app_desc.h"
#include "esp_mac.h"
#include "esp_random.h"
#include <atomic>
#include <thread>
#include <chrono>
#include <cstdio>
#include <cstring>
std::vector<FServ *> g_servs; std::string g_hap_log; static hap_cfg_t g_cfg = {4096, 7, 8, UNIQUE_SSID};
std::atomic<bool> g_started{false}; std::atomic<int> g_paired{0}, g_reopen{0}, g_reset{0}, g_cfgnum{0}, g_updates_in_write{0}; static hap_event_handler_t g_handler; static int g_cfg_tries;
std::string g_code, g_id, g_host, g_acc; int g_fail = 0;
std::atomic<int> g_slow{0};
static FChar *C(hap_char_t *c) { return (FChar *)c; }
static FServ *S(hap_serv_t *s) { return (FServ *)s; }
int hap_get_config(hap_cfg_t *c) { *c = g_cfg; return 0; }
int hap_set_config(const hap_cfg_t *c) { g_cfg = *c; return 0; }
int hap_init(hap_transport_t) { if (getenv("HAPPAIRED")) g_paired = atoi(getenv("HAPPAIRED")); return getenv("HAPINITFAIL") ? -1 : 0; }
int hap_start(void) { if (getenv("HAPSTARTFAIL")) return -1; g_started = true; return 0; }
hap_acc_t *hap_acc_create(hap_acc_cfg_t *c) { g_acc = std::string(c->name) + "|" + c->serial_num + "|" + c->fw_rev + "|" + std::to_string(c->cid) + "|" + std::to_string(g_cfg.unique_param) + "|" + std::to_string(g_cfg.max_event_notif_chars); return (hap_acc_t *)1; }
int hap_acc_add_serv(hap_acc_t *, hap_serv_t *s) { g_servs.push_back(S(s)); return 0; }
void hap_add_accessory(hap_acc_t *) {}
static FChar *mk(const char *t, char f, float v, float lo, float hi) { auto c = new FChar; c->type = t; c->fmt = f; c->lim = true; c->lo = lo; c->hi = hi; if (f == 'f') c->val.f = v; else c->val.u = (uint32_t)v; return c; }
hap_serv_t *hap_serv_thermostat_create(uint8_t a, uint8_t b, float t, float g, uint8_t u) { auto s = new FServ; s->type = "4A"; s->chars = {mk("F", 'u', a, 0, 2), mk("33", 'u', b, 0, 3), mk("11", 'f', t, 0, 100), mk("35", 'f', g, 10, 38), mk("36", 'u', u, 0, 1)}; return (hap_serv_t *)s; }
hap_serv_t *hap_serv_switch_create(bool on) { auto s = new FServ; s->type = "49"; auto c = mk("25", 'b', on, 0, 1); c->lim = false; s->chars = {c}; return (hap_serv_t *)s; }
hap_serv_t *hap_serv_fan_v2_create(uint8_t a) { auto s = new FServ; s->type = "B7"; s->chars = {mk("B0", 'u', a, 0, 1)}; return (hap_serv_t *)s; }
hap_char_t *hap_char_target_fan_state_create(uint8_t v) { return (hap_char_t *)mk("BF", 'u', v, 0, 1); }
hap_char_t *hap_char_current_fan_state_create(uint8_t v) { return (hap_char_t *)mk("AF", 'u', v, 0, 2); }
hap_char_t *hap_char_current_relative_humidity_create(float v) { return (hap_char_t *)mk("10", 'f', v, 0, 100); }
hap_char_t *hap_char_name_create(char *n) { auto c = new FChar; c->type = std::string("23:") + n; c->fmt = 's'; return (hap_char_t *)c; }
int hap_serv_add_char(hap_serv_t *s, hap_char_t *c) { if (!s || !c) return -1; S(s)->chars.push_back(C(c)); return 0; }
hap_char_t *hap_serv_get_char_by_uuid(hap_serv_t *s, const char *u) { for (auto c : S(s)->chars) if (c->type == u) return (hap_char_t *)c; return nullptr; }
void hap_serv_set_priv(hap_serv_t *s, void *p) { S(s)->priv = p; }
void hap_serv_set_write_cb(hap_serv_t *s, hap_serv_write_t w) { S(s)->w = w; }
void hap_serv_set_read_cb(hap_serv_t *s, hap_serv_read_t r) { S(s)->r = r; }
void hap_serv_mark_primary(hap_serv_t *s) { S(s)->primary = true; }
void hap_char_add_valid_vals(hap_char_t *c, const uint8_t *v, size_t n) { C(c)->valid.assign(v, v + n); }
void hap_char_int_set_constraints(hap_char_t *c, int a, int b, int) { C(c)->lim = true; C(c)->lo = a; C(c)->hi = b; }
void hap_char_float_set_constraints(hap_char_t *c, float a, float b, float) { C(c)->lim = true; C(c)->lo = a; C(c)->hi = b; }
static bool in_range(FChar *c, const hap_val_t &v) { if (!c->lim) return true; float x = c->fmt == 'f' ? v.f : (float)v.u; return !(x > c->hi || x < c->lo); }
int hap_char_update_val(hap_char_t *hc, hap_val_t *v)
{
    if (!hc || !v) return -1;
    if (!in_range(C(hc), *v)) { C(hc)->rejected++; return -1; }
    if (g_slow == 1 && C(hc)->type == "F") { g_slow = 2; std::this_thread::sleep_for(std::chrono::milliseconds(80)); }  // in the middle of update()
    bool ch = C(hc)->fmt == 'f' ? C(hc)->val.f != v->f : C(hc)->fmt == 'b' ? C(hc)->val.b != v->b : C(hc)->val.u != v->u;
    C(hc)->val = *v; if (ch) { C(hc)->changes++; char t[64]; if (C(hc)->fmt == 'f') snprintf(t, 64, "%s=%g ", C(hc)->type.c_str(), v->f); else snprintf(t, 64, "%s=%u ", C(hc)->type.c_str(), C(hc)->fmt == 'b' ? v->b : v->u); if (g_hap_log.size() < 20000) g_hap_log += t; }
    return 0;
}
const hap_val_t *hap_char_get_val(hap_char_t *c) { return &C(c)->val; }
const char *hap_char_get_type_uuid(hap_char_t *c) { return C(c)->type.c_str(); }
void hap_set_setup_code(const char *c) { g_code = c; }
int hap_set_setup_id(const char *c) { g_id = c; return 0; }
void hap_register_event_handler(hap_event_handler_t h) { g_handler = h; }
int hap_get_paired_controller_count() { return g_paired; }
int hap_reset_pairings() { g_reset++; return getenv("HAPRESETFAIL") ? -1 : 0; }
void hap_pair_setup_re_enable(void) { g_reopen++; }
int hap_update_config_number() { if (g_cfg_tries++ < 3) return -1; g_cfgnum++; return 0; }
int mdns_hostname_set(const char *h) { g_host = h; return 0; }
const esp_app_desc_t *esp_app_get_description() { static esp_app_desc_t d; snprintf(d.version, 32, "%s", getenv("VER") ? getenv("VER") : "ad6772a"); return &d; }
int esp_read_mac(uint8_t *m, int) { const uint8_t x[] = {0x24, 0x6f, 0x28, 0xa1, 0xb2, 0xc3}; memcpy(m, x, 6); return 0; }
uint32_t esp_random() { static int k = 0; static const char *e = getenv("RANDOM"); if (e) { const char *p = e; for (int i = 0; i < k && p; i++) { p = strchr(p, ','); if (p) p++; } k++; if (p && *p) return strtoul(p, 0, 10); } static uint32_t s = 12345; s = s * 1664525 + 1013904223; return s; }
static const char *uuid(const std::string &n) { return n == "mode" ? "33" : n == "sp" ? "35" : n == "units" ? "36" : n == "away" ? "25" : n == "cur" ? "F" : n == "temp" ? "11" : n == "hum" ? "10" : n == "active" ? "B0" : n == "fanauto" ? "BF" : n == "fancur" ? "AF" : "?"; }
// "mode=1,sp=22.5": like a PUT: checks the range, then one call per service with all of them
std::string hap_put(const char *text)
{
    std::string out, t = text; std::vector<std::vector<hap_write_data_t>> per(g_servs.size()); std::vector<std::vector<hap_status_t>> st(g_servs.size());
    for (auto &x : st) x.reserve(16);
    while (!t.empty()) {
        size_t e = t.find(','); std::string one = t.substr(0, e); t = e == std::string::npos ? "" : t.substr(e + 1);
        size_t q = one.find('='); std::string n = one.substr(0, q), v = one.substr(q + 1); bool found = false;
        for (size_t k = 0; k < g_servs.size(); k++) for (auto c : g_servs[k]->chars) if (c->type == uuid(n)) {
            found = true; hap_val_t val = {}; if (c->fmt == 'f') val.f = strtof(v.c_str(), 0); else if (c->fmt == 'b') val.b = atoi(v.c_str()); else val.u = strtoul(v.c_str(), 0, 10);
            if (!in_range(c, val)) { out += n + ":range "; continue; }
            st[k].push_back((hap_status_t)-1); hap_write_data_t w = {}; w.hc = (hap_char_t *)c; w.val = val; w.status = &st[k].back(); per[k].push_back(w); out += n + ":" + std::to_string(k) + "." + std::to_string(st[k].size() - 1) + " ";
        }
        if (!found) out += n + ":absent ";
    }
    for (size_t k = 0; k < per.size(); k++) if (!per[k].empty()) { if (!g_servs[k]->w) { out += "nocb "; continue; } int r = g_servs[k]->w(per[k].data(), (int)per[k].size(), g_servs[k]->priv, nullptr); out += "ret=" + std::to_string(r); for (auto &s : st[k]) out += "," + std::to_string((int)s); out += " "; }
    return out;
}
std::string hap_get()
{
    std::string out = "{";
    for (auto s : g_servs) for (auto c : s->chars) {
        if (c->fmt == 's') continue; hap_status_t st = (hap_status_t)0; int r = s->r ? s->r((hap_char_t *)c, &st, s->priv, nullptr) : 0; char t[160];
        snprintf(t, sizeof t, "%s\"%s\":[%g,%d,%d,%d]", out.size() > 1 ? "," : "", c->type.c_str(), c->fmt == 'f' ? c->val.f : c->fmt == 'b' ? (float)c->val.b : (float)c->val.u, (int)st, r, c->rejected); out += t;
    }
    return out + "}";
}
std::string hap_info()
{
    std::string out = g_acc + "|" + g_host + "|" + g_code + "|" + g_id + "|" + std::to_string(g_cfgnum) + "|" + std::to_string(g_reopen) + "|" + std::to_string(g_reset) + "|";
    for (auto s : g_servs) { out += s->type + (s->primary ? "*" : "") + "("; for (auto c : s->chars) { char t[80]; snprintf(t, 80, "%s[%g..%g%s]", c->type.c_str(), c->lo, c->hi, ""); out += t; for (auto v : c->valid) out += "v" + std::to_string(v); out += " "; } out += ")"; }
    return out;
}
void hap_event(int e, int n) { g_paired = n; if (g_handler) g_handler((hap_event_t)e, nullptr); }

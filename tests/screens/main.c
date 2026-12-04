// Real LVGL + real ui.c / ui_menu.c / ui_wifi_prov.c / ui_Screen1.c / ui_helpers.c, with the application faked.
// Commands on stdin drive it; "shot <file>" writes the framebuffer as RGB. Every reply is one JSON line.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lvgl.h"
#include "ui.h"
#include "screens/ui_menu.h"
#include "ui_dim.h"
#include "screens/ui_wifi_prov.h"
#include "screens/ui_homescreen.h"
#include "iot_button.h"
#include "iot_knob.h"
#include "freertos/queue.h"
#include "qrcodegen.h"

#define W 471
#define H 466
static lv_color_t fb[W * H];
static lv_color_t dbuf[W * 20];
static int        in_lvgl;      // set only while lv_timer_handler runs: LVGL calls outside it are the old bug
int               n_start, n_retry, n_cancel, n_adjust, n_away, n_outside, n_resume, n_save, n_tz, n_flush;
static float      adjust_sum, man_sp; static int man_min, n_man, n_stop, n_mode, n_frost, n_fan, by_knob;
static ui_homescreen_status_t hs = {.sensor_ok = true, .temperature = 21.4f, .alt_ok = true, .alt_temperature = 24.6f, .humidity_ok = true, .humidity = 44, .setpoint = 21, .time_valid = true, .schedule = true, .frost = true, .wifi_rssi = -50};
static int   sens, n_sens, rd_ok[2] = {1, 1}; static float rd_t[2] = {20.4f, 24.6f};
static time_t     now_s = 1796042640;  // Mon 30 Nov 2026 12:44 UTC
time_t fake_time(time_t *t) { return now_s; }
static wifi_prov_status_t st;
static wifi_info_t        wi; static homekit_status_t hk = {.state = HOMEKIT_UNPAIRED}; static int n_open, n_remove; static uint8_t hkqr[qrcodegen_BUFFER_LEN_FOR_VERSION(3)];
static ui_menu_status_t   ms = {.setpoint = 7, .away = true, .frost = true, .fan_limit = 70, .fan_minutes = 30};
static ui_menu_info_t     in = {"1.0.4-12-g31b14d5", "Nov 29 2026 22:41", "power on", 98765, 8100000};
static ui_menu_window_t   win[2][2] = {{{true, 6, 30, 8, 30, 20.5f}, {true, 22, 0, 1, 0, 18}}, {{true, 8, 0, 23, 0, 21}, {false, 0, 0, 0, 0, 20}}};
static const char *tzn[] = {"UTC", "London", "Paris", "Moscow", "Dubai", "India", "Bangkok", "Singapore", "Tokyo", "Sydney", "Auckland", "US Eastern", "US Central", "US Mountain", "US Pacific", "US Hawaii"};
static int        tz, save_mode = 1, pend_kind, pend_d, pend_i, pend_tz;
static ui_menu_window_t pend_w;
static uint8_t    qr[qrcodegen_BUFFER_LEN_FOR_VERSION(4)];
extern uint8_t    HF_ui_screen_id;

// unused demo screens

// queue
struct q { int n, sz, head, cnt; char *d; };
QueueHandle_t xQueueCreate(int n, int sz) { struct q *q = calloc(1, sizeof *q); q->n = n; q->sz = sz; q->d = malloc(n * sz); return q; }
int xQueueSend(QueueHandle_t h, const void *p, int t) { struct q *q = h; if (q->cnt == q->n) return 0; memcpy(q->d + (q->head + q->cnt) % q->n * q->sz, p, q->sz); q->cnt++; return 1; }
int xQueueReceive(QueueHandle_t h, void *p, int t) { struct q *q = h; if (!q->cnt) return 0; memcpy(p, q->d + q->head * q->sz, q->sz); q->head = (q->head + 1) % q->n; q->cnt--; return 1; }
void *heap_caps_malloc(size_t n, unsigned c) { return malloc(n); }

static int bright = -1, n_bright; static lv_indev_data_t touch; static char trace[400];
static void f_bright(int p) { if (!in_lvgl && bright != -1) n_outside++; bright = p; n_bright++; if (strlen(trace) < 380) sprintf(trace + strlen(trace), "%s%d", trace[0] ? "," : "", p); }
static void f_touch(lv_indev_drv_t *d, lv_indev_data_t *o) { *o = touch; }
static void outside(void) { if (!in_lvgl) n_outside++; }
static void f_start(void) { outside(); n_start++; memset(&st, 0, sizeof st); st.state = PROV_STARTING; }
static void f_retry(void) { outside(); n_retry++; st.state = PROV_STARTING; }
static void f_cancel(void) { outside(); n_cancel++; st.state = PROV_IDLE; }
static void f_status(wifi_prov_status_t *o) { outside(); *o = st; }
void __real_ui_homescreen_input(void);
void __wrap_ui_homescreen_input(void) { outside(); if (by_knob) n_adjust++; else n_away++; __real_ui_homescreen_input(); }
static void m_start(float sp, int min) { outside(); n_man++; man_sp = sp; man_min = min; }
static void m_mode(int m) { extern int pend_kind_, pend_; outside(); if (m < 0 || m > 2) abort(); n_mode++; pend_kind_ = 4; pend_ = m; void mset(void); mset(); }
static void m_frost(bool on) { extern int pend_kind_, pend_; outside(); n_frost++; pend_kind_ = 5; pend_ = on; void mset(void); mset(); }

static void m_fan(int m) { extern int pend_kind_, pend_; outside(); if (m < 0 || m > 2) abort(); n_fan++; pend_kind_ = 6; pend_ = m; void mset(void); mset(); }
static void m_status(ui_menu_status_t *o) { outside(); *o = ms; }
static void m_stop(void) { outside(); n_stop++; ms.override_active = false; }
static void m_getw(int d, int i, ui_menu_window_t *o) { outside(); if (d < 0 || d > 1 || i < 0 || i > 1) abort(); *o = win[d][i]; }
static void apply(void) { if (pend_kind == 1) win[pend_d][pend_i] = pend_w; if (pend_kind == 2) tz = pend_tz; if (pend_kind == 3) sens = pend_tz; if (pend_kind == 4) { ms.mode = pend_tz; ms.override_active = false; } if (pend_kind == 5) ms.frost = pend_tz; if (pend_kind == 6) ms.fan_mode = pend_tz; pend_kind = 0; }
int pend_kind_, pend_; void mset(void) { pend_kind = pend_kind_; pend_tz = pend_; if (save_mode) apply(); }
static void m_savew(int d, int i, const ui_menu_window_t *w) { outside(); n_save++; pend_kind = 1; pend_d = d; pend_i = i; pend_w = *w; if (save_mode) apply(); }
static int m_tzn(void) { outside(); return 16; }
static const char *m_tzname(int i) { outside(); if (i < 0 || i > 15) abort(); return tzn[i]; }
static int m_tzget(void) { outside(); return tz; }
static void m_tzset(int i) { outside(); n_tz++; pend_kind = 2; pend_tz = i; if (save_mode) apply(); }
static int m_senget(void) { outside(); return sens; }
static void m_senset(int i) { outside(); if (i < 0 || i > 1) abort(); n_sens++; pend_kind = 3; pend_tz = i; if (save_mode) apply(); }
static bool m_read(int i, float *t) { outside(); if (i < 0 || i > 1) abort(); *t = rd_t[i]; return rd_ok[i]; }
static ui_menu_save_t m_save(void) { outside(); return (ui_menu_save_t)save_mode; }
static void m_wifi(wifi_info_t *o) { outside(); *o = wi; }
static void m_hk(homekit_status_t *o) { outside(); *o = hk; }
static void m_open(void) { outside(); n_open++; }
static void m_remove(void) { outside(); n_remove++; hk.state = HOMEKIT_REMOVING; }
static void hk_code(const char *c) { char p[32]; uint8_t t[sizeof hkqr]; strcpy(hk.code, c); sprintf(p, "X-HM://008%.3s%.2s%sAB", c, c + 4, "QX7Z12345" + 4); while (strlen(p) < 20) strcat(p, "7"); p[20] = 0; hk.qr = qrcodegen_encodeText(p, t, hkqr, qrcodegen_Ecc_QUARTILE, 2, 3, qrcodegen_Mask_AUTO, 1) ? hkqr : NULL; }
static void m_info(ui_menu_info_t *o) { outside(); *o = in; }

static void flush(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *p)
{
    n_flush++;
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++) fb[y * W + x] = *p++;
    lv_disp_flush_ready(d);
}
static void run(int ms)
{
    in_lvgl = 1;
    for (int t = 0; t < ms; t += 5) { lv_tick_inc(5); lv_timer_handler(); }
    in_lvgl = 0;
}
static int shot_ms = 200;
static void shot(const char *fn)
{
    run(shot_ms);
    FILE *f = fopen(fn, "wb");
    for (int i = 0; i < W * H; i++) { lv_color32_t c; c.full = lv_color_to32(fb[i]); fputc(c.ch.red, f); fputc(c.ch.green, f); fputc(c.ch.blue, f); }
    fclose(f);
}
static void jstr(const char *s) { putchar('"'); for (; *s; s++) if (*s == '"' || *s == '\\') printf("\\%c", *s); else if ((unsigned char)*s < 32) printf("\\u%04x", *s); else putchar(*s); putchar('"'); }
static void reply(void)
{
    printf("{\"screen\":%d,\"start\":%d,\"retry\":%d,\"cancel\":%d,\"adjust\":%d,\"sum\":%.1f,\"away\":%d,\"outside\":%d,\"open\":%d,\"remove\":%d,\"stop\":%d,\"man\":%d,\"msp\":%.2f,\"mmin\":%d,\"nmode\":%d,\"nfrost\":%d,\"nfan\":%d,\"fanm\":%d,\"mode\":%d,\"frost\":%d,\"save\":%d,\"tzset\":%d,\"tz\":%d,\"sens\":%d,\"nsens\":%d,\"flush\":%d,\"win\":[", HF_ui_screen_id, n_start, n_retry,
           n_cancel, n_adjust, adjust_sum, n_away, n_outside, n_open, n_remove, n_stop, n_man, man_sp, man_min, n_mode, n_frost, n_fan, ms.fan_mode, ms.mode, ms.frost, n_save, n_tz, tz, sens, n_sens, n_flush);
    for (int i = 0; i < 4; i++) { ui_menu_window_t *w = &win[i / 2][i % 2]; printf("%s[%s,%d,%d,%d,%d,%.2f]", i ? "," : "", w->enabled ? "true" : "false", w->start_h, w->start_min, w->end_h, w->end_min, w->setpoint); }
    // visible labels of the screen that is showing, in creation order, with position and font height
    printf("],\"bright\":%d,\"nbright\":%d,\"trace\":[%s],\"labels\":[", bright, n_bright, trace); trace[0] = 0;
    lv_obj_t *s = lv_scr_act(); int first = 1;
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(s); i++) {
        lv_obj_t *l = lv_obj_get_child(s, i);
        if (!lv_obj_check_type(l, &lv_label_class) || lv_obj_has_flag(l, LV_OBJ_FLAG_HIDDEN)) continue;
        printf("%s[", first ? "" : ","); first = 0; jstr(lv_label_get_text(l));
        lv_color32_t c; c.full = lv_color_to32(lv_obj_get_style_text_color(l, 0));
        lv_point_t ts; lv_txt_get_size(&ts, lv_label_get_text(l), lv_obj_get_style_text_font(l, 0), 0, 0, lv_obj_get_width(l), lv_label_get_recolor(l) ? LV_TEXT_FLAG_RECOLOR : 0);
        printf(",%d,%d,%d,\"%02x%02x%02x\",%d,%d,%d]", lv_obj_get_y(l), lv_obj_get_height(l), lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)), c.ch.red, c.ch.green, c.ch.blue, lv_obj_get_x(l), lv_obj_get_width(l), ts.x);
    }
    printf("]}\n"); fflush(stdout);
}
int main(void)
{
    static lv_disp_draw_buf_t db; static lv_disp_drv_t dd;
    lv_init();
    lv_disp_draw_buf_init(&db, dbuf, NULL, W * 20);
    lv_disp_drv_init(&dd); dd.hor_res = W; dd.ver_res = H; dd.draw_buf = &db; dd.flush_cb = flush;
    lv_disp_drv_register(&dd);
    static const ui_wifi_callbacks_t w = {f_start, f_retry, f_cancel, f_status};
    static const ui_menu_callbacks_t mc = {m_status, m_start, m_stop, m_mode, m_frost, m_getw, m_savew, m_tzn, m_tzname, m_tzget, m_tzset, m_senget, m_senset, m_read, m_save, m_wifi, m_hk, m_open, m_remove, m_info, m_fan};
    hk_code("518-27-934");
    LVGL_button_event((void *)BUTTON_PRESS_UP);  // before ui_init: must not crash
    ui_homescreen_update(&hs);
    static lv_indev_drv_t id; lv_indev_drv_init(&id); id.type = LV_INDEV_TYPE_POINTER; id.read_cb = f_touch; lv_indev_drv_register(&id);
    if (getenv("NOCBS") == NULL) ui_dim_register_callback(f_bright);
    ui_init(); if (getenv("NOWAIT") == NULL) run(100);
    char line[256], a[32], b[200];
    if (getenv("NOCBS") == NULL) { ui_wifi_register_callbacks(&w); ui_menu_register_callbacks(&mc); }
    while (fgets(line, sizeof line, stdin)) {
        a[0] = b[0] = 0; sscanf(line, "%31s %199[^\r\n]", a, b);
        by_knob = !strcmp(a, "knob") || !strcmp(a, "turn") || (by_knob && !strcmp(a, "run"));
        if (!strcmp(a, "run")) run(atoi(b));
        else if (!strcmp(a, "shot")) shot(b);
        else if (!strcmp(a, "shotms")) shot_ms = atoi(b);
        else if (!strcmp(a, "conn")) { wi.connected = atoi(b); if (!wi.connected) wi.rssi = 0; }
        else if (!strcmp(a, "wssid")) { memset(wi.ssid, 0, sizeof wi.ssid); strncpy(wi.ssid, b, 32); }
        else if (!strcmp(a, "wip")) { memset(wi.ip, 0, sizeof wi.ip); strncpy(wi.ip, b, 15); }
        else if (!strcmp(a, "rssi")) wi.rssi = atoi(b);
        else if (!strcmp(a, "wfail")) sscanf(b, "%d %hhu", (int *)&wi.failure, &wi.reason);
        else if (!strcmp(a, "over")) { float sp; int on, rem; sscanf(b, "%d %f %d", &on, &sp, &rem); ms.override_active = on; ms.setpoint = sp; ms.override_remaining_s = rem; }
        else if (!strcmp(a, "hk")) hk.state = atoi(b);
        else if (!strcmp(a, "hkcode")) hk_code(b);
        else if (!strcmp(a, "hknoqr")) hk.qr = NULL;
        else if (!strcmp(a, "mode")) ms.mode = atoi(b);
        else if (!strcmp(a, "frost")) ms.frost = atoi(b);
        else if (!strcmp(a, "fan")) { int m, on; unsigned rem; sscanf(b, "%d %d %u %d %d", &m, &on, &rem, &ms.fan_limit, &ms.fan_minutes); ms.fan_mode = m; ms.fan_running = on; ms.fan_remaining_s = rem; }
        else if (!strcmp(a, "base")) { int aw; sscanf(b, "%f %d", &ms.setpoint, &aw); ms.away = aw; }
        else if (!strcmp(a, "win")) { int d, i, en; ui_menu_window_t *x; sscanf(b, "%d %d", &d, &i); x = &win[d][i]; sscanf(b, "%d %d %d %hhu %hhu %hhu %hhu %f", &d, &i, &en, &x->start_h, &x->start_min, &x->end_h, &x->end_min, &x->setpoint); x->enabled = en; }
        else if (!strcmp(a, "savemode")) { save_mode = atoi(b); if (save_mode == 1) apply(); if (save_mode == 2) pend_kind = 0; }
        else if (!strcmp(a, "homerssi")) { hs.wifi_rssi = atoi(b); ui_homescreen_update(&hs); run(50); }
        else if (!strcmp(a, "now")) now_s = atoll(b);
        else if (!strcmp(a, "read")) { int i, ok; float t; sscanf(b, "%d %d %f", &i, &ok, &t); rd_ok[i] = ok; rd_t[i] = t; }
        else if (!strcmp(a, "hs")) {  // sensor temp humidity setpoint heating away override remaining time_valid rssi floor alt_ok alt humidity_ok
            int s, h, w, o, v, fl = 0, ao = 1, ho = 1, sc = 1, of = 0, fr = 1, fn = 0; unsigned rem; hs.alt_temperature = 24.6f;
            sscanf(b, "%d %f %f %f %d %d %d %u %d %d %d %d %f %d %d %d %d %d", &s, &hs.temperature, &hs.humidity, &hs.setpoint, &h, &w, &o, &rem, &v, &hs.wifi_rssi, &fl, &ao, &hs.alt_temperature, &ho, &sc, &of, &fr, &fn); hs.schedule = sc; hs.off = of; hs.frost = fr; hs.fan = fn;
            hs.primary_floor = fl; hs.alt_ok = ao; hs.humidity_ok = ho; hs.sensor_ok = s; hs.heating = h; hs.away = w; hs.override_active = o; hs.override_remaining_s = rem; hs.time_valid = v;
            ui_homescreen_update(&hs); run(60);
        }
        else if (!strcmp(a, "state")) st.state = atoi(b);
        else if (!strcmp(a, "ssid")) strncpy(st.ssid, b, 32);
        else if (!strcmp(a, "ip")) strncpy(st.ip, b, 15);
        else if (!strcmp(a, "reason")) st.reason = atoi(b);
        else if (!strcmp(a, "noqr")) st.qr = NULL;
        else if (!strcmp(a, "id")) {
            uint8_t t[sizeof qr]; char p[160];
            sscanf(b, "%15s %11s", st.name, st.code);
            snprintf(p, sizeof p, "{\"ver\":\"v1\",\"name\":\"%s\",\"pop\":\"%s\",\"transport\":\"ble\"}", st.name, st.code);
            st.qr = qrcodegen_encodeText(p, t, qr, qrcodegen_Ecc_LOW, 1, 4, qrcodegen_Mask_AUTO, 1) ? qr : NULL;
        }
        else if (!strcmp(a, "knob")) { LVGL_knob_event((void *)(uintptr_t)(atoi(b) > 0 ? KNOB_LEFT : KNOB_RIGHT)); }
        else if (!strcmp(a, "turn")) { int k = atoi(b); for (; k; k += k > 0 ? -1 : 1) { LVGL_knob_event((void *)(uintptr_t)(k > 0 ? KNOB_LEFT : KNOB_RIGHT)); run(25); } }
        else if (!strcmp(a, "ver")) strncpy(in.version, b, 32);
        else if (!strcmp(a, "touch")) { touch.state = atoi(b); touch.point.x = 100; touch.point.y = 300; run(60); }
        else if (!strcmp(a, "down")) { LVGL_button_event((void *)BUTTON_PRESS_DOWN); run(60); }
        else if (!strcmp(a, "up")) { LVGL_button_event((void *)BUTTON_PRESS_UP); run(60); }
        else if (!strcmp(a, "longpress")) { LVGL_button_event((void *)BUTTON_LONG_PRESS_HOLD); run(60); }
        else if (!strcmp(a, "click")) { LVGL_button_event((void *)BUTTON_PRESS_DOWN); LVGL_button_event((void *)BUTTON_PRESS_UP); run(60); }
        else if (!strcmp(a, "hold")) {  // press, then HOLD events with LVGL stalled: the queue must not overflow
            LVGL_button_event((void *)BUTTON_PRESS_DOWN);
            LVGL_button_event((void *)BUTTON_LONG_PRESS_START);
            for (int i = 0; i < 200; i++) LVGL_button_event((void *)BUTTON_LONG_PRESS_HOLD);
            LVGL_button_event((void *)BUTTON_LONG_PRESS_UP);
            LVGL_button_event((void *)BUTTON_PRESS_UP); run(60);
        }
        reply();
    }
    return 0;
}

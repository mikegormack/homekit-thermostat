#include "../ui.h"
#include "ui_wifi_prov.h"
#include <qrcodegen.h>
#include <esp_heap_caps.h>
#include <stdio.h>

/*
 * Everything in this file runs in the LVGL task (button events are queued to it, see ui.c), so no
 * extra locking is needed. The Wi-Fi handler does the slow work in its own task; this screen polls
 * its status. The layout keeps clear of the corners so it also fits a round 466 px panel.
 */

#define QR_CANVAS_PX    264
#define QR_QUIET        4       // white border in modules; scanners need at least this much
#define POLL_MS         200
#define SUCCESS_SHOW_MS 8000    // time to read the address before going back to the home screen
#define SLOW_MS         45000   // connecting for this long: say so
#define ABANDONED_MS    600000  // nothing has happened for this long: cancel, the thermostat is offline meanwhile

lv_obj_t *ui_wifi_prov = NULL;

static lv_obj_t   *s_title  = NULL;
static lv_obj_t   *s_canvas = NULL;
static lv_obj_t   *s_ident  = NULL;  // device name and code, for setup without the QR code
static lv_obj_t   *s_head   = NULL;
static lv_obj_t   *s_detail = NULL;
static lv_obj_t   *s_hint   = NULL;  // what the button does
static lv_color_t *s_cbuf   = NULL;
static lv_timer_t *s_poll   = NULL;

static wifi_prov_state_t s_shown;
static uint32_t          s_shown_since;
static bool              s_slow_shown;

static ui_wifi_callbacks_t s_cbs = {0};

void ui_wifi_register_callbacks(const ui_wifi_callbacks_t *cbs)
{
    s_cbs = *cbs;
}

static wifi_prov_status_t get_status(void)
{
    wifi_prov_status_t st = {0};
    if (s_cbs.get_status) s_cbs.get_status(&st);
    return st;
}

static void draw_qr(const uint8_t *qrcode)
{
    int size   = qrcodegen_getSize(qrcode);
    int scale  = QR_CANVAS_PX / (size + 2 * QR_QUIET);
    int origin = (QR_CANVAS_PX - size * scale) / 2;

    // Written straight into the canvas buffer: much quicker than one draw call per module
    for (int y = 0; y < QR_CANVAS_PX; y++) {
        for (int x = 0; x < QR_CANVAS_PX; x++) {
            int  mx   = x - origin, my = y - origin;
            bool dark = mx >= 0 && my >= 0 && mx < size * scale && my < size * scale &&
                        qrcodegen_getModule(qrcode, mx / scale, my / scale);
            s_cbuf[y * QR_CANVAS_PX + x] = dark ? lv_color_black() : lv_color_white();
        }
    }
    lv_obj_invalidate(s_canvas);
}

static lv_obj_t *add_label(const lv_font_t *font, uint32_t color, lv_coord_t width, lv_align_t align, lv_coord_t y)
{
    lv_obj_t *l = lv_label_create(ui_wifi_prov);
    lv_obj_set_width(l, width);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, align, 0, y);
    lv_label_set_text(l, "");
    return l;
}

void ui_wifi_prov_screen_init(void)
{
    if (!s_cbuf) {
        size_t buf_bytes = QR_CANVAS_PX * QR_CANVAS_PX * sizeof(lv_color_t);
        s_cbuf = heap_caps_malloc(buf_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_cbuf)
            s_cbuf = malloc(buf_bytes);
    }

    ui_wifi_prov = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(ui_wifi_prov, lv_color_black(), 0);
    lv_obj_clear_flag(ui_wifi_prov, LV_OBJ_FLAG_SCROLLABLE);

    s_title = add_label(&lv_font_montserrat_22, 0xFFFFFF, 240, LV_ALIGN_TOP_MID, 34);
    lv_label_set_text(s_title, "WiFi Setup");

    if (s_cbuf) {
        s_canvas = lv_canvas_create(ui_wifi_prov);
        lv_canvas_set_buffer(s_canvas, s_cbuf, QR_CANVAS_PX, QR_CANVAS_PX, LV_IMG_CF_TRUE_COLOR);
        lv_obj_align(s_canvas, LV_ALIGN_CENTER, 0, -32);
        lv_obj_add_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
    }

    s_ident  = add_label(&lv_font_montserrat_22, 0xFFFFFF, 390, LV_ALIGN_TOP_MID, 338);
    s_head   = add_label(&lv_font_montserrat_32, 0xFFFFFF, 400, LV_ALIGN_CENTER, -60);
    s_detail = add_label(&lv_font_montserrat_22, 0xAAAAAA, 390, LV_ALIGN_TOP_MID, 205);
    s_hint   = add_label(&lv_font_montserrat_22, 0xAAAAAA, 330, LV_ALIGN_TOP_MID, 368);
}

static void show(const wifi_prov_status_t *st)
{
    char        ssid[33];
    char        ident[64]   = "";
    char        detail[128] = "";
    const char *head        = "";
    const char *hint        = "";
    uint32_t    color       = 0xFFFFFF;
    bool        qr          = false;

    ui_copy_ascii(ssid, sizeof(ssid), st->ssid);

    switch (st->state) {
        case PROV_STARTING:
            head = "Starting";
            break;
        case PROV_READY:
            qr = st->qr && s_cbuf;
            if (!qr) {
                head = "Ready";
                snprintf(detail, sizeof(detail), "The QR code could not be shown");
            }
            snprintf(ident, sizeof(ident), "%s   Code: %s", st->name, st->code);
            hint = "App: ESP BLE Provisioning\nPress button to cancel";
            break;
        case PROV_CONNECTING:
            head = "Connecting";
            snprintf(detail, sizeof(detail), "%s", ssid);
            hint = "Press button to cancel";
            break;
        case PROV_FAILED_AUTH:
            head  = "Wrong password";
            color = 0xFF5500;
            snprintf(detail, sizeof(detail), "%s", ssid);
            hint = "Press button to try again\nHold to go back";
            break;
        case PROV_FAILED_NOT_FOUND:
            head  = "Network not found";
            color = 0xFF5500;
            snprintf(detail, sizeof(detail), "%s\n\nOnly 2.4 GHz networks work", ssid);
            hint = "Press button to try again\nHold to go back";
            break;
        case PROV_FAILED_OTHER:
            head  = "Not connected";
            color = 0xFF5500;
            snprintf(detail, sizeof(detail), "%s\n\nCheck the password (reason %u)", ssid, st->reason);
            hint = "Press button to try again\nHold to go back";
            break;
        case PROV_SUCCESS:
            head  = "Connected";
            color = 0x00CC00;
            snprintf(detail, sizeof(detail), "%s\n\nhttp://%s:8080", ssid, st->ip);
            hint = "Press button to continue";
            break;
        case PROV_START_FAILED:
            head  = "Setup failed";
            color = 0xFF5500;
            snprintf(detail, sizeof(detail), "WiFi setup could not be started");
            hint = "Press button to go back";
            break;
        case PROV_IDLE:
            break;
    }

    if (qr) draw_qr(st->qr);
    if (s_canvas) {
        if (qr) lv_obj_clear_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
        else    lv_obj_add_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_style_text_color(s_head, lv_color_hex(color), 0);
    lv_label_set_text(s_head, head);
    lv_label_set_text(s_detail, detail);
    lv_label_set_text(s_ident, ident);
    lv_label_set_text(s_hint, hint);

    s_shown       = st->state;
    s_shown_since = lv_tick_get();
    s_slow_shown  = false;
}

static void leave(void)
{
    if (s_poll) lv_timer_pause(s_poll);
    ui_go_home();
}

static void cancel_to_menu(void)
{
    if (s_cbs.cancel) s_cbs.cancel();
    if (s_poll) lv_timer_pause(s_poll);
    ui_go_menu(false);
}

static void poll_cb(lv_timer_t *timer)
{
    (void)timer;
    wifi_prov_status_t st = get_status();

    if (st.state == PROV_IDLE) {  // the session ended by itself
        leave();
        return;
    }
    if (st.state != s_shown)
        show(&st);

    uint32_t shown_ms = lv_tick_elaps(s_shown_since);
    if (s_shown == PROV_SUCCESS && shown_ms >= SUCCESS_SHOW_MS) {
        leave();
    } else if (s_shown != PROV_STARTING && s_shown != PROV_SUCCESS && shown_ms >= ABANDONED_MS) {
        if (s_cbs.cancel) s_cbs.cancel();
        leave();
    } else if (s_shown == PROV_CONNECTING && shown_ms >= SLOW_MS && !s_slow_shown) {
        s_slow_shown = true;
        lv_label_set_text(s_hint, "This is taking a while\nPress button to cancel");
    }
}

void ui_wifi_prov_enter(void)
{
    if (s_cbs.start) s_cbs.start();

    wifi_prov_status_t st = get_status();
    show(&st);

    if (!s_poll) s_poll = lv_timer_create(poll_cb, POLL_MS, NULL);
    lv_timer_resume(s_poll);
}

void ui_wifi_prov_button(void)
{
    wifi_prov_status_t st = get_status();

    switch (st.state) {
        case PROV_STARTING:  // takes a moment and cannot be interrupted
            return;
        case PROV_FAILED_AUTH:
        case PROV_FAILED_NOT_FOUND:
        case PROV_FAILED_OTHER:
            if (s_cbs.retry) s_cbs.retry();
            return;
        case PROV_READY:
        case PROV_CONNECTING:
        case PROV_START_FAILED:
            cancel_to_menu();
            return;
        case PROV_SUCCESS:
        case PROV_IDLE:
            break;
    }
    leave();
}

void ui_wifi_prov_hold(void)
{
    wifi_prov_status_t st = get_status();

    if (st.state == PROV_STARTING)
        return;
    if (st.state == PROV_SUCCESS || st.state == PROV_IDLE)
        leave();
    else
        cancel_to_menu();
}

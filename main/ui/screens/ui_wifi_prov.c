#include "../ui.h"
#include "ui_wifi_prov.h"
#include <qrcodegen.h>
#include <esp_heap_caps.h>

#define QR_MODULE_PX   8
#define QR_MAX_MODULES 33   // worst-case for qrcodegen version 4
#define QR_CANVAS_PX   (QR_MAX_MODULES * QR_MODULE_PX)  // 264

lv_obj_t *ui_wifi_prov = NULL;

static lv_obj_t   *s_title  = NULL;
static lv_obj_t   *s_canvas = NULL;
static lv_obj_t   *s_label  = NULL;
static lv_color_t *s_cbuf   = NULL;

static ui_wifi_callbacks_t s_cbs = {0};

void ui_wifi_register_callbacks(const ui_wifi_callbacks_t *cbs)
{
    s_cbs = *cbs;
}

bool ui_wifi_is_connected(void)
{
    return s_cbs.is_connected ? s_cbs.is_connected() : false;
}

static void draw_qr(const uint8_t *qrcode)
{
    int size  = qrcodegen_getSize(qrcode);
    int scale = QR_CANVAS_PX / size;
    if (scale < 1) scale = 1;

    lv_canvas_fill_bg(s_canvas, lv_color_white(), LV_OPA_COVER);

    lv_draw_rect_dsc_t rect_dsc;
    lv_draw_rect_dsc_init(&rect_dsc);
    rect_dsc.bg_color     = lv_color_black();
    rect_dsc.bg_opa       = LV_OPA_COVER;
    rect_dsc.radius       = 0;
    rect_dsc.border_width = 0;

    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            if (qrcodegen_getModule(qrcode, x, y)) {
                lv_canvas_draw_rect(s_canvas,
                                    x * scale, y * scale,
                                    scale, scale,
                                    &rect_dsc);
            }
        }
    }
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

    s_title = lv_label_create(ui_wifi_prov);
    lv_obj_set_style_text_color(s_title, lv_color_white(), 0);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, 10);
    lv_label_set_text(s_title, "WiFi Setup");

    s_canvas = lv_canvas_create(ui_wifi_prov);
    lv_canvas_set_buffer(s_canvas, s_cbuf, QR_CANVAS_PX, QR_CANVAS_PX, LV_IMG_CF_TRUE_COLOR);
    lv_canvas_fill_bg(s_canvas, lv_color_white(), LV_OPA_COVER);
    lv_obj_align(s_canvas, LV_ALIGN_CENTER, 0, -15);

    s_label = lv_label_create(ui_wifi_prov);
    lv_obj_set_width(s_label, 420);
    lv_label_set_long_mode(s_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(s_label, lv_color_white(), 0);
    lv_obj_set_style_text_align(s_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_label, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_label_set_text(s_label, "Press button to go back");
}

void ui_wifi_prov_enter(void)
{
    uint8_t *qr_buf = NULL;

    lv_label_set_text(s_label, "Starting BLE provisioning...");

    if (s_cbs.start_provisioning && s_cbs.start_provisioning(&qr_buf) && qr_buf) {
        draw_qr(qr_buf);
        lv_label_set_text(s_label, "Scan with ESP BLE Prov app\nPress button to cancel");
    } else {
        lv_canvas_fill_bg(s_canvas, lv_color_white(), LV_OPA_COVER);
        lv_label_set_text(s_label, "Failed to start provisioning\nPress button to go back");
    }
}

void ui_wifi_prov_exit(void)
{
    if (s_cbs.stop_provisioning)
        s_cbs.stop_provisioning();
    lv_canvas_fill_bg(s_canvas, lv_color_white(), LV_OPA_COVER);
    lv_label_set_text(s_label, "Press button to go back");
}

#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include "lvgl.h"

/* Made by tools/make_home_fonts.py */
extern const lv_font_t ui_font_digits;        /* 0-9 - */
extern const lv_font_t ui_font_small_digits;  /* 0-9 . C ° */
extern const lv_font_t ui_font_icons;         /* the large symbols below */
extern const lv_font_t ui_font_sensors;       /* the two sensor symbols, the snowflake and the fan */
extern const lv_font_t ui_font_menu;          /* the symbols of the settings menu: the selected one */
extern const lv_font_t ui_font_menu_small;    /* and the others */

/* The flame and the drop have two layers, drawn on top of each other */
#define UI_ICON_FLAME_OUTER "\xEE\x80\x80"
#define UI_ICON_FLAME_INNER "\xEE\x80\x81"
#define UI_ICON_DROP        "\xEE\x80\x82"
#define UI_ICON_DROP_SHINE  "\xEE\x80\x83"
#define UI_ICON_HOME        "\xEE\x80\x84"
#define UI_ICON_AWAY        "\xEE\x80\x85"
#define UI_ICON_SCHEDULE    "\xEE\x80\x86"
#define UI_ICON_OVERRIDE    "\xEE\x80\x87"

#define UI_ICON_AMBIENT     "\xEE\x80\x88"
#define UI_ICON_FLOOR       "\xEE\x80\x89"

#define UI_ICON_FROST       "\xEE\x80\x8B"
#define UI_ICON_FAN         "\xEE\x80\x8C"
#define UI_ICON_OFF         "\xEE\x80\x8A"  /* one of the large symbols */

#define UI_ICON_MENU_MANUAL     "\xEE\x80\x90"
#define UI_ICON_MENU_MODE       "\xEE\x80\x91"
#define UI_ICON_MENU_SCHEDULE   "\xEE\x80\x92"
#define UI_ICON_MENU_TIMEZONE   "\xEE\x80\x93"
#define UI_ICON_MENU_SENSOR     "\xEE\x80\x94"
#define UI_ICON_MENU_FROST      "\xEE\x80\x95"
#define UI_ICON_MENU_HOMEKIT    "\xEE\x80\x96"
#define UI_ICON_MENU_WIFI       "\xEE\x80\x97"
#define UI_ICON_MENU_WIFI_SETUP "\xEE\x80\x98"
#define UI_ICON_MENU_FAN        "\xEE\x80\x9A"
#define UI_ICON_MENU_INFO       "\xEE\x80\x99"

#ifdef __cplusplus
}
#endif

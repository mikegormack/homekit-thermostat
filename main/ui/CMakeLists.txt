SET(SOURCES screens/ui_Screen1.c
    screens/ui_wifi_prov.c
    screens/ui_menu.c
    screens/ui_home_fonts.c
    ui.c
    ui_dim.c
    components/ui_comp_hook.c
    ui_helpers.c
    ui_events.c)

add_library(ui ${SOURCES})

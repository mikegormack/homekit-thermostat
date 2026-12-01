"""Builds the real screens with the real LVGL for the PC: ui.exe, driven by test.py."""
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import common
import glob, hashlib, subprocess
from concurrent.futures import ThreadPoolExecutor
B = os.path.dirname(os.path.abspath(__file__)); R = common.ROOT + '/'; O = common.out('screens')
LV = common.lvgl()
stub = {
 'freertos/FreeRTOS.h': '#pragma once\n#define pdTRUE 1\n',
 'freertos/queue.h': '#pragma once\ntypedef void *QueueHandle_t;\nQueueHandle_t xQueueCreate(int,int);int xQueueSend(QueueHandle_t,const void*,int);int xQueueReceive(QueueHandle_t,void*,int);\n',
 'esp_log.h': '#pragma once\n#define ESP_LOGI(...) ((void)0)\n#define ESP_LOGE(...) ((void)0)\n',
 'esp_heap_caps.h': '#pragma once\n#include <stddef.h>\n#include <stdlib.h>\n#define MALLOC_CAP_SPIRAM 1\n#define MALLOC_CAP_8BIT 2\nvoid *heap_caps_malloc(size_t,unsigned);\n',
 'led_strip.h': '#pragma once\n',
 'iot_button.h': '#pragma once\ntypedef enum {BUTTON_PRESS_DOWN=0,BUTTON_PRESS_UP,BUTTON_PRESS_REPEAT,BUTTON_PRESS_REPEAT_DONE,BUTTON_SINGLE_CLICK,BUTTON_DOUBLE_CLICK,BUTTON_MULTIPLE_CLICK,BUTTON_LONG_PRESS_START,BUTTON_LONG_PRESS_HOLD,BUTTON_LONG_PRESS_UP,BUTTON_PRESS_END} button_event_t;\nvoid LVGL_button_event(void*);\n',
 'iot_knob.h': '#pragma once\ntypedef enum {KNOB_LEFT=0,KNOB_RIGHT,KNOB_H_LIM,KNOB_L_LIM,KNOB_ZERO} knob_event_t;\nvoid LVGL_knob_event(void*);\n',
}
for p, s in stub.items():
    common.write(O + '/stub/' + p, s)
D = ['-DLV_CONF_SKIP', '-DLV_COLOR_DEPTH=16', '-DLV_COLOR_16_SWAP=1', '-DLV_MEM_CUSTOM=1', '-DLV_FONT_MONTSERRAT_12=1', '-DLV_FONT_MONTSERRAT_14=1',
     '-DLV_FONT_MONTSERRAT_16=1', '-DLV_FONT_MONTSERRAT_22=1', '-DLV_FONT_MONTSERRAT_26=1', '-DLV_FONT_MONTSERRAT_32=1', '-DLV_FONT_MONTSERRAT_48=1', '-DLV_FONT_DEFAULT=&lv_font_montserrat_16', '-DLV_USE_ASSERT_NULL=1']
I = ['-I' + x for x in (O + '/stub', LV, LV + 'src', R + 'main/ui', R + 'main', R + 'components/qrcodegen')]
os.makedirs(O + '/o', exist_ok=True)
lv = [f for f in glob.glob(LV + 'src/**/*.c', recursive=True) if 'qrcodegen' not in f and 'lv_qrcode' not in f]
own = [R + 'main/ui/ui.c', R + 'main/ui/ui_helpers.c', R + 'main/ui/ui_dim.c', R + 'main/ui/screens/ui_wifi_prov.c', R + 'main/ui/screens/ui_Screen1.c', R + 'main/ui/screens/ui_menu.c', R + 'main/ui/screens/ui_set_bar.c', R + 'main/ui/screens/ui_home_fonts.c', R + 'components/qrcodegen/qrcodegen.c', os.path.join(B, 'main.c')]
def cc(f):
    o = O + '/o/' + hashlib.md5(f.replace('\\', '/').lower().encode()).hexdigest()[:8] + '_' + os.path.basename(f) + '.o'
    if f in lv and os.path.exists(o) and os.path.getmtime(o) > os.path.getmtime(f): return o, ''
    r = subprocess.run(['gcc', '-c', '-O1', '-g', '-D_POSIX_THREAD_SAFE_FUNCTIONS'] + ([] if f in lv else ['-Wall']) + (['-include', os.path.join(B, 'faketime.h')] if 'ui_Screen1' in f else []) + D + I + [f, '-o', o], capture_output=True, text=True)
    return o, (r.stderr if (r.returncode or f not in lv) else '')
with ThreadPoolExecutor(os.cpu_count()) as ex: res = list(ex.map(cc, lv + own))
err = ''.join(e for _, e in res)
if 'error' in err: sys.exit(err[:4000])
common.write(O + '/objs.rsp', '\n'.join('"' + o.replace('\\', '/') + '"' for o, _ in res))
r = subprocess.run(['gcc', '@objs.rsp', '-o', 'ui.exe', '-Wl,--wrap=ui_homescreen_input', '-lm'], cwd=O, capture_output=True, text=True); print(r.stderr[:3000]); sys.exit(r.returncode)

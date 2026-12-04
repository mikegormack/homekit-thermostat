"""Checks the tests: plants one fault at a time in a copy of the code and sees whether a test notices.

    python tests/faults.py              all of them (hours; run.py must have passed first)
    python tests/faults.py ring bar     only these groups
    python tests/faults.py -j 4 hk      four at a time

A fault that is NOT CAUGHT is a gap in the tests, unless it makes no difference. Faults are found by the text they
replace: NO MATCH means that the code has changed, so the fault has to be changed too. See KNOWN below.
"""
import os, subprocess, sys, time
sys.dont_write_bytecode = True
import common
sys.stdout.reconfigure(errors='replace', encoding='utf-8')
S, R, rd = common.TESTS, common.ROOT + '/', common.source
# They make no difference that can be seen
KNOWN = {'font: hint too low on the lists', 'bar: menu shown at first', 'homekit menu: QR code mirrored', 'mode: no frost protection by default', 'homekit: first state is not sent',
         'homekit: set point not rounded', 'homekit: off temperature used always', 'homekit: busy ends too early',
         'homekit: schedule: used although away',
         'trend: cleared: without a partition', 'trend: read without a partition', 'trend: read without a clock',
         'trend: csv: values without a clock',
         'rtc: switchover turned off needlessly',
         'rtc: month 0', 'rtc: month 13'}  # these two read behind a table, and it depends on what is there
WORK = common.out('faults', os.environ.get('PART', '0/1').replace('/', '_of_'))  # of this process
tot = [0, 0]
def report(name, lines, rc):
    bad = [l[4:].split(' {')[0].split(' [')[0].strip() for l in lines if l.startswith('FAIL')]
    if name.startswith('NOTHING CHANGED'):
        ok, text = not bad, 'as it should be, nothing was caught' if not bad else '*** FALSE ALARM *** ' + bad[0]
    elif bad:
        ok, text = True, 'caught: ' + '; '.join(bad[:2])[:110].replace('\n', ' ')
    elif name in KNOWN:
        ok, text = True, 'not caught, but that makes no difference'
    else:
        ok, text = False, '*** NOT CAUGHT *** rc %s' % rc
    tot[0 if ok else 1] += 1
    print('%-62s %s' % (name, text), flush=True)


# ---- screens
L = common.out('screens')
D = open(S + '/screens/build.py', encoding='utf-8').read()
ns = dict(common=common, os=os, O=L, R=R, LV=common.lvgl())
exec(D[D.index("D = ['-DLV_CONF_SKIP'"):D.index("os.makedirs(O + '/o'")], ns)
try:
    objs = [o.strip('"') for o in open(L + '/objs.rsp').read().split('\n')]
except OSError:
    sys.exit('Run tests/run.py first')
K, N = map(int, os.environ.get('PART', '0/1').split('/')); cnt = [0]
def mine():
    cnt[0] += 1; return cnt[0] % N == K
def lv(name, f, *pairs):
    if not mine(): return
    c = rd(f)
    for a, b in pairs:
        if c.count(a) != 1: print('NO MATCH (%d)' % c.count(a), name, a); tot[1] += 1; return
        c = c.replace(a, b)
    if os.environ.get('DRY'): tot[0] += 1; return
    base = os.path.basename(f)
    d = common.out('faults', os.path.basename(WORK), 'ui', 'screens')
    src = d + '/' + base if 'screens/' in f else d[:-8] + '/' + base
    c = c.replace('#include "../ui.h"', '#include "ui.h"').replace('#include "ui_', '#include "screens/ui_').replace('#include "screens/ui_helpers.h"', '#include "ui_helpers.h"').replace('#include "screens/ui_dim.h"', '#include "ui_dim.h"')
    open(src, 'w', encoding='utf-8', newline='\n').write(c)
    r = subprocess.run(['gcc', '-c', '-O1', '-D_POSIX_THREAD_SAFE_FUNCTIONS'] + (['-include', S + '/screens/faketime.h'] if 'ui_Screen1' in f else []) + ns['D'] + ns['I'] + [src, '-o', WORK + '/m.o'], capture_output=True, text=True)
    if r.returncode: print('COMPILE', name, r.stderr[:400]); tot[1] += 1; return
    o = [WORK + '/m.o' if x.endswith('_' + base + '.o') else x for x in objs]
    assert WORK + '/m.o' in o, base
    common.write(WORK + '/m.rsp', '\n'.join('"%s"' % x for x in o))
    r = subprocess.run(['gcc', '@m.rsp', '-o', 'm.exe', '-Wl,--wrap=ui_homescreen_input', '-lm'], cwd=WORK, capture_output=True, text=True)
    if r.returncode: print('LINK', name, r.stderr[:400]); tot[1] += 1; return
    try: t = subprocess.run([sys.executable, '-W', 'ignore', S + '/screens/test.py', WORK + '/m.exe', 'q'], env=dict(os.environ, TEST_DIR=WORK, FIRST='1'), capture_output=True, timeout=600)
    except subprocess.TimeoutExpired: tot[0] += 1; print('%-62s caught: hang' % name, flush=True); return
    lines = t.stdout.decode('utf-8', 'replace').splitlines()
    if t.returncode and not any(l.startswith('FAIL') for l in lines): lines.append('FAIL crashed: ' + t.stderr.decode('utf-8', 'replace').strip()[-80:])
    report(name, lines, t.returncode)
M, U, P, H = 'main/ui/screens/ui_menu.c', 'main/ui/ui.c', 'main/ui/screens/ui_wifi_prov.c', 'main/ui/screens/ui_Screen1.c'
def screens():
    lv('release after a hold counts as a press', U, ('ev == BUTTON_PRESS_UP && !s_hold_sent', 'ev == BUTTON_PRESS_UP'))
    lv('hold repeats', U, ('ev == BUTTON_LONG_PRESS_HOLD && !s_hold_sent', 'ev == BUTTON_LONG_PRESS_HOLD'))
    lv('knob reversed in the menu', U, ('ui_menu_knob(+1)', 'ui_menu_knob(-2+1)'))
    lv('menu reopens where it was', U, ('            ui_go_menu(true);', '            ui_go_menu(false);'))
    lv('cancelled setup lands at the top of the menu', P, ('ui_go_menu(false);', 'ui_go_menu(true);'))
    lv('abandoned setup never ends', P, ('shown_ms >= ABANDONED_MS', 'false'))
    lv('abandoned setup is not cancelled', P, ('''        if (s_cbs.cancel) s_cbs.cancel();
        leave();''', '        leave();'))
    lv('hold in setup forgets to cancel', P, ('''static void cancel_to_menu(void)
{
    if (s_cbs.cancel) s_cbs.cancel();''', '''static void cancel_to_menu(void)
{'''))
    lv('hold cancels a setup that succeeded', P, ('if (st.state == PROV_SUCCESS || st.state == PROV_IDLE)\n        leave();', 'if (st.state == PROV_IDLE)\n        leave();'))
    lv('hold interrupts the start', P, ('    if (st.state == PROV_STARTING)\n        return;\n', ''))
    lv('setup starts without asking', M, ('if (get_wifi().connected) {\n                open_page', 'if (false) {\n                open_page'))
    lv('confirm page starts on Start', M, ('open_page(PAGE_SETUP, SETUP_CANCEL)', 'open_page(PAGE_SETUP, SETUP_START)'))
    lv('cancel and start swapped', M, ('if (sel == SETUP_START) {', 'if (sel != SETUP_START) {'))
    pass
    pass
    lv('list runs off the end', M, ('sel >= 0 && sel < n)', 'sel >= 0 && sel <= n)'))
    lv('list wraps', M, ('        if (s_page == PAGE_MAIN)\n            sel = (sel + n) % n;', '        if (n)\n            sel = (sel + n) % n;'))
    lv('wrong day saved', M, ('s_day = sel / UI_MENU_WINDOWS;', 's_day = 0;'))
    lv('wrong window saved', M, ('s_idx = sel % UI_MENU_WINDOWS;', 's_idx = 0;'))
    lv('edits survive hold', M, ('            s_win = s_win_before;\n', ''))
    lv('hold leaves the page instead of the edit', M, ('    if (s_edit != EDIT_NONE) {\n        if (s_page == PAGE_MANUAL) {\n            s_man_setpoint =', '    if (0) {\n        if (s_page == PAGE_MANUAL) {\n            s_man_setpoint ='))
    lv('edits apply while editing (saved on hold)', M, ('    } else {\n        s_page = s_parent[s_page];\n    }\n    render();\n}', '    } else {\n        if (s_page == PAGE_WINDOW) s_cbs.save_window(s_day, s_idx, &s_win);\n        s_page = s_parent[s_page];\n    }\n    render();\n}'))
    lv('empty window can be saved', M, ('            if (window_empty(&s_win))\n                return;\n', ''))
    lv('unchanged window is written', M, ('if (same_window(&s_win, &s_win_stored)) {\n                s_page', 'if (false) {\n                s_page'))
    lv('set point change not noticed', M, (' && a->setpoint == b->setpoint', ''))
    lv('end minute change not noticed', M, ('a->end_h == b->end_h && a->end_min == b->end_min', 'a->end_h == b->end_h'))
    lv('start edits the end', M, ('else         s_win.start_h = step_hour', 'else         s_win.end_h = step_hour'))
    lv('hour does not wrap', M, ('(h + 24 + step) % 24', '(h + 24 + step) % 25'))
    lv('minute carries past 59', M, ('(uint8_t)((m + 60) % 60)', '(uint8_t)(m + 60 > 119 ? 60 : (m + 60) % 60)'))
    lv('odd minutes jump by 5', M, ('step > 0 ? (min / 5 + 1) * 5 : ((min + 4) / 5 - 1) * 5', 'min + 5 * step'))
    lv('no upper set point limit', M, ('    if (sp > UI_MENU_MAX_SETPOINT) sp = UI_MENU_MAX_SETPOINT;\n', ''))
    lv('no lower set point limit', M, ('    if (!(sp > UI_MENU_MIN_SETPOINT)) sp = UI_MENU_MIN_SETPOINT;\n', ''))
    lv('odd set point not rounded', M, ('floorf(sp * 2 + 0.01f) / 2 + 0.5f : ceilf(sp * 2 - 0.01f) / 2 - 0.5f', 'sp + 0.5f : sp - 0.5f'))
    lv('input accepted while saving', M, ('    if (s_saving)\n        return false;\n', ''))
    lv('failed save looks saved', M, ('if (state == UI_SAVE_OK) {', 'if (state != UI_SAVE_PENDING) {'))
    lv('pending save looks saved', M, ('if (state == UI_SAVE_OK) {', 'if (state != UI_SAVE_FAILED) {'), ('state == UI_SAVE_PENDING && lv_tick', 'false && lv_tick'))
    lv('waits forever for a save', M, (' && lv_tick_elaps(s_saving_since) < SAVE_MAX_MS', ''))
    lv('message never goes away', M, ('if (s_message && lv_tick_elaps(s_message_since) >= MESSAGE_MS)', 'if (false)'))
    lv('never times out', M, ('lv_tick_elaps(s_last_input) >= IDLE_MS', 'false'))
    lv('times out despite input', M, ('static bool input(void)\n{\n    s_last_input = lv_tick_get();', 'static bool input(void)\n{'))
    lv('timezone opens at the top', M, ('open_page(PAGE_TIMEZONE, timezone_now())', 'open_page(PAGE_TIMEZONE, 0)'))
    lv('same timezone written again', M, ('            if (sel == timezone_now() && !s_not_stored) {\n                s_page', '            if (false) {\n                s_page'))
    lv('timezone off by one', M, ('s_cbs.set_timezone(sel)', 's_cbs.set_timezone(sel - 1)'))
    lv('unchanged labels redraw', M, ('    if (strcmp(lv_label_get_text(label), text) != 0)\n', ''))
    lv('no next-day note', M, ('end_minutes(&s_win) < start_minutes(&s_win)', 'false'))
    lv('signal shown when not known', M, ('        if (wi.rssi)\n', ''))
    lv('address page shows odd characters raw', M, ('ui_copy_ascii(ssid, sizeof(ssid), wi.ssid)', 'memcpy(ssid, wi.ssid, 33)'))
    pass
    lv('selected row font too big', M, ('s_row[2] = add_label(&lv_font_montserrat_32', 's_row[2] = add_label(&lv_font_montserrat_48'))
    lv('hint outside the round panel', M, ('ring ? 292 : 380', 'ring ? 292 : 440'))
    lv('position bar outside the panel', M, ('#define POS_SIZE  452', '#define POS_SIZE  470'))
    lv('callbacks used without a check', M, ('if (s_cbs.get_info) s_cbs.get_info(&in);', 's_cbs.get_info(&in);'))
    lv('Wi-Fi icon outside the round panel', H, ('LV_ALIGN_TOP_LEFT, X_SIDE, Y_WIFI, LV_SYMBOL_WIFI', 'LV_ALIGN_TOP_LEFT, X_SIDE + 110, Y_WIFI, LV_SYMBOL_WIFI'))
    lv('Wi-Fi icon stays grey (original bug)', H, ('    set_color(s_wifi, color);\n', '    (void)color;\n'))

def screens3():
    lv('idle screen redraws', M, ('    if (start == shown_start && len == shown_len)\n        return;\n', ''))

def screens2():
    for f in ('enabled', 'start_h', 'start_min', 'end_h', 'end_min', 'setpoint'): lv('change of %s not noticed' % f, M, ('a->%s == b->%s' % (f, f), 'true'))
def home():
    G = 'main/ui/screens/ui_home_fonts.c'
    lv('home: temperature not rounded', H, ('lroundf(LV_CLAMP(-99.9f, temperature, 99.9f) * 10.0f)', '(LV_CLAMP(-99.9f, temperature, 99.9f) * 10.0f)'))
    lv('home: minus lost', H, ('tenths < 0 ? "-" : ""', '""'))
    lv('home: minus taken from the degrees', H, ('tenths < 0 ? "-" : ""', 'tenths <= -10 ? "-" : ""'))
    lv('home: -0.0', H, ('tenths < 0 ? "-" : ""', 'temperature < 0 ? "-" : ""'))
    lv('home: sign kept in the decimal', H, ('size % 10)', 'tenths % 10)'))
    lv('home: temperature not limited', H, ('LV_CLAMP(-99.9f, temperature, 99.9f)', 'temperature'))
    lv('home: humidity not limited', H, ('LV_CLAMP(0.0f, st->humidity, 100.0f)', 'st->humidity'))
    lv('home: humidity cut off', H, ('(int)lroundf(LV_CLAMP(0.0f', '(int)(LV_CLAMP(0.0f'))
    lv('home: old reading stays after a fault (original)', H, ('    if (st->sensor_ok)\n        temperature_text', '    if (true)\n        temperature_text'))
    lv('home: digits stay white after a fault', H, ('set_color(s_int, st->sensor_ok ? COL_TEXT : COL_OFF)', 'set_color(s_int, COL_TEXT)'))
    lv('home: unit stays white after a fault', H, ('set_color(s_unit, st->sensor_ok ? COL_TEXT : COL_OFF)', 'set_color(s_unit, COL_TEXT)'))
    lv('home: fault not mentioned', H, ('    } else if (!st->sensor_ok) {\n', '    } else if (false) {\n'))
    lv('home: fault not red', H, ('        color = COL_FAULT;\n', ''))
    lv('home: set point without decimals', H, ('"%s Set %.1f" DEGREE_C', '"%s Set %.0f" DEGREE_C'))
    lv('home: set point shows the temperature', H, ('st->setpoint);\n    set_text(s_set', 'st->temperature);\n    set_text(s_set'))
    lv('home: flame always lit', H, ('set_color(s_flame_outer, st->heating ?', 'set_color(s_flame_outer, true ?'))
    lv('home: inner flame always lit', H, ('set_color(s_flame_inner, st->heating ?', 'set_color(s_flame_inner, true ?'))
    lv('home: flame follows away', H, ('set_color(s_flame_outer, st->heating ?', 'set_color(s_flame_outer, st->away ?'))
    lv('home: mode swapped', H, ('st->away ? UI_ICON_AWAY : UI_ICON_HOME', 'st->away ? UI_ICON_HOME : UI_ICON_AWAY'))
    lv('home: mode colour swapped', H, ('st->away ? COL_AWAY : COL_HOME', 'st->away ? COL_HOME : COL_AWAY'))
    lv('home: override not shown', H, ('st->override_active ? UI_ICON_OVERRIDE : UI_ICON_SCHEDULE', 'false ? UI_ICON_OVERRIDE : UI_ICON_SCHEDULE'))
    lv('home: override shown for away', H, ('st->override_active ? UI_ICON_OVERRIDE : UI_ICON_SCHEDULE', 'st->away ? UI_ICON_OVERRIDE : UI_ICON_SCHEDULE'))
    lv('home: override not amber', H, ('st->override_active ? COL_OVERRIDE :', 'false ? COL_OVERRIDE :'))
    lv('home: calendar green without a clock', H, ('st->time_valid ? COL_SCHEDULE : COL_OFF', 'true ? COL_SCHEDULE : COL_OFF'))
    lv('home: end time flickers', H, ('if (end > s_end + 2 || end < s_end - 2) s_end = end;', 's_end = end;'))
    lv('home: end time never changes', H, ('if (end > s_end + 2 || end < s_end - 2) s_end = end;', 'if (!s_end) s_end = end;'))
    lv('home: shorter override not noticed', H, (' || end < s_end - 2', ''))
    lv('home: longer override not noticed', H, ('end > s_end + 2 || ', ''))
    lv('home: end time not rounded', H, ('s_end + 30;', 's_end;'))
    lv('home: end time in UTC', H, ('localtime_r(&rounded, &t)', 'gmtime_r(&rounded, &t)'))
    lv('home: end time without a clock', H, ('st->override_active && st->time_valid', 'st->override_active'))
    lv('home: remaining time rounded down', H, ('(st->override_remaining_s + 59) / 60', 'st->override_remaining_s / 60'))
    lv('home: remaining minutes wrong', H, ('min / 60, min % 60', 'min / 60, min'))
    lv('home: 60 minutes is not an hour', H, ('if (min >= 60)', 'if (min > 60)'))
    lv('home: unset clock not mentioned', H, ('} else if (!st->time_valid && st->schedule) {', '} else if (false) {'))
    lv('home: old note stays', H, ('    set_text(s_note, text);', '    if (text[0]) set_text(s_note, text);'))
    lv('home: shows 1970 until the clock is set (original)', H, ('t.tm_year >= 2023 - 1900', 'true'))
    lv('home: clock in UTC', H, ('localtime_r(&now, &t)', 'gmtime_r(&now, &t)'))
    lv('home: day with a leading zero', H, ("date[0] == '0' ? date + 1 : date", 'date'))
    lv('home: date not updated', H, ("    set_text(s_date, date[0] == '0' ? date + 1 : date);\n", ''))
    lv('home: clock not updated', H, ('    lv_timer_create(tick_cb, 1000, NULL);\n', ''))
    lv('home: text redrawn every time (original)', H, ('    if (strcmp(lv_label_get_text(lbl), text) != 0)\n', ''))
    lv('home: colour redrawn every time (original)', H, ('    if (lv_obj_get_style_text_color(lbl, 0).full != c.full)\n', ''))
    lv('home: update before the screen exists', H, ('    if (!s_fan) return;', '    if (false) return;'))
    lv('home: humidity runs over the edge', H, ('#define X_SIDE   326', '#define X_SIDE   352'))
    lv('home: digits over the side column', H, ('#define X_INT    236', '#define X_INT    262'))
    lv('home: digits over the edge', H, ('#define X_INT    236', '#define X_INT    205'))
    lv('home: decimal too low', H, ('X_INT, y_frac, "")', 'X_INT, y_frac + 4, "")'))
    lv('home: note too low', H, ('LV_ALIGN_TOP_MID, 0, 390, "")', 'LV_ALIGN_TOP_MID, 0, 430, "")'))
    lv('home: symbols overlap', H, ('#define ICON_GAP 84', '#define ICON_GAP 44'))
    lv('home: no highlight on the drop', H, ('LV_ALIGN_TOP_LEFT, X_SIDE, Y_DROP, UI_ICON_DROP_SHINE', 'LV_ALIGN_TOP_LEFT, X_SIDE + 500, Y_DROP, UI_ICON_DROP_SHINE'))
    lv('home: symbols swapped in the font header', H, ('#include "ui_home_fonts.h"\n', '#include "ui_home_fonts.h"\n#undef UI_ICON_DROP\n#define UI_ICON_DROP UI_ICON_FLAME_OUTER\n'))
    lv('home: Wi-Fi signal steps off by one', H, ('rssi >= -75', 'rssi >= -76'))
    for a, b, n in (('0x0, 0x1,', '0x1, 0x0,', 'icon order'),):
        c = rd(G); i = c.index('ui_font_icons_list[] = {') ; lv('home: ' + n + ' wrong in the font', G, (c[i:c.index('};', i)], c[i:c.index('};', i)].replace('0x0, 0x1, 0x2,', '0x0, 0x2, 0x3,')))
# ---- Wi-Fi handler
def wifi():
    sys.path.insert(0, S + '/wifi'); import build as wb; sys.path.pop(0); sys.modules.pop('build')
    src = rd('main/app_wifi_handler.cpp')
    def mut(name, *pairs, test='test.cpp', arg=None):
        if not mine(): return
        c = src
        for a, b in pairs:
            if c.count(a) != 1: print('NO MATCH (%d)' % c.count(a), name, a); tot[1] += 1; return
            c = c.replace(a, b)
        if os.environ.get('DRY'): tot[0] += 1; return
        common.write(WORK + '/m.cpp', c)
        r = subprocess.run(wb.command(WORK + '/m.cpp', test, WORK + '/wifi.exe', '-w'), capture_output=True, text=True)
        if r.returncode: print('COMPILE', name, r.stderr[:500]); tot[1] += 1; return
        try: t = subprocess.run([WORK + '/wifi.exe'] + ([arg] if arg else []), capture_output=True, text=True, timeout=150)
        except subprocess.TimeoutExpired: tot[0] += 1; print('%-62s caught: hang' % name, flush=True); return
        l = t.stdout.splitlines()
        if t.returncode and not any(x.startswith('FAIL') for x in l): l.append('FAIL crashed')
        report(name, l, t.returncode)
    mut('stale connected flag (original bug)', ('		s_disconnect_reason = event->reason;\n		set_connected(nullptr);\n', '		s_disconnect_reason = event->reason;\n'))
    mut('lost address ignored', ('event_id == IP_EVENT_STA_LOST_IP)\n	{\n		set_connected(nullptr);', 'event_id == IP_EVENT_STA_LOST_IP)\n	{\n'))
    mut('lost address not subscribed', ('esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, &event_handler, NULL)', 'ESP_OK'))
    mut('only the cache is cleared, not the flag', ('		xEventGroupClearBits(wifi_event_group, WIFI_CONNECTED_EVENT);\n', '		;\n'))
    mut('signal survives a disconnect', ('	s_info.rssi = 0;\n', ''))
    mut('setup attempts shown as the network', ('if (!s_prov_owns_wifi && event->reason', 'if (event->reason'))
    mut('own disconnects shown as a failure', (' && event->reason != WIFI_REASON_ASSOC_LEAVE)', ')'))
    mut('cancelled setup keeps the rejected name', ('	info_set_network(s_saved_wifi_cfg.sta.ssid);\n', ''), ('if (!s_prov_owns_wifi && event->reason != WIFI_REASON_ASSOC_LEAVE)', 'if (event->reason != WIFI_REASON_ASSOC_LEAVE)'))
    mut('connected name not taken', ('		info_set_network(((wifi_event_sta_connected_t*)event_data)->ssid);\n', ''))
    mut('reason not recorded', ('			s_info.failure = prov_failure(event->reason);\n', ''))
    mut('saved name not read at boot', ('			info_set_network(saved.sta.ssid);\n', '			;\n'), test='boot.cpp')
    mut('setup without Wi-Fi crashes', ('	if (!wifi_event_group)\n		return false;', ''), test='boot.cpp', arg='x')
    mut('restore old network after success (earlier bug)', ('if (!s_prov_restarting && !s_prov_success)', 'if (!s_prov_restarting)'))

# ---- control task
def make_control():
    sys.path.insert(0, S + '/control'); import build as cb; sys.path.pop(0); sys.modules.pop('build')
    d = common.out('faults', os.path.basename(WORK), 'control')
    def mut(name, f, *pairs, suite='test'):
        if os.environ.get('ONLY') and name not in os.environ['ONLY'].split('|'): return
        if not mine(): return
        c = rd(f)
        for a, b in pairs:
            if c.count(a) != 1: print('NO MATCH (%d)' % c.count(a), name, a); tot[1] += 1; return
            c = c.replace(a, b)
        if os.environ.get('DRY'): tot[0] += 1; return
        common.write(d + '/m.cpp', c)
        r = subprocess.run(cb.command([d + '/m.cpp'] + [R + x for x in cb.SOURCES if x != f], d + '/host.exe', '-w'), capture_output=True, text=True)
        if r.returncode: print('COMPILE', name, r.stderr[:500]); tot[1] += 1; return
        t = subprocess.Popen([sys.executable, S + '/control/harness.py', suite], env=dict(os.environ, TEST_DIR=d, FIRST='1'), stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try: out, err = t.communicate(timeout=600)
        except subprocess.TimeoutExpired:  # ends host.exe too: otherwise the next fault cannot be built
            subprocess.run(['taskkill', '/F', '/T', '/PID', str(t.pid)], capture_output=True); t.communicate()
            tot[0] += 1; print('%-62s caught: hang' % name, flush=True); time.sleep(1); return
        l = out.splitlines()
        if t.returncode and not any(x.startswith('FAIL') for x in l): l.append('FAIL crashed ' + err[-80:])
        report(name, l, t.returncode); time.sleep(.3)
    return mut
control_mut = make_control()

def control():
    mut = control_mut
    C, Z = 'main/ThermostatControl.cpp', 'main/Timezones.cpp'
    mut('window not stored', C, ('bool ok = m_th.save() == ESP_OK;', 'bool ok = true;'))
    mut('window saved as the wrong day', C, ('(Thermostat::DayType)r.day, r.idx, r.window', '(Thermostat::DayType)0, r.idx, r.window'))
    mut('window saved as the wrong one', C, ('(Thermostat::DayType)r.day, r.idx, r.window', '(Thermostat::DayType)r.day, 0, r.window'))
    mut('window change not logged', C, ('            m_log.add(r.src, LogEvt::SCHED_SAVED);\n', ''))
    mut('timezone failure not reported', C, ('bool ok = timezone_apply(r.idx);', 'bool ok = true; timezone_apply(r.idx);'))
    mut('timezone not stored', Z, ('nvs_set_i32(h, "tz_idx", (int32_t)idx) == ESP_OK && ', ''))
    mut('timezone in use not updated', Z, ('    s_current = idx;\n', ''))
    mut('full queue looks pending', C, ('        m_save_state = SaveState::FAILED;\n}', '        ;\n}'))
    mut('save mutex never released', 'components/thermostat/thermostat.cpp', ('    xSemaphoreGive(m_save_mutex);\n', ''))

# ---- ring menu
def ring():
    m = lambda name, *p: lv('ring: ' + name, M, *p)
    m('does not go round', ('        if (s_page == PAGE_MAIN)\n            sel = (sel + n) % n;  // a ring has no end\n', ''))
    m('goes round forwards only', ('sel = (sel + n) % n;', 'sel = sel < 0 ? 0 : sel % n;'))
    m('negative remainder', ('sel = (sel + n) % n;', 'sel = sel % n;'))
    m('anticlockwise', ('lroundf(RING_R * sinf(a))', 'lroundf(-RING_R * sinf(a))'))
    m('starts at the bottom', ('lroundf(-RING_R * cosf(a))', 'lroundf(RING_R * cosf(a))'))
    m('starts at the side', ('RING_R * sinf(a)', 'RING_R * cosf(a)'), ('-RING_R * cosf(a)', 'RING_R * sinf(a)'))
    m('half a ring', ('2 * (float)M_PI * item', '(float)M_PI * item'))
    m('not closed', ('* item / MAIN_COUNT', '* item / (MAIN_COUNT + 1)'))
    m('degrees for radians', ('2 * (float)M_PI * item', '360.0f * item'))
    m('too large', ('#define RING_R    182', '#define RING_R    200'))
    m('too small', ('#define RING_R    182', '#define RING_R    140'))
    m('selected disc too large', ('#define DISC_SEL  84', '#define DISC_SEL  100'))
    m('selected disc too small', ('#define DISC_SEL  84', '#define DISC_SEL  72'))
    m('selected disc not larger', ('#define DISC_SEL  84', '#define DISC_SEL  60'))
    m('other discs too large', ('#define DISC_SIZE 60', '#define DISC_SIZE 70'))
    m('other discs too small', ('#define DISC_SIZE 60', '#define DISC_SIZE 46'))
    m('all discs large', ('sel ? DISC_SEL : DISC_SIZE, sel ? DISC_SEL : DISC_SIZE', 'DISC_SEL, DISC_SEL'))
    m('disc is an ellipse', ('sel ? DISC_SEL : DISC_SIZE, sel ? DISC_SEL : DISC_SIZE', 'sel ? DISC_SEL : DISC_SIZE, DISC_SIZE'))
    m('no white ring', ('sel ? HALO : 0', '0'))
    m('white ring on all', ('sel ? HALO : 0', 'HALO'))
    m('white ring on the others', ('sel ? HALO : 0', 'sel ? 0 : HALO'))
    m('ring without a gap', ('    lv_obj_set_style_outline_pad(s_disc[i], HALO_GAP, 0);\n'.replace('    ', '        '), ''))
    m('ring over the edge', ('#define HALO_GAP  4', '#define HALO_GAP  12'))
    m('ring too thick', ('#define HALO      3 ', '#define HALO      9 '))
    pass
    pass
    m('wrong one selected', ('i == s_sel[PAGE_MAIN];', 'i == s_sel[PAGE_MAIN] - 1;'))
    m('none selected', ('i == s_sel[PAGE_MAIN];', 'false;'))
    m('disc above the symbol', ('    s_pos = lv_arc_create', '    for (int i = 0; i < MAIN_COUNT; i++) lv_obj_move_foreground(s_disc[i]);\n    s_pos = lv_arc_create'))
    m('discs are square', ('        lv_obj_set_style_radius(s_disc[i], LV_RADIUS_CIRCLE, 0);\n', ''))
    m('discs see-through', ('        lv_obj_set_style_bg_opa(s_disc[i], LV_OPA_COVER, 0);\n', ''))
    m('discs with the theme', ('        lv_obj_remove_style_all(s_disc[i]);\n', ''))
    pass
    m('discs all dark', ('lv_color_hex(s_items[i].disc)', 'lv_color_hex(0x282828)'))
    m('discs in the colour of the name', ('lv_color_hex(s_items[i].disc)', 'lv_color_hex(s_items[i].name)'))
    m('all discs in one colour', ('s_items[i].disc', 's_items[0].disc'))
    m('all discs in the colour of the selected one', ('s_items[i].disc', 's_items[s_sel[PAGE_MAIN]].disc'))
    m('two colours swapped', ('UI_ICON_MENU_SENSOR, 0xE53935', 'UI_ICON_MENU_SENSOR, 0x1E9648'))
    m('discs in the wrong place', ('lv_obj_align(s_disc[i], LV_ALIGN_CENTER, x, y);', 'lv_obj_align(s_disc[i], LV_ALIGN_CENTER, x + 4, y);'))
    m('look not updated', ('if (look == shown[i])', 'if (shown[i])'))
    m('look updated only when selected', ('if (look == shown[i])', 'if (shown[i] && !sel)'))
    pass
    m('selection not updated', ('1 + sel', '1'))
    pass
    m('redrawn all the time', ('if (look == shown[i])', 'if (false)'))
    m('never drawn', ('1 + sel', '0 * sel'))
    m('disc stays on the other pages', ('            set(s_disc[i], LV_OBJ_FLAG_HIDDEN);\n', '            if (show || i == 0) set(s_disc[i], LV_OBJ_FLAG_HIDDEN);\n'))
    m('symbols stay on the other pages', ('            set(s_icon[i], LV_OBJ_FLAG_HIDDEN);\n', '            if (show) set(s_icon[i], LV_OBJ_FLAG_HIDDEN);\n'))
    m('ring does not come back', ('lv_obj_flag_t) = show ? lv_obj_clear_flag : lv_obj_add_flag', 'lv_obj_flag_t) = lv_obj_add_flag'))
    m('ring on every page', ('    draw_ring(ring);', '    draw_ring(true);'))
    m('no ring', ('    draw_ring(ring);', '    draw_ring(false);'))
    pass
    pass
    m('symbols all large', ('sel ? &ui_font_menu : &ui_font_menu_small', '&ui_font_menu'))
    m('symbols all small', ('sel ? &ui_font_menu : &ui_font_menu_small', '&ui_font_menu_small'))
    m('symbol sizes swapped', ('sel ? &ui_font_menu : &ui_font_menu_small', 'sel ? &ui_font_menu_small : &ui_font_menu'))
    m('name white', ('ring ? s_items[s_sel[PAGE_MAIN]].name : 0xFFFFFF', '0xFFFFFF'))
    m('name in the colour of the disc', ('s_items[s_sel[PAGE_MAIN]].name', 's_items[s_sel[PAGE_MAIN]].disc'))
    m('name always in the first colour', ('s_items[s_sel[PAGE_MAIN]].name', 's_items[0].name'))
    m('name coloured on the other pages', ('ring ? s_items[s_sel[PAGE_MAIN]].name : 0xFFFFFF', 's_items[s_sel[PAGE_MAIN]].name'))
    pass
    m('line below in the list colour', ('ring ? COL_SUMMARY : COL_VALUE', 'COL_VALUE'))
    m('list values in the ring colour', ('ring ? COL_SUMMARY : COL_VALUE', 'COL_SUMMARY'))
    m('line below not updated', ('    set_color(s_value, ring ? COL_SUMMARY : COL_VALUE);\n', ''))
    pass
    pass
    pass
    pass
    m('two symbols swapped', ('{UI_ICON_MENU_MANUAL,', '{UI_ICON_MENU_X,'), ('{UI_ICON_MENU_SCHEDULE,', '{UI_ICON_MENU_MANUAL,'), ('{UI_ICON_MENU_X,', '{UI_ICON_MENU_SCHEDULE,'))
    m('symbol missing', ('{UI_ICON_MENU_INFO,', '{"",'))
    m('other rows still shown', (' && (!ring || r == MID)', ''))
    m('no name', (' && (!ring || r == MID)', ' && !ring'))
    m('position bar still shown', ('draw_position(ring ? 0 : n)', 'draw_position(n)'))
    m('no position bar on the lists', ('draw_position(ring ? 0 : n)', 'draw_position(0)'))
    m('title at the top', ('ring ? 162 : 36', '38'))
    m('title stays in the middle', ('ring ? 162 : 36', '164'))
    m('name off the middle', ('ring ? 0 : -12', '-12'))
    m('name of the list pages moved', ('ring ? 0 : -12', '0'))
    m('value over the name', ('ring ? 38 : 26', 'ring ? 20 : 26'))
    m('value too low on the lists', ('ring ? 38 : 26', '60'))
    m('hint at the bottom of the ring', ('ring ? 292 : 380', '386'))
    m('hint in the middle of the lists', ('ring ? 292 : 380', '298'))
    F = 'main/ui/screens/ui_home_fonts.c'; c = rd(F)
    for w in ('ui_font_menu', 'ui_font_menu_small'):
        i = c.index(w + '_list[] = {'); t = c[i:c.index('};', i)]
        lv('ring: symbol missing in ' + w, F, (t, t.replace('0x6', '0x7')))
        lv('ring: symbols out of order in ' + w, F, (t, t.replace('0x1, 0x2', '0x2, 0x3').replace('0x3, 0x3', '0x3, 0x4')))

# ---- second sensor
def second():
    lv('2: small shows the primary', H, ('temperature_text(st->alt_temperature', 'temperature_text(st->temperature'))
    lv('2: large shows the other', H, ('temperature_text(st->temperature', 'temperature_text(st->alt_temperature'))
    lv('2: small shown without a reading', H, ('    if (st->alt_ok) {', '    if (true) {'))
    lv('2: small follows the primary sensor fault', H, ('    if (st->alt_ok) {', '    if (st->sensor_ok) {'))
    lv('2: small goes with the humidity', H, ('    if (st->alt_ok) {', '    if (st->alt_ok && st->humidity_ok) {'))
    lv('2: humidity goes with the primary (old)', H, ('    if (st->humidity_ok)', '    if (st->sensor_ok)'))
    lv('2: humidity shown without a reading', H, ('    if (st->humidity_ok)', '    if (true)'))
    lv('2: symbols swapped', H, ('st->primary_floor ? UI_ICON_AMBIENT : UI_ICON_FLOOR);\n    set_text(s_alt,', 'st->primary_floor ? UI_ICON_FLOOR : UI_ICON_AMBIENT);\n    set_text(s_alt,'))
    lv('2: symbol never changes', H, ('st->primary_floor ? UI_ICON_AMBIENT : UI_ICON_FLOOR);\n    set_text(s_alt,', 'UI_ICON_FLOOR);\n    set_text(s_alt,'))
    lv('2: set point symbol swapped', H, ('st->primary_floor ? UI_ICON_FLOOR : UI_ICON_AMBIENT;', 'st->primary_floor ? UI_ICON_AMBIENT : UI_ICON_FLOOR;'))
    lv('2: set point without symbol', H, ('"%s Set %.1f" DEGREE_C, sensor,', '"Set %.1f" DEGREE_C,'))
    lv('2: set point font without its text', H, ('    set_font.fallback = &lv_font_montserrat_32;\n', ''))
    lv('2: no degree sign', H, ('"%s%s" DEGREE, w, f', '"%s%s", w, f'))
    lv('2: no decimal', H, ('"%s%s" DEGREE, w, f', '"%s" DEGREE, w'))
    lv('2: stays white without a reading', H, ('set_color(s_alt, st->alt_ok ? COL_TEXT : COL_OFF)', 'set_color(s_alt, COL_TEXT)'))
    lv('2: symbol stays lit without a reading', H, ('set_color(s_alt_icon, st->alt_ok ? COL_DIM : COL_OFF)', 'set_color(s_alt_icon, COL_DIM)'))
    lv('2: never lit', H, ('set_color(s_alt, st->alt_ok ? COL_TEXT : COL_OFF)', 'set_color(s_alt, COL_OFF)'))
    lv('2: wrong sensor named in the fault', H, ('st->primary_floor ? "floor" : "ambient"', 'st->primary_floor ? "ambient" : "floor"'))
    lv('2: fault when only the other one fails', H, ('    } else if (!st->sensor_ok) {\n', '    } else if (!st->sensor_ok || !st->alt_ok) {\n'))
    lv('2: over the humidity', H, ('#define Y_ALT    183', '#define Y_ALT    160'))
    lv('2: over the Wi-Fi symbol', H, ('#define Y_ALT    183', '#define Y_ALT    200'))
    lv('2: over the edge', H, ('X_TEXT, Y_ALT + 3', 'X_SIDE + 58, Y_ALT + 3'))
    lv('2: symbol beside the line', H, ('X_SIDE + 3, Y_ALT, ""', 'X_SIDE + 3, Y_ALT + 8, ""'))
    lv('2: symbols swapped in the header', H, ('#include "ui_home_fonts.h"\n', '#include "ui_home_fonts.h"\n#undef UI_ICON_FLOOR\n#define UI_ICON_FLOOR UI_ICON_AMBIENT\n'))
    lv('2: large font for the small one', H, ('s_alt        = label(text,', 's_alt        = label(&lv_font_montserrat_48,'))
    lv('2: symbol missing in the font', 'main/ui/screens/ui_home_fonts.c', ('ui_font_sensors_list[] = {0x0, 0x1, 0x3, 0x4}', 'ui_font_sensors_list[] = {0x0, 0x2, 0x4}'))
    # menu
    lv('menu: sensor page opens at the top', M, ('open_page(PAGE_SENSOR, sensor_now())', 'open_page(PAGE_SENSOR, 0)'))
    lv('menu: sensor names swapped', M, ('{"Ambient", "Floor"}', '{"Floor", "Ambient"}'))
    lv('menu: wrong sensor set', M, ('s_cbs.set_sensor(sel)', 's_cbs.set_sensor(1 - sel)'))
    lv('menu: sensor not set', M, ('                if (s_cbs.set_sensor) s_cbs.set_sensor(sel);\n', ''))
    lv('menu: same sensor written again', M, ('sel == sensor_now() && !s_not_stored', 'false'))
    lv('menu: failed sensor save cannot be retried (bug found)', M, ('sel == sensor_now() && !s_not_stored', 'sel == sensor_now()'))
    lv('menu: failed timezone save cannot be retried (old bug)', M, ('sel == timezone_now() && !s_not_stored', 'sel == timezone_now()'))
    lv('menu: failed save remembered for ever', M, ('    s_not_stored = false;\n', ''), ('s_not_stored = state != UI_SAVE_OK;', 'if (state != UI_SAVE_OK) s_not_stored = true;'))
    lv('menu: success forgets nothing', M, ('    s_not_stored = false;\n', ''), ('s_not_stored = state != UI_SAVE_OK;', 'if (state != UI_SAVE_OK) s_not_stored = true;'))
    lv('menu: reading of the other sensor', M, ('if (sensor_reading(sel, &t))', 'if (sensor_reading(1 - sel, &t))'))
    lv('menu: no warning', M, ('"No reading: heating would be off"', '""'))
    lv('menu: in use not marked', M, ('used ? "In use, " : ""', '""'))
    lv('menu: in use without a reading', M, ('used ? "In use, no reading: heating is off" :', 'false ? "" :'))
    lv('menu: missing reading shown', M, ('    return s_cbs.get_reading && s_cbs.get_reading(idx, temperature);', '    *temperature = 0; if (s_cbs.get_reading) s_cbs.get_reading(idx, temperature);\n    return true;'))
    lv('menu: crash without callbacks', M, ('    return s_cbs.get_reading && s_cbs.get_reading', '    return s_cbs.get_reading'))
    lv('menu: crash without get_sensor', M, ('s_cbs.get_sensor && s_cbs.get_sensor()', 's_cbs.get_sensor()'))
    lv('menu: value of the main row', M, ('s_sensors[sensor_now()]', 's_sensors[0]'))
    lv('menu: a third sensor', M, ('return UI_SENSORS;', 'return UI_SENSORS + 1;'))
    lv('menu: hold leaves the menu', M, ('[PAGE_SENSOR] = PAGE_MAIN', '[PAGE_SENSOR] = PAGE_SCHEDULE'))
    lv('menu: sensors swapped on the info page', M, ('sensor[UI_SENSOR_AMBIENT], sensor[UI_SENSOR_FLOOR]', 'sensor[UI_SENSOR_FLOOR], sensor[UI_SENSOR_AMBIENT]'))
    lv('menu: row missing', M, ('    MAIN_SENSOR,\n    MAIN_FROST,\n', '    MAIN_FROST,\n    MAIN_SENSOR,\n'))

def control2():
    C, W, TC = 'main/ThermostatControl.cpp', 'main/ControlServer.cpp', 'main/ThermostatControl.h'
    m = control_mut
    m('heating follows ambient only (old)', C, ('st.main().ok ? m_th.update(st.main().temperature)', 'st.ambient().ok ? m_th.update(st.ambient().temperature)'))
    m('heating follows the other one', C, ('st.main().ok ? m_th.update(st.main().temperature)', 'st.other().ok ? m_th.update(st.other().temperature)'))
    m('falls back to the other sensor', C, ('m_th.update(st.main().temperature) : m_th.update_no_sensor()', 'm_th.update(st.main().temperature) : st.other().ok ? m_th.update(st.other().temperature) : m_th.update_no_sensor()'))
    m('keeps heating without a reading', C, ('st.main().ok ? m_th.update', 'true ? m_th.update'))
    m('floor never read', C, ('m_floor && floor_sensor_read(m_floor, &t) == ESP_OK', 'false'))
    m('floor error ignored', C, ('m_floor && floor_sensor_read(m_floor, &t) == ESP_OK', 'm_floor && (floor_sensor_read(m_floor, &t), true)'))
    m('floor read without one', C, ('m_floor && floor_sensor_read', 'floor_sensor_read'))
    m('floor recorded as ambient', C, ('record(st, Sensor::FLOOR, m_floor', 'record(st, Sensor::AMBIENT, m_floor'))
    m('ambient recorded as floor', C, ('record(st, Sensor::AMBIENT, m_ambient', 'record(st, Sensor::FLOOR, m_ambient'))
    m('one failure counter for both', C, ('    int     &n = m_failures[(int)sensor];', '    int     &n = m_failures[0];'))
    m('a single miss is a fault', C, ('    if (n >= MAX_SENSOR_FAILURES)\n        r.ok = false;', '    r.ok = false;'))
    m('a fault never ends', C, ('        n = 0;\n        r =', '        r ='))
    m('old reading stays after a fault', C, ('    if (n >= MAX_SENSOR_FAILURES)\n        r.ok = false;', ''))
    m('too hot accepted', C, (' && temperature < 60.0f', ''))
    m('too cold accepted', C, (' && temperature > -20.0f', ''))
    m('not a number accepted', C, ('temperature > -20.0f && temperature < 60.0f', '!(temperature <= -20.0f) && !(temperature >= 60.0f)'))
    m('missing sensor is not a fault', C, ('    if (!present)\n        n = MAX_SENSOR_FAILURES;\n', '    if (!present)\n        n = 0;\n'))
    m('new choice not taken over', C, ('        st.primary     = primary;\n', ''))
    m('old fault hides the new one', C, ('        m_fault_logged = false;\n    }\n\n    bool fault', '    }\n\n    bool fault'))
    m('fault logged again and again', C, ('    if (fault && !m_fault_logged)', '    if (fault)'))
    m('fault of the other sensor logged', C, ('m_failures[(int)primary] >=', 'm_failures[1 - (int)primary] >='))
    m('recovery not logged', C, ('        m_log.add(LogSrc::SYSTEM, LogEvt::SENSOR_OK, (uint16_t)primary);\n', ''))
    m('fault logged for the wrong sensor', C, ('LogEvt::SENSOR_FAULT, (uint16_t)primary', 'LogEvt::SENSOR_FAULT, 0'))
    m('recovery logged for the wrong sensor', C, ('LogEvt::SENSOR_OK, (uint16_t)primary', 'LogEvt::SENSOR_OK, 0'))
    m('stale temperature in the log', C, ('st.main().ok ? tenths(st.main().temperature) : EventLog::NO_READING', 'tenths(st.main().temperature)'))
    m('ambient temperature in the log', C, ('tenths(st.main().temperature) : EventLog', 'tenths(st.ambient().temperature) : EventLog'))
    m('choice not stored', C, ('store(NVS_PRIMARY, (int32_t)sensor)', 'true'))
    m('choice not committed', C, ('nvs_set_i32(h, key, value) == ESP_OK && nvs_commit(h) == ESP_OK', 'nvs_set_i32(h, key, value) == ESP_OK'))
    m('choice not used', C, ('    m_primary = sensor;\n', ''))
    m('choice not logged', C, ('    m_log.add(src, LogEvt::SENSOR_SELECT, (uint16_t)sensor);\n', ''))
    m('choice logged as the web', C, ('m_log.add(src, LogEvt::SENSOR_SELECT', 'm_log.add(LogSrc::WEB, LogEvt::SENSOR_SELECT'))
    m('stored choice not loaded', C, ('    m_primary = sensor == (int32_t)Sensor::FLOOR ? Sensor::FLOOR : Sensor::AMBIENT;\n', ''))
    m('nonsense stored choice used', C, ('    m_primary = sensor == (int32_t)Sensor::FLOOR ? Sensor::FLOOR : Sensor::AMBIENT;\n', '    m_primary = (Sensor)sensor;\n'))
    m('floor by default', C, ('int32_t      sensor = (int32_t)Sensor::AMBIENT', 'int32_t      sensor = (int32_t)Sensor::FLOOR'))
    m('menu failure not reported', C, ('set_primary(r.src, (Sensor)r.idx) ? SaveState::OK : SaveState::FAILED', 'set_primary(r.src, (Sensor)r.idx) ? SaveState::OK : SaveState::OK'))
    m('menu choice fixed', C, ('    r.idx     = (uint8_t)sensor;\n', '    r.idx     = 1;\n'))
    m('save mutex never released (sensor)', C, ('(int32_t)sensor);\n    xSemaphoreGive(m_save_mutex);\n', '(int32_t)sensor);\n'))
    m('web: temperatures swapped', W, ('(int)st.primary, temp, alt, air', '(int)st.primary, alt, temp, air'))
    m('web: humidity with the primary', W, ('if (st.ambient().ok)', 'if (st.main().ok)'))
    m('web: other shown without a reading', W, ('if (st.other().ok)', 'if (true)'))
    m('web: primary shown without a reading', W, ('if (st.main().ok)', 'if (true)'))
    m('web: third sensor accepted', W, ('ThermostatControl::NUM_SENSORS - 1, &idx', 'ThermostatControl::NUM_SENSORS, &idx'))
    m('web: failure not reported', W, ('    if (!server_from_req(req)->sensor_set(idx))', '    if (!server_from_req(req)->sensor_set(idx) && false)'))
    m('web: other sensor selected', W, ('->sensor_set(idx)', '->sensor_set(1 - idx)'))
    m('web: address missing', W, ('        {"/api/sensor", HTTP_POST, sensor_post_handler, this},\n', ''))
    m('web: primary not reported', W, ('(int)st.primary, temp', '0, temp'))

def driver():
    sys.path.insert(0, S + '/floor'); import build as fb; sys.path.pop(0); sys.modules.pop('build')
    src = rd('components/floor_sensor/floor_sensor.c')
    def mut(name, *pairs):
        if not mine(): return
        c = src
        for a, b in pairs:
            if c.count(a) != 1: print('NO MATCH (%d)' % c.count(a), name, a); tot[1] += 1; return
            c = c.replace(a, b)
        if os.environ.get('DRY'): tot[0] += 1; return
        common.write(WORK + '/m.c', c)
        try: t = fb.run(WORK + '/m.c', WORK + '/floor.exe')
        except subprocess.TimeoutExpired: tot[0] += 1; print('%-62s caught: hang' % name); return
        if t is None: tot[1] += 1; print('COMPILE', name); return
        l = t.stdout.splitlines()
        if t.returncode and not any(x.startswith('FAIL') for x in l): l.append('FAIL crashed')
        report(name, l, t.returncode)
    mut('driver: bytes swapped', ('buf[2 * i] << 8 | buf[2 * i + 1]', 'buf[2 * i + 1] << 8 | buf[2 * i]'))
    mut('driver: low byte lost', ('buf[2 * i] << 8 | buf[2 * i + 1]', 'buf[2 * i] << 8'))
    mut('driver: one sample only', ('    *code = (float)sum / SAMPLES;', '    *code = (float)(buf[0] << 8 | buf[1]);'))
    mut('driver: last sample dropped', ('i < SAMPLES; i++', 'i < SAMPLES - 1; i++'))
    mut('driver: wrong divisor', ('(float)sum / SAMPLES', '(float)sum / (SAMPLES - 1)'))
    mut('driver: average cut off', ('(float)sum / SAMPLES', '(float)(sum / SAMPLES / 8 * 8)'))
    mut('driver: junk accepted', ('        if (buf[2 * i] & 0xF0)  // always 0 in what the MCP3221 sends\n            return ESP_ERR_INVALID_RESPONSE;\n', ''))
    mut('driver: junk partly accepted', ('& 0xF0', '& 0x80'))
    mut('driver: bus error ignored', ('    if (ret != ESP_OK)\n        return ret;\n\n    int sum', '    int sum'))
    mut('driver: read error ignored', ('    esp_err_t ret = read_adc(handle->dev, &code);\n    if (ret != ESP_OK)\n        return ret;\n', '    esp_err_t ret = read_adc(handle->dev, &code);\n    (void)ret;\n'))
    for a in ('0x4D', '0x48', '0x49', '0x4A', '0x4B', '0x4C', '0x4E', '0x4F'): mut('driver: address %s missing' % a, ('{0x4D, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4E, 0x4F}', '{' + ', '.join(x for x in ('0x4D', '0x48', '0x49', '0x4A', '0x4B', '0x4C', '0x4E', '0x4F') if x != a) + '}'))
    mut('driver: usual address last', ('{0x4D, 0x48,', '{0x48, 0x4D,'))
    mut('driver: searches too far', ('0x4E, 0x4F}', '0x4E, 0x4F, 0x50}'))
    mut('driver: stops at the first', (' && ret != ESP_OK; i++', ' && i < 1; i++'))
    mut('driver: goes on after finding it', (' && ret != ESP_OK; i++', '; i++'))
    mut('driver: devices left on the bus', ('    if (ret != ESP_OK)\n        i2c_master_bus_rm_device(*dev);\n', ''))
    mut('driver: log level not restored', ('    esp_log_level_set("i2c.master", level);\n', '    (void)level;\n'))
    mut('driver: noisy search', ('    esp_log_level_set("i2c.master", ESP_LOG_NONE);\n', ''))
    mut('driver: handle set although not found', ('        free(h);\n        return ESP_ERR_NOT_FOUND;', '        *out_handle = h;\n        return ESP_ERR_NOT_FOUND;'))
    mut('driver: delete forgets the device', ('    i2c_master_bus_rm_device(handle->dev);\n    free(handle);', '    free(handle);'))
    mut('driver: divider upside down', ('code / (FULL_SCALE - code)', '(FULL_SCALE - code) / code'))
    mut('driver: series resistor ignored', (' - c->r_series;', ';'))
    mut('driver: series resistor added', (' - c->r_series;', ' + c->r_series;'))
    mut('driver: full scale wrong', ('#define FULL_SCALE 4096.0f', '#define FULL_SCALE 4000.0f'))
    mut('driver: beta formula sign', ('1.0f / T25 + logf', '1.0f / T25 - logf'))
    mut('driver: ratio upside down', ('logf(r / c->r25)', 'logf(c->r25 / r)'))
    mut('driver: log10', ('logf(r / c->r25)', 'log10f(r / c->r25)'))
    mut('driver: Kelvin', (' / c->beta) - T0;', ' / c->beta);'))
    mut('driver: 25 degrees wrong', ('#define T25        298.15f', '#define T25        293.15f'))
    mut('driver: fixed probe value', ('logf(r / c->r25)', 'logf(r / 10000.0f)'))
    mut('driver: fixed beta', ('/ c->beta)', '/ 3950.0f)'))
    mut('driver: fixed pull-up', ('c->r_pullup * code', '10000.0f * code'))
    mut('driver: open not noticed', ('r >= R_MIN && r <= R_MAX', 'r >= R_MIN'))
    mut('driver: short not noticed', ('r >= R_MIN && r <= R_MAX', 'r <= R_MAX'))
    mut('driver: open limit too high', ('#define R_MAX      1e6f', '#define R_MAX      1e8f'))
    mut('driver: short limit too high', ('#define R_MIN      50.0f', '#define R_MIN      5000.0f'))
    mut('driver: waits for ever', ('#define TIMEOUT_MS 20', '#define TIMEOUT_MS -1'))

# ---- dimming
def dim():
    X = 'main/ui/ui_dim.c'
    m = lambda name, *p: lv('dim: ' + name, X, *p)
    u = lambda name, *p: lv('dim: ' + name, U, *p)
    m('never', ('>= DIM_AFTER_MS', '> 0xFFFFFFF0'))
    m('always', ('lv_disp_get_inactive_time(NULL) >= DIM_AFTER_MS', 'true'))
    m('too early', ('#define DIM_AFTER_MS   60000', '#define DIM_AFTER_MS   55000'))
    m('too late', ('#define DIM_AFTER_MS   60000', '#define DIM_AFTER_MS   63000'))
    m('not full brightness', ('#define BRIGHT_PERCENT 100', '#define BRIGHT_PERCENT 50'))
    m('dims to black', ('#define DIM_PERCENT    10', '#define DIM_PERCENT    0'))
    m('dims too little', ('#define DIM_PERCENT    10', '#define DIM_PERCENT    40'))
    m('no fade', ('#define FADE_MS        1000', '#define FADE_MS        50'))
    m('fade too slow', ('#define FADE_MS        1000', '#define FADE_MS        3000'))
    m('undershoots', ('s_level - step > DIM_PERCENT ? s_level - step : DIM_PERCENT', 's_level - step'))
    m('fades up', ('s_level - step > DIM_PERCENT ? s_level - step', 's_level + step > DIM_PERCENT ? s_level + step'))
    m('sent all the time', ('    if (level == s_level)\n        return;\n', ''))
    m('never sent', ('    if (s_set_brightness) s_set_brightness(level);\n', ''))
    m('crash without a callback', ('if (s_set_brightness) s_set', 's_set'))
    m('level forgotten', ('    s_level = level;\n', ''))
    m('touch does not wake', ('    if (!s_dimmed)\n        wake();\n    else\n', '    if (s_dimmed)\n'))
    m('dimmed is never cleared', ('    s_dimmed = false;\n', ''), ('s_dimmed = lv_disp', 's_dimmed |= lv_disp'))
    m('wakes only with the next tick', ('    set_level(BRIGHT_PERCENT);\n', '    if (!s_dimmed) return;\n'))
    m('input does not count', ('    ui_dim_keep_awake();\n    wake();\n', '    wake();\n'))
    m('input does not wake', ('    ui_dim_keep_awake();\n    wake();\n', '    ui_dim_keep_awake();\n'))
    m('first input always acts', ('return was_dimmed;', 'return false;'))
    m('input never acts', ('return was_dimmed;', 'return true;'))
    m('tells the state after waking', ('return was_dimmed;', 'return s_dimmed;'))
    m('keep awake does nothing', ('    lv_disp_trig_activity(NULL);\n', ''))
    m('not set at the start', ('    ui_dim_input();\n', ''))
    m('no timer', ('    lv_timer_create(tick_cb, TICK_MS, NULL);\n', ''))
    m('timer too slow', ('#define TICK_MS        50', '#define TICK_MS        500'))
    u('not started', ('    ui_dim_init();\n', ''))
    u('setup screen dims', ('        ui_dim_keep_awake();  // WiFi', '        ;  // WiFi'))
    u('menu never dims', ('if (HF_ui_screen_id == 4)\n        ui_dim', 'if (HF_ui_screen_id >= 4)\n        ui_dim'))
    u('home never dims', ('if (HF_ui_screen_id == 4)\n        ui_dim', 'if (HF_ui_screen_id != 5)\n        ui_dim'))
    u('wakes on release only', ('        post_input(INPUT_BUTTON, ev);  // wakes the display before the button is released\n', ''))
    u('button down counts as a press', ('        else if (in.event == BUTTON_PRESS_DOWN)\n', '        else if (false)\n'))
    u('press that wakes acts', ('            ignore_press = woken;\n', ''))
    u('every press ignored', ('            ignore_press = woken;\n', '            ignore_press = true;\n'))
    u('press after a wake ignored', ('            ignore_press = woken;\n', '            ignore_press |= woken;\n'), ('            ignore_press = false;\n', ''))
    u('lone release acts', ('if (!woken && !ignore_press)', 'if (!ignore_press)'))
    u('only the release is checked', ('if (!woken && !ignore_press)', 'if (!woken)'))
    u('turn that wakes acts', ('            if (!ignore_turn)\n', '            if (true)\n'))
    u('only one step ignored', ('            if (!ignore_turn)\n', '            if (!woken)\n'))
    u('knob ignored for ever', ('                ignore_turn = false;\n', '                ;\n'))
    u('knob ignored too long', ('#define WAKE_TURN_MS 400', '#define WAKE_TURN_MS 600'))
    u('knob ignored too short', ('#define WAKE_TURN_MS 400', '#define WAKE_TURN_MS 300'))
    u('time of waking not noted', ('                woken_at    = lv_tick_get();\n', ''))
    u('every step restarts the pause', ('            else if (lv_tick_elaps(woken_at) >= WAKE_TURN_MS)\n', '            else if (lv_tick_elaps(woken_at) < WAKE_TURN_MS)\n                woken_at = lv_tick_get();\n            else\n'))
    u('knob does not wake', ('bool woken = ui_dim_input();', 'bool woken = in.kind == INPUT_BUTTON && ui_dim_input();'))
    u('button does not wake', ('bool woken = ui_dim_input();', 'bool woken = in.kind == INPUT_KNOB && ui_dim_input();'))
    u('press ignored also ignores the knob', ('            if (!ignore_turn)\n', '            if (!ignore_turn && !ignore_press)\n'))

# ---- larger text
def font():
    g = lambda n, c, w, al, y: 'add_label(%s, %s, %s, %s, %s)' % (n, c, w, al, y)
    for name, old in (('title', 'FONT_SMALL, COL_TITLE, 240'), ('row 0', 'FONT_SMALL, 0x808080, 340, LV_ALIGN_CENTER, -122'), ('value', 'FONT_SMALL, COL_VALUE'), ('row 4', 'FONT_SMALL, 0x808080, 340, LV_ALIGN_CENTER, 120'), ('body', 'FONT_SMALL, 0xDDDDDD'), ('hint', 'FONT_SMALL, COL_TITLE, 310')):
        lv('font: menu %s small again' % name, M, (old, old.replace('FONT_SMALL', '&lv_font_montserrat_16')))
    for name, old in (('title', '&lv_font_montserrat_22, 0xFFFFFF, 240'), ('ident', '&lv_font_montserrat_22, 0xFFFFFF, 390'), ('detail', '&lv_font_montserrat_22, 0xAAAAAA, 390'), ('hint', '&lv_font_montserrat_22, 0xAAAAAA, 330')):
        lv('font: setup %s small again' % name, P, (old, old.replace('_22', '_16')))
    m = lambda n, *p: lv('font: ' + n, M, *p)
    m('all too large', ('#define FONT_SMALL (&lv_font_montserrat_22)', '#define FONT_SMALL (&lv_font_montserrat_32)'))
    m('menu one size too large', ('#define FONT_SMALL (&lv_font_montserrat_22)', '#define FONT_SMALL (&lv_font_montserrat_26)'))
    pass
    m('value too narrow', ('COL_VALUE, 420', 'COL_VALUE, 360'))
    m('hint too narrow', ('COL_TITLE, 310', 'COL_TITLE, 200'))
    m('hint too low on the lists', ('ring ? 292 : 380', 'ring ? 292 : 396'))
    m('hint over the last row', ('ring ? 292 : 380', 'ring ? 292 : 360'))
    m('hint too low on the ring', ('ring ? 292 : 380', 'ring ? 312 : 380'))
    m('hint over the value on the ring', ('ring ? 292 : 380', 'ring ? 276 : 380'))
    m('info too low', ('s_page == PAGE_INFO ? 118 : 205', 's_page == PAGE_INFO ? 170 : 205'))
    m('info too high', ('s_page == PAGE_INFO ? 118 : 205', 's_page == PAGE_INFO ? 40 : 205'))
    m('body over the heading', ('s_page == PAGE_INFO ? 118 : 205', 's_page == PAGE_INFO ? 118 : 180'))
    m('outer row over the next', ('340, LV_ALIGN_CENTER, 120', '340, LV_ALIGN_CENTER, 96'))
    q = lambda n, *p: lv('font: setup ' + n, P, *p)
    q('title over the QR code', ('LV_ALIGN_TOP_MID, 34)', 'LV_ALIGN_TOP_MID, 52)'))
    q('ident over the QR code', ('LV_ALIGN_TOP_MID, 338)', 'LV_ALIGN_TOP_MID, 324)'))
    q('ident wraps', ('0xFFFFFF, 390', '0xFFFFFF, 340'))
    q('ident over the edge', ('"%s   Code: %s"', '"%s           Code: %s"'))
    q('hint over the ident', ('LV_ALIGN_TOP_MID, 368)', 'LV_ALIGN_TOP_MID, 350)'))
    q('hint over the edge', ('LV_ALIGN_TOP_MID, 368)', 'LV_ALIGN_TOP_MID, 396)'))
    q('hint wraps', ('0xAAAAAA, 330', '0xAAAAAA, 240'))
    q('long hint again', ('"App: ESP BLE Provisioning', '"Use the ESP BLE Provisioning app'))
    q('one size too large', ('&lv_font_montserrat_22, 0xAAAAAA, 330', '&lv_font_montserrat_26, 0xAAAAAA, 330'))

# ---- modes, manual, frost protection
def mode():
    m = lambda n, *p: lv('mode: ' + n, M, *p)
    h = lambda n, *p: lv('mode: home ' + n, H, *p)
    u = lambda n, *p: lv('mode: input ' + n, U, *p)
    u('turn does nothing', ('KNOB_LEFT)\n    {\n        if (HF_ui_screen_id == 1) {\n            ui_homescreen_input();', 'KNOB_LEFT)\n    {\n        if (HF_ui_screen_id == 1) {\n            ;'))
    u('turn back does nothing', ('KNOB_RIGHT)\n    {\n        if (HF_ui_screen_id == 1) {\n            ui_homescreen_input();', 'KNOB_RIGHT)\n    {\n        if (HF_ui_screen_id == 1) {\n            ;'))
    u('press does nothing', ('        if (HF_ui_screen_id == 1)\n        {\n            ui_homescreen_input();', '        if (HF_ui_screen_id == 1)\n        {\n            ;'))
    u('press opens the menu', ('        if (HF_ui_screen_id == 1)\n        {\n            ui_homescreen_input();', '        if (HF_ui_screen_id == 1)\n        {\n            ui_homescreen_input(); ui_go_menu(true);'))
    u('turn opens the menu', ('KNOB_LEFT)\n    {\n        if (HF_ui_screen_id == 1) {\n            ui_homescreen_input();', 'KNOB_LEFT)\n    {\n        if (HF_ui_screen_id == 1) {\n            ui_homescreen_input(); ui_go_menu(true);'))
    h('hint is not shown', ('    s_hint       = true;\n', ''))
    h('hint stays', ('        s_hint = false;\n', '')); h('hint stays until the next reading', ('        s_hint = false;\n        show_note();', '        s_hint = false;'))
    h('hint too short', ('#define HINT_MS 3000', '#define HINT_MS 1000')); h('hint too long', ('#define HINT_MS 3000', '#define HINT_MS 6000')); h('hint time is not restarted', ('    s_hint_since = lv_tick_get();\n', '    if (!s_hint_since || lv_tick_elaps(s_hint_since) > 3500) s_hint_since = lv_tick_get();\n'))
    h('hint waits for the next reading', ('    s_hint_since = lv_tick_get();\n    show_note();\n', '    s_hint_since = lv_tick_get();\n'))
    h('reading removes the hint', ('    s_status_known = true;\n', '    s_status_known = true; s_hint = false;\n')); h('fault hides the hint', ('    if (s_hint) {\n', '    if (s_hint && st->sensor_ok) {\n'))
    h('status is not kept', ('    s_status       = *st;\n', '    if (!s_status_known) s_status = *st;\n')); h('no timer for the hint', ('    lv_timer_create(hint_cb, 200, NULL);\n', ''))
    h('hint over nothing known', ('    } else if (!s_status_known) {\n        text[0] = \'\\0\';\n', ''))
    h('off is not shown', ('st->off ? UI_ICON_OFF : ', '')); h('off has the home symbol colour', ('st->off ? COL_DIM : ', ''))
    h('calendar lit although not used', ('st->schedule && st->time_valid ?', 'st->time_valid ?')); h('calendar lit without a clock', ('st->schedule && st->time_valid ?', 'st->schedule ?')); h('clock missing although not needed', ('!st->time_valid && st->schedule', '!st->time_valid')); h('clock note never', ('!st->time_valid && st->schedule', 'false'))
    m('manual opens without editing', ('        edit_manual(MAN_SETPOINT);\n    }', '    }')); m('manual starts with the wrong temperature', ('#define MANUAL_SETPOINT 21.0f', '#define MANUAL_SETPOINT 20.0f')); m('manual starts with the wrong time', ('#define MANUAL_MIN      120', '#define MANUAL_MIN      150')); m('manual without limit', ('#define MANUAL_MIN_MAX  (24 * 60)', '#define MANUAL_MIN_MAX  (48 * 60)'))
    m('manual starts with the away temperature', ('st.mode == UI_MODE_SCHEDULE && !st.away ?', 'st.mode == UI_MODE_SCHEDULE ?')); m('manual ignores the set point in use', ('st.mode == UI_MODE_SCHEDULE && !st.away ? st.setpoint : MANUAL_SETPOINT', 'MANUAL_SETPOINT')); m('manual always starts with the set point in use', ('st.mode == UI_MODE_SCHEDULE && !st.away ? st.setpoint', 'true ? st.setpoint'))
    m('manual: first press starts at once', ('edit_manual(editing ? MAN_TIME : MAN_SETPOINT);', 'if (editing) { s_cbs.start_manual(s_man_setpoint, s_man_min); leave(); } else edit_manual(MAN_SETPOINT);')); m('manual: press on the temperature never goes on', ('edit_manual(editing ? MAN_TIME : MAN_SETPOINT);', 'edit_manual(MAN_SETPOINT);')); m('manual: skips the time', ('editing ? MAN_TIME : MAN_SETPOINT', 'editing ? MAN_START : MAN_SETPOINT'))
    m('manual: press on the time does not end it', ('                s_edit             = EDIT_NONE;\n                s_sel[PAGE_MANUAL] = MAN_START;', '                s_sel[PAGE_MANUAL] = MAN_START;')); m('manual: not on to start', ('                s_sel[PAGE_MANUAL] = MAN_START;\n', '')); m('manual: time cannot be edited again', ('            } else {\n                edit_manual(MAN_TIME);', '            } else {\n                ;'))
    m('manual: start is not passed on', ('if (s_cbs.start_manual) s_cbs.start_manual(s_man_setpoint, s_man_min);', ';')); m('manual: start passes on the old temperature', ('start_manual(s_man_setpoint, s_man_min)', 'start_manual(s_man_setpoint_before - 1, s_man_min)')); m('manual: start passes on hours', ('start_manual(s_man_setpoint, s_man_min)', 'start_manual(s_man_setpoint, s_man_min / 60)')); m('manual: start stays', ('s_cbs.start_manual(s_man_setpoint, s_man_min);\n            leave();', 's_cbs.start_manual(s_man_setpoint, s_man_min);'))
    m('manual: stop does nothing', ('if (s_cbs.stop_manual) s_cbs.stop_manual();', ';')); m('manual: stop stays', ('s_cbs.stop_manual();\n            leave();', 's_cbs.stop_manual();')); m('manual: stop and start swapped', ('        case MAN_START:\n            if (s_cbs', '        case MAN_STOP:\n            if (s_cbs')); m('manual: stop always offered', ('get_status().override_active ? MAN_COUNT : MAN_STOP;', 'MAN_COUNT;')); m('manual: stop never offered', ('get_status().override_active ? MAN_COUNT : MAN_STOP;', 'MAN_STOP;'))
    m('manual: left on stop when it runs out', ('        s_sel[PAGE_MANUAL] = MAN_START;  // it', '        ;  // it')); m('manual: does not open on stop', ('open_page(PAGE_MANUAL, MAN_STOP);', 'open_page(PAGE_MANUAL, MAN_START);')); m('manual: active one starts with 2 h', ('s_man_min      = (int)((st.override_remaining_s + 59) / 60);', 's_man_min      = MANUAL_MIN;')); m('manual: active one rounded down', ('s_man_min      = (int)((st.override_remaining_s + 59) / 60);', 's_man_min      = (int)(st.override_remaining_s / 60);')); m('manual: active one starts with 21', ('        s_man_setpoint = st.setpoint;\n        s_man_min      = (int)', '        s_man_setpoint = MANUAL_SETPOINT;\n        s_man_min      = (int)')); m('manual: can be 0 min', ('        if (s_man_min < 1) s_man_min = 1;\n', '')); m('manual: can open above a day', ('        if (s_man_min > MANUAL_MIN_MAX) s_man_min = MANUAL_MIN_MAX;\n', ''))
    m('manual: hold does not undo the temperature', ('            s_man_setpoint = s_man_setpoint_before;\n', '')); m('manual: hold does not undo the time', ('            s_man_min      = s_man_min_before;\n', '')); m('manual: hold undoes all', ('    s_man_setpoint_before = s_man_setpoint;\n', '    if (row == MAN_SETPOINT) s_man_setpoint_before = s_man_setpoint;\n')); m('manual: hold starts it', ('        if (s_page == PAGE_MANUAL) {\n            s_man_setpoint =', '        if (s_page == PAGE_MANUAL) {\n            s_cbs.start_manual(s_man_setpoint, s_man_min);\n            s_man_setpoint =')); m('manual: left alone, it starts', ('    if (!s_saving && lv_tick_elaps(s_last_input) >= IDLE_MS) {\n', '    if (!s_saving && lv_tick_elaps(s_last_input) >= IDLE_MS) {\n        if (s_page == PAGE_MANUAL) s_cbs.start_manual(s_man_setpoint, s_man_min);\n'))
    m('time: steps', ('min < 240 ? (min / 30 + 1) * 30', 'min < 180 ? (min / 30 + 1) * 30')); m('time: steps down', ('min <= 240 ? ((min', 'min <= 300 ? ((min')); m('time: steps down at 4 h', ('min <= 240 ? ((min', 'min < 240 ? ((min')); m('time: odd ones skip a step', ('((min + 29) / 30 - 1) * 30', '(min / 30 - 1) * 30')); m('time: down to 0', ('    if (min < 30) min = 30;\n', '')); m('time: above a day', ('return min > MANUAL_MIN_MAX ? MANUAL_MIN_MAX : min;', 'return min;')); m('time: odd hours', ('((min + 59) / 60 - 1) * 60', '(min / 60) * 60')); m('time and temperature swapped', ('        if (s_sel[s_page] == MAN_SETPOINT)\n            s_man', '        if (s_sel[s_page] != MAN_SETPOINT)\n            s_man')); m('temperature not limited', ('s_man_setpoint = step_setpoint(s_man_setpoint, step);', 's_man_setpoint += step * .5f;'))
    m('text: 1 h 0 min', ('    else if (min % 60)\n', '    else if (true)\n')); m('text: what is left rounded down', ('(st->override_remaining_s + 59) / 60)', 'st->override_remaining_s / 60)')); m('text: hours lost', ('        snprintf(buf, len, "%u h", min / 60);', '        snprintf(buf, len, "%u h", min);')); m('text: change is called start', ('? "Change" : "Start"', '? "Start" : "Start"')); m('text: start is called change', ('? "Change" : "Start"', '? "Change" : "Change"')); m('text: then, wrong mode', ('then[mode_now()]', 'then[0]')); m('text: hint of start', ('"Press to start\\nHold to go back"', '"Press to change\\nHold to go back"')); m('text: hint of stop', ('"Press to stop\\nHold to go back"', '"Press to change\\nHold to go back"')); m('text: hint for the time', ('"Turn to change\\nPress for the time"', '"Turn to change\\nPress when done"'))
    m('menu: manual shows nothing', ('                if (st.override_active)\n                    manual_text(buf, len, &st);\n                else\n', '')); m('menu: mode value', ('s_modes[mode_now()]);\n            } else', 's_modes[0]);\n            } else')); m('menu: frost value', ('get_status().frost ? "On" : "Off");\n            } else', '"On");\n            } else')); m('menu: mode opens frost', ('open_page(PAGE_MODE, mode_now());', 'open_page(PAGE_FROST, 0);'))
    m('menu: two items swapped', ('    MAIN_MANUAL,\n    MAIN_MODE,\n', '    MAIN_MODE,\n    MAIN_MANUAL,\n')); m('menu: snowflake for power', ('{UI_ICON_MENU_MODE,', '{UI_ICON_MENU_FROST,')); m('menu: same colour twice', ('0x2E9BD6, 0x8AD4FF', '0x1E9648, 0x5AD685'))
    m('mode: opens at the first', ('open_page(PAGE_MODE, mode_now());', 'open_page(PAGE_MODE, 0);')); m('mode: turning selects', ('            s_sel[s_page] = sel;\n    }\n    render();', '            s_sel[s_page] = sel;\n        if (s_page == PAGE_MODE) s_cbs.set_mode(s_sel[s_page]);\n    }\n    render();')); m('mode: not passed on', ('if (s_cbs.set_mode) s_cbs.set_mode(sel);', ';')); m('mode: wrong one', ('s_cbs.set_mode(sel);', 's_cbs.set_mode((sel + 1) % 3);')); m('mode: not saved, says so nowhere', ('s_cbs.set_mode(sel);\n                save_started();', 's_cbs.set_mode(sel);\n                s_page = PAGE_MAIN;')); m('mode: writes although in use', ('sel == (int)mode_now() && !get_status().override_active && !s_not_stored', 'false')); m('mode: the one in use does not end a manual one', ('&& !get_status().override_active && !s_not_stored', '&& !s_not_stored')); m('mode: no second try', ('&& !get_status().override_active && !s_not_stored', '&& !get_status().override_active')); m('mode: unknown ones crash or show up', ('return m < UI_MODES ? m : UI_MODE_SCHEDULE;', 'return m < UI_MODES ? m : UI_MODE_OFF;'))
    m('mode: in use not shown', ('sel == (int)mode_now() ? "In use, " : ""', '""')); m('mode: frost text wrong way round', ('else if (get_status().frost)\n                snprintf(buf, len, "%sfrost', 'else if (!get_status().frost)\n                snprintf(buf, len, "%sfrost')); m('mode: away text', ('"%sset to %.1f" DEG_C, used, UI_MENU_AWAY', '"%sset to %.0f" DEG_C, used, UI_MENU_AWAY')); m('mode: rows', ('{"Schedule", "Away", "Off"}', '{"Schedule", "Off", "Away"}')); m('mode: one row short', ('return UI_MODES;', 'return UI_MODES - 1;'))
    m('frost: opens at the wrong one', ('get_status().frost ? FROST_ON : FROST_OFF', 'get_status().frost ? FROST_OFF : FROST_ON')); m('frost: wrong way round', ('s_cbs.set_frost(sel == FROST_ON);', 's_cbs.set_frost(sel != FROST_ON);')); m('frost: not passed on', ('if (s_cbs.set_frost) s_cbs.set_frost(sel == FROST_ON);', ';')); m('frost: writes although in use', ('(sel == FROST_ON) == get_status().frost && !s_not_stored', 'false')); m('frost: no second try', ('== get_status().frost && !s_not_stored', '== get_status().frost')); m('frost: in use not shown', ('(sel == FROST_ON) == get_status().frost ? "In use, " : ""', '""')); m('frost: rows', ('i == FROST_ON ? "On" : "Off"', 'i == FROST_ON ? "Off" : "On"')); m('frost: sets the mode', ('s_cbs.set_frost(sel == FROST_ON);', 's_cbs.set_mode(sel);')); m('frost: texts swapped', ('            if (sel == FROST_ON)\n', '            if (sel != FROST_ON)\n'))

def control3():
    mut = control_mut
    C, T_, W_ = 'main/ThermostatControl.cpp', 'components/thermostat/thermostat.cpp', 'main/ControlServer.cpp'
    t = lambda n, *p: mut('mode: ' + n, T_, *p); c = lambda n, *p: mut('mode: ' + n, C, *p); w = lambda n, *p: mut('mode: web ' + n, W_, *p)
    t('off still follows the schedule', ('    if (m_mode == Mode::OFF) {\n', '    if (false) {\n')); t('away follows the schedule', ('    if (m_mode == Mode::AWAY) {\n', '    if (false) {\n')); t('away and off swapped', ('if (m_mode == Mode::OFF) {', 'if (m_mode == Mode::AWAY) {'), ('    if (m_mode == Mode::AWAY) {\n        out_away = true;\n        return', '    if (m_mode == Mode::OFF) {\n        out_away = true;\n        return'))
    t('frost protection always', ('out_heat = m_frost;', 'out_heat = true;')); t('frost protection never', ('out_heat = m_frost;', 'out_heat = false;')); t('frost protection the wrong way round', ('out_heat = m_frost;', 'out_heat = !m_frost;')); t('frost protection for every mode', ('    out_heat = true;\n', '    out_heat = m_frost;\n')); t('heat is ignored', ('if (!temp || !heat) {', 'if (!temp) {')); t('no reading is ignored', ('if (!temp || !heat) {', 'if (!heat) {'))
    t('off blocks manual', ('    s.off                  =', '    if (m_mode == Mode::OFF) s.override_active = false;\n    s.off                  =')); t('frost temperature', ('        return FROST_SETPOINT;', '        return FROST_SETPOINT + 1;')); t('away temperature', ('    if (m_mode == Mode::AWAY) {\n        out_away = true;\n        return AWAY_SETPOINT;', '    if (m_mode == Mode::AWAY) {\n        out_away = true;\n        return AWAY_SETPOINT + 1;')); t('away is home', ('    if (m_mode == Mode::AWAY) {\n        out_away = true;', '    if (m_mode == Mode::AWAY) {\n        out_away = false;'))
    t('mode comes before manual', ('    if (m_override_until > 0) {\n        out_away = false;', '    if (m_override_until > 0 && m_mode != Mode::OFF) {\n        out_away = false;')); t('mode does not end manual', ('    if (!keep_override)\n', '    if (false)\n')); t('only a new mode ends manual', ('    m_mode = mode;\n    if (!keep_override)\n', '    bool same = m_mode == mode; m_mode = mode;\n    if (!keep_override && !same)\n')); t('mode is not set', ('    m_mode = mode;\n', '')); t('frost is not set', ('    m_frost = on;\n', '')); t('off by default', ('m_mode(Mode::SCHEDULE)', 'm_mode(Mode::OFF)')); t('no frost protection by default', ('m_frost(true)', 'm_frost(false)'))
    t('off also while manual', ('m_mode == Mode::OFF && !s.override_active', 'm_mode == Mode::OFF')); t('status: frost', ('    s.frost                = m_frost;\n', '')); t('status: mode', ('    s.mode                 = m_mode;\n', '')); t('status: off', ('    s.off                  = m_mode == Mode::OFF && !s.override_active;\n', '')); t('manual counts as away', ('    if (m_override_until > 0) {\n        out_away = false;', '    if (m_override_until > 0) {\n        out_away = true;')); t('manual not limited', ('    if (setpoint > MAX_SETPOINT) setpoint = MAX_SETPOINT;\n', '')); t('manual not limited below', ('    if (setpoint < MIN_SETPOINT) setpoint = MIN_SETPOINT;\n', ''))
    c('not stored', ('    return store(NVS_MODE, (int32_t)mode);', '    return true;')); c('stored under the wrong name', ('store(NVS_MODE, (int32_t)mode)', 'store(NVS_FROST, (int32_t)mode)')); c('store failure hidden', ('    return store(NVS_MODE, (int32_t)mode);', '    store(NVS_MODE, (int32_t)mode); return true;')); c('only applied if it could be stored', ('    m_th.set_mode(mode, keep_override);\n', '    if (store(NVS_MODE, (int32_t)mode)) m_th.set_mode(mode, keep_override);\n')); c('not logged', ('    m_log.add(src, LogEvt::MODE_SELECT, (uint16_t)mode);\n', '')); c('logged as the web', ('m_log.add(src, LogEvt::MODE_SELECT', 'm_log.add(LogSrc::WEB, LogEvt::MODE_SELECT')); c('value not logged', ('LogEvt::MODE_SELECT, (uint16_t)mode', 'LogEvt::MODE_SELECT, 0'))
    c('frost not stored', ('    bool ok = store(NVS_FROST, on);', '    bool ok = true;')); c('frost store failure hidden', ('    bool ok = store(NVS_FROST, on);', '    store(NVS_FROST, on); bool ok = true;')); c('frost not applied', ('    m_th.set_frost(on);\n', '')); c('frost not logged', ('    m_log.add(src, LogEvt::FROST_SELECT, on);\n', '')); c('frost value not logged', ('LogEvt::FROST_SELECT, on', 'LogEvt::FROST_SELECT, 0')); c('not loaded', ('        nvs_get_i32(h, NVS_MODE, &mode);\n', '')); c('frost not loaded', ('        nvs_get_i32(h, NVS_FROST, &frost);\n', '')); c('unknown mode taken over', ('if (mode >= 0 && mode < Thermostat::NUM_MODES)', 'if (true)')); c('off not taken over', ('mode < Thermostat::NUM_MODES)', 'mode < Thermostat::NUM_MODES - 1)')); c('negative mode taken over', ('mode >= 0 && ', '')); c('frost off without a stored value', ('int32_t      frost  = 1;', 'int32_t      frost  = 0;')); c('frost: only 1 counts as on', ('set_frost(frost != 0)', 'set_frost(frost == 1)')); c('mode by default away', ('(int32_t)Thermostat::Mode::SCHEDULE;', '(int32_t)Thermostat::Mode::AWAY;'))
    c('waiting manual request survives off on the web', ('    m_mode_changes++;\n    return apply_mode', '    return apply_mode')); c('waiting manual request is not checked', ('bool valid = r.order == m_mode_changes;', 'bool valid = true;')); c('order taken when handled', ('    r.order   = m_mode_changes;\n    send(r);', '    r.order   = 0;\n    send(r);')); c('manual dropped is logged', ('            if (valid)\n                m_log.add', '            m_log.add'.replace('            m_log', '            if (true)\n                m_log'))); c('manual after a menu mode is dropped', ('            m_save_state = apply_mode(r.src,', '            m_mode_changes++; m_save_state = apply_mode(r.src,')); c('checked outside the lock', ('            xSemaphoreTake(m_save_mutex, portMAX_DELAY);\n            bool valid = r.order == m_mode_changes;\n', '            bool valid = r.order == m_mode_changes;\n            for (volatile int k = 0; k < 3000; k++) ;\n            xSemaphoreTake(m_save_mutex, portMAX_DELAY);\n'))
    c('menu: mode not applied', ('m_save_state = apply_mode(r.src, (Thermostat::Mode)r.idx) ? SaveState::OK : SaveState::FAILED;', 'm_save_state = SaveState::OK;')); c('menu: mode failure hidden', ('apply_mode(r.src, (Thermostat::Mode)r.idx) ? SaveState::OK : SaveState::FAILED', 'apply_mode(r.src, (Thermostat::Mode)r.idx) ? SaveState::OK : SaveState::OK')); c('menu: frost not applied', ('m_save_state = set_frost(r.src, r.idx) ? SaveState::OK : SaveState::FAILED;', 'm_save_state = SaveState::OK;')); c('menu: frost failure hidden', ('set_frost(r.src, r.idx) ? SaveState::OK : SaveState::FAILED', 'set_frost(r.src, r.idx) ? SaveState::OK : SaveState::OK')); c('menu: mode always off', ('    r.idx     = (uint8_t)mode;\n    m_mode_changes++;\n    send_save', '    r.idx     = 2;\n    m_mode_changes++;\n    send_save')); c('menu: frost always on', ('    r.idx     = on;\n    send_save', '    r.idx     = 1;\n    send_save'))
    c('manual: not limited in time', ('m_th.set_override(r.value, r.hours)', 'm_th.set_override(r.value, 1000)')); c('manual: not logged', ('                m_log.add(r.src, LogEvt::OVERRIDE_SET, tenths(r.value));', '                ;')); c('manual: stop does nothing', ('                m_th.clear_override();\n', '')); c('manual: stop not logged', ('                m_log.add(r.src, LogEvt::OVERRIDE_CLEAR);\n', '')); c('manual: end not logged', ('        m_log.add(LogSrc::SCHED, LogEvt::OVERRIDE_END);', '        ;')); c('a new mode is logged as home or away too', (' && st.th.mode == before.mode)', ')')); c('the schedule no longer logs home and away', (' && st.th.mode == before.mode)', ' && false)'))
    w('mode limit', ('"mode", Thermostat::NUM_MODES - 1', '"mode", Thermostat::NUM_MODES')); w('off cannot be selected', ('"mode", Thermostat::NUM_MODES - 1', '"mode", Thermostat::NUM_MODES - 2')); w('mode failure hidden', ('if (!server_from_req(req)->mode_set((Thermostat::Mode)mode))', 'server_from_req(req)->mode_set((Thermostat::Mode)mode); if (false)')); w('mode not set', ('if (!server_from_req(req)->mode_set((Thermostat::Mode)mode))', 'if (false)')); w('frost failure hidden', ('if (!server_from_req(req)->frost_set(value))', 'server_from_req(req)->frost_set(value); if (false)')); w('frost not set', ('if (!server_from_req(req)->frost_set(value))', 'if (false)')); w('frost takes numbers', ('cJSON_IsBool(on);', 'cJSON_IsBool(on) || cJSON_IsNumber(on);')); w('frost takes anything', ('cJSON_IsBool(on);', 'true;')); w('frost the wrong way round', ('cJSON_IsTrue(on);', '!cJSON_IsTrue(on);'))
    w('status: off', ('st.th.off ? "true" : "false"', 'st.th.off ? "false" : "true"')); w('status: frost', ('st.th.frost ? "true" : "false"', 'st.th.frost ? "true" : "true"')); w('status: mode', ('(int)st.th.mode,', '0,')); w('status cut off', ('char buf[512];\n    snprintf(buf, sizeof(buf),\n             "{\\"primary', 'char buf[160];\n    snprintf(buf, sizeof(buf),\n             "{\\"primary')); w('frost and mode swapped', ('{"/api/mode", HTTP_POST, mode_post_handler, this}', '{"/api/mode", HTTP_POST, frost_post_handler, this}'))

def bar():
    B_ = 'main/ui/screens/ui_set_bar.c'
    b = lambda n, *p: lv('bar: ' + n, B_, *p); h = lambda n, *p: lv('bar: ' + n, H, *p); m = lambda n, *p: lv('bar: menu ' + n, M, *p)
    b('starts elsewhere', ('#define BAR_START   180', '#define BAR_START   170')); b('not up to 3 o\'clock', ('#define BAR_SPAN    180', '#define BAR_SPAN    160')); b('beyond 3 o\'clock', ('#define BAR_SPAN    180', '#define BAR_SPAN    190')); b('the wrong way round', ('lv_arc_set_angles(bar, BAR_START, BAR_START + len);', 'lv_arc_set_angles(bar, 360 - len, 360);')); b('lower half', ('#define BAR_START   180', '#define BAR_START   0'))
    b('too thick', ('#define BAR_WIDTH   9', '#define BAR_WIDTH   16')); b('too thin', ('#define BAR_WIDTH   9', '#define BAR_WIDTH   4')); b('too small', ('#define BAR_SIZE    458', '#define BAR_SIZE    444')); b('over the edge', ('#define BAR_SIZE    458', '#define BAR_SIZE    466')); b('length does not change', ('BAR_MIN + (BAR_SPAN - BAR_MIN) * tenths / range;', '90;')); b('always full', ('BAR_MIN + (BAR_SPAN - BAR_MIN) * tenths / range;', 'BAR_SPAN;')); b('nothing at the lowest', ('#define BAR_MIN     2 ', '#define BAR_MIN     0 ')); b('angles never set', ('    lv_arc_set_angles(bar, BAR_START, BAR_START + len);\n', '    (void)len;\n'))
    b('colour does not change', ('BAR_HUE_MIN + (BAR_HUE_MAX - BAR_HUE_MIN) * tenths / range;', 'BAR_HUE_MIN;')); b('red to blue', ('#define BAR_HUE_MIN 220', '#define BAR_HUE_MIN 360'), ('#define BAR_HUE_MAX 360', '#define BAR_HUE_MAX 220')); b('through green', ('#define BAR_HUE_MAX 360', '#define BAR_HUE_MAX 0')); b('not up to red', ('#define BAR_HUE_MAX 360', '#define BAR_HUE_MAX 320')); b('not from blue', ('#define BAR_HUE_MIN 220', '#define BAR_HUE_MIN 260')); b('pale', ('85, 100), LV_PART_INDICATOR', '40, 100), LV_PART_INDICATOR')); b('dark', ('85, 100), LV_PART_INDICATOR', '85, 50), LV_PART_INDICATOR')); b('red is blue again', ('hue % 360, 85', '(hue == 360 ? 220 : hue), 85'))
    b('whole degrees only', ('* 10.0f);\n    int range', '* 1.0f) * 10;\n    int range')); b('not limited above', ('LV_CLAMP(UI_SET_BAR_MIN, setpoint, UI_SET_BAR_MAX)', 'LV_MAX(UI_SET_BAR_MIN, setpoint)')); b('not limited below', ('LV_CLAMP(UI_SET_BAR_MIN, setpoint, UI_SET_BAR_MAX)', 'LV_MIN(UI_SET_BAR_MAX, setpoint)'))
    b('not cleared when switched off', ('empty ? LOOK_EMPTY : tenths;', 'tenths;'), ('    if (empty) return;\n', '')); b('not back after off', ('    lv_obj_set_user_data(bar, (void *)(intptr_t)look);\n', '    if (!empty) lv_obj_set_user_data(bar, (void *)(intptr_t)look);\n')); b('drawn again all the time', ('    if (look == (int)(intptr_t)lv_obj_get_user_data(bar)) return;\n', '')); b('drawn only once', ('    if (look == (int)(intptr_t)lv_obj_get_user_data(bar)) return;\n', '    if (lv_obj_get_user_data(bar) != (void *)(intptr_t)LOOK_EMPTY) return;\n')); b('off and 5 degrees mixed up', ('#define LOOK_EMPTY -1', '#define LOOK_EMPTY 0')); b('hidden', ('empty ? LV_OPA_TRANSP : LV_OPA_COVER', 'LV_OPA_TRANSP')); b('a stub is left when off', ('empty ? LV_OPA_TRANSP : LV_OPA_COVER', 'LV_OPA_COVER')); b('shown before the first reading', ('    lv_obj_set_style_arc_opa(bar, LV_OPA_TRANSP, LV_PART_INDICATOR);\n', '')); b('no track', ('lv_color_hex(COL_BAR), LV_PART_MAIN', 'lv_color_black(), LV_PART_MAIN')); b('bright track', ('#define COL_BAR 0x282828', '#define COL_BAR 0x606060')); b('off-centre', ('    lv_obj_center(bar);\n', '')); b('one state for both bars', ('    if (look == (int)(intptr_t)lv_obj_get_user_data(bar)) return;\n', '    static int last = -1; if (look == last) return; last = look;\n'))
    h('never drawn', ('    ui_set_bar_show(s_bar, st->setpoint, st->off);\n', '')); h('shown while off', ('st->setpoint, st->off)', 'st->setpoint, false)')); h('follows the temperature', ('ui_set_bar_show(s_bar, st->setpoint,', 'ui_set_bar_show(s_bar, st->temperature,'))
    m('never shown', ('bool show = s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;', 'bool show = false;')); m('not on manual', ('s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;', 's_page == PAGE_WINDOW;')); m('not on the heating time', ('s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;', 's_page == PAGE_MANUAL;')); m('also in the list', ('s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;', 's_page == PAGE_MANUAL || s_page == PAGE_WINDOW || s_page == PAGE_SCHEDULE;')); m('on all but the ring', ('s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;', 's_page != PAGE_MAIN;')); m('on the ring', ('s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;', 's_page == PAGE_MAIN || s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;')); m('on the mode page', ('s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;', 's_page == PAGE_MODE || s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;')); m('on the info page', ('s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;', 's_page == PAGE_INFO || s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;')); m('stays', ('    if (show == lv_obj_has_flag(s_bar, LV_OBJ_FLAG_HIDDEN)) {', '    if (show && lv_obj_has_flag(s_bar, LV_OBJ_FLAG_HIDDEN)) {')); m('shown at first', ('    lv_obj_add_flag(s_bar, LV_OBJ_FLAG_HIDDEN);\n', ''))
    m('shows the set point in use', ('s_page == PAGE_MANUAL ? s_man_setpoint : s_win.setpoint, false', 'get_status().setpoint, false')); m('wrong page\'s value', ('s_page == PAGE_MANUAL ? s_man_setpoint : s_win.setpoint', 's_page != PAGE_MANUAL ? s_man_setpoint : s_win.setpoint')); m('stored value of the heating time', ('s_man_setpoint : s_win.setpoint, false', 's_man_setpoint : s_win_stored.setpoint, false')); m('empty if the heating time is off', ('s_win.setpoint, false)', 's_win.setpoint, s_page == PAGE_WINDOW && !s_win.enabled)')); m('only while editing', ('s_win.setpoint, false)', 's_win.setpoint, s_edit == EDIT_NONE)')); m('follows only with the timer', ('    draw_position(ring ? 0 : n);\n    draw_bar();', '    draw_position(ring ? 0 : n);\n    { static int k; if (k++ % 2) draw_bar(); }')); m('old value while editing', ('s_page == PAGE_MANUAL ? s_man_setpoint :', 's_page == PAGE_MANUAL ? s_man_setpoint_before :'))
    m('position under it', ('#define POS_SIZE_BAR 432', '#define POS_SIZE_BAR 452')); m('position not moved', ('show ? POS_SIZE_BAR : POS_SIZE, show ? POS_SIZE_BAR : POS_SIZE', 'POS_SIZE, POS_SIZE')); m('position stays inside', ('show ? POS_SIZE_BAR : POS_SIZE, show ? POS_SIZE_BAR : POS_SIZE', 'POS_SIZE_BAR, POS_SIZE_BAR')); m('position an ellipse', ('show ? POS_SIZE_BAR : POS_SIZE, show ? POS_SIZE_BAR : POS_SIZE', 'show ? POS_SIZE_BAR : POS_SIZE, POS_SIZE')); m('title into it', ('ring ? 162 : 36', 'ring ? 162 : 10'))
    h('humidity under the bar', ('#define X_SIDE   326', '#define X_SIDE   338')); h('digits into the symbols', ('#define X_INT    236', '#define X_INT    250')); h('values into their symbols', ('(X_SIDE + 41)', '(X_SIDE + 30)'))
    i = lambda n, *p: lv('snowflake: ' + n, H, *p)
    i('always shown', ('st->frost ? UI_ICON_FROST : ""', 'UI_ICON_FROST')); i('never shown', ('st->frost ? UI_ICON_FROST : ""', '""')); i('the wrong way round', ('st->frost ? UI_ICON_FROST : ""', 'st->frost ? "" : UI_ICON_FROST')); i('only while off', ('st->frost ? UI_ICON_FROST', 'st->frost && st->off ? UI_ICON_FROST')); i('only while heating', ('st->frost ? UI_ICON_FROST', 'st->frost && st->heating ? UI_ICON_FROST')); i('lit whenever it heats', ('st->off && st->heating ? COL_FROST ', 'st->heating ? COL_FROST ')); i('lit whenever off', ('st->off && st->heating ? COL_FROST ', 'st->off ? COL_FROST ')); i('never lit', ('st->off && st->heating ? COL_FROST ', 'false ? COL_FROST ')); i('always lit', ('st->off && st->heating ? COL_FROST ', 'true ? COL_FROST ')); i('not grey', ('#define COL_FROST_IDLE  0x707070', '#define COL_FROST_IDLE  0x1E96FF')); i('wrong colour', ('#define COL_FROST       0x7FD8FF', '#define COL_FROST       0xFF5A14')); i('wrong symbol', ('st->frost ? UI_ICON_FROST', 'st->frost ? UI_ICON_FLOOR')); i('over the Wi-Fi symbol', ('#define Y_FROST  256', '#define Y_FROST  240')); i('into the set point', ('#define Y_FROST  256', '#define Y_FROST  266')); i('beside the Wi-Fi symbol', ('X_SIDE + 3, Y_FROST', 'X_SIDE + 43, Y_FROST')); i('text is back', ('"%s Off", sensor', '"%s Off, frost", sensor')); i('off shows the set point', ('    if (st->off)\n        snprintf(set', '    if (false)\n        snprintf(set')); i('set point line into the symbols', ('#define Y_SET    290', '#define Y_SET    302')); i('symbols into the note', ('#define ICON_Y   333', '#define ICON_Y   345'))

def hkmenu():
    m = lambda n, *p: lv('homekit menu: ' + n, M, *p)
    m('QR code drawn off (found by the tests)', ('s_qr_buf + QR_PALETTE + y *', 's_qr_buf + QR_BYTES - (QR_PX - y) *')); m('QR code inverted', ('if (dark) row', 'if (!dark) row')); m('QR code mirrored', ('0x80 >> x % 8);\n                else', '1 << x % 8);\n                else')); m('QR code without a border', ('#define QR_QUIET 4', '#define QR_QUIET 0')); m('QR code turned', ('qrcodegen_getModule(hk->qr, mx / scale, my / scale);', 'qrcodegen_getModule(hk->qr, my / scale, mx / scale + 1);')); m('QR code never drawn', ('if (show && strcmp(shown, hk->code) != 0) {', 'if (false) {')); m('QR code drawn all the time', ('if (show && strcmp(shown, hk->code) != 0) {', 'if (show) {')); m('QR code of the first code', ('if (show && strcmp(shown, hk->code) != 0) {', 'if (show && !shown[0]) {')); m('QR code stays', ('if (s_qr && show == lv_obj_has_flag(s_qr', 'if (s_qr && show && show == lv_obj_has_flag(s_qr')); m('QR code when paired', ('hk->state == HOMEKIT_UNPAIRED && hk->qr', 'hk->state != HOMEKIT_NO_WIFI && hk->qr')); m('QR code on every page', ('show = s_page == PAGE_HOMEKIT && hk', 'show = hk')); m('QR code too low', ('lv_obj_align(s_qr, LV_ALIGN_CENTER, 0, -32);', 'lv_obj_align(s_qr, LV_ALIGN_CENTER, 0, -20);')); m('QR code without data', (' && hk->qr && s_qr;', ' && s_qr;'))
    m('code not shown', ('    if (qr) snprintf(head, sizeof(head), "%s", hk.code);\n', '')); m('code over the QR code', ('qr ? 120 : -60', '-60')); m('code too low', ('qr ? 120 : -60', 'qr ? 150 : -60')); m('headings low everywhere', ('qr ? 120 : -60', '120')); m('code not shown without the QR code', ('            if (!qr) {\n', '            if (false) {\n'))
    m('cannot be found', ('    if (page == PAGE_HOMEKIT && s_cbs.open_pairing)\n        s_cbs.open_pairing();\n', '')); m('can be found from every page', ('if (page == PAGE_HOMEKIT && s_cbs.open_pairing)', 'if (s_cbs.open_pairing)')); m('removes without asking', ('                open_page(PAGE_UNPAIR, UNPAIR_CANCEL);', '                s_cbs.remove_pairing();')); m('remove is selected first', ('open_page(PAGE_UNPAIR, UNPAIR_CANCEL)', 'open_page(PAGE_UNPAIR, UNPAIR_REMOVE)')); m('cancel removes', ('sel == UNPAIR_REMOVE && s_cbs', 'sel == UNPAIR_CANCEL && s_cbs')); m('never removes', ('sel == UNPAIR_REMOVE && s_cbs.remove_pairing', 'false')); m('removing can be pressed again', ('else if (state != HOMEKIT_REMOVING)\n', 'else\n')); m('hold removes', ('        s_page = s_parent[s_page];\n    }\n    render();', '        if (s_page == PAGE_UNPAIR) s_cbs.remove_pairing();\n        s_page = s_parent[s_page];\n    }\n    render();')); m('turning removes', ('            s_sel[s_page] = sel;\n    }\n    render();', '            s_sel[s_page] = sel;\n        if (s_page == PAGE_UNPAIR && sel) s_cbs.remove_pairing();\n    }\n    render();')); m('asks although not paired', ('if (state == HOMEKIT_PAIRED)\n                open', 'if (state != HOMEKIT_REMOVING)\n                open')); m('back to the menu after removing', ('            s_page = PAGE_HOMEKIT;\n', '            s_page = PAGE_MAIN;\n')); m('unpair goes back to the menu', ('[PAGE_UNPAIR] = PAGE_HOMEKIT', '[PAGE_UNPAIR] = PAGE_MAIN'))
    m('wrong state', ('[HOMEKIT_NO_WIFI] = "Needs WiFi"', '[HOMEKIT_NO_WIFI] = "Starting"')); m('paired and not paired swapped', ('[HOMEKIT_UNPAIRED] = "Not paired", [HOMEKIT_PAIRED] = "Paired"', '[HOMEKIT_UNPAIRED] = "Paired", [HOMEKIT_PAIRED] = "Not paired"')); m('hint when paired', ('"Press to remove pairing\\nHold to go back"', '"Press to go back"')); m('hint with the code', ('"Scan with the Home app\\nPress to go back"', '"Press to go back"')); m('paired is not green', ('"Add more people\\nin the Home app");\n            *color = COL_OK;', '"Add more people\\nin the Home app");')); m('failed is not red', ('            *color = COL_BAD;\n            break;\n    }', '            break;\n    }')); m('restart not mentioned', ('"From all phones. Then it restarts"', '"From all phones"')); m('crash without callbacks', ('if (s_cbs.get_homekit) s_cbs', 's_cbs')); m('wrong symbol', ('{UI_ICON_MENU_HOMEKIT,', '{UI_ICON_MENU_WIFI,')); m('opens Wi-Fi status', ('open_page(PAGE_HOMEKIT, 0);', 'open_page(PAGE_WIFI, 0);')); m('hint of the ring too wide again', ('"Press: open\\nHold: home"', '"Press to select\\nHold to go home"'))

def hk():
    K, C, T_ = 'main/HomeKit.cpp', 'main/ThermostatControl.cpp', 'components/thermostat/thermostat.cpp'
    k = lambda n, *p: control_mut('homekit: ' + n, K, *p, suite='homekit'); c = lambda n, *p: control_mut('homekit: ' + n, C, *p, suite='homekit')
    k('does not wait for Wi-Fi', ('    while (!m_connected())', '    while (false)')); k('requests from before the start are kept', ('bool open = m_open_wanted.exchange(false), remove = m_remove_wanted.exchange(false);\n    if (m_state != HOMEKIT_UNPAIRED)\n        return;', 'if (m_state != HOMEKIT_UNPAIRED)\n        return;\n    bool open = m_open_wanted.exchange(false), remove = m_remove_wanted.exchange(false);'), ('        m_open_wanted   = false;  // from before the start\n        m_remove_wanted = false;\n', '')); k('failure not shown', ('        m_state = HOMEKIT_FAILED;\n    }\n\n    // Task', '    }\n\n    // Task')); k('first state is not sent', ('// or paired, see status()\n        m_control.request_refresh();', '// or paired, see status()')); k('open while paired', ('if (open && !m_paired)', 'if (open)')); k('never open', ('if (open && !m_paired)', 'if (false)')); k('remove although not paired', ('if (remove && m_paired)', 'if (remove)')); k('remove does nothing', ('if (remove && m_paired)', 'if (false)')); k('removing not shown', ('        m_state = HOMEKIT_REMOVING;\n', '')); k('failed removal stays', ('            m_state = HOMEKIT_UNPAIRED;\n    }\n}', '            ;\n    }\n}')); k('paired not shown', ('        out->state = HOMEKIT_PAIRED;\n', '        ;\n')); k('code shown before the start', ('    if (out->state != HOMEKIT_UNPAIRED)\n        return;\n', '')); k('menu requests never handled', ('    handle_menu();\n\n', ''))
    k('same digits allowed', ('code % 11111111 == 0 || ', '')); k('12345678 allowed', ('code == 12345678 || ', '')); k('87654321 allowed', (' || code == 87654321', '')); k('code length', ('strlen(s) != 10 || ', '')); k('code dashes', (" || s[3] != '-' || s[6] != '-'", '')); k('code digits', ("if (s[i] < '0' || s[i] > '9')\n            return false;", '')); k('id length', ('    if (strlen(s) != 4)\n        return false;\n', '')); k('id characters', ("        if (!(*s >= '0' && *s <= '9') && !(*s >= 'A' && *s <= 'Z'))\n            return false;\n", '        ;\n')); k('stored code not checked', (' && code_valid(m_code) &&', ' &&')); k('stored id not checked', (' && id_valid(m_setup_id);', ';')); k('new code every time', ('    if (!ok)\n    {\n        uint32_t code;', '    if (true)\n    {\n        uint32_t code;')); k('some codes more likely', ('code >= 4200000000u || ', '')); k('new code not checked', (' || code_too_simple(code % 100000000));', ');')); k('new code too long', ('        code %= 100000000;\n', '')); k('store failure hidden', ('    nvs_close(h);\n    return ok;\n}\n\nvoid HomeKit::make_qr', '    nvs_close(h);\n    return true;\n}\n\nvoid HomeKit::make_qr')); k('id not random over all', ('esp_random() % 36', 'esp_random() % 26')); k('code logged', ('    make_qr();\n\n', '    make_qr(); ESP_LOGI(TAG, "%s", m_code);\n\n')); k('QR code of another kind', ('m_setup_id, false, HAP_CID_THERMOSTAT)', 'm_setup_id, false, (hap_cid_t)8)')); k('QR code says it needs Wi-Fi', ('m_setup_id, false, HAP_CID', 'm_setup_id, true, HAP_CID')); k('no QR code', ('        m_qr = s_qr;\n', '        ;\n')); k('code not given to the SDK', ('    hap_set_setup_code(m_code);\n', '')); k('id not given to the SDK', ('    hap_set_setup_id(m_setup_id);\n', ''))
    k('version', ("    if (*version == 'v')\n        version++;\n", '')); k('version of a hash', ('"%u.%u.%u", &a, &b, &c) < 2)', '"%u.%u.%u", &a, &b, &c) < 1)')); k('events ignored', ('    hap_register_event_handler(event);\n', '')); k('paired at the start not noticed', ('    m_paired = hap_get_paired_controller_count() > 0;\n\n', '')); k('paired is never ended', ('if (event == HAP_EVENT_CTRL_PAIRED || event == HAP_EVENT_CTRL_UNPAIRED)', 'if (event == HAP_EVENT_CTRL_PAIRED)')); k('one removed counts as all', ('s_homekit->m_paired = hap_get_paired_controller_count() > 0;', 's_homekit->m_paired = event == HAP_EVENT_CTRL_PAIRED;')); k('name of the SDK on the network', ('    mdns_hostname_set(host);\n', '')); k('change of services not announced', ('    check_database_version();\n\n', '')); k('announced every time', ('if (!known || stored != DATABASE_VERSION)', 'if (true)'), ('bool ok = !known;', 'bool ok = false;')); k('announced only if it is ready at once', ('i < 20 && !ok', 'i < 1 && !ok')); k('announced on the first start', ('bool ok = !known;', 'bool ok = false;')); k('name not unique', ('UNIQUE_NAME;', 'UNIQUE_SSID;')); k('few notifications', ('    cfg.max_event_notif_chars = MAX_NOTIFICATIONS;\n', '')); k('start failure hidden', ('    if (hap_start() != HAP_SUCCESS)\n        return false;\n', '    hap_start();\n')); k('init failure hidden', ('    if (hap_init(HAP_TRANSPORT_WIFI) != HAP_SUCCESS)\n        return false;\n', '    hap_init(HAP_TRANSPORT_WIFI);\n')); k('cooling offered', ('target_modes[]  = {MODE_OFF, MODE_HEAT, MODE_AUTO};', 'target_modes[]  = {MODE_OFF, MODE_HEAT, MODE_COOL, MODE_AUTO};')); k('temperature limits of the SDK', ('    hap_char_float_set_constraints(m_temperature, MIN_TEMPERATURE, MAX_TEMPERATURE, 0.1f);\n', '')); k('set point limits of the SDK', ('    hap_char_float_set_constraints(m_setpoint, Thermostat::MIN_SETPOINT, Thermostat::MAX_SETPOINT, 0.5f);\n', '')); k('Fahrenheit offered', ('    hap_char_int_set_constraints(units, 0, 0, 1);  // the display only has Celsius\n', '')); k('not primary', ('    hap_serv_mark_primary(thermostat);\n', '')); k('no humidity', ('hap_serv_add_char(thermostat, m_humidity) == HAP_SUCCESS', 'true')); k('no name for the switch', ('hap_serv_add_char(away, hap_char_name_create(const_cast<char *>("Away"))) == HAP_SUCCESS', 'true')); k('not reported before', ('if (m_started && !m_control.busy())', 'if (!m_started && !m_control.busy())'))
    k('old state sent while a request waits', ('if (m_started && !m_control.busy())', 'if (m_started)')); k('heating state', ('st.th.heating ? MODE_HEAT : MODE_OFF', 'st.th.heating ? MODE_OFF : MODE_HEAT')); k('manual shown as auto', ('st.th.override_active                          ? MODE_HEAT', 'false ? MODE_HEAT')); k('off shown as auto', ('st.th.mode == Thermostat::Mode::OFF ? MODE_OFF', 'false ? MODE_OFF')); k('away shown as off', ('st.th.mode == Thermostat::Mode::OFF ? MODE_OFF', 'st.th.mode != Thermostat::Mode::SCHEDULE ? MODE_OFF')); k('off comes before manual', ('st.th.override_active                          ? MODE_HEAT', 'st.th.override_active && st.th.mode != Thermostat::Mode::OFF ? MODE_HEAT')); k('frost temperature shown', ('if (!st.th.off)  // the frost', 'if (true)  // the frost')); k('set point not sent', ('            set_float(m_setpoint, round_tenth(scheduled', '            (void)round_tenth; (void)(round_tenth(scheduled')); k('temperature of the other sensor', ('set_float(m_temperature, round_tenth(st.main().temperature))', 'set_float(m_temperature, round_tenth(st.ambient().temperature))')); k('temperature not rounded', ('round_tenth(st.main().temperature)', 'st.main().temperature')); k('humidity not sent', ('            set_float(m_humidity,', '            if (false) set_float(m_humidity,')); k('switch on by the schedule', ('away.b         = st.th.mode == Thermostat::Mode::AWAY;', 'away.b         = st.th.away;')); k('switch off while manual', ('away.b         = st.th.mode == Thermostat::Mode::AWAY;', 'away.b         = st.th.mode == Thermostat::Mode::AWAY && !st.th.override_active;')); k('switch not sent', ('        hap_char_update_val(m_away, &away);\n', '')); k('old reading after a failure', ('        *status = HAP_STATUS_COMM_ERR;\n        return HAP_FAIL;\n', '')); k('failure of the other sensor', ('m_temperature_ok = st.main().ok;', 'm_temperature_ok = st.ambient().ok;')); k('humidity follows the primary sensor', ('m_humidity_ok    = st.ambient().ok;', 'm_humidity_ok    = st.main().ok;')); k('read failure without a status', ('        *status = HAP_STATUS_COMM_ERR;\n', ''))
    k('heat and auto swapped', ('w.val.u == MODE_HEAT)\n            mode = ThermostatControl::Remote::MANUAL', 'w.val.u == MODE_HEAT)\n            mode = ThermostatControl::Remote::SCHEDULE')); k('cooling taken for heat', ('w.val.u == MODE_HEAT)', '(w.val.u == MODE_HEAT || w.val.u == MODE_COOL))')); k('off ignored', ('            mode = ThermostatControl::Remote::OFF;\n', '            ;\n')); k('not a number accepted', ('w.hc == self->m_setpoint && w.val.f >= Thermostat::MIN_SETPOINT && w.val.f <= Thermostat::MAX_SETPOINT', 'w.hc == self->m_setpoint && !(w.val.f < Thermostat::MIN_SETPOINT)')); k('rejected ones without a status', ('            continue;\n        else\n        {\n            *w.status = HAP_STATUS_VAL_INVALID;\n            ret       = HAP_FAIL;', '            continue;\n        else\n        {\n            ret       = HAP_FAIL;')); k('rejected ones look accepted', ('            continue;\n        else\n        {\n            *w.status = HAP_STATUS_VAL_INVALID;\n            ret       = HAP_FAIL;', '            continue;\n        else\n        {\n            *w.status = HAP_STATUS_VAL_INVALID;')); k('set point not rounded', ('sp = round_tenth(w.val.f);', 'sp = w.val.f;')); k('off temperature forgotten', ('            self->m_off_setpoint = sp;\n', '            ;\n')); k('off temperature kept for ever', ('            m_off_setpoint = NAN;\n', '            ;\n')); k('off not known', (' || (alone && shown == MODE_OFF)', '')); k('off together with a temperature', ('(mode == ThermostatControl::Remote::OFF || (alone && shown == MODE_OFF))', '(alone && shown == MODE_OFF)')); k('not shown at once', ('                    hap_char_update_val(data[i].hc, &data[i].val);\n        }', '                    ;\n        }')); k('full queue looks accepted', ('                    *data[i].status = HAP_STATUS_RES_BUSY;\n            ret = HAP_FAIL;', '                    ;')); k('full queue: shown as accepted', ('        else\n        {\n            for (int i = 0; i < count; i++)\n                if (*data[i].status == HAP_STATUS_SUCCESS)\n                    *data[i].status = HAP_STATUS_RES_BUSY;', '        else\n        {\n            for (int i = 0; i < count; i++)\n                hap_char_update_val(data[i].hc, &data[i].val), *data[i].status = HAP_STATUS_RES_BUSY;')); k('rejected ones are stored', ('if (*data[i].status == HAP_STATUS_SUCCESS)\n                    hap_char_update_val', 'hap_char_update_val')); k('logged as the web', ('request_remote(LogSrc::HOMEKIT', 'request_remote(LogSrc::WEB')); k('switch logged as the web', ('request_away(LogSrc::HOMEKIT', 'request_away(LogSrc::WEB')); k('switch the wrong way round', ('LogSrc::HOMEKIT, data[i].val.b)', 'LogSrc::HOMEKIT, !data[i].val.b)')); k('switch: full queue hidden', ('            *data[i].status = HAP_STATUS_RES_BUSY;\n        else\n', '            *data[i].status = HAP_STATUS_SUCCESS;\n        else\n')); k('switch: failure looks like success', ('            continue;\n        }\n        ret = HAP_FAIL;', '            continue;\n        }')); k('switch does nothing', ('!self->m_control.request_away(LogSrc::HOMEKIT, data[i].val.b)', 'false')); k('written without the lock', ('    float    sp   = NAN;\n\n    xSemaphoreTake(self->m_lock, portMAX_DELAY);\n    for (int i = 0; i < count; i++)\n    {\n        hap_write_data_t &w', '    float    sp   = NAN;\n\n    for (int i = 0; i < count; i++)\n    {\n        hap_write_data_t &w'), ('    xSemaphoreGive(self->m_lock);\n    return ret;\n}\n\nint HomeKit::write_away', '    return ret;\n}\n\nint HomeKit::write_away')); k('lock never released', ('    xSemaphoreGive(self->m_lock);\n    return ret;\n}\n\nint HomeKit::write_away', '    return ret;\n}\n\nint HomeKit::write_away')); k('update keeps the lock', ('FAN_IDLE : FAN_INACTIVE);\n    }\n    xSemaphoreGive(m_lock);', 'FAN_IDLE : FAN_INACTIVE);\n    }'))
    c('order not checked', ('    if (r.order != m_mode_changes)\n    {\n        // The mode', '    if (false)\n    {\n        // The mode')); c('order not checked for the switch', ('r.order != m_mode_changes || cur.mode == Thermostat::Mode::OFF', 'cur.mode == Thermostat::Mode::OFF')); c('off and auto swapped', ('mode == Remote::OFF ? Thermostat::Mode::OFF : Thermostat::Mode::SCHEDULE', 'mode == Remote::OFF ? Thermostat::Mode::SCHEDULE : Thermostat::Mode::OFF')); c('logged without a change', ('        if (cur.mode != m || cur.override_active)\n', '')); c('auto does not end manual', ('        if (cur.mode != m || cur.override_active)\n', '        if (cur.mode != m)\n')); c('set point switches off to manual', ('!(mode != Remote::MANUAL && cur.off) && ', '')); c('heat again starts over', (' && !(mode == Remote::MANUAL && isnan(r.value) && cur.override_active)', '')); c('heat at 7 degrees while away', ('cur.away ? cur.schedule_setpoint : cur.setpoint', 'cur.setpoint')); c('heat at 7 degrees when off', ('sp = cur.off ? r.hours : cur.away', 'sp = cur.off ? (isnan(r.hours) ? cur.setpoint : r.hours) : cur.away')); c('off temperature ignored', ('cur.off ? r.hours : cur.away', 'cur.off ? NAN : cur.away')); c('off temperature used always', ('sp = cur.off ? r.hours : cur.away', 'sp = cur.off || !isnan(r.hours) ? r.hours : cur.away')); c('longer one is shortened', ('        if (cur.override_active && cur.override_remaining_s > hours * 3600.0f)\n            hours = cur.override_remaining_s / 3600.0f;\n', '')); c('shorter one is not prolonged', ('cur.override_active && cur.override_remaining_s > hours * 3600.0f', 'cur.override_active')); c('set point not logged', ('        m_log.add(r.src, LogEvt::OVERRIDE_SET, tenths(sp));\n', '')); c('set point not set', ('        m_th.set_override(sp, hours);\n', '')); c('remote lock never released', ('        m_log.add(r.src, LogEvt::OVERRIDE_SET, tenths(sp));\n    }\n    xSemaphoreGive(m_save_mutex);', '        m_log.add(r.src, LogEvt::OVERRIDE_SET, tenths(sp));\n    }'))
    c('away also when off', ('r.order != m_mode_changes || cur.mode == Thermostat::Mode::OFF', 'r.order != m_mode_changes')); c('away on does not end manual', ('cur.mode != Thermostat::Mode::AWAY || cur.override_active', 'cur.mode != Thermostat::Mode::AWAY')); c('away logged without a change', ('r.idx && (cur.mode != Thermostat::Mode::AWAY || cur.override_active)', 'r.idx')); c('away off ends manual', ('Thermostat::Mode::SCHEDULE, true);', 'Thermostat::Mode::SCHEDULE, false);')); c('away off always', ('!r.idx && cur.mode == Thermostat::Mode::AWAY', '!r.idx')); c('away keeps manual', ('Thermostat::Mode::AWAY, false);', 'Thermostat::Mode::AWAY, true);')); c('switch lock never released', ('Thermostat::Mode::SCHEDULE, true);\n    }\n    xSemaphoreGive(m_save_mutex);', 'Thermostat::Mode::SCHEDULE, true);\n    }')); c('never busy', ('    m_waiting++;\n', ''), ('    m_waiting--;\n    ESP', '    ESP'), ('                m_waiting--;\n', '')); c('busy for ever after a full queue', ('    m_waiting--;\n    ESP', '    ESP')); c('busy ends too late', ('                m_waiting--;\n', '')); c('busy ends too early', ('                handle(r);\n                m_waiting--;', '                m_waiting--;\n                handle(r);')); c('mode not stored', ('    return store(NVS_MODE, (int32_t)mode);', '    return true;')); c('full queue not reported', ('    r.idx     = (uint8_t)mode;\n    r.order   = m_mode_changes;\n    return send(r);', '    r.idx     = (uint8_t)mode;\n    r.order   = m_mode_changes;\n    send(r); return true;')); c('full queue not reported for the switch', ('    r.idx     = on;\n    r.order   = m_mode_changes;\n    return send(r);', '    r.idx     = on;\n    r.order   = m_mode_changes;\n    send(r); return true;'))
    control_mut('homekit: override always kept', T_, ('    if (!keep_override)\n', '    if (false)\n'), suite='homekit'); control_mut('homekit: override never kept', T_, ('    if (!keep_override)\n', ''), suite='homekit')

    # the set point of the schedule
    k('auto: manual as before', ('        if (alone && shown == MODE_AUTO)\n            mode = ThermostatControl::Remote::SCHEDULE_SETPOINT;\n', '')); k('heat: changes the schedule', ('alone && shown == MODE_AUTO', 'alone && shown != MODE_OFF')); k('off: changes the schedule', ('alone && shown == MODE_AUTO', 'alone && shown != MODE_HEAT'), ('(alone && shown == MODE_OFF)', '(alone && shown == MODE_AUTO)')); k('mode overruled by the one shown', ('if (alone && shown == MODE_AUTO)', 'if (shown == MODE_AUTO)')); k('auto shows what applies', ('!st.th.override_active && !isnan(st.th.schedule_setpoint)', 'false')); k('heat shows the schedule', ('!st.th.override_active && !isnan(st.th.schedule_setpoint)', '!isnan(st.th.schedule_setpoint)')); k('no window shown as nothing', ('!st.th.override_active && !isnan(st.th.schedule_setpoint)', '!st.th.override_active')); k('kept temperature from auto', ('(alone && shown == MODE_OFF)', 'alone'))
    c('schedule: set although the same', ('    if (!m_th.set_schedule_setpoint(setpoint))\n        return;\n', '    m_th.set_schedule_setpoint(setpoint);\n')); c('schedule: not set', ('    if (!m_th.set_schedule_setpoint(setpoint))\n        return;\n', '')); c('schedule: not stored', ('    m_th.save();\n    m_log', '    m_log')); c('schedule: not logged', ('    m_log.add(src, LogEvt::SCHED_SAVED, tenths(setpoint));\n', '')); c('schedule: logged without the set point', ('LogEvt::SCHED_SAVED, tenths(setpoint)', 'LogEvt::SCHED_SAVED')); c('schedule: logged as the system', ('m_log.add(src, LogEvt::SCHED_SAVED, tenths', 'm_log.add(LogSrc::SYSTEM, LogEvt::SCHED_SAVED, tenths')); c('schedule: failure told to the menu', ('    m_th.save();\n    m_log', '    if (m_th.save() != ESP_OK) m_save_state = SaveState::FAILED;\n    m_log'))
    c('schedule: ignored together with auto', ('        if (mode == Remote::SCHEDULE && !isnan(r.value))\n            store_setpoint(r.src, r.value);\n', '')); c('schedule: changed by off', ('if (mode == Remote::SCHEDULE && !isnan(r.value))', 'if (!isnan(r.value))')); c('schedule: auto without a temperature', ('if (mode == Remote::SCHEDULE && !isnan(r.value))', 'if (mode == Remote::SCHEDULE)')); c('schedule: only together with a change of the mode', ('            apply_mode_locked(r.src, m, false);\n        if (mode == Remote::SCHEDULE &&', '            apply_mode_locked(r.src, m, false);\n        if (cur.mode != m && mode == Remote::SCHEDULE &&')); c('schedule: changed although just switched off', ('mode == Remote::SCHEDULE_SETPOINT && !cur.off && !cur', 'mode == Remote::SCHEDULE_SETPOINT && !cur')); c('schedule: changed although just manual', (' && !cur.off && !cur.override_active)\n    {\n        store', ' && !cur.off)\n    {\n        store')); c('schedule: not while away', (' && !cur.off && !cur.override_active)\n    {\n        store', ' && !cur.off && !cur.away && !cur.override_active)\n    {\n        store')); c('schedule: also by heat', ('    else if (mode == Remote::SCHEDULE_SETPOINT &&', '    else if (mode != Remote::MANUAL &&')); c('heat without a window: nothing', ('            if (isnan(sp))\n                sp = REMOTE_SETPOINT;\n', ''))
    t = lambda n, *p: control_mut('homekit: ' + n, T_, *p, suite='homekit')
    t('schedule: disabled windows too', ('if (w.enabled && w.setpoint != setpoint)', 'if (w.setpoint != setpoint)')); t('schedule: says nothing has changed', ('    return changed;\n', '    return false;\n')); t('schedule: says always changed', ('    return changed;\n', '    return true;\n')); t('schedule: first window only', ('                changed    = true;\n', '                changed    = true; break;\n')); t('schedule: weekdays only', ('    for (auto &day : m_windows)\n        for (auto &w : day)\n            if', '    auto &day = m_windows[0];\n        for (auto &w : day)\n            if')); t('schedule: shown late', ('        m_schedule_setpoint = setpoint;\n', '        ;\n')); t('schedule: used late', ('            m_setpoint = setpoint;\n    }\n    xSemaphoreGive', '            ;\n    }\n    xSemaphoreGive')); t('schedule: used although away', ('&& m_override_until == 0 && !m_away)\n            m_setpoint', '&& m_override_until == 0)\n            m_setpoint')); t('schedule: lock kept', ('            m_setpoint = setpoint;\n    }\n    xSemaphoreGive(m_mutex);', '            m_setpoint = setpoint;\n    }')); t('schedule: not in the status', ('    s.schedule_setpoint    = m_schedule_setpoint;\n', '    s.schedule_setpoint    = NAN;\n')); t('schedule: always the next window', ('    const TimeWindow *w = active_window(t.tm_hour, t.tm_min, t.tm_wday);\n    if (!w)', '    const TimeWindow *w = nullptr;\n    if (!w)')); t('schedule: only the active window', ('    if (!w)\n        w = next_window', '    if (false)\n        w = next_window')); t('schedule: no window is 0 degrees', ('w ? w->setpoint : NAN;', 'w ? w->setpoint : 0;'))
    t('next window: one that is over', (' || (ahead == 0 && start <= hour * 60 + minute))', ')')); t('next window: empty ones', ('start == w.end_h * 60 + w.end_min || ', '')); t('next window: disabled ones', ('!w.enabled || start ==', 'start ==')); t('next window: the last one of the day', ('!next || start < first', '!next || start > first')); t('next window: the first one listed', ('!next || start < first', '!next')); t('next window: the last one listed', ('!next || start < first', 'true')); t('next window: time not remembered', ('                first = start;\n', '')); t('next window: today only', ('ahead < 7', 'ahead < 1')); t('next window: not a week ahead', ('ahead < 7', 'ahead < 6')); t('next window: kind of day of today', ('m_windows[is_weekend(wday + ahead)]', 'm_windows[is_weekend(wday)]')); t('next window: minutes ignored', ('int start = w.start_h * 60 + w.start_min;\n            if', 'int start = w.start_h * 60;\n            if')); t('weekend: no Sunday', ('wday % 7 == 0 || wday % 7 == 6', 'wday % 7 == 6')); t('weekend: no Saturday', ('wday % 7 == 0 || wday % 7 == 6', 'wday % 7 == 0')); t('active window: not from yesterday', ('back <= 1; back++', 'back < 1; back++')); t('active window: yesterday is today', ('is_weekend(wday + 7 - back)', 'is_weekend(wday)'))

def fan():
    F, C, W, K = 'main/FanControl.cpp', 'main/ThermostatControl.cpp', 'main/ControlServer.cpp', 'main/HomeKit.cpp'
    f = lambda n, *p: control_mut('fan: ' + n, F, *p); c = lambda n, *p: control_mut('fan: ' + n, C, *p); w = lambda n, *p: control_mut('fan: web: ' + n, W, *p)
    f('on does not run', ('on          = m_mode == Mode::ON;', 'on          = false;')); f('off runs', ('on          = m_mode == Mode::ON;', 'on          = m_mode != Mode::AUTO;'))
    f('never ready again', ('            if (humidity_ok && humidity < m_limit - HYSTERESIS)\n                m_armed = true;\n', ''))
    f('no hysteresis', ('humidity < m_limit - HYSTERESIS', 'humidity < m_limit')); f('hysteresis too large', ('humidity < m_limit - HYSTERESIS', 'humidity < m_limit - HYSTERESIS - 1'))
    f('starts below the limit', ('humidity >= m_limit)', 'humidity >= m_limit - 1)')); f('starts only above the limit', ('humidity >= m_limit)', 'humidity > m_limit)'))
    f('runs again while humid', ('                m_armed     = false;\n', '')); f('never stops', ('            if (m_run_until && now >= m_run_until)\n                m_run_until = 0;\n', ''))
    f('time in seconds', ('(int64_t)m_minutes * 60 * 1000000', '(int64_t)m_minutes * 1000000')); f('run restarted while humid', ('if (humidity_ok && m_armed && humidity >= m_limit)', 'if (humidity_ok && humidity >= m_limit && !m_run_until)'))
    f('starts without a reading', ('if (humidity_ok && m_armed && humidity >= m_limit)', 'if (m_armed && humidity >= m_limit)'))
    f('ready again without a reading', ('if (humidity_ok && humidity < m_limit - HYSTERESIS)', 'if (humidity < m_limit - HYSTERESIS)'))
    f('on or off leaves a run going', ('            m_run_until = 0;\n            m_armed     = true;', '            m_armed     = true;'))
    f('auto after off is not ready', ('            m_armed     = true;  // automatic', '            // automatic'))
    f('mode not stored', ('bool ok = store(NVS_MODE, (int32_t)mode);', 'bool ok = true;')); f('settings not stored', ('bool ok = store(NVS_LIMIT, limit) && store(NVS_MINUTES, minutes);', 'bool ok = store(NVS_LIMIT, limit);'))
    f('storing failure hidden', ('bool ok = store(NVS_LIMIT, limit) && store(NVS_MINUTES, minutes);', 'bool ok = true; store(NVS_LIMIT, limit) && store(NVS_MINUTES, minutes);'))
    f('stored mode not used', ('        m_mode = (Mode)mode;\n', '')); f('stored mode not checked', ('if (mode >= 0 && mode < NUM_MODES)', 'if (mode >= 0)'))
    f('stored settings not used', ('        m_limit   = limit;\n', '')); f('stored settings not checked', ('    if (valid_settings(limit, minutes))\n', '    if (true)\n'))
    f('mode change not logged', ('    if (changed)\n        m_log.add(src, LogEvt::FAN_MODE', '    if (false)\n        m_log.add(src, LogEvt::FAN_MODE'))
    f('mode logged without a change', ('    bool changed = mode != m_mode;', '    bool changed = true;')); f('settings logged without a change', ('    bool changed = limit != m_limit || minutes != m_minutes;', '    bool changed = true;'))
    f('settings logged wrong', ('(uint16_t)(limit * 256 + minutes)', '(uint16_t)(minutes * 256 + limit)')); f('on and off not logged', ('    m_log.add(LogSrc::SYSTEM, on ? LogEvt::FAN_ON : LogEvt::FAN_OFF,', '    if (0) m_log.add(LogSrc::SYSTEM, on ? LogEvt::FAN_ON : LogEvt::FAN_OFF,'))
    f('relay not switched', ('    if (m_output)\n        m_output(on);', '')); f('relay switched every time', ('    if (!changed)\n        return;\n', '    if (!changed && !on)\n        return;\n'))
    f('limit not checked', ('limit >= MIN_LIMIT && ', '')); f('time not checked', (' && minutes <= MAX_MINUTES', '')); f('mode not checked', ('    if ((int)mode >= NUM_MODES)\n        return false;\n', ''))
    f('remaining time not counted down', ('    st.remaining_s = m_running ? remaining_s(now) : 0;', '    st.remaining_s = m_running && m_run_until ? m_minutes * 60 : 0;'))
    f('remaining shown when on', ('    st.remaining_s = m_running ? remaining_s(now) : 0;', '    st.remaining_s = m_running ? m_minutes * 60 : 0;'))
    f('ready not reported', ('    st.armed       = m_armed;\n', ''))
    c('not run', ('        m_fan->update(st.ambient().ok, st.humidity);\n', '')); c('follows the primary sensor', ('m_fan->update(st.ambient().ok', 'm_fan->update(st.main().ok'))
    c('knob: not stored looks stored', ('m_save_state = m_fan && m_fan->set_mode(r.src, (FanControl::Mode)r.idx) ? SaveState::OK : SaveState::FAILED;', 'm_fan && m_fan->set_mode(r.src, (FanControl::Mode)r.idx); m_save_state = SaveState::OK;'))
    c('knob: as the wrong source', ('m_fan && m_fan->set_mode(r.src,', 'm_fan && m_fan->set_mode(LogSrc::WEB,'))
    w('mode out of range', ('get_int(root, "mode", FanControl::NUM_MODES - 1, &mode)', 'get_int(root, "mode", FanControl::NUM_MODES, &mode)'))
    w('nothing accepted', ('bool       ok       = (has_mode || has_set) && ', 'bool       ok       = '))
    w('settings not checked together', (' && FanControl::valid_settings(limit, minutes);', ';'))
    w('mode dropped with settings', ('fan_set(has_mode ? mode : -1, limit, minutes)', 'fan_set(has_mode && !has_set ? mode : -1, limit, minutes)'))
    w('remaining time', ('(unsigned long)st.fan.remaining_s, st.fan.limit', '(unsigned long)st.fan.remaining_s / 60, st.fan.limit'))
    w('running shown as off', ('(int)st.fan.mode, st.fan.running ? "true" : "false"', '(int)st.fan.mode, "false"'))
    w('storing failure hidden', ('        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Fan set but could not be stored");\n        return ESP_FAIL;\n', '        ;\n'))
    w('not on the page', ('<select id="fm" onchange="saveFanMode()">', '<select id="fx" onchange="saveFanMode()">'))
    w('events not named', ("17:'fan on', 18:'fan off'", "17:'fan', 18:'fan off'"))
    k = lambda n, *p: control_mut('fan: homekit: ' + n, K, *p, suite='homekit')
    k('off shown as on', ('set_int(m_fan_active, fan_on);', 'set_int(m_fan_active, 1);')); k('target overwritten while off', ('        if (fan_on)  // while off', '        if (true)  // while off'))
    k('auto shown as manual', ('st.fan.mode == FanControl::Mode::AUTO ? FAN_AUTO : FAN_MANUAL', 'FAN_MANUAL')); k('idle shown as blowing', ('st.fan.running ? FAN_BLOWING : fan_on ? FAN_IDLE : FAN_INACTIVE', 'fan_on ? FAN_BLOWING : FAN_INACTIVE'))
    k('idle shown as off', ('st.fan.running ? FAN_BLOWING : fan_on ? FAN_IDLE : FAN_INACTIVE', 'st.fan.running ? FAN_BLOWING : FAN_INACTIVE'))
    k('target alone while off switches', ('if (active >= 0 || (target >= 0 && on))', 'if (active >= 0 || target >= 0)')); k('target alone while on ignored', ('if (active >= 0 || (target >= 0 && on))', 'if (active >= 0)'))
    k('written target ignored', ('(target >= 0 ? target : (int)hap_char_get_val(self->m_fan_target)->u) == FAN_AUTO', 'hap_char_get_val(self->m_fan_target)->u == FAN_AUTO'))
    k('shown target ignored', ('(target >= 0 ? target : (int)hap_char_get_val(self->m_fan_target)->u) == FAN_AUTO', 'target == FAN_AUTO'))
    k('shown active ignored', ('active >= 0 ? active : hap_char_get_val(self->m_fan_active)->u', 'active > 0'))
    k('busy shown as accepted', ('        if (taken)\n            hap_char_update_val(data[i].hc, &data[i].val);', '        if (true)\n            hap_char_update_val(data[i].hc, &data[i].val);'))
    k('other values accepted', ('            *w.status = HAP_STATUS_VAL_INVALID;\n            ret       = HAP_FAIL;\n        }\n    }\n\n    // What is not written', '        }\n    }\n\n    // What is not written'))
    k('not as from HomeKit', ('request_fan(LogSrc::HOMEKIT,', 'request_fan(LogSrc::WEB,'))
    k('services not announced again', ('DATABASE_VERSION = 2;', 'DATABASE_VERSION = 1;')); k('no fan', ('    hap_acc_add_serv(acc, fan);\n', ''))
    k('no name', ('              hap_serv_add_char(fan, hap_char_name_create(const_cast<char *>("Fan"))) == HAP_SUCCESS;', '              true;'))
    S1, M_ = 'main/ui/screens/ui_Screen1.c', 'main/ui/screens/ui_menu.c'
    lv('fan: home: never shown', S1, ('set_text(s_fan, st->fan ? UI_ICON_FAN : "");', 'set_text(s_fan, "");')); lv('fan: home: always shown', S1, ('set_text(s_fan, st->fan ? UI_ICON_FAN : "");', 'set_text(s_fan, UI_ICON_FAN);'))
    lv('fan: home: the snowflake instead', S1, ('set_text(s_fan, st->fan ? UI_ICON_FAN : "");', 'set_text(s_fan, st->fan ? UI_ICON_FROST : "");')); lv('fan: home: in the wrong place', S1, ('X_TEXT, Y_FROST, "");  /* last', 'X_TEXT, Y_WIFI, "");  /* last'))
    lv('fan: menu: wrong mode saved', M_, ('if (s_cbs.set_fan) s_cbs.set_fan(sel);', 'if (s_cbs.set_fan) s_cbs.set_fan((sel + 1) % UI_FAN_MODES);'))
    lv('fan: menu: the one in use saved again', M_, ('            if (sel == (int)fan_now() && !s_not_stored) {', '            if (false) {'))
    lv('fan: menu: not saved', M_, ('                if (s_cbs.set_fan) s_cbs.set_fan(sel);\n                save_started();', '                save_started();'))
    lv('fan: menu: opens at the top', M_, ('            open_page(PAGE_FAN, fan_now());', '            open_page(PAGE_FAN, 0);'))
    lv('fan: menu: time left rounded down', M_, ('(unsigned)((st.fan_remaining_s + 59) / 60)', '(unsigned)(st.fan_remaining_s / 60)'))
    lv('fan: menu: running not shown', M_, ('if (m == UI_FAN_AUTO && st.fan_running) {', 'if (false) {'))
    lv('fan: menu: in use not said', M_, ('const char      *used = sel == (int)fan_now() ? "In use, " : "";', 'const char      *used = "";'))
    lv('fan: menu: limit not said', M_, ('snprintf(buf, len, "Auto, above %d%%", st.fan_limit);', 'snprintf(buf, len, "Auto");'))

def null():
    n_ = int(os.environ.get('PART', '0/1').split('/')[1])
    for i in range(n_): control_mut('NOTHING CHANGED, homekit suite', 'main/HomeKit.cpp', suite='homekit')
    for i in range(n_): control_mut('NOTHING CHANGED, control suite', 'main/HomeKit.cpp')

def mock():
    sys.path.insert(0, S + '/floor'); import build as fb; sys.path.pop(0); sys.modules.pop('build')
    src = rd('components/floor_sensor/floor_sensor_mock.c')
    def mut(name, a, b):
        if not mine(): return
        if src.count(a) != 1: print('NO MATCH (%d)' % src.count(a), name, a); tot[1] += 1; return
        if os.environ.get('DRY'): tot[0] += 1; return
        common.write(WORK + '/mm.c', src.replace(a, b))
        t = fb.run_mock(WORK + '/mm.c', WORK + '/mock.exe')
        if t is None: tot[1] += 1; print('COMPILE', name); return
        l = t.stdout.splitlines()
        if t.returncode and not any(x.startswith('FAIL') for x in l): l.append('FAIL crashed')
        report(name, l, t.returncode)
    mut('mock: says nothing', '    ESP_LOGW(', '    (void)TAG; if (0) ESP_LOGW(')
    mut('mock: start not remembered', '    h->start = esp_timer_get_time();\n', '')
    mut('mock: only up', '(x < 0.5f ? 2 * x : 2 - 2 * x)', 'x')
    mut('mock: jumps', '2 - 2 * x)', '0)')
    mut('mock: does not repeat', ' % period)', ')')
    mut('mock: too fast', 'PERIOD_S 600', 'PERIOD_S 60')
    mut('mock: lowest', 'T_MIN    18.0f', 'T_MIN    17.0f')
    mut('mock: highest', 'T_MAX    24.0f', 'T_MAX    25.0f')
    mut('mock: overflow', '(int64_t)PERIOD_S * 1000000', '(int)(PERIOD_S * 1000000u * 8)')
    mut('mock: error', '    return ESP_OK;\n}\n\nesp_err_t floor_sensor_delete', '    return ESP_FAIL;\n}\n\nesp_err_t floor_sensor_delete')


def trend():
    sys.path.insert(0, S + '/trend'); import build as tb; sys.path.pop(0); sys.modules.pop('build')
    src = rd('main/TrendLog.cpp'); head = rd('main/TrendLog.h')
    def mut(name, *pairs, h=False):
        name = 'trend: ' + name
        if os.environ.get('ONLY') and name not in os.environ['ONLY'].split('|'): return
        if not mine(): return
        c, d = src, head
        for a, b in pairs:
            if (d if h else c).count(a) != 1: print('NO MATCH (%d)' % (d if h else c).count(a), name, a); tot[1] += 1; return
            if h: d = d.replace(a, b)
            else: c = c.replace(a, b)
        if os.environ.get('DRY'): tot[0] += 1; return
        w = common.out('faults', os.path.basename(WORK), 'trend'); common.write(w + '/TrendLog.cpp', c); common.write(w + '/TrendLog.h', d)
        try: t = tb.run(w + '/TrendLog.cpp', w + '/trend.exe', *(['-include', w + '/TrendLog.h'] if h else []))
        except subprocess.TimeoutExpired: tot[0] += 1; print('%-62s caught: hang' % name, flush=True); return
        if t is None: tot[1] += 1; print('COMPILE', name); return
        l = t.stdout.splitlines()
        if t.returncode and not any(x.startswith('FAIL') for x in l): l.append('FAIL crashed')
        report(name, l, t.returncode)
    # what is stored
    mut('checksum ignored', ('                continue;\n            Bucket &d', '                ;\n            Bucket &d'), ('if (r.crc != crc(r) || r.ts < start || r.ts >= start + rows * step_s)', 'if (r.ts < start || r.ts >= start + rows * step_s) continue; if (false)')); mut('checksum: not of everything', ('i < offsetof(Record, crc)', 'i < 8')); mut('checksum not stored', ('    r.crc = crc(r);\n', '    r.crc = 0;\n'))
    mut('header: magic not checked', (' && h->magic == MAGIC', '')); mut('header: number not checked', (' &&\n           h->check == ~h->seq', '')); mut('header: read error ignored', ('h, sizeof(*h)) == ESP_OK &&', 'h, sizeof(*h)) != 999 &&'))
    mut('oldest sector continued', ('m_sector < 0 || h.seq > m_seq', 'm_sector < 0 || h.seq < m_seq')); mut('first sector continued', (' || h.seq > m_seq', '')); mut('last sector continued', ('(m_sector < 0 || h.seq > m_seq)', 'true')); mut('number not continued', ('            m_seq    = h.seq;\n', '            ;\n'))
    mut('position: always a new sector', ('for (m_pos = RECORDS; m_pos > 0; m_pos--)', 'for (m_pos = RECORDS; false; m_pos--)')); mut('position: from the beginning', ('        if (esp_partition_read(m_part, at, &r, sizeof(r)) != ESP_OK || memcmp(&r, &empty, sizeof(r)) != 0)\n            break;', '        if (esp_partition_read(m_part, at, &r, sizeof(r)) != ESP_OK)\n            break;')); mut('position: one too early', ('sizeof(Header) + (m_pos - 1) * sizeof(Record)', 'sizeof(Header) + m_pos * sizeof(Record)')); mut('position: unfinished ones overwritten', ('memcmp(&r, &empty, sizeof(r)) != 0)', 'r.crc == crc(r))'))
    mut('sector not erased', ('esp_partition_erase_range(m_part, m_sector * SECTOR, SECTOR) != ESP_OK ||', '')); mut('erase error ignored', ('SECTOR, SECTOR) != ESP_OK ||', 'SECTOR, SECTOR) == 999 ||')); mut('header error ignored', ('&h, sizeof(h)) != ESP_OK)', '&h, sizeof(h)) == 999)')); mut('same sector again', ('(m_sector + 1) % m_sectors', 'm_sector < 0 ? 0 : m_sector')); mut('does not go round', ('(m_sector + 1) % m_sectors', 'm_sector + 1')); mut('skips the last sector', ('(m_sector + 1) % m_sectors', '(m_sector + 1) % (m_sectors - 1)')); mut('numbers all the same', ('    m_seq++;\n', '')); mut('position not reset', ('    m_seq++;\n    m_pos = 0;\n', '    m_seq++;\n')); mut('wrong check in the header', ('~(m_seq + 1)', '~m_seq'))
    mut('failed sector tried for ever', ('    m_sector       = (m_sector + 1) % m_sectors;\n', '    const int keep = m_sector; m_sector = (m_sector + 1) % m_sectors;\n'), ('        return false;\n    m_seq++;', '    {\n        m_sector = keep;\n        return false;\n    }\n    m_seq++;'))
    mut('never a new sector', ('m_pos >= RECORDS && !open_sector()', 'm_sector < 0 && !open_sector()')); mut('always a new sector', ('m_pos >= RECORDS && !open_sector()', '!open_sector()')); mut('one record too many', ('m_pos >= RECORDS &&', 'm_pos > RECORDS &&')); mut('written into the header', ('SECTOR + sizeof(Header) + m_pos', 'SECTOR + m_pos')); mut('all in the same place', ('    m_pos++;\n', '')); mut('failed place used again', ('    m_pos++;\n    if (esp_partition_write(m_part, at, &r, sizeof(r)) != ESP_OK)\n        ESP_LOGW', '    if (esp_partition_write(m_part, at, &r, sizeof(r)) == ESP_OK)\n        m_pos++;\n    else\n        ESP_LOGW'))
    mut('cleared: nothing', ('esp_partition_write(m_part, i * SECTOR, &cleared, sizeof(cleared))', 'esp_partition_write(m_part, i * SECTOR, &cleared, 0)')); mut('cleared: erased', ('esp_partition_write(m_part, i * SECTOR, &cleared, sizeof(cleared))', 'esp_partition_erase_range(m_part, i * SECTOR, cleared + SECTOR)')); mut('cleared: not the last one', ('for (int i = 0; i < m_sectors; i++)\n    {\n        Header         h;', 'for (int i = 0; i < 2; i++)\n    {\n        Header         h;')); mut('cleared: goes on in the same sector', ('    m_pos    = RECORDS;\n    m_active = false;', '    m_active = false;')); mut('cleared: goes on measuring', ('    m_pos    = RECORDS;\n    m_active = false;', '    m_pos    = RECORDS;')); mut('cleared: empty ones again and again', ('read_header(i, &h) && esp_partition_write(', 'esp_partition_write(')); mut('cleared: lock kept', ('    m_active = false;\n    xSemaphoreGive(m_mutex);', '    m_active = false;')); mut('cleared: without a partition', ('    if (!m_part)\n        return;\n    xSemaphoreTake', '    xSemaphoreTake')); mut('cleared: starts at the beginning', ('    m_pos    = RECORDS;\n    m_active', '    m_pos    = RECORDS; m_sector = -1; m_seq = 0;\n    m_active'))
    mut('one sector is enough', ('m_part->size / SECTOR < 2', 'm_part->size / SECTOR < 1')); mut('no partition: not noticed', ('!m_part || m_part->size', 'm_part && m_part->size')); mut('too small: used all the same', ('        m_part = nullptr;\n', '')); mut('half of the partition', ('m_sectors = m_part->size / SECTOR;', 'm_sectors = m_part->size / SECTOR / 2;')); mut('only a few sectors', ('m_sectors = m_part->size / SECTOR;', 'm_sectors = m_part->size / SECTOR; if (m_sectors > 24) m_sectors = 24;'))
    # what is measured
    mut('interval starts late', ('now - now % INTERVAL_S', 'now - now % INTERVAL_S + INTERVAL_S')); mut('interval not aligned', ('now - now % INTERVAL_S', 'now - (now - 100) % INTERVAL_S')); mut('time not taken into account', ('m_total_us += us - m_last_us;', 'm_total_us += 1;')); mut('heating not counted', ('            m_heating_us += us - m_last_us;\n', '            ;\n')); mut('heating counted always', ('        if (m_heating)\n', '')); mut('heating: the new state', ('        if (m_heating)\n', '        if (st.th.heating)\n')); mut('heating not remembered', ('        m_heating = st.th.heating;\n', '        m_heating = false;\n')); mut('last time not remembered', ('        m_last_us = us;\n', '        if (!m_count[0]) m_last_us = us;\n')); mut('written on every update', ('!valid || ts != m_ts', 'true')); mut('never written', ('!valid || ts != m_ts', '!valid')); mut('not written when the clock is lost', ('!valid || ts != m_ts', 'valid && ts != m_ts')); mut('not if the clock is put back', ('!valid || ts != m_ts', '!valid || ts > m_ts')); mut('gap belongs to the interval', ('            finish();\n            m_active = false;', '            finish();\n            m_active = !valid;'))
    mut('interval not finished', ('            finish();\n', '')); mut('goes on with the old one', ('            finish();\n            m_active = false;', '            finish();')); mut('clock of the thermostat ignored', ('st.th.time_valid && now >= CLOCK_SET', 'now >= CLOCK_SET')); mut('1970 accepted', ('st.th.time_valid && now >= CLOCK_SET', 'st.th.time_valid')); mut('updates without a partition', ('    if (!m_part)\n        return;\n\n    const uint32_t now   =', '    const uint32_t now   =')); mut('update: lock kept', ('        m_heating = st.th.heating;\n    }\n    xSemaphoreGive(m_mutex);', '        m_heating = st.th.heating;\n    }'))
    mut('sums not reset', ('        m_sum[i]   = 0;\n', '        if (m_seq == 0 && m_pos) m_sum[i] = 0;\n')); mut('counts not reset', ('        m_count[i] = 0;\n', '        if (m_seq == 0) m_count[i] = 0;\n')); mut('times not reset', ('m_total_us = m_heating_us = 0;', 'if (!m_seq) m_total_us = m_heating_us = 0;')); mut('interval not remembered', ('    m_ts       = ts;\n', '    if (!m_ts) m_ts = ts;\n')); mut('sensors swapped', ('{a.ok, f.ok, a.ok};', '{f.ok, a.ok, a.ok};'), ('{a.temperature, f.temperature, st.humidity}', '{f.temperature, a.temperature, st.humidity}')); mut('failed sensor counts', ('            if (ok[i])\n            {', '            {')); mut('humidity of a failed sensor', ('{a.ok, f.ok, a.ok};', '{a.ok, f.ok, true};')); mut('humidity depends on the floor', ('{a.ok, f.ok, a.ok};', '{a.ok, f.ok, f.ok};')); mut('floor depends on ambient', ('{a.ok, f.ok, a.ok};', '{a.ok, a.ok, a.ok};'))
    mut('last value instead of the mean', ('m_sum[i] += value[i];', 'm_sum[i] = value[i];')); mut('not divided', ('m_sum[i] / m_count[i] * 10.0f', 'm_sum[i] * 10.0f')); mut('whole degrees', ('lroundf(m_sum[i] / m_count[i] * 10.0f)', '(lroundf(m_sum[i] / m_count[i]) * 10)')); mut('not rounded', ('(int16_t)lroundf(m_sum[i]', '(int16_t)(m_sum[i]')); mut('humidity not rounded', ('(uint8_t)lroundf(m_sum[2]', '(uint8_t)(m_sum[2]')); mut('no reading is 0 degrees', ('* 10.0f) : NO_TEMP', '* 10.0f) : 0')); mut('no humidity is 0', (') : NO_HUMIDITY', ') : 0')); mut('heating rounded down', ('* 100 + m_total_us / 2', '* 100')); mut('heating rounded up', ('* 100 + m_total_us / 2', '* 100 + m_total_us - 1')); mut('time of the end', ('    r.ts = m_ts;\n', '    r.ts = m_ts + INTERVAL_S;\n'))
    # what is made of it
    mut('24 hours: step', ('case 24:      return INTERVAL_S;', 'case 24:      return 600;')); mut('7 days: step', ('return 1800;', 'return 3600;')); mut('30 days: step', ('return 7200;', 'return 3600;')); mut('any range', ('default:      return 0;', 'default:      return 300;')); mut('range not checked', ('    if (!step_s)\n        return nullptr;\n', '    if (!step_s)\n        return strdup("");\n')); mut('a step too far back', ('(now / step_s + 1) * step_s', '(now / step_s) * step_s')); mut('a step too far ahead', ('(now / step_s + 1) * step_s', '(now / step_s + 2) * step_s')); mut('not aligned', ('(now / step_s + 1) * step_s - hours', 'now + 1 - hours')); mut('rows without a clock', ('    for (int i = 0; valid && i < rows; i++)', '    for (int i = 0; i < rows; i++)')); mut('read without a clock', ('m_part && valid && i < m_sectors', 'm_part && i < m_sectors')); mut('read without a partition', ('m_part && valid && i < m_sectors', 'valid && i < m_sectors')); mut('last sector not read', ('valid && i < m_sectors', 'valid && i < m_sectors - 1')); mut('first sector not read', ('for (int i = 0; m_part', 'for (int i = 1; m_part'))
    mut('cleared ones shown', ('return read_header(sector, &h) &&', 'return (read_header(sector, &h), true) &&')); mut('read error ignored', ('RECORDS * sizeof(Record)) == ESP_OK;', 'RECORDS * sizeof(Record)) != 999;')); mut('read with the header', ('sector * SECTOR + sizeof(h), records', 'sector * SECTOR, records')); mut('last record not read', ('for (int k = 0; k < RECORDS; k++', 'for (int k = 0; k < RECORDS - 1; k++')); mut('first record not read', ('for (int k = 0; k <', 'for (int k = 1; k <')); mut('too old ones', ('r.ts < start || r.ts >= start + rows', 'r.ts >= start + rows')); mut('too new ones', (' || r.ts >= start + rows * step_s', '')); mut('one too new', ('r.ts >= start + rows', 'r.ts > start + rows')); mut('the oldest one left out', ('r.ts < start || r.ts >= start + rows', 'r.ts <= start || r.ts >= start + rows'))
    mut('wrong row', ('(r.ts - start) / step_s', '(r.ts - start) / step_s / 2')); mut('missing temperatures count', ('                if (r.temp[t] != NO_TEMP)\n', '')); mut('missing humidity counts', ('            if (r.humidity != NO_HUMIDITY)\n', '')); mut('sum: last temperature', ('d.sum[t] += r.temp[t];', 'd.sum[t] = r.temp[t];')); mut('sum: last humidity', ('d.sum[2] += r.humidity;', 'd.sum[2] = r.humidity;')); mut('sum: last heating', ('d.sum[3] += r.heating;', 'd.sum[3] = r.heating;')); mut('total: not added up', ('heating += r.heating * INTERVAL_S;', 'heating = r.heating * INTERVAL_S;')); mut('total: one second each', ('heating += r.heating * INTERVAL_S;', 'heating += r.heating;')); mut('total: of the step', ('heating += r.heating * INTERVAL_S;', 'heating += r.heating * step_s;')); mut('total: minutes', ('(heating / 100)', '(heating / 6000)')); mut('json: lock kept', ('    xSemaphoreGive(m_mutex);\n\n    size_t n = snprintf', '    size_t n = snprintf')); mut('rows not empty at first', ('    memset(b, 0, buckets);\n', '    memset(b, 1, buckets);\n')); mut('storage always there', ('m_part ? "true" : "false"', '"true"')); mut('no commas', ("            out[n++] = ',';\n", "            out[n++] = ' ';\n")); mut('empty row is 0', ('"null");\n            continue', '"0");\n            continue')); mut('empty rows with values', ('        if (!d.count[3])\n', '        if (d.count[3] > 60000)\n')); mut('missing value is 0', ('{"null", "null", "null"}', '{"0.0", "0.0", "0"}')); mut('temperatures times ten', ('/ d.count[t] / 10)', '/ d.count[t])')); mut('two decimals', ('"%.1f"', '"%.2f"')); mut('row not divided', ('lround((double)d.sum[3] / d.count[3])', 'lround((double)d.sum[3])')); mut('humidity not divided', ('lround((double)d.sum[2] / d.count[2])', 'lround((double)d.sum[2])')); mut('not finished', ('text - n, "]}");', 'text - n, "]");')); mut('length missing', ('    *len = n;\n', '')); mut('too little room', ('rows * 26 + 128 + 7', 'rows * 20 + 128 + 7')); mut('too little room for the rows', ('malloc(text + buckets + SECTOR)', 'malloc(text + 64)'))
    # the web page
    W = 'main/ControlServer.cpp'; k = lambda n, *p, f=W: control_mut('trend: ' + n, f, *p)
    k('web: range ignored', ('        *hours = atoi(v);\n', '        (void)v;\n')); k('web: range not checked', ('    if (TrendLog::valid_range(*hours))\n', '')); k('web: other default', ('    *hours = 24;\n', '    *hours = 168;\n')); k('web: no default', ('    *hours = 24;\n', '    *hours = 0;\n')); k('web: out of memory', ('    if (!buf)\n        return httpd_resp_send_500(req);\n    httpd_resp_set_type(req, "application/json");', '    if (!buf)\n        return httpd_resp_sendstr(req, "");\n    httpd_resp_set_type(req, "application/json");')); k('web: not JSON', ('        return httpd_resp_send_500(req);\n    httpd_resp_set_type(req, "application/json");\n    httpd_resp_set_hdr(req, "Cache-Control", "no-store");\n    esp_err_t ret = httpd_resp_send(req, buf, (ssize_t)len);', '        return httpd_resp_send_500(req);\n    esp_err_t ret = httpd_resp_send(req, buf, (ssize_t)len);')); k('web: not cleared', ('    server_from_req(req)->trend_clear();\n', '')); k('web: no page', ('        {"/trends", HTTP_GET, trends_handler, this},\n', '')); k('web: wrong page', ('httpd_resp_sendstr(req, TRENDS_HTML)', 'httpd_resp_sendstr(req, EVENTS_HTML + 1)')); k('web: no data', ('        {"/api/trend", HTTP_GET, trend_get_handler, this},\n', '')); k('web: cleared by looking at it', ('{"/api/trend/clear", HTTP_POST,', '{"/api/trend/clear", HTTP_GET,'))
    # the export
    c = lambda n, *p: mut('csv: ' + n, *p)
    c('newest sector first', ('(newest + i) % m_sectors', '(newest + i - 1) % m_sectors')); c('not from the oldest', ('(newest + i) % m_sectors', '(i - 1) % m_sectors')); c('goes on with the recording', ('(newest + i) % m_sectors', '(m_sector + i) % m_sectors')); c('not the newest sector', ('start && i <= m_sectors', 'start && i < m_sectors')); c('not the oldest sector', ('for (int i = 1; start', 'for (int i = 2; start')); c('a sector twice', ('start && i <= m_sectors', 'start && i <= m_sectors + 1')); c('locked while sending', ('        xSemaphoreGive(m_mutex);\n\n        for (int k = 0; there', '        struct Give { SemaphoreHandle_t m; ~Give() { xSemaphoreGive(m); } } give{m_mutex};\n\n        for (int k = 0; there')); c('lock kept', ('    const int newest = m_sector;  // as it is now: recording may go on to the next one meanwhile\n    xSemaphoreGive(m_mutex);\n', '    const int newest = m_sector;\n'))
    c('values without a clock', ('for (int i = 1; start &&', 'for (int i = 1;')); c('a sector that cannot be read', ('for (int k = 0; there && ok', 'for (int k = 0; ok')); c('checksum ignored', ('if (r.crc != crc(r) || r.ts < start || r.ts >= start + hours', 'if (r.ts < start || r.ts >= start + hours')); c('too old ones', ('r.ts < start || r.ts >= start + hours', 'r.ts >= start + hours')); c('the oldest one left out', ('r.ts < start || r.ts >= start + hours', 'r.ts <= start || r.ts >= start + hours')); c('too new ones', (' || r.ts >= start + hours * 3600', '')); c('one too new', ('r.ts >= start + hours', 'r.ts > start + hours')); c('always 24 hours', ('start + hours * 3600)', 'start + 24 * 3600)'))
    c('last record', ('there && ok && k < RECORDS', 'there && ok && k < RECORDS - 1')); c('first record', ('for (int k = 0; there', 'for (int k = 1; there')); c('pieces too long', ('n + LINE > CSV_PIECE', 'n + LINE > CSV_PIECE + 100')); c('a piece for every line', ('n + LINE > CSV_PIECE', 'n > LINE')); c('everything sent twice', ('                n  = 0;\n', '')); c('never sent in between', ('                ok = send(out, n);\n', '')); c('lost connection not noticed', ('                ok = send(out, n);\n', '                send(out, n);\n')); c('tried again', ('    ok = ok && send(out, n);\n', '    ok = send(out, n) && ok;\n')); c('tried again for each sector', ('i <= m_sectors && ok; i++', 'i <= m_sectors; i++'), ('there && ok && k', 'there && k')); c('lost with the last piece', ('    ok = ok && send(out, n);\n', '    if (ok) send(out, n);\n')); c('last piece not sent', ('    ok = ok && send(out, n);\n', '')); c('no head', ('size_t n  = snprintf(out, CSV_PIECE,', 'size_t n  = 0 * snprintf(out, CSV_PIECE,')); c('out of memory not noticed', ('    ok = ok && send(out, n);\n    free(record);\n    return ok;', '    ok = ok && send(out, n);\n    free(record);\n    return true;'))
    c('order of the date', ('"%Y-%m-%d %H:%M", &t', '"%d-%m-%Y %H:%M", &t')); c('time of the end', ('(time_t)r.ts;', '(time_t)r.ts + INTERVAL_S;')); c('present time', ('(time_t)r.ts;', 'time(nullptr);')); c('unix time of the interval', ('(unsigned long)r.ts);', '(unsigned long)r.ts / 300);')); c('sensors swapped', ('r.temp[s] / 10.0', 'r.temp[1 - s] / 10.0')); c('whole degrees', ('",%.1f", r.temp', '",%.0f", r.temp')); c('missing temperature is a number', ('r.temp[s] != NO_TEMP ? snprintf', 'true ? snprintf')); c('missing humidity is 255', ('r.humidity != NO_HUMIDITY ? snprintf', 'true ? snprintf')); c('missing temperature: no column', ('snprintf(out + n, 12, ",");', 'snprintf(out + n, 12, "");')); c('missing humidity: no column', ('snprintf(out + n, 8, ",");', 'snprintf(out + n, 8, "");')); c('end of the line', ('",%u\\r\\n"', '",%u\\n"')); c('humidity for heating', ('",%u\\r\\n", r.heating', '",%u\\r\\n", r.humidity'))
    k('web: csv: no page', ('        {"/api/trend/csv", HTTP_GET, trend_csv_handler, this},\n', '')); k('web: csv: range not checked', ('    int hours;\n    if (!get_range(req, &hours))\n        return ESP_FAIL;\n\n    // "thermostat', '    int hours;\n    get_range(req, &hours);\n\n    // "thermostat')); k('web: csv: type', ('"text/csv"', '"text/plain"')); k('web: csv: shown instead of saved', ('            httpd_resp_set_hdr(req, "Content-Disposition", name);\n', '')); k('web: csv: kept by the browser', ('            httpd_resp_set_hdr(req, "Cache-Control", "no-store");\n            httpd', '            httpd')); k('web: csv: name', ('date, hours / 24)', 'date, hours)')); k('web: csv: date', ('"%Y-%m-%d", &t', '"%Y-%d-%m", &t')); k('web: csv: no memory', ('    if (!started)\n        return httpd_resp_send_500(req);\n', '')); k('web: csv: header for every piece', ('            started = true;\n', '')); k('web: csv: not ended', ('ok ? httpd_resp_send_chunk(req, nullptr, 0) : ESP_FAIL', 'ok ? ESP_OK : ESP_FAIL')); k('web: csv: ended as if complete', ('ok ? httpd_resp_send_chunk(req, nullptr, 0) : ESP_FAIL', '(ok, httpd_resp_send_chunk(req, nullptr, 0))')); k('web: csv: lost connection not told', ('return httpd_resp_send_chunk(req, text, (ssize_t)len) == ESP_OK;', 'httpd_resp_send_chunk(req, text, (ssize_t)len); return true;'))


def rtc():
    sys.path.insert(0, S + '/rtc'); import build as rb; sys.path.pop(0); sys.modules.pop('build')
    DRV, CLK = rd(rb.DRIVER), rd(rb.CLOCK)
    def mut(name, *pairs, clock=False):
        name = 'rtc: ' + name
        if os.environ.get('ONLY') and name not in os.environ['ONLY'].split('|'): return
        if not mine(): return
        c = CLK if clock else DRV
        for a, b in pairs:
            if c.count(a) != 1: print('NO MATCH (%d)' % c.count(a), name, a); tot[1] += 1; return
            c = c.replace(a, b)
        if os.environ.get('DRY'): tot[0] += 1; return
        w = common.out('faults', os.path.basename(WORK), 'rtc'); common.write(w + '/rv3028.c', DRV if clock else c); common.write(w + '/SystemClock.cpp', c if clock else CLK)
        try: t = rb.run(w + '/rv3028.c', w + '/SystemClock.cpp', w)
        except subprocess.TimeoutExpired: tot[0] += 1; print('%-62s caught: hang' % name, flush=True); return
        if t is None: tot[1] += 1; print('COMPILE', name); return
        l = t.stdout.splitlines()
        if t.returncode and not any(x.startswith('FAIL') for x in l): l.append('FAIL crashed')
        report(name, l, t.returncode)
    d = mut
    d('address', ('#define ADDR       0x52', '#define ADDR       0x51')); d('speed', ('400 * 1000', '1000 * 1000')); d('waits too long for an answer', ('#define TIMEOUT_MS 20', '#define TIMEOUT_MS 1000')); d('other device reported', ('return ESP_ERR_NOT_FOUND;', 'return ret;')); d('not there: shown as found', ('    if (ret != ESP_OK) {\n        i2c_master_bus_rm_device(h->dev);\n        free(h);\n        return ESP_ERR_NOT_FOUND;\n    }\n', '')); d('not there: device left', ('    if (ret != ESP_OK) {\n        i2c_master_bus_rm_device(h->dev);\n', '    if (ret != ESP_OK) {\n')); d('not there: errors in the log', ('    esp_log_level_set("i2c.master", ESP_LOG_NONE);\n', '')); d('errors stay out of the log', ('    esp_log_level_set("i2c.master", level);\n', '')); d('bus error ignored', ('    if (ret != ESP_OK) {\n        free(h);\n        return ret;\n    }\n', '')); d('deleted: device left', ('    i2c_master_bus_rm_device(handle->dev);\n', ''))
    d('backup flag not cleared', ('        write_reg(h, REG_STATUS, status & ~STATUS_BSF);\n', '')); d('backup flag: wrong bit', ('STATUS_BSF    0x20', 'STATUS_BSF    0x10')); d('backup flag: everything cleared', ('status & ~STATUS_BSF', '0')); d('backup not set up', ('    ret     = setup_backup(h);\n', '    (void)setup_backup; ret = ESP_OK;\n')); d('failure not reported', ('*backup = ret == ESP_OK;', '*backup = true;')); d('success not reported', ('*backup = ret == ESP_OK;', '*backup = false;')); d('failure not in the log', ('    if (ret != ESP_OK)\n        ESP_LOGW(TAG, "Could not', '    if (0)\n        ESP_LOGW(TAG, "Could not')); d('failure: no clock at all', ('    *out_handle = h;\n    return ESP_OK;', '    *out_handle = h;\n    return ret;'))
    d('does not wait for the refresh', ('    ESP_RETURN_ON_ERROR(wait_eeprom(h), TAG, "EEPROM busy");\n', '')); d('calibration lost', ('(backup & BACKUP_OFFSET) | BACKUP_FEDE', 'BACKUP_FEDE')); d('calibration: wrong bit', ('BACKUP_OFFSET 0x80', 'BACKUP_OFFSET 0x40')); d('fast edge detection off', ('| BACKUP_FEDE | BACKUP_DSM', '| BACKUP_DSM')); d('level switching', ('BACKUP_DSM    0x04', 'BACKUP_DSM    0x0C')); d('switchover off', ('BACKUP_DSM    0x04', 'BACKUP_DSM    0x08')); d('trickle charger on', ('| BACKUP_FEDE | BACKUP_DSM', '| BACKUP_FEDE | BACKUP_DSM | 0x20')); d('the rest is kept', ('(backup & BACKUP_OFFSET) |', 'backup |')); d('written every time', ('    if (backup != want) {\n', '    if (true) {\n')); d('never written', ('    if (backup != want) {\n', '    if (false) {\n')); d('refresh not turned off', ('    ESP_RETURN_ON_ERROR(write_reg(h, REG_CONTROL1, control1 | CONTROL1_EERD), TAG, "EERD");\n', '')); d('refresh stays off', ('        esp_err_t ret2 = write_reg(h, REG_CONTROL1, control1 & ~CONTROL1_EERD);', '        esp_err_t ret2 = ESP_OK;')); d('refresh stays off after a reset', (' || (control1 & CONTROL1_EERD)', '')); d('refresh: always written', ('    if (backup != want || (control1', '    if (true || backup != want || (control1')); d('refresh: wrong bit', ('CONTROL1_EERD 0x08', 'CONTROL1_EERD 0x04')); d('control: other bits lost', ('control1 & ~CONTROL1_EERD', '0')); d('control: other bits set', ('REG_CONTROL1, control1 | CONTROL1_EERD', 'REG_CONTROL1, 0xFF')); d('refresh: failure ignored', ('        if (ret == ESP_OK)\n            ret = ret2;\n', '        (void)ret2;\n')); d('store: failure ignored', ('            ret = store_backup(h, backup, want);', '            store_backup(h, backup, want);')); d('busy after turning it off: ignored', ('        ret = wait_eeprom(h);\n        if (ret == ESP_OK)\n', ''))
    d('EEPROM accessed with the switchover on', ('    if (old & BACKUP_BSM) {\n', '    if (false) {\n')); d('switchover turned off needlessly', ('    if (old & BACKUP_BSM) {\n', '    if (true) {\n')); d('turned off: the rest lost', ('old & ~BACKUP_BSM)', '0)')); d('EEPROM address', ('write_reg(h, REG_EEADDR, REG_BACKUP)', 'write_reg(h, REG_EEADDR, 0x36)')); d('EEPROM data', ('write_reg(h, REG_EEDATA, value)', 'write_reg(h, REG_EEDATA, old)')); d('EEPROM not written', ('    ESP_RETURN_ON_ERROR(eeprom_command(h, EECMD_WRITE), TAG, "write");\n', '')); d('everything written', ('EECMD_WRITE 0x21', 'EECMD_WRITE 0x11')); d('not read back', ('    if (check != value)\n        return ESP_ERR_INVALID_RESPONSE;\n', '')); d('reads its own data back', ('    ESP_RETURN_ON_ERROR(eeprom_command(h, EECMD_READ), TAG, "read");\n', '    ESP_RETURN_ON_ERROR(write_reg(h, REG_EEDATA, value), TAG, "x");\n')); d('read back: command without effect', ('    ESP_RETURN_ON_ERROR(write_reg(h, REG_EEDATA, (uint8_t)~value), TAG, "EEDATA");\n', ''), ('EECMD_READ  0x22', 'EECMD_READ  0x12')); d('takes effect only after a power cut', ('    return write_reg(h, REG_BACKUP, value);  // now it takes effect\n', '    return ESP_OK;\n')); d('takes effect: failure ignored', ('    return write_reg(h, REG_BACKUP, value);  // now it takes effect\n', '    write_reg(h, REG_BACKUP, value);\n    return ESP_OK;\n')); d('first command left out', ('    ESP_RETURN_ON_ERROR(write_reg(h, REG_EECMD, EECMD_FIRST), TAG, "EECMD");\n', '')); d('does not wait for the EEPROM', ('    vTaskDelay(pdMS_TO_TICKS(10) + 1);  // at least 10 ms, EEbusy is not set at once (4.6.7)\n    return wait_eeprom(h);', '    return ESP_OK;')); d('asks for EEbusy at once', ('    vTaskDelay(pdMS_TO_TICKS(10) + 1);  // at least 10 ms, EEbusy is not set at once (4.6.7)\n', '')); d('waits for ever', ('i < 20; i++', 'i < 2000000000; i++')); d('waits too short', ('i < 20; i++', 'i < 3; i++')); d('busy: gives up at once', ('        vTaskDelay(pdMS_TO_TICKS(10) + 1);\n', '')); d('busy: not noticed', ('return ESP_ERR_TIMEOUT;', 'return ESP_OK;')); d('busy: wrong bit', ('STATUS_EEBUSY 0x80', 'STATUS_EEBUSY 0x40')); d('busy: bus error ignored', ('        if (ret != ESP_OK)\n            return ret;\n        if (!(status & STATUS_EEBUSY))', '        if (ret != ESP_OK)\n            return ESP_OK;\n        if (!(status & STATUS_EEBUSY))'))
    d('lost time used', ('    if (status & STATUS_PORF)\n        return ESP_ERR_INVALID_STATE;\n', '')); d('lost time: wrong bit', ('STATUS_PORF   0x01', 'STATUS_PORF   0x02')); d('12 hours understood as 24', ('    if (control2 & CONTROL2_12H)\n        return ESP_ERR_INVALID_RESPONSE;\n', '')); d('12 hours: wrong bit', ('CONTROL2_12H  0x02', 'CONTROL2_12H  0x04')); d('12 hours kept', ('    if (control2 & CONTROL2_12H) {\n', '    if (false) {\n')); d('12 hours: other bits lost', ('control2 & ~CONTROL2_12H', '0')); d('12 hours: always written', ('    if (control2 & CONTROL2_12H) {\n', '    if (true) {\n'))
    d('second 60', ('second > 59', 'second > 99')); d('minute 60', ('minute > 59', 'minute > 99')); d('hour 24', ('hour > 23', 'hour > 24')); d('month 0', ('month < 1 ||', 'month < 0 ||')); d('month 13', ('        month > 12 ||', '        month > 99 ||')); d('day 0', ('day < 1 ||', 'day < 0 ||')); d('day 32', ('day > days_in_month(yy, month)', 'day > 31')); d('second not checked', ('second < 0 || ', '')); d('minute not checked', ('minute < 0 || ', '')); d('hour not checked', ('hour < 0 || ', '')); d('year not checked', ('yy < 0 || ', '')); d('not a digit: units', ('(v & 0x0F) > 9 || ', '')); d('not a digit: tens', (' || (v >> 4) > 9', '')); d('read in pieces', ('REG_SECONDS, r, sizeof(r))', 'REG_SECONDS, r, 6)')); d('hours and minutes swapped', ('hour * 3600 + minute * 60', 'minute * 3600 + hour * 60')); d('seconds lost', (' + second;', ';')); d('date and weekday swapped', ('day = from_bcd(r[4])', 'day = from_bcd(r[3])')); d('read: bcd', ('-1 : (v >> 4) * 10', '-1 : (v >> 4) * 16')); d('written: bcd', ('v / 10 << 4', 'v / 10 << 3')); d('leap day', ('    if (month > 2 && y % 4 == 0)\n        d++;\n', '')); d('leap day: in February', ('month > 2 && y', 'month > 1 && y')); d('leap day: in April', ('month > 2 && y', 'month > 3 && y')); d('leap years before', ('(y + 3) / 4', 'y / 4')); d('29 February', (' + (month == 2 && year % 4 == 0)', '')); d('start of the century', ('10957', '10956')); d('year off by one', ('days_of(2000 + yy', 'days_of(2001 + yy'))
    d('set: local time', ('gmtime_r(&t, &tm);', 't += 3600; gmtime_r(&t, &tm);')); d('set: before 2000', ('tm.tm_year < 100 || ', '')); d('set: after 2099', (' || tm.tm_year > 199', '')); d('set: last year left out', ('tm.tm_year > 199', 'tm.tm_year > 198')); d('set: month', ('tm.tm_mon + 1', 'tm.tm_mon')); d('set: weekday', ('(uint8_t)tm.tm_wday', '(uint8_t)(tm.tm_wday + 1)')); d('set: from the minutes on', ('buf[8] = {REG_SECONDS, ', 'buf[8] = {REG_SECONDS + 1, ')); d('set: without the year', ('buf, sizeof(buf), TIMEOUT_MS), TAG, "time"', 'buf, sizeof(buf) - 1, TIMEOUT_MS), TAG, "time"')); d('set: failure ignored', ('    ESP_RETURN_ON_ERROR(i2c_master_transmit(handle->dev, buf, sizeof(buf), TIMEOUT_MS), TAG, "time");', '    i2c_master_transmit(handle->dev, buf, sizeof(buf), TIMEOUT_MS);')); d('set: flag not cleared', ('    if (status & STATUS_PORF)\n        return write_reg(handle, REG_STATUS, status & ~STATUS_PORF);\n', '')); d('set: all flags cleared', ('status & ~STATUS_PORF', '0')); d('set: flag always written', ('    if (status & STATUS_PORF)\n        return write_reg', '    if (true)\n        return write_reg')); d('set: flag failure ignored', ('        return write_reg(handle, REG_STATUS, status & ~STATUS_PORF);', '        write_reg(handle, REG_STATUS, status & ~STATUS_PORF);'))
    c = lambda n, *p: mut('clock: ' + n, *p, clock=True)
    c('no chip: crash', ('        ESP_LOGW(TAG, "No real-time clock: after a power cut the schedule has to wait for NTP");\n        return;\n', '        ESP_LOGW(TAG, "No real-time clock: after a power cut the schedule has to wait for NTP");\n')); c('time not used', ('        settimeofday(&tv, nullptr);\n', '')); c('lost time used', ('err == ESP_OK && t >= PLAUSIBLE', 'err != ESP_FAIL')); c('too early', ('err == ESP_OK && t >= PLAUSIBLE', 'err == ESP_OK')); c('the first possible time', ('t >= PLAUSIBLE', 't > PLAUSIBLE')); c('half a second', ('= 500000;', '= 0;')); c('state after the start', ('        m_state  = Rtc::OK;\n        m_source', '        m_source')); c('source after the start', ('        m_source = Source::RTC;\n', '')); c('source: as NTP', ('m_source = Source::RTC;', 'm_source = Source::NTP;')); c('written back', ('        m_source = Source::RTC;\n', '        m_source = Source::RTC; m_pending = true;\n')); c('no time is no chip', ('err == ESP_OK || err == ESP_ERR_INVALID_STATE ||', 'err == ESP_OK ||')); c('nonsense is no chip', (' || err == ESP_ERR_INVALID_RESPONSE', '')); c('too early is no chip', ('err == ESP_OK || err == ESP_ERR_INVALID_STATE', 'err == ESP_ERR_INVALID_STATE')); c('no answer is no time', ('lost ? Rtc::LOST : Rtc::MISSING', 'Rtc::LOST')); c('backup not known', ('rtc && backup;', 'false;')); c('backup always', ('rtc && backup;', 'true;')); c('chip not remembered', ('    m_rtc    = rtc;\n', '')); c('NTP: source', ('    m_source  = Source::NTP;\n', '')); c('NTP: not passed on', ('    m_pending = true;\n}', '}')); c('NTP: in its own task', ('    m_pending = true;\n}', '    m_pending = true;\n    update();\n}')); c('NTP: again and again', ('m_pending.exchange(false)', 'm_pending.load()')); c('NTP: without a chip', ('!m_rtc || !m_pending', '!m_pending')); c('NTP: 1970 passed on', ('    if (tv.tv_sec < PLAUSIBLE)\n        return;\n', '')); c('NTP: not rounded', (' + (tv.tv_usec >= 500000)', '')); c('NTP: always rounded up', (' + (tv.tv_usec >= 500000)', ' + 1')); c('NTP: half rounded down', ('tv.tv_usec >= 500000', 'tv.tv_usec > 500000')); c('NTP: state', ('        m_state  = Rtc::OK;\n        m_failed', '        m_failed')); c('failure: not tried again', ('    m_pending = true;  // again', '    // again')); c('failure: log full', ('    if (!m_failed)\n', '')); c('failure: not in the log', ('    if (!m_failed)\n', '    if (m_failed)\n')); c('failure: only once ever', ('        m_failed = false;\n', '')); c('failure: not noticed', ('    if (err == ESP_OK)\n    {\n        m_state', '    if (true)\n    {\n        m_state'))
    k = lambda n, *p: control_mut('rtc: ' + n, 'main/ControlServer.cpp', *p); k('web: not told', ('server_from_req(req)->time_from_rtc() ? "true" : "false"', '"false"')); k('web: the wrong way round', ('server_from_req(req)->time_from_rtc() ? "true" : "false"', 'server_from_req(req)->time_from_rtc() ? "false" : "true"'))
    sys.path.insert(0, S + '/wifi'); import build as wb; sys.path.pop(0); sys.modules.pop('build'); src = rd('main/app_wifi_handler.cpp')
    def w(name, a, b):
        name = 'rtc: wifi: ' + name
        if os.environ.get('ONLY') and name not in os.environ['ONLY'].split('|'): return
        if not mine(): return
        if src.count(a) != 1: print('NO MATCH (%d)' % src.count(a), name, a); tot[1] += 1; return
        if os.environ.get('DRY'): tot[0] += 1; return
        common.write(WORK + '/wm.cpp', src.replace(a, b)); r = subprocess.run(wb.command(WORK + '/wm.cpp', 'boot.cpp', WORK + '/wm.exe', '-w'), capture_output=True, text=True)
        if r.returncode: print('COMPILE', name, r.stderr[:300]); tot[1] += 1; return
        t = subprocess.run([WORK + '/wm.exe'], capture_output=True, text=True, timeout=300); l = [x for x in t.stdout.splitlines()]
        if t.returncode and not any(x.startswith('FAIL') for x in l): l.append('FAIL crashed')
        report(name, l, t.returncode)
    w('not told', '\tif (s_time_sync_cb)\n\t\ts_time_sync_cb();\n', ''); w('nobody to tell: crash', '\tif (s_time_sync_cb)\n\t\ts_time_sync_cb();\n', '\ts_time_sync_cb();\n'); w('not remembered', '\ts_time_sync_cb = cb;\n', ''); w('NTP not watched', '\tesp_sntp_set_time_sync_notification_cb(ntp_sync_cb);\n', '')


GROUPS = ['screens', 'screens2', 'screens3', 'home', 'second', 'ring', 'dim', 'font', 'mode', 'bar', 'hkmenu', 'wifi', 'control', 'control2', 'control3', 'hk', 'driver', 'mock', 'trend', 'rtc', 'fan']  # and null: no fault, must not be caught


def main():
    args = sys.argv[1:]
    jobs = 1
    if '-j' in args:
        i = args.index('-j'); jobs = int(args[i + 1]); del args[i:i + 2]
    unknown = [a for a in args if a not in GROUPS + ['null']]
    if unknown:
        sys.exit('Unknown: %s. There are: %s' % (' '.join(unknown), ' '.join(GROUPS + ['null'])))
    t0 = time.time()
    if jobs > 1:
        ps = [subprocess.Popen([sys.executable, '-u', __file__] + args, env=dict(os.environ, PART='%d/%d' % (k, jobs))) for k in range(jobs)]
        try:
            sys.exit(max([p.wait() for p in ps]))
        except KeyboardInterrupt:
            for p in ps:
                p.kill()
            raise
    for part in args or GROUPS:
        globals()[part]()
    print('%d as they should be, %d gaps in the tests or not run, %.0f s' % (tot[0], tot[1], time.time() - t0))
    sys.exit(1 if tot[1] else 0)


main()

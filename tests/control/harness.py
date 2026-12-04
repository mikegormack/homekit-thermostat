"""harness.py test     the thermostat and its web page: drives host.exe (see build.py and host.cpp)
   harness.py homekit  the same for HomeKit
   harness.py serve    serves the real pages on localhost:8099 (the API is answered by the real C++ handlers)"""
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import common
import atexit, json, re, subprocess, threading, time
H = os.environ.get('TEST_DIR') or common.out('control')  # with host.exe
R = common.ROOT + '/main/'

class Host:
    def __init__(self, **env):
        self.p = subprocess.Popen([os.path.join(H, 'host.exe')], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=open(os.path.join(H, 'host.log'), 'a' if env else 'w'), env=dict(os.environ, **env))
        self.l = threading.Lock(); atexit.register(self.p.kill)
    def req(self, m, u, body=b''):
        with self.l:
            self.p.stdin.write(('%s %s %d\n' % (m, u, len(body))).encode() + body); self.p.stdin.flush()
            code, typ, n = self.p.stdout.readline().decode().rsplit(' ', 2)[0:3] if False else self._head()
            return code, typ, self.p.stdout.read(n)
    def _head(self):
        h = self.p.stdout.readline().decode().strip()
        code, rest = h.split(' ', 1); typ, n = rest.rsplit(' ', 1)
        return int(code), typ, int(n)
    def get(self, u): return json.loads(self.req('GET', u)[2])
    def post(self, u, o=None, raw=None):
        c, _, b = self.req('POST', u, raw if raw is not None else (json.dumps(o).encode() if o is not None else b''))
        return c, b.decode()
    def ctl(self, m, v): self.req(m, str(v)); time.sleep(0.45)   # > one 5 s sample at 20x

def week(**kw):
    def w(en, s, e, sp): return dict(enabled=en, start_h=s[0], start_min=s[1], end_h=e[0], end_min=e[1], setpoint=sp)
    return {'days': [{'windows': [w(True, (6, 30), (8, 30), 20.5), w(True, (22, 0), (1, 0), 18)]},
                     {'windows': [w(True, (8, 0), (23, 0), 21), w(False, (0, 0), (0, 0), 20)]}]}

def homekit():
    n = [0, 0]
    def ck(name, cond, info=''):
        if not cond and os.environ.get('FIRST'): print('FAIL ' + name, info, flush=True); h.p.kill(); os._exit(1)
        n[0 if cond else 1] += 1; print(('ok   ' if cond else 'FAIL ') + name, '' if cond else info, flush=True)
    def hc(m, v='0', x=None): return (x or h).req(m, str(v))[2].decode()
    put = lambda t, w=.25: (hc('HKPUT', t), time.sleep(w))[0]
    val = lambda: {k: v[0] for k, v in json.loads(hc('HKGET')).items()}; V = lambda: (lambda v: (v['33'], v['35'], v['F'], v['25']))(val())
    S = lambda: h.get('/api/status'); ev = lambda k=3: [(e['type'], e['src'], e['val']) for e in h.get('/api/log')[:k]]
    MON = 1764547200; WK = week()
    h = Host(); h.req("URIS", "0"); time.sleep(.4)
    ck('not started without Wi-Fi', hc('HKSTAT') == "0 '' -" and hc('HKINFO').startswith('|'), hc('HKSTAT')); hc('HKSTART'); time.sleep(.4); ck('waits for Wi-Fi', hc('HKSTAT') == "0 '' -" and hc('HKINFO').startswith('|'), hc('HKINFO')); hc('HKOPEN'); hc('HKREMOVE')
    hc('WIFI', 1); time.sleep(.8); I = hc('HKINFO').split('|'); ck('starts with it, not paired', hc('HKSTAT').startswith("2 '") and I[0] == 'Thermostat' and I[1] == '246F28A1B2C3' and I[2] == '1.0.0' and I[3:6] == ['9', '2', '16'], (hc('HKSTAT'), I))
    ck('own network name', I[6] == 'thermostat-a1b2c3', I); code, sid = I[7], I[8]; ck('setup code', re.fullmatch(r'\d{3}-\d\d-\d{3}', code) and re.fullmatch('[0-9A-Z]{4}', sid) and hc('HKSTAT') == "2 '%s' 25" % code, (code, sid, hc('HKSTAT')))
    ck('requests from before the start: nothing was reset', I[11] == '0' and I[9] == '0' and I[10] == '0', I); svc = I[12]; ck('services: thermostat first, with the right limits', svc.startswith('4A*(') and 'F[0..1]v0v1 ' in svc and '33[0..3]v0v1v3 ' in svc and '11[-20..60]' in svc and '35[5..35]' in svc and '36[0..0]' in svc and '10[0..100]' in svc and '23:Thermostat' in svc and ')49(25[' in svc and '23:Away' in svc and ')B7(B0[0..1] BF[0..1] AF[0..2] 23:Fan' in svc, svc)
    # the QR code, read independently
    m = [[c == '1' for c in l] for l in hc('HKQR').split()]; N = len(m); fmt = 0
    for r, c in [(8, 0), (8, 1), (8, 2), (8, 3), (8, 4)]: fmt = fmt << 1 | m[r][c]
    mask = (fmt ^ 0b10101) & 7; mf = [lambda r, c: (r + c) % 2, lambda r, c: r % 2, lambda r, c: c % 3, lambda r, c: (r + c) % 3, lambda r, c: (r // 2 + c // 3) % 2, lambda r, c: r * c % 2 + r * c % 3, lambda r, c: (r * c % 2 + r * c % 3) % 2, lambda r, c: ((r + c) % 2 + r * c % 3) % 2][mask]
    bits, c, up = [], N - 1, True
    while c > 0:
        if c == 6: c -= 1
        for r in (range(N - 1, -1, -1) if up else range(N)):
            for cc in (c, c - 1):
                if not ((r < 9 and cc < 9) or (r < 9 and cc >= N - 8) or (r >= N - 8 and cc < 9) or r == 6 or cc == 6 or (16 <= r <= 20 and 16 <= cc <= 20)): bits.append(m[r][cc] ^ (mf(r, cc) == 0))
        up = not up; c -= 2
    v_ = lambda a, k: int(''.join('1' if b else '0' for b in bits[a:a + k]), 2); AN = '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:'; n_ = v_(4, 9); t = ''; a = 13
    while len(t) + 1 < n_: t += AN[v_(a, 11) // 45] + AN[v_(a, 11) % 45]; a += 11
    if len(t) < n_: t += AN[v_(a, 6)]
    p_ = int(t[7:16], 36) if t.startswith('X-HM://') else 0; ck('QR code: the code, a thermostat, over IP, and the id', N == 25 and len(t) == 20 and p_ & 0x7ffffff == int(code.replace('-', '')) and p_ >> 31 & 255 == 9 and p_ >> 28 & 1 == 1 and p_ >> 30 & 1 == 0 and p_ >> 29 & 1 == 0 and t[16:] == sid, (t, p_))
    ck('the code is not in the log, nor on the web', code not in open(os.path.join(H, 'host.log'), errors='replace').read() and code not in json.dumps(S()), code)
    # state
    h.post('/api/schedule', WK); h.ctl('CLOCK', MON + 7 * 3600); h.ctl('TEMP', 18); ck('home by the schedule: auto, heating', V() == (3, 20.5, 1, 0), V()); v = val(); ck('readings', v['11'] == 18 and v['10'] == 52, v)
    h.ctl('TEMP', 18.04); h.ctl('TEMP', 18.04); ck('temperature in tenths', val()['11'] == 18 and 'nan' not in hc('HKGET'), val()); hc('HKLOG'); h.ctl('TEMP', 18.03); time.sleep(.5); ck('nothing is sent without a change', hc('HKLOG') == '', ''); h.ctl('TEMP', 18.26); ck('but with one', hc('HKLOG') == '11=18.3 ', hc('HKLOG')); h.ctl('TEMP', 21); ck('warm enough: not heating', V() == (3, 20.5, 0, 0), V()); h.ctl('TEMP', 18)
    h.ctl('CLOCK', MON + 12 * 3600); ck('away by the schedule: auto, switch off, the next window', V() == (3, 18, 0, 0) and S()['setpoint'] == 7, V()); h.ctl('CLOCK', MON + 7 * 3600)
    h.post('/api/override', dict(setpoint=22.5, hours=1)); time.sleep(.3); ck('manual from the web: heat', V() == (1, 22.5, 1, 0), V()); h.post('/api/override/clear'); time.sleep(.3); ck('and back to auto', V() == (3, 20.5, 1, 0), V())
    h.post('/api/mode', dict(mode=2)); time.sleep(.3); ck('off: the set point stays, not the one of frost protection', V() == (0, 20.5, 0, 0), V()); h.ctl('TEMP', 5); ck('frost protection heating: off, heating', V() == (0, 20.5, 1, 0), V()); h.ctl('TEMP', 18)
    h.post('/api/mode', dict(mode=1)); time.sleep(.3); ck('away mode: auto, switch on', V() == (3, 20.5, 0, 1) and S()['setpoint'] == 7, V()); h.post('/api/override', dict(setpoint=22, hours=1)); time.sleep(.3); ck('manual while away: heat, switch on', V() == (1, 22, 1, 1), V()); h.post('/api/mode', dict(mode=0)); time.sleep(.3); ck('schedule again', V() == (3, 20.5, 1, 0), V())
    ck('every value was accepted by the SDK', all(x[3] == 0 for x in json.loads(hc('HKGET')).values()), hc('HKGET'))
    # readings that fail
    g = lambda k: json.loads(hc('HKGET'))[k]; h.ctl('FAIL', 1); time.sleep(1); ck('no reading: an error instead of the old one', g('11')[1:3] == [-70402, -1] and g('10')[1:3] == [-70402, -1] and g('33')[1:3] == [0, 0] and g('35')[1:3] == [0, 0] and g('F')[0] == 0, hc('HKGET')); h.ctl('FAIL', 0); ck('and back', g('11')[1:3] == [0, 0] and g('10')[1:3] == [0, 0], hc('HKGET'))
    hc('MSENS', 1); time.sleep(.3); ck('follows the primary sensor', val()['11'] == 23.3 or val()['11'] == 23.2, val()); h.ctl('FAIL', 1); time.sleep(1); ck('floor primary, ambient failed: only humidity', g('11')[1] == 0 and g('10')[1] == -70402, hc('HKGET')); h.ctl('FAIL', 0); hc('MSENS', 0); time.sleep(.3)
    h.ctl('TEMP', -15); ck('below zero', val()['11'] == -15 and g('11')[3] == 0, val()); h.ctl('TEMP', 59.96); ck('60 degrees', val()['11'] == 60 and g('11')[3] == 0, val()); h.ctl('TEMP', 18)
    # writes: temperature
    h.post('/api/log/clear'); r = put('mode=1,sp=22'); st = S(); ck('temperature: manual for two hours', st['override'] and st['setpoint'] == 22 and 7190 < st['remaining'] <= 7200 and V() == (1, 22, 1, 0) and 'ret=0,0,0' in r and ev()[0] == (3, 3, 220), (r, st, V(), ev())); r = put('sp=23.5'); ck('temperature: changed', S()['setpoint'] == 23.5 and V()[1] == 23.5, S())
    h.ctl('ADV', 3600); put('sp=19'); ck('temperature: two hours again', 7190 < S()['remaining'] <= 7200 and S()['setpoint'] == 19 and V() == (1, 19, 1, 0), S()); h.post('/api/override', dict(setpoint=20, hours=8)); time.sleep(.3); put('sp=21'); st = S(); ck('temperature: never shortens a longer one', st['setpoint'] == 21 and 28700 < st['remaining'] <= 28800, st)
    h.ctl('ADV', 29000); ck('when it runs out: auto', V()[0] == 3 and not S()['override'], (V(), S())); h.ctl('CLOCK', MON + 7 * 3600)
    r = put('mode=1,sp=20.56'); ck('temperature: from a phone set to Fahrenheit', S()['setpoint'] == 20.6 and abs(V()[1] - 20.6) < .01, (S(), V()))
    for t_ in ('sp=4', 'sp=36', 'mode=4', 'units=1', 'temp=5', 'cur=1'): b = (S()['setpoint'], S()['mode'], S()['override']); r = put(t_); ck('rejected: ' + t_, ('range' in r or 'ret=-1' in r) and (S()['setpoint'], S()['mode'], S()['override']) == b, r)
    r = put('mode=2'); ck('rejected: cooling', 'ret=-1,-70410' in r and S()['mode'] == 0 and V()[0] == 1, (r, V())); r = put('units=0'); ck('display units: Celsius is fine', 'ret=0,0' in r, r); r = put('mode=2,sp=24'); ck('one bad value: the other one counts', 'ret=-1' in r and '-70410' in r and S()['setpoint'] == 24, (r, S())); r = put('sp=nan'); ck('rejected: not a number', 'ret=-1' in r and S()['setpoint'] == 24, (r, S()))
    put('sp=22'); hc('HKLOG'); put('mode=2,sp=23', .5); ck('rejected: not even for a moment', '33=2' not in hc('HKLOG') and S()['setpoint'] == 23, S()); put('sp=24')
    # writes: mode
    h.post('/api/log/clear'); put('mode=3'); ck('auto ends it', V() == (3, 20.5, 1, 0) and not S()['override'] and ev(1) == [(15, 3, 0)], (V(), ev())); h.post('/api/log/clear'); put('mode=3'); ck('auto again: nothing to do, nothing logged', ev() == [] and V()[0] == 3, ev())
    put('mode=1'); st = S(); ck('heat: manual at the set point in use', st['override'] and st['setpoint'] == 20.5 and 7190 < st['remaining'] <= 7200 and V() == (1, 20.5, 1, 0), (st, V())); h.ctl('ADV', 600); put('mode=1'); ck('heat again: nothing changes', S()['remaining'] < 6700 and S()['setpoint'] == 20.5, S())
    put('mode=0'); st = S(); ck('off', (st['mode'], st['off'], st['override'], st['heating']) == (2, True, False, False) and V() == (0, 20.5, 0, 0) and ev(2)[-1] == (15, 3, 2) or (15, 3, 2) in ev(3), (st, V(), ev())); ck('off is stored', hc('NVM').split()[0] == '2', hc('NVM'))
    h.post('/api/log/clear'); put('sp=23'); st = S(); ck('temperature while off: nothing happens, but it is kept', st['off'] and not st['override'] and not st['heating'] and V() == (0, 23, 0, 0) and ev() == [], (st, V(), ev())); time.sleep(.6); ck('and stays', V() == (0, 23, 0, 0), V())
    put('mode=1'); st = S(); ck('heat: manual at that temperature, although off', st['override'] and st['setpoint'] == 23 and st['mode'] == 2 and st['heating'] and V() == (1, 23, 1, 0), (st, V())); put('sp=22'); ck('which can be changed', S()['setpoint'] == 22 and S()['override'], S()); h.ctl('ADV', 7300); st = S(); ck('and off again when it runs out', st['off'] and not st['heating'] and V()[0] == 0, (st, V())); h.ctl('CLOCK', MON + 7 * 3600)
    put('mode=1'); ck('heat: what was set before that is forgotten', S()['setpoint'] == 21, S()); put('mode=0'); put('mode=3'); ck('off to auto', V() == (3, 20.5, 1, 0), V())
    h.ctl('CLOCK', MON + 12 * 3600); put('mode=1'); ck('heat while away by the schedule: not at 7 degrees', S()['setpoint'] == 18 and S()['override'], S()); put('mode=3'); time.sleep(.2); put('mode=1,sp=19.5'); ck('temperature while away by the schedule', S()['setpoint'] == 19.5 and S()['override'], S()); put('mode=3'); h.ctl('CLOCK', MON + 7 * 3600)
    # together, like a scene
    put('mode=1,sp=24'); ck('together: heat at 24', S()['setpoint'] == 24 and S()['override'] and V() == (1, 24, 1, 0), (S(), V())); put('sp=25,mode=1'); ck('together: the other order', S()['setpoint'] == 25, S()); put('mode=0,sp=19'); ck('together: off at 19 is off', S()['off'] and not S()['override'] and V()[:2] == (0, 19), (S(), V())); put('mode=1,sp=22'); ck('together: on again', S()['override'] and S()['setpoint'] == 22, S()); put('mode=0'); put('mode=1'); ck('together: the 19 is gone', S()['setpoint'] == 21, S()); put('mode=0,sp=18.5'); put('mode=1'); ck('together: off at 18.5, then heat', S()['setpoint'] == 18.5 and S()['override'], S())
    hc('HKSEQ', 'mode=3;mode=1;sp=23'); time.sleep(.3); ck('one right after the other: auto, heat, temperature', S()['override'] and S()['setpoint'] == 23, S()); put('mode=3')
    # the set point of the schedule
    SP = lambda: [w['setpoint'] for d in h.get('/api/schedule')['days'] for w in d['windows']]; stored = lambda: [float(x) for x in hc('STOREDSP').split()]; commits = lambda: int(hc('COMMITS'))
    def times(): return [[(w['enabled'], w['start_h'], w['start_min'], w['end_h'], w['end_min']) for w in d['windows']] for d in h.get('/api/schedule')['days']]
    def reset(w=WK): h.post('/api/mode', dict(mode=0)); h.post('/api/schedule', w); time.sleep(.2); h.post('/api/log/clear')
    reset(); t0_ = times(); r = put('sp=22.5'); st = S(); ck('auto: changes the schedule, all windows that are enabled', SP() == [22.5, 22.5, 22.5, 20] and times() == t0_, SP()); ck('and not manually', not st['override'] and st['mode'] == 0 and st['setpoint'] == 22.5 and V() == (3, 22.5, 1, 0) and 'ret=0,0' in r, (st, V(), r)); ck('it is stored', stored() == [22.5, 22.5, 22.5, 20], stored()); ck('and logged', ev(9) == [(8, 3, 225)], ev(9))
    k_ = commits(); h.post('/api/log/clear'); put('sp=22.5'); ck('the same again: not written, not logged', commits() == k_ + 1 and ev(9) == [], (commits(), k_, ev(9)))  # clearing the log writes once
    h.ctl('ADV', 86400); ck('it stays', V()[:2] == (3, 22.5) and S()['setpoint'] == 22.5, (V(), S())); h.ctl('CLOCK', MON + 5 * 86400 + 12 * 3600); ck('also at the weekend', S()['setpoint'] == 22.5 and V()[1] == 22.5, (S(), V())); h.ctl('CLOCK', MON + 7 * 3600)
    put('sp=20.56'); ck('from a phone set to Fahrenheit', abs(SP()[0] - 20.6) < .01 and ev(1) == [(8, 3, 206)], (SP(), ev()))
    for t_ in ('sp=4', 'sp=36', 'sp=nan'): b = SP(); r = put(t_); ck('schedule, rejected: ' + t_, ('range' in r or 'ret=-1' in r) and SP() == b, (r, SP()))
    reset(); h.ctl('CLOCK', MON + 12 * 3600); put('sp=19'); st = S(); ck('between the windows: the schedule all the same', SP() == [19, 19, 19, 20] and V() == (3, 19, 0, 0), (SP(), V())); ck('but it does not heat before the window', st['setpoint'] == 7 and st['away'] and not st['override'], st); h.ctl('CLOCK', MON + 22 * 3600 + 60); ck('then it does', S()['setpoint'] == 19 and not S()['away'] and V()[:2] == (3, 19), S()); h.ctl('CLOCK', MON + 7 * 3600)
    reset(); put('away=1'); put('sp=21.5'); st = S(); ck('away: the schedule, for later', SP() == [21.5, 21.5, 21.5, 20] and st['setpoint'] == 7 and st['away'] and st['mode'] == 1 and not st['heating'] and V() == (3, 21.5, 0, 1), (SP(), st, V())); put('away=0'); ck('back home: in use', S()['setpoint'] == 21.5 and S()['heating'], S())
    reset(); put('mode=1,sp=25'); put('sp=24'); ck('heat: the schedule stays', S()['setpoint'] == 24 and S()['override'] and SP() == [20.5, 18, 21, 20], (S(), SP())); put('mode=3'); ck('and is back with auto', V() == (3, 20.5, 1, 0), V())
    put('mode=0'); put('sp=24'); ck('off: the schedule stays', SP() == [20.5, 18, 21, 20] and S()['off'], SP()); put('mode=0,sp=23'); ck('off together with a temperature: too', SP() == [20.5, 18, 21, 20] and S()['off'], SP()); put('mode=3'); ck('auto after that: too', SP() == [20.5, 18, 21, 20] and V()[:2] == (3, 20.5), (SP(), V()))
    put('mode=0'); put('mode=3,sp=24'); ck('together: off to auto at 24', SP() == [24, 24, 24, 20] and S()['mode'] == 0 and V()[:2] == (3, 24) and (8, 3, 240) in ev(9), (SP(), V(), ev(9))); reset(); put('mode=1,sp=25'); put('sp=23,mode=3'); ck('together: heat to auto at 23', SP() == [23, 23, 23, 20] and not S()['override'] and V() == (3, 23, 1, 0), (SP(), V())); put('mode=3,sp=22'); ck('together: auto to auto at 22', SP() == [22, 22, 22, 20] and V() == (3, 22, 1, 0), (SP(), V()))
    reset(); hc('HKSEQ', 'mode=1,sp=25;mode=3;sp=24'); time.sleep(.3); ck('one right after the other: auto, then the temperature', SP() == [24, 24, 24, 20] and not S()['override'] and V() == (3, 24, 1, 0), (SP(), V())); reset(); hc('HKSEQ', 'mode=1;sp=24;mode=3'); time.sleep(.3); ck('heat, temperature, auto: that was the manual one', SP() == [20.5, 18, 21, 20] and V() == (3, 20.5, 1, 0), (SP(), V())); hc('HKSEQ', 'mode=0;sp=24;mode=1'); time.sleep(.3); ck('off, temperature, heat: kept for it', SP() == [20.5, 18, 21, 20] and S()['setpoint'] == 24 and S()['override'], (SP(), S()))
    reset(); hc('HKSEQ', 'sp=24;mode=0'); time.sleep(.3); put('mode=1'); ck('temperature in auto, off, heat: it was not meant for that', S()['setpoint'] == 21 and S()['override'], S())
    for hh_ in (7, 12): reset(); h.ctl('CLOCK', MON + hh_ * 3600); hc('HKSEQ', 'sp=23.5;mode=1'); time.sleep(.3); ck('temperature, then heat at %d:00: heats at that' % hh_, S()['setpoint'] == 23.5 and S()['override'] and SP() == [23.5, 23.5, 23.5, 20], (S(), SP()))
    h.ctl('CLOCK', MON + 7 * 3600); reset(); put('away=1'); hc('HKSEQ', 'sp=23;mode=1'); time.sleep(.3); ck('the same while away', S()['setpoint'] == 23 and S()['override'], S())
    # the state has changed, but the Home app does not show that yet
    reset(); hc('HKPRE', '0;sp=25'); time.sleep(.3); st = S(); ck('manual at the knob just before: that one is changed, not the schedule', st['override'] and st['setpoint'] == 25 and SP() == [20.5, 18, 21, 20] and V() == (1, 25, 1, 0), (st, SP(), V())); hc('HKPRE', '1;sp=24'); time.sleep(.3); st = S(); ck('manual has just ended: manual again, not the schedule', st['override'] and st['setpoint'] == 24 and SP() == [20.5, 18, 21, 20], (st, SP()))
    reset(); hc('HKPRE', '2;sp=25'); time.sleep(.3); st = S(); ck('just switched off: stays off, and so does the schedule', st['off'] and not st['override'] and SP() == [20.5, 18, 21, 20] and V()[0] == 0, (st, SP(), V())); reset(); hc('HKLOG'); hc('HKSTALL', 'sp=26'); time.sleep(.3); l = hc('HKLOG').split(); ck('schedule: no going back to the old value in between', [x for x in l if x.startswith('35=')] == ['35=26'] and V()[:2] == (3, 26), l)
    reset(); b = hc('SAVE')[0]; hc('NVSFAIL', 1); put('sp=23'); ck('schedule cannot be stored: in use all the same, and the menu is not told', S()['setpoint'] == 23 and hc('SAVE')[0] == b, (S(), hc('SAVE'))); hc('NVSFAIL', 0)
    # which window is shown
    def wk(*ws): return {'days': [{'windows': [dict(zip(('enabled', 'start_h', 'start_min', 'end_h', 'end_min', 'setpoint'), w)) for w in ws[k:k + 2]]} for k in (0, 2)]}
    A, B_, C_, D_ = (True, 6, 30, 8, 30, 20.5), (True, 22, 0, 1, 0, 18), (True, 8, 0, 23, 0, 21), (True, 5, 0, 6, 0, 16); no = lambda w: (False,) + w[1:]
    for nm, w, at_ in (('all', wk(A, B_, C_, D_), (('Mon 05:00', 0, 5, 0, 20.5), ('Mon 06:29', 0, 6, 29, 20.5), ('Mon 06:30', 0, 6, 30, 20.5), ('Mon 08:30', 0, 8, 30, 18), ('Mon 22:00', 0, 22, 0, 18), ('Tue 00:30', 1, 0, 30, 18), ('Tue 01:00', 1, 1, 0, 20.5), ('Sat 00:30', 5, 0, 30, 18), ('Sat 01:00', 5, 1, 0, 16), ('Sat 06:00', 5, 6, 0, 21), ('Sat 23:00', 5, 23, 0, 16), ('Sun 23:00', 6, 23, 0, 20.5))),
                       ('weekdays only', wk(A, no(B_), no(C_), no(D_)), (('Fri 09:00', 4, 9, 0, 20.5), ('Sun 23:30', 6, 23, 30, 20.5))), ('weekends only', wk(no(A), no(B_), C_, no(D_)), (('Sun 23:30', 6, 23, 30, 21), ('Mon 07:00', 0, 7, 0, 21))), ('the later one empty', wk(A, (True, 10, 0, 10, 0, 30), C_, D_), (('Mon 09:00', 0, 9, 0, 20.5),)), ('one that has not been set', wk(A, no(B_), no(C_), no(D_)), (('Mon 12:00', 0, 12, 0, 20.5),))):
        reset(w)
        for n_, d, hh_, mm_, want in at_: h.ctl('CLOCK', MON + d * 86400 + hh_ * 3600 + mm_ * 60); ck('shown with %s, %s' % (nm, n_), V()[:2] == (3, want), (V(), S()))
    h.ctl('CLOCK', MON + 12 * 3600); reset(wk(no(A), no(B_), no(C_), no(D_))); ck('no window at all: what applies', V()[:2] == (3, 7), V()); put('sp=22'); ck('there is nothing to change', V()[:2] == (3, 7) and SP() == [20.5, 18, 21, 16] and ev(9) == [] and not S()['override'], (V(), SP(), ev(9))); put('mode=1'); ck('heat: not at 7 degrees', S()['setpoint'] == 21 and S()['heating'], S())
    reset(wk((True, 10, 0, 10, 0, 30), no(B_), no(C_), no(D_))); ck('only an empty window: the same', V()[:2] == (3, 7), V()); h.ctl('CLOCK', MON + 7 * 3600); reset()
    h.ctl('CLOCK', 1000); ck('clock not set: no error, and it can be changed', V()[0] == 3 and 'nan' not in hc('HKGET'), V()); put('sp=22'); ck('clock not set: changed', SP() == [22, 22, 22, 20] and V()[:2] == (3, 22) and S()['setpoint'] == 7, (SP(), V(), S())); h.ctl('CLOCK', MON + 7 * 3600); reset()
    # the Away switch
    h.post('/api/log/clear'); r = put('away=1'); st = S(); ck('away on', (st['mode'], st['away'], st['setpoint'], st['heating']) == (1, True, 7, False) and V() == (3, 20.5, 0, 1) and 'ret=0,0' in r and (15, 3, 1) in ev(), (st, V(), ev(), r)); h.post('/api/log/clear'); put('away=1'); ck('away on again: nothing to do', ev() == [], ev()); ck('away is stored', hc('NVM').split()[0] == '1', hc('NVM'))
    put('away=0'); st = S(); ck('away off: the schedule', st['mode'] == 0 and V() == (3, 20.5, 1, 0) and ev(2)[-1] == (15, 3, 0), (st, V(), ev())); h.post('/api/log/clear'); put('away=0'); ck('away off again: nothing to do', ev() == [] and S()['mode'] == 0, ev())
    put('mode=1,sp=23'); put('away=1'); st = S(); ck('away ends a manual one', st['mode'] == 1 and not st['override'] and not st['heating'] and V() == (3, 20.5, 0, 1), (st, V())); put('mode=1,sp=22'); ck('away: the temperature can still be set', S()['override'] and S()['mode'] == 1 and V() == (1, 22, 1, 1), (S(), V())); put('away=1'); ck('leaving again ends that', not S()['override'] and V() == (3, 20.5, 0, 1), V())
    put('mode=1,sp=22'); put('away=0'); st = S(); ck('coming home keeps the temperature set just before', st['override'] and st['setpoint'] == 22 and st['mode'] == 0 and V() == (1, 22, 1, 0), (st, V())); put('mode=3')
    put('away=1'); hc('HKSEQ', 'mode=1,sp=21.5;away=0'); time.sleep(.3); ck('arriving: temperature, then switch', S()['override'] and S()['setpoint'] == 21.5 and S()['mode'] == 0, S()); put('away=1'); hc('HKSEQ', 'away=0;mode=1,sp=21.5'); time.sleep(.3); ck('arriving: switch, then temperature', S()['override'] and S()['setpoint'] == 21.5 and S()['mode'] == 0, S()); put('away=1'); put('away=0,mode=1,sp=22'); ck('arriving: both at once', S()['override'] and S()['setpoint'] == 22 and S()['mode'] == 0, S())
    put('mode=0'); h.post('/api/log/clear'); put('away=1'); st = S(); ck('off wins: leaving', st['off'] and V()[0] == 0 and V()[3] == 0 and ev() == [], (st, V(), ev())); put('away=0'); ck('off wins: arriving', S()['off'] and V()[3] == 0 and ev() == [], (S(), V())); put('away=0,sp=22'); ck('off wins: arriving with a temperature', S()['off'] and not S()['heating'] and not S()['override'], S()); put('mode=1'); put('away=1'); ck('off wins: leaving while manual', S()['mode'] == 2, S()); put('mode=3'); ck('auto after that', V()[0] == 3 and S()['mode'] == 0, V()); put('away=1'); put('mode=3'); ck('auto also ends away', S()['mode'] == 0 and V()[3] == 0, V()); put('away=1'); put('mode=0'); ck('off from away', S()['off'] and V()[3] == 0, V()); put('mode=3')
    # order
    hc('HKLOG'); hc('HKSTALL', 'mode=1,sp=26'); time.sleep(.3); l = hc('HKLOG').split(); ck('no going back to the old value in between', [x for x in l if x.startswith('35=')] == ['35=26'] and V()[1] == 26, l); put('mode=3')
    for t_, k_ in (('mode=1,sp=26', '35='), ('sp=24', '35='), ('away=1', '25='), ('mode=0', '33=')):
        hc('HKSLOW', t_); time.sleep(.4); l = [x for x in hc('HKLOG').split() if x.startswith(k_)]; ck('written while the state is being reported: %s stays' % t_, len(l) == 1, l); put('mode=3'); put('away=0'); reset()
    hc('HKSTALL', 'away=1'); time.sleep(.3); l = hc('HKLOG').split(); ck('nor for the switch', [x for x in l if x.startswith('25=')] == ['25=1'] and V()[3] == 1, l); hc('HKSTALL', 'mode=0'); time.sleep(.3); l = hc('HKLOG').split(); ck('nor for the mode', [x for x in l if x.startswith('33=')] == ['33=0'], l); put('mode=3')
    for t_ in ('mode=1,sp=25', 'sp=25', 'mode=3', 'mode=3,sp=25', 'away=1'): h.post('/api/mode', dict(mode=0)); time.sleep(.3); h.post('/api/log/clear'); hc('HKOFF', t_); time.sleep(.3); st = S(); ck('off on the web after ' + t_ + ': off', st['off'] and not st['override'] and st['mode'] == 2 and V()[0] == 0 and V()[3] == 0 and SP() == [20.5, 18, 21, 20] and [e for e in ev(9) if e[0] in (3, 8, 15)] == [(15, 0, 2)], (st, V(), ev(9)))
    h.post('/api/mode', dict(mode=0)); time.sleep(.3); hc('HKLOG'); r = hc('HKFLOOD', 'sp=26'); time.sleep(.5); ck('queue full: not even for a moment', '35=26' not in hc('HKLOG')); ck('queue full: busy, not shown as accepted', 'ret=-1,-70403' in r and S()['setpoint'] == 20.5 and V()[1] == 20.5, (r, S(), V())); r = hc('HKFLOOD', 'away=1'); time.sleep(.5); ck('queue full: the switch too', 'ret=-1,-70403' in r and V()[3] == 0, (r, V())); put('mode=1,sp=22'); ck('works again after that', S()['setpoint'] == 22 and V() == (1, 22, 1, 0), (S(), V())); h.post('/api/override/clear'); time.sleep(.3); ck('and is kept up to date', V() == (3, 20.5, 1, 0), V()); put('mode=3')
    before = hc('SAVE')[0]; hc('NVSFAIL', 1); put('away=1'); ck('cannot be stored: in use all the same, and the menu is not told', S()['mode'] == 1 and hc('SAVE')[0] == before, hc('SAVE')); hc('NVSFAIL', 0); put('away=0')
    for t_, m_ in (('away=1', 0), ('away=0', 1), ('sp=25', 1), ('mode=3,sp=25', 1), ('mode=1', 0), ('mode=3', 1), ('mode=0', 0)):
        h.post('/api/mode', dict(mode=1 if t_ == 'away=0' else 0)); time.sleep(.3); h.post('/api/log/clear'); hc('HKMODE', '%s;%d' % (t_, m_)); time.sleep(.3); st = S(); ck('mode %d on the web after %s: that came last' % (m_, t_), st['mode'] == m_ and not st['override'] and SP() == [20.5, 18, 21, 20] and [e for e in ev(9) if e[0] in (3, 8, 15)] == [(15, 0, m_)], (st, ev(9)))
    h.post('/api/mode', dict(mode=0)); time.sleep(.3)
    # the fan
    FV = lambda: (lambda v: (v['B0'], v['BF'], v['AF']))(val()); FS = lambda: S()['fan']; fan = lambda **o: (h.post('/api/fan', o), time.sleep(.3))
    ck('fan: off, auto for later', FV() == (0, 1, 0) and FS() == 0, FV()); fan(mode=1); ck('fan: on: active, manual, blowing', FV() == (0 + 1, 0, 2), FV()); fan(mode=2); ck('fan: auto, dry: active, auto, idle', FV() == (1, 1, 1), FV())
    hc('HUM', 75); time.sleep(.6); ck('fan: auto, humid: blowing', FV() == (1, 1, 2) and S()['fan_on'], FV()); hc('HUM', 52); fan(mode=0); ck('fan: off again: auto kept for later', FV() == (0, 1, 0), FV())
    h.post('/api/log/clear'); r = put('active=1'); ck('fan: switched on: auto, as shown', FS() == 2 and 'ret=0,0' in r and ev(1) == [(19, 3, 2)], (FS(), r, ev())); put('active=0'); ck('fan: switched off', FS() == 0 and FV() == (0, 1, 0), (FS(), FV()))
    r = put('fanauto=0'); ck('fan: manual while off: kept, nothing switched', FS() == 0 and FV() == (0, 0, 0) and 'ret=0,0' in r, (FS(), FV(), r)); time.sleep(.6); ck('fan: and stays', FV() == (0, 0, 0), FV()); put('active=1'); ck('fan: then on: manual', FS() == 1 and FV() == (1, 0, 2), (FS(), FV()))
    put('fanauto=1'); ck('fan: auto while on', FS() == 2 and FV() == (1, 1, 1), (FS(), FV())); put('fanauto=0'); ck('fan: manual while on', FS() == 1 and FV() == (1, 0, 2), (FS(), FV()))
    put('active=0,fanauto=1'); ck('fan: together: off, auto for later', FS() == 0 and FV() == (0, 1, 0), (FS(), FV())); put('fanauto=0,active=1'); ck('fan: together: on, manual', FS() == 1 and FV() == (1, 0, 2), (FS(), FV())); put('active=1,fanauto=1'); ck('fan: together: on, auto', FS() == 2, FS())
    for t_ in ('active=2', 'fanauto=2', 'fancur=1', 'fancur=2'): b = (FS(), FV()); r = put(t_); ck('fan: rejected: ' + t_, ('range' in r or 'ret=-1' in r) and (FS(), FV()) == b, (r, FS(), FV()))
    put('active=0'); r = hc('HKFLOOD', 'active=1'); time.sleep(.5); ck('fan: queue full: busy, not switched', 'ret=-1,-70403' in r and FS() == 0 and FV()[0] == 0, (r, FS(), FV()))
    h.post('/api/log/clear'); hc('HKFLOOD', 'fanauto=0'); time.sleep(.5); ck('fan: queue full, only for later: nothing to switch, so kept', FV() == (0, 0, 0) and FS() == 0, FV()); put('fanauto=1')
    ck('fan: every value was accepted by the SDK', all(json.loads(hc('HKGET'))[k][3] == 0 for k in ('B0', 'BF', 'AF')), hc('HKGET'))
    # pairing
    hc('HKOPEN'); time.sleep(.2); ck('opening the page: can be found again', hc('HKINFO').split('|')[10] == '1', hc('HKINFO')); hc('HKREMOVE'); time.sleep(.2); ck('nothing to remove', hc('HKINFO').split('|')[11] == '0' and hc('HKSTAT').startswith('2 '), hc('HKINFO'))
    hc('HKEV', '1,1'); ck('paired', hc('HKSTAT').startswith("3 '"), hc('HKSTAT')); hc('HKOPEN'); time.sleep(.2); ck('paired: stays closed', hc('HKINFO').split('|')[10] == '1', hc('HKINFO')); hc('HKEV', '3,1'); hc('HKEV', '1,2'); hc('HKEV', '2,1'); ck('one of two removed: still paired', hc('HKSTAT').startswith('3 '), hc('HKSTAT')); hc('HKEV', '2,0'); ck('the last one removed', hc('HKSTAT').startswith("2 '%s'" % code), hc('HKSTAT')); hc('HKEV', '1,1'); hc('HKREMOVE'); time.sleep(.2); ck('removed at the thermostat', hc('HKSTAT') == "4 '' -" and hc('HKINFO').split('|')[11] == '1', hc('HKSTAT')); hc('HKREMOVE'); time.sleep(.2); ck('only once', hc('HKINFO').split('|')[11] == '1', hc('HKINFO')); ck('the heating goes on', S()['mode'] == 0); h.p.kill()
    def run(**env):
        x = Host(**env); hc('WIFI', 1, x); hc('HKSTART', 0, x); time.sleep(1); r = hc('HKSTAT', 0, x), hc('HKINFO', 0, x).split('|'), x; return r
    for env, st_ in ((dict(HAPPAIRED='1'), '3'), (dict(HAPPAIRED='0'), '2'), (dict(HAPINITFAIL='1'), '5'), (dict(HAPSTARTFAIL='1'), '5'), (dict(HKNVSFAIL='1'), '5')):
        s_, I, x = run(**env); ck('start with %s' % env, s_[0] == st_ and (st_ in '23') == ("'%s'" % I[7] in s_ and I[7] != ''), (s_, I)); ck('the thermostat works anyway (%s)' % env, x.get('/api/status')['mode'] == 0); x.p.kill()
    s_, I, x = run(HAPPAIRED='1', HAPRESETFAIL='1'); hc('HKREMOVE', 0, x); time.sleep(.2); ck('removing fails: still paired', hc('HKSTAT', 0, x)[0] == '3', hc('HKSTAT', 0, x)); x.p.kill()
    s_, I, x = run(HKCODE='518-27-934', HKID='AB3D'); ck('keeps its code', I[7:9] == ['518-27-934', 'AB3D'], I); x.p.kill()
    for c_, i_ in (('518-27-93', 'AB3D'), ('518-27-9341', 'AB3D'), ('51827934', 'AB3D'), ('111-11-111', 'AB3D'), ('000-00-000', 'AB3D'), ('123-45-678', 'AB3D'), ('876-54-321', 'AB3D'), ('518-2x-934', 'AB3D'), ('518+27-934', 'AB3D'), ('518-27-934', 'AB3'), ('518-27-934', 'ab3d'), ('518-27-934', 'AB 3')):
        s_, I, x = run(HKCODE=c_, HKID=i_); ck('makes a new one instead of %s %s' % (c_, i_), I[7] != c_ and re.fullmatch(r'\d{3}-\d\d-\d{3}', I[7]) and re.fullmatch('[0-9A-Z]{4}', I[8]) and s_[0] == '2', I); x.p.kill()
    for rnd, want in (('12345678,5,6,7,8', None), ('87654321,9', None), ('0,77777777,42,0,35,10,36', '000-00-042'), ('4200000042,100000043,0,35,10,36', '000-00-043'), ('4194304001,1,2,3,4', '943-04-001')):
        s_, I, x = run(RANDOM=rnd); ck('random %s' % rnd, (I[7] == want if want else I[7] not in ('123-45-678', '876-54-321')), I); x.p.kill()
    s_, I, x = run(RANDOM='518,0,9,10,35'); ck('setup id: every kind of character', I[7] == '000-00-518' and I[8] == '09AZ', I); x.p.kill()
    for v_, w in (('v1.4.2-12-g31b14d5', '1.4.2'), ('1.4', '1.4.0'), ('ad6772a', '1.0.0'), ('7a6b', '1.0.0'), ('2.10.3', '2.10.3'), ('', '1.0.0'), ('vx', '1.0.0')): s_, I, x = run(VER=v_); ck('version %r' % v_, I[2] == w, I[2]); x.p.kill()
    for d_, w in (('2', '0'), ('1', '1'), ('0', '1'), ('3', '1')): s_, I, x = run(HKDB=d_); ck('services changed since %s: told once' % d_, I[9] == w, I[9]); x.p.kill()
    print('%d passed, %d failed' % tuple(n)); sys.exit(1 if n[1] else 0)

def test():
    h = Host(); h.req('URIS', '0'); time.sleep(0.5); n = [0, 0]  # on a busy PC it takes a while until it runs
    def ck(name, cond, info=''):
        if not cond and os.environ.get('FIRST'): print('FAIL ' + name, info, flush=True); h.p.kill(); os._exit(1)
        n[0 if cond else 1] += 1; print(('ok   ' if cond else 'FAIL ') + name, '' if cond else info)
    S = lambda: h.get('/api/status')
    ck('only the boot event at start', [e['type'] for e in h.get('/api/log')] == [10], h.get('/api/log'))
    st = S(); ck('no clock: frost protection, time null', st['setpoint'] == 7 and st['away'] and st['time'] is None, st)
    ck('default schedule disabled at 20', all(not w['enabled'] and w['setpoint'] == 20 for d in h.get('/api/schedule')['days'] for w in d['windows']))
    c, t = h.post('/api/schedule', week()); ck('schedule saved', c == 200, (c, t))
    ck('schedule round trip', h.get('/api/schedule') == week(), h.get('/api/schedule'))
    ck('body > one segment', len(json.dumps(week())) > 37)
    ck('still frost protection before NTP', S()['setpoint'] == 7)
    MON = 1764547200  # 2025-12-01 00:00 UTC, Monday
    at = lambda d, hh, mm=0: h.ctl('CLOCK', MON + d * 86400 + hh * 3600 + mm * 60)
    at(0, 7); st = S(); ck('Mon 07:00 home 20.5, heating at 18.5', st['setpoint'] == 20.5 and st['heating'] and not st['away'], st)
    h.ctl('TEMP', 20.4); ck('keeps heating below set point', S()['heating'])
    h.ctl('TEMP', 20.5); ck('stops at set point', not S()['heating'])
    h.ctl('TEMP', 20.1); ck('hysteresis holds off', not S()['heating'])
    h.ctl('TEMP', 19.9); ck('restarts below band', S()['heating'])
    at(0, 8, 30); st = S(); ck('window end -> away 7', st['setpoint'] == 7 and st['away'] and not st['heating'], st)
    at(1, 0, 30); ck('wraps midnight (Tue 00:30)', S()['setpoint'] == 18, S())
    at(1, 1, 0); ck('wrap ends 01:00', S()['setpoint'] == 7, S())
    at(5, 12); ck('Sat 12:00 weekend window', S()['setpoint'] == 21, S())
    at(5, 0, 30); ck('Fri night window runs into Sat', S()['setpoint'] == 18, S())
    at(6, 0, 30); ck('Sun 00:30 no window', S()['setpoint'] == 7, S())
    at(7, 0, 30); ck('Mon 00:30 not covered by a weekday window', S()['setpoint'] == 7, S())
    at(7, 22, 30); ck('Mon 22:30 before midnight', S()['setpoint'] == 18, S())
    at(0, 12)
    c, t = h.post('/api/override', dict(setpoint=22.5, hours=2)); time.sleep(.2); st = S()
    ck('override', c == 200 and st['setpoint'] == 22.5 and st['override'] and not st['away'] and 7100 < st['remaining'] <= 7200 and st['heating'], st)
    h.ctl('CLOCK', MON + 400 * 86400 + 12 * 3600); ck('override survives clock jump', S()['override'])
    h.ctl('ADV', 7300); st = S(); ck('override expires', not st['override'], st)
    h.post('/api/override', dict(setpoint=20, hours=1)); time.sleep(.2); ck('override again', S()['override'])
    h.post('/api/override/clear'); time.sleep(.2); ck('clear override', not S()['override'])
    h.ctl('TEMP', 10); h.post('/api/override', dict(setpoint=20, hours=1)); time.sleep(.2); ck('heating before fault', S()['heating'])
    h.ctl('FAIL', 1); time.sleep(1); st = S(); ck('sensor fault -> heating off, temp null', not st['heating'] and st['temp'] is None, st)
    h.ctl('FAIL', 0); ck('sensor recovers -> heats', S()['heating'])
    h.ctl('TEMP', 200); time.sleep(1); ck('implausible reading -> heating off', not S()['heating']); h.ctl('TEMP', 19)
    bad = lambda name, u, o=None, raw=None: ck('rejects ' + name, h.post(u, o, raw)[0] == 400, h.post(u, o, raw))
    for k, v in [('setpoint', 4.9), ('setpoint', 36), ('setpoint', None), ('setpoint', '20'), ('hours', 0), ('hours', 25), ('hours', None)]:
        o = dict(setpoint=20, hours=1); o[k] = v; bad('override %s=%r' % (k, v), '/api/override', o)
    bad('empty body', '/api/override'); bad('garbage', '/api/override', raw=b'{nope'); bad('array', '/api/override', raw=b'[1]'); bad('oversize', '/api/schedule', raw=b'x' * 5000)
    bad('deep nesting', '/api/schedule', raw=b'[' * 1000)
    for k, v in [('start_h', 24), ('start_h', -1), ('end_min', 60), ('start_min', 1.5), ('setpoint', 99), ('setpoint', None), ('enabled', 1)]:
        w = week(); w['days'][1]['windows'][1][k] = v; w['days'][0]['windows'][0]['setpoint'] = 30; bad('schedule %s=%r' % (k, v), '/api/schedule', w)
    for w in ({}, {'days': []}, {'days': [1, 2]}, {'days': week()['days'] * 2}): bad('schema %.30s' % w, '/api/schedule', w)
    ck('rejected schedules changed nothing', h.get('/api/schedule') == week())
    tz = h.get('/api/timezone'); ck('timezones', tz['index'] == 0 and len(tz['names']) == 16 and tz['names'][10] == 'Auckland', tz)
    ck('set timezone', h.post('/api/timezone', dict(index=10))[0] == 200 and h.get('/api/timezone')['index'] == 10)
    for i in (16, -1, 1.5, '1', None): bad('timezone %r' % (i,), '/api/timezone', dict(index=i))
    # settings from the knob menu
    sv = lambda: h.req('SAVE', '0')[2].decode()
    ck('timezone: current = stored', sv().split()[1:] == ['10', '10'], sv())
    h.post('/api/override/clear'); time.sleep(.2); before = h.get('/api/schedule')
    h.req('MWIN', '1,1,1,9,5,21,40,19.5'); time.sleep(.3); w = h.get('/api/schedule'); want = json.loads(json.dumps(before)); want['days'][1]['windows'][1] = dict(enabled=True, start_h=9, start_min=5, end_h=21, end_min=40, setpoint=19.5)
    ck('menu: saves that window, leaves the others', w == want and sv()[0] == '1', (w, sv())); e = h.get('/api/log')[0]; ck('menu: logged as the knob', (e['type'], e['src']) == (8, 1), e)
    h.req('CLOCK', str(MON + 5 * 86400 + 10 * 3600)); h.req('MWIN', '1,1,1,9,0,23,0,22'); h.req('MWIN', '1,0,0,8,0,23,0,21'); time.sleep(.3); ck('menu: takes effect at once', S()['setpoint'] == 22 and not S()['override'], S())
    h.req('MTZ', '3'); time.sleep(.3); ck('menu: timezone applied and stored', sv() == '1 3 3' and h.get('/api/timezone')['index'] == 3, sv()); e = h.get('/api/log')[0]; ck('menu: timezone logged', (e['type'], e['src'], e['val']) == (13, 1, 3), e)
    h.req('NVSFAIL', '1'); h.req('MTZ', '4'); time.sleep(.3); ck('menu: timezone store failure reported', sv()[0] == '2', sv()); h.req('MWIN', '0,0,1,1,0,2,0,20'); time.sleep(.3); ck('menu: schedule store failure reported', sv()[0] == '2', sv())
    h.req('NVSFAIL', '0'); h.req('MTZ', '10'); time.sleep(.3); ck('menu: works again', sv() == '1 10 10', sv())
    # two sensors
    pr = lambda x=h: x.req('PRIM', '0')[2].decode(); ev = lambda k=3, x=h: [(e['type'], e['src'], e['val']) for e in x.get('/api/log')[:k]]
    h.post('/api/override/clear'); h.ctl('CLOCK', MON + 12 * 3600); h.ctl('TEMP', 19); h.post('/api/override', dict(setpoint=21, hours=2)); time.sleep(.4); h.post('/api/log/clear'); st = S()
    ck('sensors: ambient is the default, floor is the other', st['primary'] == 0 and st['temp'] == 19 and st['alt'] == 23.25 and st['hum'] == 52 and st['heating'] and pr() == '0 -1 0 11', (st, pr()))
    c, t = h.post('/api/sensor', dict(primary=1)); time.sleep(.2); st = S(); ck('sensors: web selects the floor, at once', c == 200 and st['primary'] == 1 and st['temp'] == 23.25 and st['alt'] == 19 and st['hum'] == 52 and pr() == '1 1 1 11', (c, t, st, pr()))
    ck('sensors: the heating follows the floor', not st['heating'] and ev(2) == [(2, 255, 233), (14, 0, 1)] or ev(2) == [(2, 255, 232), (14, 0, 1)], (st, ev()))
    h.ctl('FTEMP', 20.4); st = S(); ck('sensors: floor below the set point: heats', st['heating'] and ev(1) == [(1, 255, 204)], (st, ev()))
    h.ctl('TEMP', 35); ck('sensors: ambient has no say then', S()['heating']); h.ctl('TEMP', 5); h.ctl('FTEMP', 21); ck('sensors: stops at the floor temperature', not S()['heating']); h.ctl('TEMP', 19); h.ctl('FTEMP', 20)
    h.post('/api/log/clear'); h.ctl('FFAIL', 1); time.sleep(1); st = S(); ck('sensors: floor fault: heating off, not handed to ambient', not st['heating'] and st['temp'] is None and st['alt'] == 19 and st['hum'] == 52 and pr() == '1 1 1 01', (st, pr()))
    ck('sensors: the fault is logged once, as the floor', sorted(ev(9)) == [(2, 255, 32768), (9, 255, 1)], ev(9))
    h.ctl('FFAIL', 0); st = S(); ck('sensors: floor works again: heats, logged', st['heating'] and st['temp'] == 20 and sorted(ev(2)) == [(1, 255, 200), (12, 255, 1)], (st, ev()))
    h.post('/api/log/clear'); h.ctl('FFAIL', 2); time.sleep(1.5); st = S(); ck('sensors: single misses do not matter', st['heating'] and st['temp'] == 20 and ev() == [], (st, ev())); h.ctl('FFAIL', 0)
    h.post('/api/log/clear'); h.ctl('FAIL', 1); time.sleep(1); st = S(); ck('sensors: ambient fault: floor heats on, humidity unknown, nothing logged', st['heating'] and st['temp'] == 20 and st['alt'] is None and st['hum'] is None and st['press'] is None and ev() == [], (st, ev()))
    h.req('MSENS', '0'); time.sleep(.3); st = S(); ck('sensors: menu selects the faulty one: off at once, logged', st['primary'] == 0 and st['temp'] is None and st['alt'] == 20 and not st['heating'] and sorted(ev(9)) == [(2, 255, 32768), (9, 255, 0), (14, 1, 0)] and sv()[0] == '1' and pr() == '0 0 0 01', (st, ev(9), pr()))
    h.post('/api/log/clear'); h.req('MSENS', '1'); time.sleep(.3); st = S(); ck('sensors: back to the working one: heats, no sensor ok event', st['heating'] and st['temp'] == 20 and sorted(ev(9)) == [(1, 255, 200), (14, 1, 1)], (st, ev(9)))
    h.ctl('FAIL', 0); time.sleep(.3); ck('sensors: the other one recovering is not logged', len(ev(9)) == 2 and S()['alt'] == 19, ev(9))
    h.post('/api/log/clear'); h.ctl('FFAIL', 1); h.ctl('FAIL', 1); time.sleep(1); h.req('MSENS', '0'); time.sleep(.3); ck('sensors: both faulty: each is logged when it is primary', [e for e in ev(9) if e[0] != 2] == [(9, 255, 0), (14, 1, 0), (9, 255, 1)] and not S()['heating'], ev(9)); h.ctl('FAIL', 0); h.ctl('FFAIL', 0)
    h.ctl('FTEMP', 80); time.sleep(1); ck('sensors: implausible floor reading', S()['alt'] is None, S()); h.ctl('FTEMP', 'nan'); time.sleep(1); ck('sensors: not a number', S()['alt'] is None, S()); h.ctl('FTEMP', -25); time.sleep(1); ck('sensors: too cold to be true', S()['alt'] is None, S()); h.ctl('FTEMP', 20); ck('sensors: and back', S()['alt'] == 20, S())
    for i in (2, -1, .5, '1', None, True): bad('sensor %r' % (i,), '/api/sensor', dict(primary=i))
    ck('sensors: rejected ones changed nothing', pr().split()[:3] == ['0', '0', '0'], pr())
    h.req('NVSFAIL', '1'); c, t = h.post('/api/sensor', dict(primary=1)); time.sleep(.2); ck('sensors: web store failure reported, but in use', c == 500 and S()['primary'] == 1, (c, t)); h.req('MSENS', '0'); time.sleep(.3); ck('sensors: menu store failure reported', sv()[0] == '2', sv()); h.req('NVSFAIL', '0'); h.req('MSENS', '1'); time.sleep(.3); ck('sensors: works again', sv()[0] == '1' and pr().split()[:3] == ['1', '1', '1'], (sv(), pr()))
    for env, want in (({'STORED': '1'}, '1 1 1 11'), ({'STORED': '0'}, '0 0 0 11'), ({'STORED': '7'}, '0 7 0 11'), ({'NOFLOOR': '1'}, '0 -1 0 10'), ({'NOFLOOR': '1', 'STORED': '1'}, '1 1 1 01'), ({'NOBME': '1'}, '0 -1 0 01')):
        x = Host(**env); time.sleep(.6); ck('sensors: after a restart with %s' % env, pr(x) == want, pr(x))
        if 'NOFLOOR' in env or 'NOBME' in env: p_ = int(want[0]); e = ev(9, x); ck('sensors: missing one is only a fault if it is primary (%s)' % env, ((9, 255, p_) in e) == (want[-2] == '0') and len([y for y in e if y[0] == 9]) <= 1 and 'null' in json.dumps(x.get('/api/status')), e)
        x.p.kill()
    h.req('MSENS', '0'); time.sleep(.3)
    # modes
    md = lambda m: h.post('/api/mode', dict(mode=m)); fr = lambda on: h.post('/api/frost', dict(on=on)); nvm = lambda x=h: x.req('NVM', '0')[2].decode(); cb = lambda: h.req('CB', '0')[2].decode().split()[0] == '1'
    h.post('/api/override/clear'); h.post('/api/schedule', week()); h.ctl('CLOCK', MON + 7 * 3600); h.ctl('TEMP', 18); st = S()
    ck('mode: schedule and frost protection are the default, nothing stored', (st['mode'], st['off'], st['frost']) == (0, False, True) and nvm() == '-1 -1' and st['setpoint'] == 20.5 and st['heating'] and cb(), (st, nvm()))
    h.post('/api/log/clear'); c, t = md(2); time.sleep(.2); st = S(); ck('mode: off stops the heating at once', c == 200 and (st['mode'], st['off'], st['heating'], st['override']) == (2, True, False, False) and not cb() and nvm() == '2 -1', (c, t, st, nvm()))
    ck('mode: logged, without an away event', ev(9) == [(2, 255, 180), (15, 0, 2)], ev(9))
    h.ctl('TEMP', 7.2); ck('frost: not above', not S()['heating']); h.ctl('TEMP', 6.6); ck('frost: not within the hysteresis', not S()['heating']); h.ctl('TEMP', 6.4); st = S(); ck('frost: heats below', st['heating'] and cb() and st['off'] and st['setpoint'] == 7 and ev(1) == [(1, 255, 64)], (st, ev(1)))
    h.ctl('TEMP', 6.9); ck('frost: goes on heating up to it', S()['heating']); h.ctl('TEMP', 7); ck('frost: and stops there', not S()['heating'] and not cb()); h.ctl('TEMP', 6); ck('frost: heats again', S()['heating'])
    h.post('/api/log/clear'); c, t = fr(False); time.sleep(.2); st = S(); ck('frost: switched off while heating: stops at once', c == 200 and not st['heating'] and not cb() and st['frost'] is False and st['off'] and nvm() == '2 0' and ev(9) == [(2, 255, 60), (16, 0, 0)], (c, t, st, ev(9), nvm()))
    h.ctl('TEMP', -10); ck('off: without frost protection it never heats', not S()['heating'] and not cb()); h.ctl('CLOCK', MON + 22 * 3600 + 1800); ck('off: also in a heating time', not S()['heating']); h.ctl('CLOCK', 0); ck('off: also without a clock', not S()['heating'] and S()['time'] is None and S()['off'], S())
    c, t = fr(True); time.sleep(.2); st = S(); ck('frost: switched on: heats at once, also without a clock', c == 200 and st['heating'] and st['frost'] and nvm() == '2 1' and cb(), (st, nvm()))
    h.ctl('FAIL', 1); time.sleep(1); ck('frost: not without a reading', not S()['heating'] and not cb()); h.ctl('FAIL', 0); ck('frost: and with one again', S()['heating']); h.ctl('TEMP', 18); h.ctl('CLOCK', MON + 12 * 3600); h.req('MSENS', '1'); h.ctl('FTEMP', 5); ck('frost: follows the primary sensor', S()['heating']); h.ctl('FTEMP', 20); h.req('MSENS', '0'); time.sleep(.3); ck('frost: and back', not S()['heating'])
    # manual, in every mode
    for m in (2, 1, 0):
        md(m); time.sleep(.2); a = S(); h.req('MMAN', '22.5,90'); time.sleep(.3); st = S(); ck('manual: in mode %d' % m, st['override'] and st['setpoint'] == 22.5 and 5390 < st['remaining'] <= 5400 and st['heating'] and not st['away'] and not st['off'] and st['mode'] == m and cb() and ev(2)[-1] == (3, 1, 225) and nvm().split()[0] == str(m), (st, ev(2)))
        h.req('MMAN', '19,30'); time.sleep(.3); st = S(); ck('manual: changed, shorter and lower (%d)' % m, st['setpoint'] == 19 and 1790 < st['remaining'] <= 1800 and st['override'], st)
        h.post('/api/log/clear'); h.ctl('ADV', 1790); ck('manual: still there (%d)' % m, S()['override']); h.ctl('ADV', 20); st = S(); ck('manual: over: back to mode %d' % m, {k: st[k] for k in ('mode', 'off', 'away', 'setpoint', 'override')} == {k: a[k] for k in ('mode', 'off', 'away', 'setpoint', 'override')} and not st['heating'] and not cb(), (a, st)); e = ev(9); ck('manual: the end is logged, no other change (%d)' % m, sorted(e) == [(2, 255, 180), (5, 2, 0)], e)
        h.req('MMAN', '22,60'); time.sleep(.3); h.req('MSTOP', '0'); time.sleep(.3); st = S(); ck('manual: stopped: back to mode %d' % m, (st['override'], st['off'], st['setpoint'], st['heating']) == (False, m == 2, a['setpoint'], False) and (4, 1, 0) in ev(3), (st, ev(3)))
        h.post('/api/override', dict(setpoint=21, hours=2)); time.sleep(.3); ck('manual: from the web too (%d)' % m, S()['override'] and S()['heating'])
        h.req('MMODE', str(m)); time.sleep(.3); st = S(); ck('mode: selecting the same one ends it (%d)' % m, not st['override'] and not st['heating'] and st['mode'] == m and sv()[0] == '1' and (15, 1, m) in ev(3), (st, ev(3)))
    fr(False); h.req('MMAN', '22,60'); time.sleep(.3); md(2); time.sleep(.3); st = S(); ck('mode: off ends a manual one', st['off'] and not st['override'] and not st['heating'] and not cb(), st); h.req('MMAN', '22,60'); time.sleep(.3); ck('manual: works while off without frost protection', S()['heating'] and cb()); h.ctl('ADV', 3700); st = S(); ck('manual: and is off again after it', st['off'] and not st['heating'] and not cb(), st); fr(True)
    h.req('MMAN', '99,60'); time.sleep(.3); ck('manual: not above 35', S()['setpoint'] == 35); h.req('MMAN', '-5,60'); time.sleep(.3); ck('manual: not below 5', S()['setpoint'] == 5)
    h.req('MMODE', '1'); time.sleep(.3); st = S(); ck('mode: away', (st['mode'], st['away'], st['off'], st['setpoint']) == (1, True, False, 7) and nvm().split()[0] == '1', st); h.ctl('CLOCK', MON + 7 * 3600); st = S(); ck('mode: away does not follow the schedule', st['setpoint'] == 7 and not st['heating'], st); fr(False); h.ctl('TEMP', 6); ck('mode: away keeps 7 without frost protection too', S()['heating']); fr(True); h.ctl('TEMP', 18)
    h.post('/api/log/clear'); md(0); time.sleep(.2); st = S(); ck('mode: back to the schedule', (st['mode'], st['away'], st['setpoint'], st['heating']) == (0, False, 20.5, True) and sorted(ev(9)) == [(1, 255, 180), (15, 0, 0)], (st, ev(9)))
    h.post('/api/log/clear'); h.ctl('CLOCK', MON + 12 * 3600); ck('mode: the schedule still logs home and away', (7, 2, 0) in ev(3), ev(3)); h.ctl('CLOCK', MON + 7 * 3600); ck('mode: both', (6, 2, 0) in ev(3), ev(3))
    for m in (3, -1, .5, '1', None, True): bad('mode %r' % (m,), '/api/mode', dict(mode=m))
    for m in (1, 0, 'on', None): bad('frost %r' % (m,), '/api/frost', dict(on=m))
    bad('mode without body', '/api/mode'); bad('frost garbage', '/api/frost', raw=b'{'); st = S(); ck('mode: rejected ones changed nothing', (st['mode'], st['frost']) == (0, True) and nvm() == '0 1', (st, nvm()))
    h.req('NVSFAIL', '1'); c, t = md(2); time.sleep(.2); ck('mode: store failure reported, but in use', c == 500 and S()['off'] and not S()['heating'], (c, t)); c, t = fr(False); ck('frost: store failure reported, but in use', c == 500 and S()['frost'] is False, (c, t)); h.req('MMODE', '1'); time.sleep(.3); ck('mode: menu store failure reported', sv()[0] == '2' and S()['mode'] == 1, sv()); h.req('NVSFAIL', '0'); h.req('MMODE', '2'); time.sleep(.3); ck('mode: works again', sv()[0] == '1' and nvm().split()[0] == '2')
    h.req('NVSFAIL', '1'); h.req('MFROST', '1'); time.sleep(.3); ck('frost: menu store failure reported', sv()[0] == '2' and S()['frost'], sv()); h.req('NVSFAIL', '0'); h.post('/api/log/clear'); h.req('MFROST', '0'); time.sleep(.3); ck('frost: from the menu', sv()[0] == '1' and nvm() == '2 0' and S()['frost'] is False and ev(1) == [(16, 1, 0)], (sv(), nvm(), ev(1))); h.req('MFROST', '1'); time.sleep(.3); ck('frost: logged as on', ev(1) == [(16, 1, 1)], ev(1))
    for k in (0, 1): b = h.req('RACE', '%d,300' % k)[2].decode(); ck('off right after a manual request is always off (%s)' % ('menu' if k else 'web'), b == '0', b)
    for m in (2, 1, 0):
        h.req('MMODE', '0'); time.sleep(.3); h.post('/api/log/clear'); h.req('STALL', str(m)); time.sleep(.3); st = S(); ck('a manual request older than the mode does nothing, and is not logged (%d)' % m, not st['override'] and st['mode'] == m and [e for e in ev(9) if e[0] in (3, 15)] == [(15, 0, m)], (st, ev(9)))
    b = h.req('RACE2', '60')[2].decode(); ck('a manual request right after a mode is not lost', b == '0', b); h.req('SPAM', '0')
    for env, want in (({'MODE': '2'}, (2, True, True)), ({'MODE': '2', 'FROST': '0'}, (2, True, False)), ({'MODE': '1'}, (1, False, True)), ({'MODE': '0', 'FROST': '1'}, (0, False, True)), ({'MODE': '3'}, (0, False, True)), ({'MODE': '-1'}, (0, False, True)), ({'FROST': '0'}, (0, False, False)), ({'FROST': '7'}, (0, False, True))):
        x = Host(**env); time.sleep(.6); st = x.get('/api/status'); ck('mode: after a restart with %s' % env, (st['mode'], st['off'], st['frost']) == want and not st['override'] and not st['heating'], st)
        if env.get('MODE') == '2': x.ctl('CLOCK', MON + 7 * 3600); x.post('/api/schedule', week()); x.ctl('TEMP', 5); time.sleep(.5); ck('mode: still off after a restart, frost protection as set (%s)' % env, x.get('/api/status')['heating'] == want[2], x.get('/api/status'))
        x.p.kill()
    h.post('/api/log/clear'); h.post('/api/mode', dict(mode=0)); h.post('/api/frost', dict(on=True)); h.req('MSENS', '1'); h.req('MSENS', '0'); time.sleep(.3)
    st = h.req('GET', '/api/status')[2]; ck('status is complete JSON', st.endswith(b'}') and len(st) < 412, st)
    r_ = [S()['rtc']]; h.req('RTC', '1'); r_.append(S()['rtc']); h.req('RTC', '0'); r_.append(S()['rtc']); ck('status: time from the real-time clock', r_ == [False, True, False], r_)
    h.post('/api/override/clear'); h.ctl('TEMP', 10); h.post('/api/override', dict(setpoint=20, hours=1)); time.sleep(.3); h.ctl('FAIL', 1); time.sleep(1); h.ctl('FAIL', 0); h.req('MTZ', '10'); h.req('MWIN', '0,0,1,1,0,2,0,20'); h.post('/api/override/clear'); time.sleep(.3); h.post('/api/override', dict(setpoint=20, hours=1)); h.ctl('ADV', 4000); time.sleep(.3)
    time.sleep(.5); log = h.get('/api/log'); kinds = {e['type'] for e in log}
    ck('log has all expected kinds', kinds >= {1, 2, 3, 4, 5, 8, 9, 12, 13, 14, 15, 16}, kinds); print('     log kinds', sorted(kinds), 'entries', len(log))
    h.req('SPAM', '500'); log = h.get('/api/log'); ck('log wraps at 128, complete JSON', len(log) == 128 and log[0]['val'] == 65535, len(log))
    h.post('/api/log/clear'); ck('log clear', len(h.get('/api/log')) == 0)
    # trends
    tr = lambda q='', x=h: x.req('GET', '/api/trend' + q); c, t, b = tr(); d = json.loads(b); ck('trends: JSON', c == 200 and t == 'application/json' and d['storage'] and d['step'] == 300 and len(d['rows']) == 288, (c, t, b[:100]))
    for q, st_, n_ in (('?hours=24', 300, 288), ('?hours=168', 1800, 336), ('?hours=720', 7200, 360), ('?x=1', 300, 288), ('?x=1&hours=720', 7200, 360)): c, t, b = tr(q); d = json.loads(b); ck('trends: range %s' % q, c == 200 and (d['step'], len(d['rows'])) == (st_, n_), (c, b[:100]))
    for q in ('?hours=0', '?hours=25', '?hours=-24', '?hours=x', '?hours='): ck('trends: rejects %s' % q, tr(q)[0] == 400, tr(q)[2][:80])
    c, t, b = h.req('GET', '/trends'); ck('trends: page', c == 200 and t == 'text/html' and b.startswith(b'<!DOCTYPE html>') and b.endswith(b'</html>'), (c, t, b[:60]))
    h.ctl('CLOCK', MON + 12 * 3600 + 1); h.ctl('TEMP', 19.5); h.ctl('FTEMP', 21.5); h.post('/api/override', dict(setpoint=25, hours=24)); time.sleep(.5); h.post('/api/trend/clear'); time.sleep(.4); h.ctl('ADV', 310); trow = lambda: [r for r in json.loads(tr()[2])['rows'] if r]; ck('trends: what the thermostat measures, and that it heats', trow() == [[19.5, 21.5, 52, 100]], trow())
    h.post('/api/override/clear'); time.sleep(.5); h.ctl('ADV', 300); h.ctl('ADV', 300); ck('trends: and that it stops', len(trow()) == 3 and trow()[2] == [19.5, 21.5, 52, 0], trow())
    c, t, b = h.req('GET', '/api/trend/csv?hours=24'); hd = h.req('HDRS', '0')[2].decode(); L_ = b.decode().split('\r\n'); ck('csv: what was recorded', c == 200 and t == 'text/csv' and L_[0] == 'Time,Unix time,Ambient (C),Floor (C),Humidity (%),Heating active (%)' and L_[1] == '2025-12-01 12:00,%d,19.5,21.5,52,100' % (MON + 12 * 3600) and len(L_) == 5 and L_[3].endswith(',19.5,21.5,52,0') and L_[4] == '', (c, t, b)); ck('csv: a file to save, complete', hd == 'Cache-Control: no-store\nContent-Disposition: attachment; filename="thermostat-trends-2025-12-01-1d.csv"\nreturned 0', hd)
    for q_, d_ in (('?hours=168', '7d'), ('?hours=720', '30d'), ('', '1d')): c, t, b2 = h.req('GET', '/api/trend/csv' + q_); hd = h.req('HDRS', '0')[2].decode(); ck('csv: range %r' % q_, c == 200 and b2 == b and '01-%s.csv"' % d_ in hd, (c, hd))
    for q_ in ('?hours=0', '?hours=25', '?hours=x'): ck('csv: rejects %s' % q_, h.req('GET', '/api/trend/csv' + q_)[0] == 400)
    h.req('OOM', '1'); c, t, b2 = h.req('GET', '/api/trend/csv'); hd = h.req('HDRS', '0')[2].decode(); h.req('OOM', '0'); ck('csv: no memory: an error, not a file', c == 500 and 'attachment' not in hd and 'unfinished' not in hd, (c, hd))
    h.req('CHUNKFAIL', '1'); c, t, b2 = h.req('GET', '/api/trend/csv'); hd = h.req('HDRS', '0')[2].decode(); ck('csv: connection lost: closed, not ended as if complete', 'returned -1 unfinished' in hd, hd); h.req('CHUNKFAIL', '0')
    c, t, b = h.req('POST', '/api/trend/clear'); ck('trends: cleared on the web', c == 200 and not any(json.loads(tr('?hours=720')[2])['rows']), (c, trow()))
    h.req('OOM', '1'); c = tr()[0]; h.req('OOM', '0'); ck('trends: no memory: an error, no crash', c == 500 and tr()[0] == 200, c)
    x = Host(NOTREND='1'); time.sleep(.4); b = json.loads(tr('', x)[2]); ck('trends: no partition: said so, the rest works', b['storage'] is False and x.get('/api/status')['mode'] == 0 and x.post('/api/trend/clear')[0] == 200, b); x.p.kill()
    src = {f: open(R + f, encoding='utf-8').read() for f in ('WebBase.cpp', 'SystemServer.cpp')}; room = int(re.search(r'max_uri_handlers\s*=\s*(\d+)', src['WebBase.cpp'])[1]); need = int(h.req('URIS', '0')[2]) + sum(len(re.findall(r'HTTP_(?:GET|POST)\s*,', s)) for s in src.values()); ck('the web server has room for all pages', 24 < need <= room, (need, room)); ck('trends: linked from the first page', 'href="/trends"' in src['WebBase.cpp'])
    # the fan
    F = lambda x=h: (lambda s: (s['fan'], s['fan_on'], s['fan_left'], s['fan_limit'], s['fan_min'], s['fan_armed']))(x.get('/api/status'))
    relay = lambda x=h: tuple(int(v) for v in x.req('RELAY', '0')[2].split()); fnv = lambda: h.req('FANNVM', '0')[2].decode()
    ev = lambda k=3: [(e['type'], e['src'], e['val']) for e in h.get('/api/log')[:k]]; fan = lambda **o: (h.post('/api/fan', o), time.sleep(.3))[0]
    ck('fan: off at first, 70 % for 30 min', F() == (0, False, 0, 70, 30, True) and relay() == (0, 0) and fnv() == '-1 -1 -1', (F(), relay(), fnv()))
    h.post('/api/log/clear'); c, t = fan(mode=1); ck('fan: on', (c, t) == (200, 'Saved') and F()[:3] == (1, True, 0) and relay() == (1, 1) and fnv() == '1 -1 -1', (c, t, F(), relay(), fnv()))
    ck('fan: logged, with the humidity', ev(2) == [(17, 255, 520), (19, 0, 1)], ev())
    h.ctl('ADV', 86400); ck('fan: on stays on', F()[:2] == (1, True) and relay() == (1, 1), (F(), relay()))
    h.post('/api/log/clear'); fan(mode=0); ck('fan: off', F()[:2] == (0, False) and relay() == (0, 2) and ev(2) == [(18, 255, 520), (19, 0, 0)], (F(), relay(), ev()))
    h.post('/api/log/clear'); c, t = fan(limit=60, minutes=10); ck('fan: settings', c == 200 and F()[3:5] == (60, 10) and fnv() == '0 60 10' and ev(1) == [(20, 0, 60 * 256 + 10)], (c, F(), fnv(), ev()))
    h.post('/api/log/clear'); fan(limit=60, minutes=10); ck('fan: the same settings again: nothing logged', ev() == [], ev())
    fan(mode=2); ck('fan: auto, not humid: waits', F() == (2, False, 0, 60, 10, True) and relay() == (0, 2), (F(), relay()))
    h.ctl('HUM', 59.9); ck('fan: just below the limit: waits', not F()[1] and relay() == (0, 2), F())
    h.post('/api/log/clear'); h.ctl('HUM', 60); f_ = F(); ck('fan: reaches the limit: runs for the time', f_[:2] == (2, True) and 590 <= f_[2] <= 600 and not f_[5] and relay() == (1, 3) and ev(1) == [(17, 255, 600)], (f_, relay(), ev()))
    h.ctl('ADV', 300); f_ = F(); ck('fan: half way', f_[1] and 290 <= f_[2] <= 300, f_)
    h.ctl('ADV', 302); ck('fan: the time is up: stops, though still humid', F()[:3] == (2, False, 0) and relay() == (0, 4), (F(), relay()))
    h.ctl('ADV', 3600); h.ctl('HUM', 75); ck('fan: still humid, even more so: does not start again', not F()[1] and not F()[5] and relay() == (0, 4), (F(), relay()))
    h.ctl('HUM', 55.1); ck('fan: not yet far enough below', not F()[5], F()); h.ctl('HUM', 61); ck('fan: so it does not start', not F()[1] and relay() == (0, 4), F())
    h.ctl('HUM', 54.9); ck('fan: 5 % below: ready again', F()[5] and not F()[1], F()); h.ctl('HUM', 62); ck('fan: and starts again', F()[1] and relay() == (1, 5), (F(), relay()))
    h.ctl('FAIL', 1); time.sleep(1); h.ctl('ADV', 120); f_ = F(); ck('fan: the sensor fails: the run goes on', f_[1] and 470 <= f_[2] <= 480 and h.get('/api/status')['hum'] is None, f_); h.ctl('ADV', 500); ck('fan: and ends', not F()[1] and relay() == (0, 6), F()); h.ctl('HUM', 40); h.ctl('ADV', 60); ck('fan: no reading: nothing changes', not F()[1] and not F()[5], F())
    fan(limit=90, minutes=10); ck('fan: no reading, limit raised: the last reading does not count', not F()[5], F()); fan(limit=60, minutes=10); h.ctl('FAIL', 0); time.sleep(.5); h.ctl('HUM', 62)
    ck('fan: reading back: it was dry, so it runs', F()[1], F())
    fan(limit=90, minutes=10); ck('fan: limit raised during a run: runs to its end', F()[1] and F()[3] == 90, F()); fan(mode=0); ck('fan: off ends a run at once', not F()[1] and relay()[0] == 0, F())
    fan(limit=60, minutes=1); fan(mode=2); ck('fan: auto while humid: runs at once', F()[1] and 50 <= F()[2] <= 60, F()); fan(mode=1); ck('fan: from auto to on: no time limit', F()[:3] == (1, True, 0), F()); h.ctl('ADV', 120); ck('fan: on', F()[1], F())
    fan(mode=2); ck('fan: and back to auto: a new run', F()[1] and 50 <= F()[2] <= 60, F()); h.ctl('ADV', 61); ck('fan: of the new time', not F()[1], F())
    h.post('/api/log/clear'); n_ = relay()[1]; fan(mode=2); fan(mode=2); ck('fan: auto again: nothing happens, nothing logged', not F()[1] and relay()[1] == n_ and ev() == [], (F(), relay(), ev()))
    h.req('MSENS', '1'); time.sleep(.3); fan(mode=0, limit=60, minutes=10); h.ctl('HUM', 70); h.ctl('FAIL', 1); time.sleep(1.2); fan(mode=2); h.ctl('ADV', 60)
    ck('fan: auto while the ambient sensor fails: waits for a reading, though the last one was humid', F()[:2] == (2, False) and h.get('/api/status')['temp'] is not None, F())
    h.ctl('FAIL', 0); time.sleep(.5); ck('fan: and runs when there is one', F()[1], F()); fan(mode=0); h.req('MSENS', '0'); time.sleep(.3)
    for o in (dict(mode=3), dict(mode=-1), dict(mode=1.5), dict(mode='1'), dict(limit=39, minutes=10), dict(limit=96, minutes=10), dict(limit=60, minutes=0), dict(limit=60, minutes=241), dict(limit=60),
              dict(minutes=10), dict(limit=60.5, minutes=10), dict(mode=1, limit=20, minutes=10), dict(x=1)):
        b = (F(), fnv()); c, t = h.post('/api/fan', o); time.sleep(.2); ck('fan: rejected: %s' % o, c == 400 and (F(), fnv()) == b, (c, t, F()))
    c, t = h.post('/api/fan', raw=b'{}'); ck('fan: rejected: nothing', c == 400, (c, t)); c, t = h.post('/api/fan', raw=b'x'); ck('fan: rejected: not JSON', c == 400, (c, t))
    c, t = fan(mode=1, limit=80, minutes=45); ck('fan: all at once', c == 200 and F()[:2] == (1, True) and F()[3:5] == (80, 45) and fnv() == '1 80 45', (c, F(), fnv()))
    h.req('NVSFAIL', '1'); c, t = fan(mode=0); ck('fan: cannot be stored: said so, in use all the same', c == 500 and not F()[1], (c, t, F())); c, t = fan(limit=50, minutes=5); ck('fan: settings too', c == 500 and F()[3:5] == (50, 5), (c, F()))
    h.req('MFAN', '1'); time.sleep(.3); ck('fan: from the knob, not stored', F()[1] and sv()[0] == '2', (F(), sv())); h.req('NVSFAIL', '0')
    h.req('MFAN', '2'); time.sleep(.3); ck('fan: from the knob', F()[0] == 2 and sv()[0] == '1' and fnv().split()[0] == '2' and ev(1)[0][:2] in ((19, 1), (17, 255), (18, 255)), (F(), sv(), ev()))
    h.req('MFAN', '3'); time.sleep(.3); ck('fan: from the knob, not a mode: ignored', F()[0] == 2 and fnv().split()[0] == '2', (F(), fnv()))
    h.ctl('HUM', 52); fan(mode=0, limit=70, minutes=30)
    for env, w in ((dict(FANMODE='1'), (1, True)), (dict(FANMODE='2', FANLIMIT='50'), (2, True)), (dict(FANMODE='7'), (0, False)), (dict(FANMODE='2', FANLIMIT='20'), (2, False))):
        x = Host(**env); time.sleep(.6); f_ = F(x); ck('fan: stored %s' % env, f_[:2] == w and relay(x) == (int(w[1]), int(w[1])) and f_[3] in (50, 70), (f_, relay(x))); x.p.kill()
    for m_ in ('0', '241'): x = Host(FANMIN=m_); time.sleep(.6); ck('fan: stored time %s: not used' % m_, F(x)[3:5] == (70, 30), F(x)); x.p.kill()
    x = Host(NOBME='1', FANMODE='2', FANLIMIT='40'); time.sleep(.6); ck('fan: no ambient sensor: auto never runs', F(x)[:2] == (2, False) and relay(x) == (0, 0), F(x)); x.p.kill()
    pg = h.req('GET', '/control')[2].decode(); ck('fan: on the control page', 'id="fm"' in pg and "FAN_MODES = ['Off', 'On', 'Auto']" in pg and "post('/api/fan'" in pg, '')
    pg = h.req('GET', '/events')[2].decode(); ck('fan: events named', "17:'fan on', 18:'fan off', 19:'fan', 20:'fan settings'" in pg, '')
    f = h.req('FLOOD', '0')[2]; ck('menu: queue full counts as not saved', f == b'2', f); time.sleep(1); ck('menu: settles', sv().split()[1:] == ['10', '10'], sv())
    print('%d passed, %d failed' % tuple(n)); h.p.kill(); sys.exit(1 if n[1] else 0)

def serve():
    from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
    page = lambda f, v: re.search(v + r' = R"html\((.*?)\)html"', open(R + f, encoding='utf-8').read(), re.S).group(1).encode()
    h = Host(); time.sleep(.5)
    h.ctl('CLOCK', int(time.time())); h.post('/api/schedule', week()); t0 = time.time()
    if os.environ.get('SEED'): h.ctl('SEED', os.environ['SEED'])  # so many days of trends
    static = {'/': ('WebBase.cpp', 'BASE_HTML'), '/logs': ('WebBase.cpp', 'LOGS_HTML'), '/system': ('SystemServer.cpp', 'SYSTEM_HTML')}
    class X(BaseHTTPRequestHandler):
        def rep(self, c, t, b, **hd):
            self.send_response(c); self.send_header('Content-Type', t + ('; charset=utf-8' if 'html' in t else '')); self.send_header('Content-Length', str(len(b)))
            for k, v in hd.items(): self.send_header(k.replace('_', '-'), v)
            self.end_headers(); self.wfile.write(b)
        def do_GET(self):
            u = self.path.split('?')[0]
            if u in static: return self.rep(200, 'text/html', page(*static[u]))
            if u == '/api/system': return self.rep(200, 'application/json', json.dumps(dict(version='1.0', date='Nov 29 2026', time='08:34:00', idf='v5.4.1', partition='factory', uptime_s=int(time.time() - t0) + 98765, reset_reason=1, heap_free=8000000, heap_min=7900000, rtc='running', last_crash='LoadProhibited <test> in task \'x\'')).encode())
            if u == '/api/logs':
                b = open(os.path.join(H, 'host.log'), 'rb').read(); s = int((re.search(r'since=(\d+)', self.path) or [0, 0])[1]); return self.rep(200, 'text/plain', b[s:], X_Next=str(len(b)))
            self.rep(*h.req('GET', self.path))
        def do_POST(self):
            b = self.rfile.read(int(self.headers.get('Content-Length') or 0))
            if self.path.startswith('/api/system') or self.path.startswith('/api/logs'): return self.rep(200, 'text/plain', b'OK')
            if self.path.startswith('/ctl/'): _, _, m, v = self.path.split('/'); h.ctl(m, v); return self.rep(200, 'text/plain', b'ok')
            self.rep(*h.req('POST', self.path, b))
        def log_message(self, *a): pass
    print('serving on http://localhost:8099', flush=True); ThreadingHTTPServer(('127.0.0.1', 8099), X).serve_forever()

{'test': test, 'serve': serve, 'homekit': homekit}[sys.argv[1]]()

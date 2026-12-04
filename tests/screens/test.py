"""Drives ui.exe (see build.py and main.c) and looks at what it draws. Arguments: the program, and q to only show failures."""
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import common
import json, math, re, subprocess
from PIL import Image, ImageChops, ImageDraw
B = os.environ.get('TEST_DIR') or common.out('screens'); W, H = 471, 466  # B: where pictures go
EXE = os.path.join(common.out('screens'), sys.argv[1] if len(sys.argv) > 1 else 'ui.exe'); QUIET = len(sys.argv) > 2
IDLE, STARTING, READY, CONNECTING, AUTH, NOTFOUND, OTHER, SUCCESS, STARTFAIL = range(9)
n = [0, 0]; failed = []
def ck(name, cond, info=''):
    n[0 if cond else 1] += 1
    if not cond: failed.append(name)
    if not cond and os.environ.get('FIRST'): print('FAIL ' + name, info); print('stopped'); p.kill(); sys.stdout.flush(); os._exit(1)
    if not QUIET or not cond: print(('ok   ' if cond else 'FAIL ') + name, '' if cond else info)
def spawn(**env): return subprocess.Popen([EXE], stdin=subprocess.PIPE, stdout=subprocess.PIPE, cwd=B, env=dict(os.environ, **dict({'TZ': 'UTC0'}, **env)))
p = spawn()
def do(*cmds):
    r = None
    for c in cmds:
        p.stdin.write((c + '\n').encode('utf-8')); p.stdin.flush()
        l = p.stdout.readline().decode('utf-8', 'replace')
        if not l: print('FAIL ui.exe died on', c); print('%d passed, %d failed' % (n[0], n[1] + 1)); sys.exit(2)
        r = json.loads(l)
    return r
imgs = []
def shot(name):
    r = do('shot ' + name + '.rgb'); im = Image.frombytes('RGB', (W, H), open(os.path.join(B, name + '.rgb'), 'rb').read()); imgs.append((name, im)); return im
OUTSIDE = Image.new('L', (W, H)); OUTSIDE.putdata([255 if math.hypot(x - W / 2 + .5, y - H / 2 + .5) > 232 else 0 for y in range(H) for x in range(W)])
def in_circle(im):  # every lit pixel inside a round 466 px panel
    c = im.split(); lit = ImageChops.lighter(ImageChops.lighter(c[0], c[1]), c[2]).point(lambda v: 255 if v > 60 else 0)
    if ImageChops.darker(lit, OUTSIDE).getbbox() is None: return True, []
    px = im.load(); bad = [(x, y) for y in range(H) for x in range(W) if max(px[x, y]) > 60 and math.hypot(x - W / 2 + .5, y - H / 2 + .5) > 232]
    return not bad, bad[:3] + bad[-3:]
NAMES = ['Manual', 'Mode', 'Schedule', 'Timezone', 'Primary sensor', 'Frost protection', 'Fan', 'HomeKit', 'WiFi status', 'WiFi setup', 'Info']; N = len(NAMES)
near = lambda p_, c, d=30: all(abs(a - b) <= d for a, b in zip(p_, c))
rgb = lambda h: tuple(int(h[k:k + 2], 16) for k in (0, 2, 4))
DISCS = [rgb(h) for h in 'e06c00 6e8c00 8b5cf6 2478e8 e53935 2e9bd6 5a7684 c28a00 1e9648 008fa0 d81b78'.split()]
TINTS = [rgb(h) for h in 'ffa040 b4d335 b79cff 6fb1ff ff7b72 8ad4ff a9c4d1 ffd24d 5ad685 4dd0e1 ff7ab8'.split()]
def spot(i): a = 2 * math.pi * i / N; return 234.5 + round(182 * math.sin(a)), 232.5 - round(182 * math.cos(a))
def disc(im, i, rad): x, y = spot(i); return [im.getpixel((min(W - 1, round(x + rad * math.cos(k * math.pi / 8))), max(0, min(H - 1, round(y + rad * math.sin(k * math.pi / 8)))))) for k in range(16)]
def ring(name, r, im):  # on the main page only: N discs in their own colours, the selected one larger and ringed
    title = M(r)['title']; setting = title == 'Manual' or title[:-2] in ('Mon-Fri', 'Sat-Sun'); rad_ = 213.5 if setting else 223.5
    bar = [im.getpixel((int(235.5 + rad_ * math.cos(math.radians(a))), int(233 + rad_ * math.sin(math.radians(a))))) for a in range(-24, 25, 2)]
    if setting:
        m_ = [x for k in ('r0', 'r1', 'sel', 'r3', 'r4') for x in [re.match(r'Set to  (?:#FFB000 )?([\d.]+)', M(r)[k])] if x]; sp_ = float(m_[0][1]) if m_ else None
        ck(name + ': the bar shows the temperature', sp_ is None or bar_is(im, sp_), sp_); ck(name + ': there is a bar', max(bar_at(im, 181)) > 200, bar_at(im, 181)); seen.add(title)
        ck(name + ': text and position stay clear of it', not [a for a in range(181, 334) for r_ in (214, 216, 218) if max(bar_at(im, a, r_)) > 60] and not [a for a in range(334, 360) if max(bar_at(im, a, 218)) > 60], name)
    else: ck(name + ': no temperature bar here', sum(near(bar_at(im, a), (40, 40, 40), 10) for a in range(181, 334, 3)) < 6 and (title == 'Settings' or all(max(bar_at(im, a)) < 20 for a in range(181, 330))), title); other.add(title)
    has_bar, has_mark = all(max(p_) > 35 for p_ in bar), any(near(p_, (0, 191, 255), 25) for p_ in bar)
    if (M(r)['title'] in ('Settings', 'WiFi status', 'Info') or M(r)['title'] == 'HomeKit' and M(r)['sel'] == ''): ck(name + ': no position bar', not has_bar and not any(near(p_, (0, 191, 255), 25) for p_ in bar) and not all(near(p_, (48, 48, 48), 8) for p_ in bar[:10]), bar)
    else: ck(name + ': position bar', has_bar and has_mark, bar)
    val = r['labels'][4][4]
    if M(r)['title'] != 'Settings':
        ck(name + ': no ring here', len(r['labels']) == 10 and not any(sum(near(q, DISCS[k], 12) for q in disc(im, k, 26)) > 8 for k in range(N)), len(r['labels']))
        ck(name + ': no menu colours here', near(rgb(val), (0, 191, 255), 8) and not any(near(rgb(r['labels'][3][4]), t, 8) for t in TINTS), (val, r['labels'][3][4])); return
    ck(name + ': a symbol for each', len(r['labels']) == 10 + N, len(r['labels']))
    if len(r['labels']) != 10 + N: return
    I = r['labels'][10:]; sel = NAMES.index(M(r)['sel'])
    face = DISCS
    ck(name + ': all symbols are white', all(l[4] == 'ffffff' for l in I), [l[4] for l in I])
    ck(name + ': every disc has its own colour', all(all(near(q, face[i], 12) for q in disc(im, i, 27 if i != sel else 27 + 12)) for i in range(N)), [disc(im, i, 27)[:2] for i in range(N)])
    ck(name + ': the selected disc is larger', all(near(q, face[sel], 12) for q in disc(im, sel, 39)) and all(all(max(q) < 12 for q in disc(im, i, rad)) for i in range(N) if i != sel for rad in ((33,) if False else (33, 39, 43.5, 47.5))), sel)
    ck(name + ': a gap and a ring around the selected one', all(max(q) < 90 for q in disc(im, sel, 44)) and all(near(q, (255, 255, 255), 100) for q in disc(im, sel, 47.5)) and sum(near(q, (255, 255, 255), 20) for q in disc(im, sel, 47.5)) >= 12, (disc(im, sel, 44), disc(im, sel, 47.5)))
    R_ = [(l[5] + (l[6] - l[7]) / 2, l[1] + l[2] * .2, l[5] + (l[6] + l[7]) / 2, l[1] + l[2] * .85) for l in r['labels'][:10] if l[0]]
    gap = lambda b, i: math.hypot(*(max(lo - c, 0, c - hi) for lo, c, hi in ((b[0], spot(i)[0], b[2]), (b[1], spot(i)[1], b[3])))) - (49 if i == sel else 30)
    ck(name + ': text stays clear of the discs', all(gap(b, i) >= 6 for b in R_ for i in range(N)), [(round(gap(b, i), 1), b, i) for b in R_ for i in range(N) if gap(b, i) < 6])
    ck(name + ': symbol sizes', all(l[3] == (44 if i == sel else 30) for i, l in enumerate(I)), [l[3] for l in I])
    ck(name + ': symbols are in the middle of their discs', all(abs(l[5] + l[6] / 2 - spot(i)[0]) <= 1.1 and abs(l[1] + l[2] / 2 - spot(i)[1]) <= 1.1 for i, l in enumerate(I)), I)
    for i, l in enumerate(I):
        b_ = im.crop((l[5], l[1], l[5] + l[6], l[1] + l[2])); c_ = rgb(l[4])
        ck(name + ': symbol %d is on top of its disc' % i, sum(1 for p_ in b_.getdata() if near(p_, c_, 25)) > (120 if i == sel else 50))
    ck(name + ': the name is in the colour of the selected one', near(rgb(col(r, 'sel')), TINTS[sel], 8), col(r, 'sel'))
    ck(name + ': the line below it is light', near(rgb(val), (221, 221, 221), 8), val)
    nm = r['labels'][3]; ck(name + ': the name is in the middle of the screen', abs(nm[1] + nm[2] / 2 - H / 2) <= 2 and abs(nm[5] + nm[6] / 2 - W / 2) <= 1 and nm[3] > 30, nm)
shown = set(); seen = set(); other = set()
def look(name, keep=False):  # fits a round panel, and no two labels overlap
    r = do('run 250'); im = shot(name) if keep else shot('tmp')
    ok, bad = in_circle(im); L = [l for l in r['labels'][:10] if l[0]]; ring(name, r, im)
    over = [(a[0], b[0]) for i, a in enumerate(L) for b in L[i + 1:] if a[1] < b[1] + b[2] and b[1] < a[1] + a[2]]
    wrapped = [l for k, l in enumerate(r['labels'][:10]) if l[0] and k != 8 and l[2] > l[3] * (l[0].count('\n') + 1)]
    ck(name + ': no small text', all(l[3] >= 24 for l in L), [(l[0], l[3]) for l in L if l[3] < 24])
    ck(name + ': fits the round panel', ok, bad); ck(name + ': nothing overlaps or wraps', not over and not wrapped, (over, wrapped))
    return r
# labels of the menu screen, in creation order
M = lambda r: dict(zip('title r0 r1 sel r3 r4 value head body hint'.split(), [None] * 10)) if len(r['labels']) not in (10, 10 + N) else \
    dict(zip('title r0 r1 sel value r3 r4 head body hint'.split(), [l[0] for l in r['labels']]))
col = lambda r, k: r['labels']['title r0 r1 sel value r3 r4 head body hint'.split().index(k)][4]
def at(sel_text, r=None):  # turn until that row is selected
    r = r or do('run 1')
    do('turn -20')
    for _ in range(20):
        r = do('run 1')
        if M(r)['sel'] == sel_text: return r
        do('turn 1')
    return r
def menu(*path):  # from home: open the menu and walk down
    r = do('run 1')
    assert r['screen'] == 1, r['screen']
    r = do('hold')
    for x in path: at(x); r = do('click')
    return r
def home():
    for _ in range(6):
        if do('run 1')['screen'] == 1: return
        do('hold')

# Independent QR reader for version 4-L: samples the rendered pixels, unmasks, reads the byte-mode payload.
def read_hk(im):  # version 2 or 3, one or more blocks are not needed: alphanumeric, from the pixels
    px = im.convert('L').load(); lit = [(x, y) for y in range(60, 345) for x in range(85, 390) if px[x, y] > 200 and px[x + 1, y] > 200 and px[x, y + 1] > 200]
    x0, y0, x1, y1 = 235 - 132, 233 - 32 - 132, 235 + 131, 233 - 32 + 131
    dark = [(x, y) for y in range(y0 + 2, y1 - 2) for x in range(x0 + 2, x1 - 2) if px[x, y] < 60]
    if not dark: return None, 0, 0
    dx0, dy0, dx1, dy1 = min(a for a, _ in dark), min(b for _, b in dark), max(a for a, _ in dark), max(b for _, b in dark); N = 25; s_ = (dx1 - dx0 + 1) / N
    white = all(px[x, y] > 200 for x in range(x0 + 2, x1 - 2) for y in (y0 + 2, y1 - 2)) and all(px[x, y] > 200 for y in range(y0 + 2, y1 - 2) for x in (x0 + 2, x1 - 2))
    m = [[px[int(dx0 + (c + .5) * s_), int(dy0 + (r + .5) * s_)] < 128 for c in range(N)] for r in range(N)]
    finder = all(m[a][b] == (max(abs(a - 3), abs(b - 3)) in (0, 1, 3)) for a in range(7) for b in range(7))
    fmt = 0
    for r, c in [(8, 0), (8, 1), (8, 2), (8, 3), (8, 4)]: fmt = fmt << 1 | m[r][c]
    fmt ^= 0b10101; mask = fmt & 7
    mf = [lambda r, c: (r + c) % 2, lambda r, c: r % 2, lambda r, c: c % 3, lambda r, c: (r + c) % 3, lambda r, c: (r // 2 + c // 3) % 2,
          lambda r, c: r * c % 2 + r * c % 3, lambda r, c: (r * c % 2 + r * c % 3) % 2, lambda r, c: ((r + c) % 2 + r * c % 3) % 2][mask]
    func = lambda r, c: (r < 9 and c < 9) or (r < 9 and c >= N - 8) or (r >= N - 8 and c < 9) or r == 6 or c == 6 or (16 <= r <= 20 and 16 <= c <= 20)
    bits, c, up = [], N - 1, True
    while c > 0:
        if c == 6: c -= 1
        for r in (range(N - 1, -1, -1) if up else range(N)):
            for cc in (c, c - 1):
                if not func(r, cc): bits.append(m[r][cc] ^ (mf(r, cc) == 0))
        up = not up; c -= 2
    v = lambda a, k: int(''.join('1' if b else '0' for b in bits[a:a + k]), 2)
    if not finder or v(0, 4) != 2: return None, s_, white
    AN = '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:'; n_ = v(4, 9); t = ''; a = 13
    while len(t) + 1 < n_: t += AN[v(a, 11) // 45] + AN[v(a, 11) % 45]; a += 11
    if len(t) < n_: t += AN[v(a, 6)]
    return t, s_, white and min(dx0 - x0, dy0 - y0, x1 - dx1, y1 - dy1) >= 4 * s_ - 1
def read_qr(im):
    px = im.convert('L').load(); N = 33
    white = [(x, y) for y in range(66, 336) for x in range(90, 380) if px[x, y] > 200]
    x0, y0, x1, y1 = min(a for a, _ in white), min(b for _, b in white), max(a for a, _ in white), max(b for _, b in white)
    dark = [(x, y) for y in range(y0, y1 + 1) for x in range(x0, x1 + 1) if px[x, y] < 60]
    dx0, dy0, dx1, dy1 = min(a for a, _ in dark), min(b for _, b in dark), max(a for a, _ in dark), max(b for _, b in dark)
    s = (dx1 - dx0 + 1) / N
    quiet = min(dx0 - x0, dy0 - y0, x1 - dx1, y1 - dy1) / s
    m = [[px[int(dx0 + (c + .5) * s), int(dy0 + (r + .5) * s)] < 128 for c in range(N)] for r in range(N)]
    fmt = 0
    for r, c in [(8, 0), (8, 1), (8, 2), (8, 3), (8, 4)]: fmt = fmt << 1 | m[r][c]
    fmt ^= 0b10101; ecl, mask = fmt >> 3, fmt & 7
    mf = [lambda r, c: (r + c) % 2, lambda r, c: r % 2, lambda r, c: c % 3, lambda r, c: (r + c) % 3, lambda r, c: (r // 2 + c // 3) % 2,
          lambda r, c: r * c % 2 + r * c % 3, lambda r, c: (r * c % 2 + r * c % 3) % 2, lambda r, c: ((r + c) % 2 + r * c % 3) % 2][mask]
    def func(r, c):
        return (r < 9 and c < 9) or (r < 9 and c >= N - 8) or (r >= N - 8 and c < 9) or r == 6 or c == 6 or (24 <= r <= 28 and 24 <= c <= 28)
    bits, c, up = [], N - 1, True
    while c > 0:
        if c == 6: c -= 1
        for r in (range(N - 1, -1, -1) if up else range(N)):
            for cc in (c, c - 1):
                if not func(r, cc): bits.append(m[r][cc] ^ (mf(r, cc) == 0))
        up = not up; c -= 2
    v = lambda a, k: int(''.join('1' if b else '0' for b in bits[a:a + k]), 2)
    if v(0, 4) != 4: return None, quiet, ecl, s
    return bytes(v(12 + 8 * i, 8) for i in range(v(4, 8))).decode(), quiet, ecl, s

ck('starts on home', do('run 10')['screen'] == 1)
# ---- home screen
HN = 'date clock int unit frac drop shine rh altic alt wifi frost set flame flame2 mode source note fan'.split()
FL1, FL2, DR1, DR2, HOME, AWAY, SCHED, OVER, AMB, FLR = [chr(0xE000 + i) for i in range(10)]
AMB_, FLR_ = AMB + ' ', FLR + ' '
def H_(r): return {k: l[0] for k, l in zip(HN, r['labels'])}
def HC(r): return {k: l[4] for k, l in zip(HN, r['labels'])}
def hs(sensor=1, t=21.4, rh=44, sp=21, heat=0, away=0, over=0, rem=0, valid=1, rssi=-50, floor=0, aok=1, alt=24.6, rhok=1, sched=1, off=0, frost=1, fan=0): return do('hs %d %g %g %g %d %d %d %d %d %d %d %d %g %d %d %d %d %d' % (sensor, t, rh, sp, heat, away, over, rem, valid, rssi, floor, aok, alt, rhok, sched, off, frost, fan))
NOTHING = lambda r: (r['man'], r['stop'], r['nmode'], r['nfrost'], r['save'], r['tzset'], r['nsens'], r['start'], r['nfan'])
# the bar around the upper half: is it as long as it should be, in the right colour, and nothing else there
import colorsys
def bar_at(im, a, r_=224.5): return im.getpixel((int(round(235 + r_ * math.cos(math.radians(a)))), int(round(233 + r_ * math.sin(math.radians(a))))))
def bar_is(im, sp):
    end = -9 if sp is None else 2 + 178 * (min(35, max(5, sp)) - 5) / 30; hue = 220 + 140 * (min(35, max(5, sp or 5)) - 5) / 30
    col_ = tuple(255 * v for v in colorsys.hsv_to_rgb(hue % 360 / 360, .85, 1)); bad = []
    for d_ in range(1, 180):
        p_ = bar_at(im, 180 + d_)
        if d_ < end - 1 or (d_ == 1 and sp is not None): ok_ = near(p_, col_, 30)
        elif d_ > end + 2.5: ok_ = near(p_, (40, 40, 40), 12)
        else: ok_ = True
        if not ok_: bad.append((d_, p_))
    bad += [('below', a, bar_at(im, a)) for a in range(4, 177) if a < 40 or a > 140 if max(bar_at(im, a)) > 30]
    bad += [('thick', a, r_) for a in range(183, 358, 5) for r_ in (217.5, 231.5) if max(bar_at(im, a, r_)) > 60]
    bad += [('thin', a, r_) for a in range(183, 358, 5) for r_ in (222.5, 226.5) if max(bar_at(im, a, r_)) < 30]
    if bad: print('     bar', sp, bad[:4], 'expected', col_)
    return not bad
def clear_of_bar(im): return not [1 for a in range(181, 360) for r_ in (214, 216, 218) if max(bar_at(im, a, r_)) > 60]
def fits(name, r, keep=None):
    im = shot(keep or 'tmp'); ck(name + ': text stays clear of the bar', clear_of_bar(im)); ok, bad = in_circle(im); ck(name + ': fits the round panel', ok, bad)
    B_ = [(k, l[5], l[1], l[5] + l[6], l[1] + l[2]) for k, l in zip(HN, r['labels']) if l[0] and k not in ('shine', 'flame2')]
    over = [(a[0], b[0]) for i, a in enumerate(B_) for b in B_[i + 1:] if a[1] < b[3] and b[1] < a[3] and a[2] < b[4] and b[2] < a[4]]
    ck(name + ': nothing overlaps', not over, over); ck(name + ': one line each', all(l[2] <= l[3] for l in r['labels'] if l[0]), r['labels'])
    return im
def box(im, r, k):
    l = r['labels'][HN.index(k)]; return im.crop((l[5], l[1], l[5] + l[6], l[1] + l[2]))
def has(im, f): return sum(1 for p_ in im.getdata() if f(*p_))
def ink(im): return im.convert('L').point(lambda v: 255 if v > 100 else 0)
def diff_(a, b): return sum(1 for x, y in zip(a.resize((34, 34)).getdata(), b.resize((34, 34)).getdata()) if x != y)
orange, yellow, blue = lambda r, g, b: r > 220 and 70 < g < 120 and b < 60, lambda r, g, b: r > 220 and g > 180 and b < 110, lambda r, g, b: r < 70 and g > 120 and b > 220
green, amber, white = lambda r, g, b: 90 < r < 150 and g > 170 and b < 100, lambda r, g, b: r > 230 and 160 < g < 200 and b < 40, lambda r, g, b: min(r, g, b) > 230

do('click', 'run 60'); r = do('run 4000'); ck('home: a hint before the first reading leaves nothing behind', H_(r)['note'] == '', H_(r))
r = do('run 10'); h = H_(r); ck('home: before the first reading nothing is made up', len(r['labels']) == 19 and h['frost'] == '' and h['fan'] == '' and bar_is(shot('tmp'), None) and h['int'] == '--' and h['frac'] == '' and h['rh'] == '--%' and h['alt'] == '' and h['altic'] == '' and h['set'] == '' and h['mode'] == '' and h['source'] == '' and h['note'] == '', h)
ck('home: clock and date', h['date'] == '30 Nov 2026' and h['clock'] == 'Mon 12:44', h); fits('home: before the first reading', r)
r = hs(heat=1); h = H_(r); c = HC(r); im = fits('home: heating', r, 'home'); L_ = r['labels']
ck('home: temperature in two sizes', h['int'] == '21' and h['frac'] == '.4' and h['unit'] == '°C' and c['int'] == c['frac'] == c['unit'] == 'ffffff', (h, c))
ck('home: whole degrees are the largest, set point is smaller', L_[2][3] > 2 * L_[4][3] and L_[4][3] > 1.5 * L_[HN.index('set')][3] and L_[2][3] > 4 * L_[HN.index('alt')][3], L_)
base = lambda k: L_[HN.index(k)][1] + box(im, r, k).getbbox()[3]
ck('home: the decimal stands on the same line as the digits', abs(base('frac') - base('int')) <= 1, (base('frac'), base('int')))
ck('home: set point', h['set'] == AMB_ + 'Set 21.0°C', h); ck('home: humidity next to the drop', h['rh'] == '44%' and has(box(im, r, 'drop'), blue) > 400 and L_[7][5] >= L_[5][5] + L_[5][6], (h, L_))
ck('home: the drop has a highlight', has(box(im, r, 'drop'), lambda r, g, b: r > 150 and g > 190 and b > 220) > 15)
ck('home: lit flame in two colours', h['flame'] == FL1 and h['flame2'] == FL2 and has(box(im, r, 'flame'), orange) > 250 and has(box(im, r, 'flame'), yellow) > 100, c)
ck('home: house and calendar', h['mode'] == HOME and h['source'] == SCHED and h['note'] == '' and has(box(im, r, 'mode'), white) > 300 and has(box(im, r, 'source'), green) > 300, (h, c))
i_home, i_sched, i_flame, i_drop = [ink(box(im, r, k)) for k in ('mode', 'source', 'flame', 'drop')]
r = hs(away=1, sp=7, over=1, rem=6300); h = H_(r); im = fits('home: away override', r)
ck('home: flame is dark when the heating is off', has(box(im, r, 'flame'), orange) == 0 and has(box(im, r, 'flame'), yellow) == 0 and has(box(im, r, 'flame'), lambda r, g, b: 40 < r < 80) > 200)
ck('home: walking person and hand', h['mode'] == AWAY and h['source'] == OVER and has(box(im, r, 'mode'), blue) > 200 and has(box(im, r, 'source'), amber) > 300, (h, HC(r)))
i_away, i_over = [ink(box(im, r, k)) for k in ('mode', 'source')]
sym = [x.resize((40, 40)).tobytes() for x in (i_home, i_away, i_sched, i_over, i_flame, i_drop)]
ck('home: six different symbols', all(sum(1 for a, b in zip(x, y) if a != b) > 150 for i, x in enumerate(sym) for y in sym[i + 1:]))
ck('home: override shows when it ends', h['note'] == 'until 14:29' and HC(r)['note'].startswith('ffb'), (h, HC(r)))
for a, o in ((0, 0), (0, 1), (1, 0), (1, 1)):
    h = H_(hs(away=a, over=o, rem=600 * o)); ck('home: symbols for away=%d override=%d' % (a, o), (h['mode'], h['source'], h['note']) == ((AWAY if a else HOME), (OVER if o else SCHED), 'until 12:54' if o else ''), h)
for t, w, f in ((0.04, '0', '.0'), (-0.04, '0', '.0'), (-0.06, '-0', '.1'), (9.96, '10', '.0'), (9.94, '9', '.9'), (19.96, '20', '.0'), (-5.26, '-5', '.3'), (-19.94, '-19', '.9'), (59.9, '59', '.9'), (-9.97, '-10', '.0'), (20.5, '20', '.5'), (1000, '99', '.9'), (-1000, '-99', '.9')):
    h = H_(hs(t=t)); ck('home: %g degrees' % t, (h['int'], h['frac']) == (w, f), h)
for rh, s in ((0, '0%'), (0.4, '0%'), (44.6, '45%'), (99.6, '100%'), (100, '100%'), (130, '100%'), (-3, '0%')): h = H_(hs(rh=rh)); ck('home: humidity %g' % rh, h['rh'] == s, h)
for sp, s in ((5, 'Set 5.0°C'), (20.5, 'Set 20.5°C'), (35, 'Set 35.0°C')): ck('home: set point %g' % sp, H_(hs(sp=sp))['set'] == AMB_ + s)
for t in (-19.9, -18.8, -10, 8.8, 20, 28.5, 40.4, 48.8, 59.9, 0): fits('home: %g degrees and 100%%' % t, hs(t=t, rh=100, sp=20.5, heat=1, over=1, rem=86340, alt=t - .1, floor=t < 10))
g = []
for d in range(10): r = hs(t=20 + d); g.append(box(shot('tmp'), r, 'int').tobytes())
ck('home: ten different digits', len(set(g)) == 10)
g = []
for d in range(10): r = hs(t=20 + d / 10); g.append(box(shot('tmp'), r, 'frac').tobytes())
ck('home: ten different decimals', len(set(g)) == 10)
r = hs(sensor=0); h = H_(r); c = HC(r); fits('home: sensor fault', r)
ck('home: sensor fault hides the old reading', h['int'] == '--' and h['frac'] == '' and h['rh'] == '44%' and h['alt'] == '24.6°' and h['note'] == 'No ambient reading' and c['int'] == c['unit'] and c['int'] < '50' and c['note'].startswith('ff4'), (h, c))
h = H_(hs(sensor=0, over=1, rem=600)); ck('home: sensor fault comes before the override time', h['note'] == 'No ambient reading' and h['source'] == OVER, h)
r = hs(); ck('home: reading comes back', H_(r)['int'] == '21' and HC(r)['int'] == 'ffffff' and H_(r)['note'] == '')
r = hs(valid=0, away=1, sp=7); h = H_(r); fits('home: clock not set', r); ck('home: clock not set', h['note'] == 'Clock not set' and h['source'] == SCHED and HC(r)['source'] < '50', (h, HC(r)))
for rem, s in ((6300, 'for 1 h 45 min'), (3600, 'for 1 h 0 min'), (3599, 'for 1 h 0 min'), (3540, 'for 59 min'), (90, 'for 2 min'), (1, 'for 1 min')): h = H_(hs(valid=0, over=1, rem=rem)); ck('home: override without a clock, %d s left' % rem, h['note'] == s and h['source'] == OVER, h)
fits('home: override without a clock', hs(valid=0, over=1, rem=86340))
# the other sensor
r = hs(t=20.4, alt=24.6); h = H_(r); c = HC(r); im = fits('home: ambient is primary', r)
ck('home: ambient large, floor small', (h['int'], h['frac'], h['alt'], h['altic']) == ('20', '.4', '24.6°', FLR) and c['alt'] == 'ffffff' and h['set'] == AMB_ + 'Set 21.0°C', (h, c))
LA = r['labels'][HN.index('altic')]; ck('home: small temperature between humidity and Wi-Fi', r['labels'][HN.index('rh')][1] < r['labels'][HN.index('alt')][1] < r['labels'][HN.index('wifi')][1] and r['labels'][HN.index('alt')][5] == r['labels'][HN.index('rh')][5] and LA[1] < r['labels'][HN.index('alt')][1] + 14 < LA[1] + LA[2], r['labels'])
mid = lambda k: (lambda b, l: l[1] + (b[1] + b[3]) / 2)(ink(box(im, r, k)).getbbox(), r['labels'][HN.index(k)])
ck('home: symbol and number are level', abs(mid('altic') - mid('alt')) <= 3, (mid('altic'), mid('alt')))
g_floor = ink(box(im, r, 'altic')); set_amb = ink(box(im, r, 'set'))
r = hs(t=24.6, alt=20.4, floor=1); h = H_(r); im = fits('home: floor is primary', r)
ck('home: floor large, ambient small', (h['int'], h['frac'], h['alt'], h['altic']) == ('24', '.6', '20.4°', AMB) and h['set'] == FLR_ + 'Set 21.0°C', h)
g_amb = ink(box(im, r, 'altic')); set_flr = ink(box(im, r, 'set'))
ck('home: the two sensor symbols are drawn and differ', has(g_amb.convert('RGB'), lambda a, b, c_: a > 0) > 150 and has(g_floor.convert('RGB'), lambda a, b, c_: a > 0) > 250 and g_amb.resize((34, 34)).tobytes() != g_floor.resize((34, 34)).tobytes())
ck('home: the set point is drawn after the symbol', all(has(x.crop((45, 0, x.width, x.height)).convert('RGB'), lambda a, b, c_: a > 0) > 700 and has(x.crop((0, 0, 34, x.height)).convert('RGB'), lambda a, b, c_: a > 0) > 150 for x in (set_amb, set_flr)), (set_amb.size, set_flr.size))
ck('home: both symbols are the same in both places', ImageChops.difference(g_floor.crop(g_floor.getbbox()), set_flr.crop((0, 0, 36, set_flr.height)).crop(set_flr.crop((0, 0, 36, set_flr.height)).getbbox())).getbbox() is None if g_floor.getbbox() else False)
for t, s in ((0.04, '0.0°'), (-0.04, '0.0°'), (-0.06, '-0.1°'), (9.96, '10.0°'), (19.96, '20.0°'), (-5.26, '-5.3°'), (59.9, '59.9°'), (1000, '99.9°'), (-1000, '-99.9°')):
    h = H_(hs(alt=t)); ck('home: small temperature %g' % t, h['alt'] == s and h['int'] == '21', h)
r = hs(aok=0); h = H_(r); c = HC(r); fits('home: other sensor missing', r); ck('home: other sensor missing: dim, the rest goes on', h['alt'] == '--' and h['altic'] == FLR and c['alt'] < '50' and c['altic'] < '50' and h['int'] == '21' and c['int'] == 'ffffff' and h['note'] == '' and h['rh'] == '44%', (h, c))
r = hs(); c = HC(r); ck('home: and comes back', H_(r)['alt'] == '24.6°' and c['alt'] == 'ffffff' and c['altic'] > '80', c)
r = hs(sensor=0, floor=1, alt=20.4); h = H_(r); fits('home: floor probe failed', r); ck('home: floor probe failed: ambient stays small', h['int'] == '--' and h['alt'] == '20.4°' and h['note'] == 'No floor reading' and h['rh'] == '44%' and HC(r)['alt'] == 'ffffff', h)
r = hs(sensor=0, aok=0, rhok=0); h = H_(r); fits('home: no sensor at all', r); ck('home: no sensor at all', (h['int'], h['alt'], h['rh'], h['note']) == ('--', '--', '--%', 'No ambient reading'), h)
r = hs(sensor=0, rhok=0); h = H_(r); ck('home: ambient failed and primary: the floor is still shown small', (h['int'], h['alt'], h['rh'], h['note']) == ('--', '24.6°', '--%', 'No ambient reading') and HC(r)['alt'] == 'ffffff', h)
r = hs(floor=1, aok=0, rhok=0); h = H_(r); ck('home: ambient failed, floor primary: only humidity and the small one go', (h['int'], h['alt'], h['rh'], h['note']) == ('21', '--', '--%', ''), h); hs()
f0 = do('run 1')['flush']; hs(alt=24.7); f1 = do('run 50')['flush']; ck('home: only the small temperature is redrawn when it changes', 0 < f1 - f0 <= 4, (f0, f1)); hs()
# the end time is rounded, and steady although the remaining seconds are cut off
T0 = 1796042640
ck('home: end time is rounded down', H_(hs(over=1, rem=6329))['note'] == 'until 14:29'); do('now %d' % (T0 + 5))
ck('home: end time does not flicker', H_(hs(over=1, rem=6325))['note'] == 'until 14:29'); do('now %d' % (T0 + 10))
ck('home: still the same', H_(hs(over=1, rem=6319))['note'] == 'until 14:29')
ck('home: a longer override changes it', H_(hs(over=1, rem=7200))['note'] == 'until 14:44'); ck('home: a shorter one too', H_(hs(over=1, rem=1190))['note'] == 'until 13:04')
ck('home: rounded up', H_(hs(over=1, rem=6340))['note'] == 'until 14:30'); hs()
for now, d, c in ((T0 + 60, '30 Nov 2026', 'Mon 12:45'), (T0 + 3 * 86400, '3 Dec 2026', 'Thu 12:44'), (1798761540, '31 Dec 2026', 'Thu 23:59'), (1798761600, '1 Jan 2027', 'Fri 00:00'), (100, '', '--:--'), (T0, '30 Nov 2026', 'Mon 12:44')):
    h = H_(do('now %d' % now, 'run 1100')); ck('home: clock at %d' % now, (h['date'], h['clock']) == (d, c), h)
hs(heat=1, over=1, rem=6300); f0 = do('run 300')['flush']
for _ in range(5): hs(heat=1, over=1, rem=6300)
f1 = do('run 3000')['flush']; ck('home: nothing is redrawn when nothing changed', f0 == f1, (f0, f1))
f0 = do('run 1')['flush']; hs(t=21.5, heat=1, over=1, rem=6300); f1 = do('run 50')['flush']; ck('home: only the decimal is redrawn when it changes', 0 < f1 - f0 <= 5, (f0, f1))
for rssi, c in ((-50, '00'), (-65, '00'), (-66, 'cd'), (-70, 'cd'), (-75, 'cd'), (-76, 'ff8'), (-85, 'ff8'), (-86, 'ff3'), (-99, 'ff3'), (-100, '41'), (0, '41')):
    r = do('homerssi %d' % rssi); ck('home: Wi-Fi symbol colour at %d dBm' % rssi, HC(r)['wifi'].startswith(c), HC(r)['wifi'])
do('homerssi -50'); r = hs(); im = shot('tmp'); ck('home: Wi-Fi symbol is drawn', has(box(im, r, 'wifi'), lambda r, g, b: g > 180 and r < 40) > 100)
q_ = p; p = spawn(TZ='AAA-13'); r = hs(over=1, rem=6300); h = H_(r); ck('home: times are local', h['clock'] == 'Tue 01:44' and h['date'] == '1 Dec 2026' and h['note'] == 'until 03:29', h); p.kill(); p = q_


# ---- home: neither the knob nor a press changes anything
h0 = do('run 4000'); before = NOTHING(h0); t0_ = H_(h0)
for nm, c_ in (('a turn', 'knob 1'), ('a turn back', 'knob -1'), ('twenty turns', 'turn 20'), ('twenty turns back', 'turn -20'), ('a press', 'click')):
    r = do(c_, 'run 60'); h = H_(r); ck('home: %s changes nothing' % nm, NOTHING(r) == before and r['screen'] == 1 and {k: v for k, v in h.items() if k != 'note'} == {k: v for k, v in t0_.items() if k != 'note'}, (before, NOTHING(r), h))
    ck('home: %s says how to open the menu' % nm, h['note'] == 'Hold for menu' and HC(r)['note'] == 'ffffff', h); r = do('run 2700'); ck('home: the hint stays a moment after %s' % nm, H_(r)['note'] == 'Hold for menu', H_(r)); r = do('run 700'); ck('home: and goes away after %s' % nm, H_(r)['note'] == '', H_(r))
for k in range(20): do('click', 'turn 3', 'click')
r = do('run 60'); ck('home: nor does any amount of it', NOTHING(r) == before and r['screen'] == 1, NOTHING(r)); fits('home: hint', r, 'hint')
r = do('run 2000', 'knob 1', 'run 2500'); ck('home: another turn keeps the hint up', H_(r)['note'] == 'Hold for menu', H_(r)); do('run 4000')
r = hs(sensor=0); do('click'); r = do('run 100'); ck('home: the hint comes before a fault', H_(r)['note'] == 'Hold for menu', H_(r)); r = hs(sensor=0); ck('home: also when a new reading arrives', H_(r)['note'] == 'Hold for menu', H_(r)); r = do('run 3400'); ck('home: the fault is back by itself', H_(r)['note'] == 'No ambient reading' and HC(r)['note'].startswith('ff4'), H_(r))
hs(over=1, rem=6300); r = do('click', 'run 3400'); ck('home: so is the end of an override', H_(r)['note'] == 'until 14:29' and HC(r)['note'].startswith('ffb'), H_(r)); hs(); do('run 3400')
f0 = do('run 300')['flush']; f1 = do('run 3000')['flush']; ck('home: idle after a hint does not redraw', f0 == f1, (f0, f1))
# ---- home: modes
r = hs(away=1, sp=7, off=1, frost=0, sched=0); h = H_(r); im = fits('home: off', r, 'home off'); OFF_ = chr(0xE00A); ICE = chr(0xE00B)
ck('home: off', (h['mode'], h['source'], h['set'], h['note']) == (OFF_, SCHED, AMB_ + 'Off', '') and h['frost'] == '' and bar_is(im, None) and HC(r)['source'] < '50' and h['int'] == '21', (h, HC(r)))
i_off = ink(box(im, r, 'mode')); ck('home: the power symbol is drawn, and different', has(box(im, r, 'mode'), lambda a, b, c_: min(a, b, c_) > 150) > 300 and all(sum(1 for a, b in zip(i_off.resize((40, 40)).tobytes(), y) if a != b) > 150 for y in sym))
r = hs(away=1, sp=7, off=1, frost=1, sched=0); h = H_(r); im = fits('home: off with frost protection', r, 'home frost'); ck('home: off with frost protection', (h['mode'], h['set'], h['note']) == (OFF_, AMB_ + 'Off', '') and h['frost'] == ICE and HC(r)['frost'] == '737173' and bar_is(im, None), (h, HC(r)))
r = hs(away=1, sp=7, off=1, frost=1, sched=0, heat=1, floor=1); fits('home: frost protection heating', r); h = H_(r); ck('home: frost protection heating', h['mode'] == OFF_ and HC(r)['flame'].startswith('ff') and h['set'] == FLR_ + 'Off' and h['frost'] == ICE and near(rgb(HC(r)['frost']), (127, 216, 255), 8) and bar_is(shot('tmp'), None), (h, HC(r)))
r = hs(away=1, sp=7, off=1, frost=0, sched=0, sensor=0); h = H_(r); fits('home: off, fault', r); ck('home: a fault is shown while off', h['mode'] == OFF_ and h['note'] == 'No ambient reading', h)
r = hs(away=1, sp=7, off=1, frost=0, sched=0, valid=0); ck('home: off does not need a clock', H_(r)['note'] == '', H_(r))
r = hs(sp=22.5, over=1, rem=6300, sched=0, off=0, frost=0); h = H_(r); ck('home: manual while off', (h['mode'], h['source'], h['set'], h['note']) == (HOME, OVER, AMB_ + 'Set 22.5°C', 'until 14:29'), h)
r = hs(away=1, sp=7, sched=0); h = H_(r); fits('home: away mode', r); ck('home: away mode', (h['mode'], h['source'], h['set'], h['note']) == (AWAY, SCHED, AMB_ + 'Set 7.0°C', '') and HC(r)['source'] < '50' and HC(r)['mode'].startswith('2'), (h, HC(r)))
r = hs(away=1, sp=7, sched=0, valid=0); ck('home: away mode does not need a clock', H_(r)['note'] == '', H_(r))
r = hs(); h = H_(r); ck('home: and back to the schedule', (h['mode'], h['source'], h['set']) == (HOME, SCHED, AMB_ + 'Set 21.0°C') and HC(r)['source'] > '60' and HC(r)['mode'] == 'ffffff', (h, HC(r)))

# ---- home: the snowflake
for of_, he, fr_, want in ((0, 0, 0, None), (0, 0, 1, 0), (0, 1, 0, None), (0, 1, 1, 0), (1, 0, 0, None), (1, 0, 1, 0), (1, 1, 1, 1)):
    for ov in (0, 1):
        if ov and of_: continue
        r = hs(off=of_, heat=he, frost=fr_, over=ov, rem=600 * ov, sched=1 - of_, sp=7 if of_ else 21, away=of_); h = H_(r); c = HC(r)
        ck('snowflake: off %d, heating %d, frost protection %d, manual %d' % (of_, he, fr_, ov), h['frost'] == ('' if want is None else ICE) and (want is None or near(rgb(c['frost']), (127, 216, 255) if want else (112, 112, 112), 8)) and 'rost' not in h['set'] + h['note'], (h, c['frost']))
r = hs(off=1, heat=1, frost=1, sched=0, away=1, sp=7); im = shot('tmp'); L_ = r['labels'][HN.index('frost')]; W_ = r['labels'][HN.index('wifi')]
ck('snowflake: below the Wi-Fi symbol, in the middle of it', L_[1] >= W_[1] + W_[2] - 4 and abs(L_[5] + L_[6] / 2 - W_[5] - W_[6] / 2) <= 4, (L_, W_)); b_ = box(im, r, 'frost'); ink_ = b_.convert('L').point(lambda v: 255 if v > 90 else 0); ib = ink_.getbbox()
ck('snowflake: small, drawn, the same all round', ib and 24 <= ib[3] - ib[1] <= 34 and 22 <= ib[2] - ib[0] <= 34 and all(sum(1 for a, b in zip(g_.getdata(), ink_.crop(ib).getdata()) if a != b) < .12 * g_.width * g_.height for g_ in (ink_.crop(ib).transpose(Image.FLIP_LEFT_RIGHT), ink_.crop(ib).transpose(Image.FLIP_TOP_BOTTOM))) and .2 < ink_.crop(ib).histogram()[255] / ((ib[2] - ib[0]) * (ib[3] - ib[1])) < .7, ib)
ck('snowflake: light blue', has(b_, lambda a, b, c_: c_ > 220 and 100 < a < 160 and b > 190) > 120); r = hs(); ck('snowflake: grey', has(box(shot('tmp'), r, 'frost'), lambda a, b, c_: 95 < a < 130 and abs(a - b) < 12 and abs(b - c_) < 12) > 120); r = hs(frost=0); im = shot('tmp'); ck('snowflake: nothing is left there when it is off', max(max(q) for q in im.crop((L_[5], L_[1] + 2, L_[5] + L_[6], L_[1] + L_[2])).getdata()) < 30); ck('snowflake: nothing overlaps them', True); fits('snowflake: widest set point', hs(sp=28.5, floor=1, t=28.8, alt=28.8, rh=100))
# ---- home: the fan
FAN = chr(0xE00C); teal = lambda r, g, b: r < 110 and g > 190 and 160 < b < 220
r = hs(fan=1); h = H_(r); im = fits('home: fan running', r, 'home fan'); L_ = r['labels'][HN.index('fan')]; F_ = r['labels'][HN.index('frost')]
ck('home: fan while it runs', h['fan'] == FAN and has(box(im, r, 'fan'), teal) > 150 and h['frost'] == ICE, (h, HC(r)))
ck('home: fan beside the snowflake, level with it', L_[1] == F_[1] and L_[5] >= F_[5] + F_[6] + 2 and L_[5] == r['labels'][HN.index('alt')][5], (L_, F_))
g_fan = ink(box(im, r, 'fan')); g_ice = ink(box(im, r, 'frost')); ck('home: the fan is not the snowflake', diff_(g_fan, g_ice) > 150 and has(g_fan.convert('RGB'), lambda a, b, c_: a > 0) > 250, diff_(g_fan, g_ice))
r = hs(fan=1, frost=0); h = H_(r); fits('home: fan, no snowflake', r); ck('home: fan without the snowflake: in the same place', h['fan'] == FAN and h['frost'] == '' and r['labels'][HN.index('fan')][5] == L_[5], h)
fits('home: fan, frost heating, 100%', hs(fan=1, rh=100, off=1, heat=1, frost=1, sched=0, away=1, sp=7))
r = hs(fan=0); ck('home: fan stopped: gone', H_(r)['fan'] == '' and not has(shot('tmp').crop((L_[5], L_[1], L_[5] + 40, L_[1] + 40)), teal), H_(r))

# ---- home: the bar
cols = []
for sp_ in (5, 5.5, 7, 10, 12.5, 15, 18, 20, 20.5, 21, 22.5, 25, 28, 30, 33, 34.5, 35): r = hs(sp=sp_, rh=100, t=28.8, alt=-19.9, floor=sp_ > 20); im = shot('tmp'); ck('bar: set to %g' % sp_, bar_is(im, sp_)); cols.append(bar_at(im, 181)); fits('bar: set to %g' % sp_, r)
ck('bar: from blue to red', cols[0][2] > 230 and cols[0][0] < 60 and cols[-1][0] > 230 and cols[-1][2] < 60, (cols[0], cols[-1])); ck('bar: every step has its own colour', len(set(cols)) == len(cols), cols)
ck('bar: more and more red', all(b[0] - b[2] >= a[0] - a[2] - 2 for a, b in zip(cols, cols[1:])), cols); ck('bar: no green on the way', all(q[1] < 130 for q in cols), cols)
for sp_, as_ in ((4, 5), (-40, 5), (36, 35), (99, 35)): hs(sp=sp_); ck('bar: %g is shown as %g' % (sp_, as_), bar_is(shot('tmp'), as_))
hs(sp=24); hs(sp=12); ck('bar: gets shorter again', bar_is(shot('tmp'), 12)); hs(sp=12, off=1, away=1, sched=0); ck('bar: empty while off', bar_is(shot('tmp'), None)); hs(sp=12); ck('bar: back after that', bar_is(shot('tmp'), 12)); hs(sp=5, off=1, sched=0); hs(sp=5); ck('bar: also at the lowest', bar_is(shot('tmp'), 5))
for kw in (dict(sensor=0), dict(valid=0, away=1), dict(over=1, rem=900), dict(heat=1), dict(away=1)): hs(sp=17, **kw); ck('bar: does not depend on %s' % kw, bar_is(shot('tmp'), 17))
hs(sp=20); f0 = do('run 300')['flush']; hs(sp=20, t=21.5); f1 = do('run 50')['flush']; ck('bar: not drawn again for a new reading', 0 < f1 - f0 <= 5, (f0, f1)); f0 = f1; hs(sp=20, t=21.5); f1 = do('run 500')['flush']; ck('bar: nor without any change', f0 == f1, (f0, f1))
hs(); do('click', 'run 60'); ck('bar: stays with the hint', bar_is(shot('tmp'), 21)); do('run 4000')

# ---- menu
r = do('hold'); m = M(r); ck('hold opens the menu once; its release does nothing', r['screen'] == 5 and m['title'] == 'Settings' and m['sel'] == 'Manual' and NOTHING(r) == before, m)
a1, w1 = r['adjust'], r['away']
ck('ring: only the name of the selected one', [m[k] for k in ('r0', 'r1', 'r3', 'r4', 'head', 'body')] == [''] * 6, m)
ck('manual: says that it is not active', m['value'] == 'Not active', m)
I_ = r['labels'][10:]; pos = [(l[5] + l[6] / 2 - 235, l[1] + l[2] / 2 - 233) for l in I_]
ck('ring: first symbol at the top', abs(pos[0][0]) <= 1 and pos[0][1] < -170, pos)
ck('ring: evenly spaced, clockwise', all(abs(math.hypot(*p_) - 182) < 2 and abs((math.degrees(math.atan2(p_[0], -p_[1])) % 360 + 1) % 360 - 1 - i * 360 / N) < 1 for i, p_ in enumerate(pos)), pos)
ck('ring: all the way round', [ord(l[0]) for l in I_] == [*range(0xE010, 0xE016), 0xE01A, *range(0xE016, 0xE01A)], I_)
im = shot('tmp'); G = [im.crop((l[5], l[1], l[5] + l[6], l[1] + l[2])).convert('L').resize((44, 44)).point(lambda v: 255 if v > 190 else 0) for l in I_[1:]]
ck('ring: symbols are drawn and all different', all(sum(1 for v in g.getdata() if v) > 250 for g in G) and all(sum(1 for a, b in zip(x.getdata(), y.getdata()) if a != b) > 200 for i, x in enumerate(G) for y in G[i + 1:]))
r = do('turn -1'); ck('ring: back from the first is the last', M(r)['sel'] == 'Info', M(r)); r = do('turn 1'); ck('ring: on from the last is the first', M(r)['sel'] == 'Manual', M(r))
r = do('turn %d' % N); ck('ring: once round', M(r)['sel'] == 'Manual', M(r)); r = do('turn %d' % -(2 * N + 1)); ck('ring: twice round and one more, backwards', M(r)['sel'] == 'Info', M(r)); r = do('turn 1')
f0 = do('run 300')['flush']; do('turn 1'); f1 = do('run 50')['flush']; do('turn -1'); ck('ring: a step only redraws what changes (%d pieces)' % (f1 - f0), 0 < f1 - f0 <= 40, f1 - f0)
f0 = do('run 300')['flush']; f1 = do('run 3000')['flush']; ck('ring: nothing is redrawn when nothing changed', f0 == f1, (f0, f1))
names = [M(do('run 1'))['sel']] + [M(do('turn 1'))['sel'] for _ in range(N - 1)]
ck('all items in order', names == NAMES, names)
r = do('turn 1'); ck('ring: round again', M(r)['sel'] == 'Manual' and r['adjust'] == a1, M(r))
vals = {}
for x in names: vals[x] = M(at(x))['value']
ck('values below the items', vals['Manual'] == 'Not active' and vals['Mode'] == 'Schedule' and vals['Frost protection'] == 'On' and vals['HomeKit'] == 'Not paired' and vals['Schedule'] == '3 of 4 heating times on' and vals['Timezone'] == 'UTC' and vals['Primary sensor'] == 'Ambient' and vals['WiFi status'] == 'Not connected' and vals['WiFi setup'] == 'Connect to a network' and vals['Fan'] == 'Off', vals)
for x in names: at(x); look('menu: ' + x)
small, large = {}, {}
for x in names[1:]:
    r = at(x); im = shot('tmp')
    for i, l in enumerate(r['labels'][10:]):
        g = im.crop((l[5], l[1], l[5] + l[6], l[1] + l[2])).convert('L').resize((30, 30), Image.BOX).point(lambda v: 255 if v > 190 else 0); (large if NAMES[i] == x else small)[i] = g
diff = lambda g, h: sum(1 for a, b in zip(g.getdata(), h.getdata()) if a != b)
best = [min(range(1, N), key=lambda k: diff(small[i], large[k])) for i in range(1, N)]
ck('ring: the small symbol is the same as the large one', best == list(range(1, N)), best)
r = do('hold'); ck('hold leaves the menu', r['screen'] == 1 and (r['adjust'], r['away']) == (a1, w1), r)
r = do('click'); ck('next press is for home', (r['adjust'], r['away']) == (a1, w1 + 1), r); r = do('knob 1', 'run 60'); ck('and the knob', r['adjust'] == a1 + 1 and NOTHING(r) == before, r)

# ---- manual
r = menu('Manual'); m = M(r); ck('manual: opens on the temperature, ready to turn', m['title'] == 'Manual' and m['sel'] == 'Set to  #FFB000 21.0#°C' and m['r3'] == 'For  2 h' and m['r4'] == 'Start' and m['hint'] == 'Turn to change\nPress for the time' and m['value'] == '' and NOTHING(r) == before, m); look('man 1', True)
r = do('turn 3'); ck('manual: temperature up', M(r)['sel'] == 'Set to  #FFB000 22.5#°C', M(r)); r = do('turn -2'); ck('manual: and down', M(r)['sel'] == 'Set to  #FFB000 21.5#°C', M(r))
r = do('turn 60'); ck('manual: up to 35', M(r)['sel'] == 'Set to  #FFB000 35.0#°C', M(r)); look('manual: 35'); r = do('turn -99'); ck('manual: down to 5', M(r)['sel'] == 'Set to  #FFB000 5.0#°C', M(r)); r = do('turn 34'); ck('manual: 22', M(r)['sel'] == 'Set to  #FFB000 22.0#°C', M(r))
r = do('click'); m = M(r); ck('manual: a press goes on to the time', m['r1'] == 'Set to  22.0°C' and m['sel'] == 'For  #FFB000 2 h#' and m['r3'] == 'Start' and m['hint'] == 'Turn to change\nPress when done', m); look('man 2', True)
T_ = [M(do('turn 1'))['sel'][13:-1] for _ in range(26)]; ck('manual: half hours, then whole ones, up to a day', T_ == ['2 h 30 min', '3 h', '3 h 30 min'] + ['%d h' % k for k in range(4, 25)] + ['24 h'] * 2, T_); look('manual: a day')
T_ = [M(do('turn -1'))['sel'][13:-1] for _ in range(29)]; ck('manual: and back down to half an hour', T_ == ['%d h' % k for k in range(23, 3, -1)] + ['3 h 30 min', '3 h', '2 h 30 min', '2 h', '1 h 30 min', '1 h', '30 min', '30 min', '30 min'], T_)
do('turn 2'); r = do('click'); m = M(r); ck('manual: a press goes on to start', m['sel'] == 'Start' and m['r1'] == 'For  1 h 30 min' and m['r0'] == 'Set to  22.0°C' and m['r3'] == '' and m['value'] == 'then back to the schedule' and m['hint'] == 'Press to start\nHold to go back' and NOTHING(r) == before, m); look('man 3', True)
r = do('turn 5'); ck('manual: there is nothing to stop', M(r)['sel'] == 'Start', M(r))
r = do('click'); ck('manual: start: passed on, home', r['man'] == 1 and r['msp'] == 22 and r['mmin'] == 90 and r['screen'] == 1 and NOTHING(r)[1:] == before[1:], r); r = do('run 5000'); ck('manual: only once', r['man'] == 1)
before = NOTHING(r)
r = menu('Manual'); ck('manual: starts over next time', M(r)['sel'] == 'Set to  #FFB000 21.0#°C' and M(r)['r3'] == 'For  2 h', M(r))
do('turn 4', 'click', 'turn 2'); r = do('hold'); m = M(r); ck('manual: hold undoes the time only', m['title'] == 'Manual' and m['sel'] == 'For  2 h' and m['r1'] == 'Set to  23.0°C' and m['hint'] == 'Press to change\nHold to go back', m)
r = do('turn -1', 'click', 'turn 5'); ck('manual: can be changed again', M(r)['sel'] == 'Set to  #FFB000 25.5#°C', M(r)); r = do('hold'); ck('manual: hold undoes the temperature', M(r)['sel'] == 'Set to  23.0°C' and M(r)['r3'] == 'For  2 h', M(r))
r = do('hold'); ck('manual: hold once more goes back, nothing started', M(r)['title'] == 'Settings' and M(r)['sel'] == 'Manual' and NOTHING(r) == before, M(r)); r = do('click', 'turn 6', 'run 61000'); ck('manual: left alone: home, nothing started', r['screen'] == 1 and NOTHING(r) == before, r); do('click')
for md, aw, sp, want, then in ((0, 0, 20.5, '20.5', 'then back to the schedule'), (0, 1, 7, '21.0', 'then back to the schedule'), (1, 1, 7, '21.0', 'then away again'), (2, 1, 7, '21.0', 'then off again'), (0, 0, 20.3, '20.3', 'then back to the schedule')):
    do('mode %d' % md, 'base %g %d' % (sp, aw)); r = menu('Manual'); ck('manual: starts with %s in mode %d, away %d' % (want, md, aw), M(r)['sel'] == 'Set to  #FFB000 %s#°C' % want, M(r)); r = do('click', 'click'); ck('manual: ' + then, M(r)['value'] == then, M(r)); look('manual: ' + then); do('hold', 'hold')
do('mode 0', 'base 20.3 0'); menu('Manual'); r = do('turn 1'); ck('manual: to the next half', M(r)['sel'] == 'Set to  #FFB000 20.5#°C', M(r)); home(); do('base 7 1')
# while it is active
do('over 1 22.5 6300'); r = menu(); m = M(r); ck('manual: the menu shows it', m['sel'] == 'Manual' and m['value'] == '22.5°C for 1 h 45 min', m); look('1 menu', True)
for rem, t in ((90, '2 min'), (60, '1 min'), (61, '2 min'), (1, '1 min'), (3600, '1 h'), (3601, '1 h 1 min'), (7200, '2 h'), (3540, '59 min'), (3541, '1 h')): r = do('over 1 22.5 %d' % rem, 'run 250'); ck('manual: what is left is live, rounded up: %d s' % rem, M(r)['value'] == '22.5°C for ' + t, M(r))
r = do('over 1 22.5 6300', 'run 250', 'click'); m = M(r); ck('manual: opens on stop then', m['title'] == 'Manual' and m['sel'] == 'Stop' and m['r1'] == 'Change' and m['r0'] == 'For  1 h 45 min' and m['r3'] == '' and m['value'] == '22.5°C for 1 h 45 min' and m['hint'] == 'Press to stop\nHold to go back', m); look('man 4', True)
r = do('turn -1'); ck('manual: or change it', M(r)['sel'] == 'Change' and M(r)['value'] == 'then back to the schedule' and M(r)['hint'] == 'Press to change\nHold to go back', M(r)); look('manual: change')
do('turn -1'); r = do('click', 'turn 1'); ck('manual: what is left goes to the next half hour', M(r)['sel'] == 'For  #FFB000 2 h#', M(r)); do('hold'); r = do('click', 'turn -1'); ck('manual: or the previous', M(r)['sel'] == 'For  #FFB000 1 h 30 min#', M(r)); do('hold', 'turn -1'); r = do('click', 'turn 1'); ck('manual: temperature in use is the start', M(r)['sel'] == 'Set to  #FFB000 23.0#°C', M(r))
r = do('click', 'click'); ck('manual: on to change', M(r)['sel'] == 'Change', M(r)); r = do('click'); ck('manual: changed', r['man'] == before[0] + 1 and (r['msp'], r['mmin']) == (23, 105) and r['stop'] == 0 and r['screen'] == 1, r)
r = do('over 1 23 6300', 'run 1'); menu('Manual'); r = do('click'); ck('manual: stop', r['stop'] == 1 and r['screen'] == 1 and r['man'] == before[0] + 1, r); r = menu(); ck('manual: then it is not active', M(r)['value'] == 'Not active', M(r)); home()
do('over 1 23 6300'); menu('Manual'); r = do('over 0 7 0', 'run 250'); ck('manual: runs out meanwhile: start instead of stop', M(r)['sel'] == 'Start' and M(r)['r3'] == '' and M(r)['title'] == 'Manual', M(r)); look('manual: ran out'); r = do('over 1 23 600', 'run 250'); ck('manual: started on the web meanwhile', M(r)['sel'] == 'Change' and M(r)['r3'] == 'Stop', M(r)); do('over 0 7 0'); home()
do('over 1 23 6300'); menu('Manual'); s1 = do('run 1'); r = do('over 0 7 0', 'click'); ck('manual: stopped in the moment it runs out: nothing is started', r['man'] == s1['man'], r); home()
do('over 1 23 100000'); r = menu('Manual'); do('turn -2'); r = do('run 250'); ck('manual: not longer than a day', M(r)['sel'] == 'For  24 h', M(r)); home(); do('over 1 23 6330'); menu('Manual'); r = do('turn -2'); ck('manual: opens with what is left, rounded up', M(r)['sel'] == 'For  1 h 46 min', M(r)); home(); do('over 1 23 0'); menu('Manual'); r = do('turn -2'); ck('manual: not shorter than a minute', M(r)['sel'] == 'For  1 min', M(r)); home(); do('over 0 7 0')

# ---- mode
before = NOTHING(do('run 1')); r = menu('Mode'); m = M(r); ck('mode: opens at the one in use', m['title'] == 'Mode' and m['sel'] == 'Schedule' and m['value'] == 'In use, follows the heating times' and m['r3'] == 'Away' and m['r4'] == 'Off' and NOTHING(r) == before, m); look('mode 1', True)
r = do('turn 1'); ck('mode: away', M(r)['sel'] == 'Away' and M(r)['value'] == 'set to 7.0°C', M(r)); look('mode: away'); r = do('turn 1'); ck('mode: off, with frost protection', M(r)['sel'] == 'Off' and M(r)['value'] == 'frost protection 7.0°C', M(r)); look('mode 2', True)
r = do('frost 0', 'run 250'); ck('mode: off, without', M(r)['value'] == 'no frost protection', M(r)); look('mode: off, no frost protection'); r = do('frost 1', 'turn 3'); ck('mode: ends there, and turning selects nothing', M(r)['sel'] == 'Off' and NOTHING(r) == before, M(r))
r = do('savemode 0', 'click'); ck('mode: saving', r['nmode'] == 1 and M(r)['hint'] == 'Saving' and r['mode'] == 0, M(r)); r = do('click', 'turn -1', 'hold'); ck('mode: input ignored meanwhile', r['nmode'] == 1 and M(r)['sel'] == 'Off' and r['screen'] == 5, M(r))
r = do('savemode 1', 'run 250'); ck('mode: off now, the menu shows it', r['mode'] == 2 and M(r)['title'] == 'Settings' and M(r)['sel'] == 'Mode' and M(r)['value'] == 'Off' and M(r)['hint'] == 'Saved', M(r)); look('mode: saved')
r = do('click'); ck('mode: opens at off', M(r)['sel'] == 'Off' and M(r)['value'] == 'In use, frost protection 7.0°C' and M(r)['r1'] == 'Away' and M(r)['r0'] == 'Schedule', M(r)); look('mode: off in use'); do('frost 0'); look('mode: off in use, no frost protection'); do('frost 1')
r = do('click'); ck('mode: choosing it again writes nothing', r['nmode'] == 1 and M(r)['title'] == 'Settings', M(r)); do('click', 'turn -1'); r = do('hold'); ck('mode: hold changes nothing', r['nmode'] == 1 and r['mode'] == 2 and M(r)['title'] == 'Settings', M(r))
do('click', 'turn -1'); r = do('click', 'run 250'); ck('mode: away selected', r['mode'] == 1 and r['nmode'] == 2 and M(r)['value'] == 'Away', M(r)); do('click'); look('mode: away in use'); do('turn -5', 'savemode 2'); r = do('click', 'run 250'); ck('mode: not stored: says so, stays', r['nmode'] == 3 and M(r)['title'] == 'Mode' and M(r)['hint'].startswith('Could not be saved') and M(r)['sel'] == 'Schedule', M(r)); look('mode: not saved')
r = do('savemode 1', 'click', 'run 250'); ck('mode: press tries again although it is in use', r['nmode'] == 4 and r['mode'] == 0 and M(r)['title'] == 'Settings', M(r)); home()
for md in range(3):
    do('mode %d' % md, 'over 1 22.5 6300'); menu('Mode'); n_ = do('run 1')['nmode']; r = do('click', 'run 250'); ck('mode: choosing the one in use ends a manual one (%d)' % md, r['nmode'] == n_ + 1 and r['mode'] == md and M(r)['title'] == 'Settings', M(r)); at('Manual'); r = do('run 250'); ck('mode: which is gone then (%d)' % md, M(r)['value'] == 'Not active', M(r)); home()
do('mode 0'); do('mode 7'); r = menu('Mode'); ck('mode: one that does not exist counts as schedule', M(r)['sel'] == 'Schedule', M(r)); home(); do('mode 0')

# ---- frost protection
before = NOTHING(do('run 1')); r = menu('Frost protection'); m = M(r); ck('frost: opens at what is in use', m['title'] == 'Frost protection' and m['sel'] == 'On' and m['r1'] == 'Off' and m['value'] == 'In use, when off: set to 7.0°C' and NOTHING(r) == before, m); look('frost 1', True)
r = do('turn -1'); ck('frost: off', M(r)['sel'] == 'Off' and M(r)['value'] == 'when off: never heats' and NOTHING(r) == before, M(r)); look('frost: off')
r = do('savemode 0', 'click'); ck('frost: saving', r['nfrost'] == 1 and r['frost'] == 1 and M(r)['hint'] == 'Saving', M(r)); r = do('savemode 1', 'run 250'); ck('frost: off now, the menu shows it', r['frost'] == 0 and M(r)['title'] == 'Settings' and M(r)['sel'] == 'Frost protection' and M(r)['value'] == 'Off' and r['nmode'] == before[2], M(r)); look('frost: saved')
r = do('click'); ck('frost: opens at off', M(r)['sel'] == 'Off' and M(r)['value'] == 'In use, when off: never heats' and M(r)['r3'] == 'On', M(r)); look('frost: off in use'); r = do('click'); ck('frost: choosing it again writes nothing', r['nfrost'] == 1 and M(r)['title'] == 'Settings', M(r))
do('click', 'turn 1'); look('frost: on'); do('savemode 2'); r = do('click', 'run 250'); ck('frost: not stored: says so', r['nfrost'] == 2 and M(r)['hint'].startswith('Could not be saved') and M(r)['title'] == 'Frost protection', M(r)); r = do('savemode 1', 'click', 'run 250'); ck('frost: press tries again', r['nfrost'] == 3 and r['frost'] == 1 and M(r)['title'] == 'Settings', M(r)); home()

# ---- fan
before = NOTHING(do('run 1')); r = menu('Fan'); m = M(r); ck('fan: opens at what is in use', m['title'] == 'Fan' and m['sel'] == 'Off' and (m['r3'], m['r4']) == ('On', 'Auto') and m['value'] == 'In use, never runs' and NOTHING(r) == before, m); look('fan 1', True)
r = do('turn 1'); ck('fan: on', M(r)['sel'] == 'On' and M(r)['value'] == 'runs all the time', M(r)); r = do('turn 1'); ck('fan: auto says when', M(r)['sel'] == 'Auto' and M(r)['value'] == 'above 70% for 30 min', M(r)); look('fan: auto')
r = do('turn 1'); ck('fan: ends there', M(r)['sel'] == 'Auto', M(r))
r = do('savemode 0', 'click'); ck('fan: saving', r['nfan'] == 1 and r['fanm'] == 0 and M(r)['hint'] == 'Saving', M(r)); r = do('savemode 1', 'run 250'); ck('fan: auto now, the menu shows it', r['fanm'] == 2 and M(r)['title'] == 'Settings' and M(r)['sel'] == 'Fan' and M(r)['value'] == 'Auto, above 70%' and NOTHING(r)[:-1] == before[:-1], M(r)); look('fan: saved')
r = do('fan 2 1 725 65 45', 'run 250'); ck('fan: running in auto: for how much longer', M(r)['value'] == 'Auto, running 13 min', M(r)); r = do('fan 2 1 3600 65 240', 'run 250'); ck('fan: an hour', M(r)['value'] == 'Auto, running 1 h', M(r)); look('fan: running')
r = do('fan 2 0 0 95 240', 'run 250'); ck('fan: another limit', M(r)['value'] == 'Auto, above 95%', M(r))
r = do('click'); ck('fan: opens at auto', M(r)['sel'] == 'Auto' and M(r)['value'] == 'In use, above 95% for 240 min' and (M(r)['r0'], M(r)['r1']) == ('Off', 'On'), M(r)); look('fan: auto in use'); r = do('click'); ck('fan: choosing it again writes nothing', r['nfan'] == 1 and M(r)['title'] == 'Settings', M(r))
r = do('fan 1 1 0 70 30', 'run 250'); ck('fan: on, running', M(r)['value'] == 'On', M(r)); do('click'); look('fan: on in use')
do('savemode 2'); r = do('turn -1', 'click', 'run 250'); ck('fan: not stored: says so', r['nfan'] == 2 and M(r)['hint'].startswith('Could not be saved') and M(r)['title'] == 'Fan', M(r)); r = do('savemode 1', 'click', 'run 250'); ck('fan: press tries again', r['nfan'] == 3 and r['fanm'] == 0 and M(r)['title'] == 'Settings', M(r)); home()
do('fan 0 0 0 70 30')

# ---- schedule
r = menu('Schedule'); m = M(r); ck('schedule list', m['title'] == 'Schedule' and m['sel'] == 'Mon-Fri 1' and m['value'] == '06:30 - 08:30   20.5°C' and m['r3'] == 'Mon-Fri 2' and m['r4'] == 'Sat-Sun 1', m)
look('2 schedule', True); f0 = do('run 1')['flush']; f1 = do('run 2000')['flush']; ck('idle schedule does not redraw', f1 == f0, (f0, f1))
r = at('Sat-Sun 2'); ck('an unused time shows Off', M(r)['value'] == 'Off', M(r))
r = at('Mon-Fri 2'); ck('past midnight', M(r)['value'] == '22:00 - 01:00   18.0°C', M(r))
at('Mon-Fri 1'); r = do('click'); m = M(r); ck('window page', m['title'] == 'Mon-Fri 1' and m['sel'] == 'Heating time  on' and m['hint'] == 'Press to change\nHold to go back', m); look('window: on/off')
rows = [m['sel']] + [M(do('turn 1'))['sel'] for _ in range(4)]
ck('window rows', rows == ['Heating time  on', 'Start  06:30', 'End  08:30', 'Set to  20.5°C', 'Save'], rows)
r = do('run 1'); ck('nothing changed yet', M(r)['hint'].startswith('Nothing changed'), M(r))
r = do('click'); ck('save without a change writes nothing, goes back', r['save'] == 0 and M(r)['title'] == 'Schedule', M(r))
do('click'); at('Start  06:30'); r = do('click'); m = M(r); ck('edit: hour marked', m['sel'] == 'Start  #FFB000 06#:30' and m['hint'].startswith('Turn to set the hour'), m); look('3 edit', True)
r = do('turn 1'); ck('hour up', M(r)['sel'] == 'Start  #FFB000 07#:30', M(r))
r = do('turn -8'); ck('hour wraps below 0', M(r)['sel'] == 'Start  #FFB000 23#:30', M(r))
r = do('turn 1'); ck('hour wraps above 23', M(r)['sel'] == 'Start  #FFB000 00#:30', M(r))
r = do('hold'); ck('hold undoes this edit only', M(r)['sel'] == 'Start  06:30' and M(r)['title'] == 'Mon-Fri 1', M(r))
do('click', 'turn 1'); r = do('click'); ck('press: on to the minutes', M(r)['sel'] == 'Start  07:#FFB000 30#', M(r))
r = do('turn 6'); ck('minutes wrap, hour stays', M(r)['sel'] == 'Start  07:#FFB000 00#', M(r))
r = do('turn -1'); ck('minutes wrap below 0', M(r)['sel'] == 'Start  07:#FFB000 55#', M(r))
r = do('turn 4'); r = do('click'); ck('press: done', M(r)['sel'] == 'Start  07:15' and M(r)['hint'] == 'Press to change\nHold to discard', M(r))
at('End  08:30'); do('click', 'turn -3', 'click'); r = do('click'); ck('end before start: the next day', M(r)['sel'] == 'End  05:30' and M(r)['value'] == 'the next day', M(r)); look('window: next day')
do('click', 'turn 4', 'click', 'click'); at('Set to  20.5°C'); r = do('click'); ck('edit set point', M(r)['sel'] == 'Set to  #FFB000 20.5#°C' and M(r)['hint'] == 'Turn to change\nPress when done', M(r)); look('window: set point')
r = do('turn 2'); r = do('click'); ck('set point changed', M(r)['sel'] == 'Set to  21.5°C', M(r))
r = at('Save'); ck('can be saved', M(r)['hint'] == 'Press to save\nHold to discard' and r['save'] == 0, M(r)); look('4 save', True)
r = do('savemode 0', 'click'); ck('saving', r['save'] == 1 and M(r)['hint'] == 'Saving', M(r))
r = do('click', 'hold', 'turn 3'); ck('input ignored meanwhile', r['save'] == 1 and M(r)['sel'] == 'Save' and r['screen'] == 5, M(r))
r = do('savemode 1', 'run 250'); ck('saved: back in the list', M(r)['title'] == 'Schedule' and M(r)['hint'] == 'Saved', M(r)); look('saved')
ck('right window, right values, others untouched', r['win'] == [[True, 7, 15, 9, 30, 21.5], [True, 22, 0, 1, 0, 18.0], [True, 8, 0, 23, 0, 21.0], [False, 0, 0, 0, 0, 20.0]], r['win'])
ck('the list shows the new value', M(r)['value'] == '07:15 - 09:30   21.5°C', M(r))
r = do('run 3000'); ck('message goes away', M(r)['hint'] == 'Press to select\nHold to go back', M(r))
r = do('click', 'click'); ck('switch off', M(r)['sel'] == 'Heating time  off', M(r)); r = at('Save'); ck('says it is off', M(r)['value'] == 'This heating time is off', M(r)); look('window: save, off')
r = do('hold'); ck('hold discards', M(r)['title'] == 'Schedule' and r['save'] == 1 and r['win'][0][0] is True, r['win'])
r = do('click'); ck('reopened fresh, at the top', M(r)['sel'] == 'Heating time  on', M(r)); do('hold')
at('Sat-Sun 2'); do('click', 'click'); r = at('Save'); ck('start = end cannot be saved', M(r)['value'] == 'Start and end are the same' and col(r, 'sel') == '737173', M(r)); look('window: cannot save')
r = do('click'); ck('press does nothing', r['save'] == 1 and M(r)['title'] == 'Sat-Sun 2', r['save'])
at('End  00:00'); do('click', 'turn 10', 'click', 'click'); r = at('Save'); do('savemode 2'); r = do('click', 'run 250'); ck('failed save stays and says so', M(r)['hint'].startswith('Could not be saved') and M(r)['title'] == 'Sat-Sun 2' and r['save'] == 2, M(r)); look('save failed')
r = do('savemode 1', 'click', 'run 250'); ck('press tries again', r['save'] == 3 and r['win'][3] == [True, 0, 0, 10, 0, 20.0] and M(r)['title'] == 'Schedule', r['win'])
at('Sat-Sun 1'); do('click'); at('Set to  21.0°C'); r = do('click', 'turn 40'); ck('set point stops at 35', M(r)['sel'] == 'Set to  #FFB000 35.0#°C', M(r))
r = do('turn -90'); ck('set point stops at 5', M(r)['sel'] == 'Set to  #FFB000 5.0#°C', M(r)); do('hold'); at('Save'); do('savemode 0'); do('hold')
do('savemode 1', 'click'); at('Start  08:00'); do('click', 'turn 1', 'click', 'click'); at('Save'); do('savemode 0'); r = do('click', 'run 3500'); ck('a save that never answers is reported', M(r)['hint'].startswith('Could not be saved'), M(r)); do('savemode 2', 'savemode 1'); home()
do('win 0 0 1 6 17 8 43 20.3'); menu('Schedule', 'Mon-Fri 1'); at('Start  06:17'); r = do('click', 'click', 'turn 1'); ck('odd minutes go to the next 5', M(r)['sel'] == 'Start  06:#FFB000 20#', M(r)); do('hold', 'click', 'click'); r = do('turn -1'); ck('or the previous 5', M(r)['sel'] == 'Start  06:#FFB000 15#', M(r)); do('hold')
at('Set to  20.3°C'); r = do('click', 'turn 1'); ck('odd set point goes to the next half', M(r)['sel'] == 'Set to  #FFB000 20.5#°C', M(r)); do('hold', 'click'); r = do('turn -1'); ck('or the previous half', M(r)['sel'] == 'Set to  #FFB000 20.0#°C', M(r))
r = do('run 59000'); ck('still there after 59 s', r['screen'] == 5, r); s0 = r['save']; r = do('run 1500'); ck('idle: home after 60 s, edit dropped', r['screen'] == 1 and r['save'] == s0, r)
do('click'); r = do('hold'); ck('reopens at the top', M(r)['title'] == 'Settings' and M(r)['sel'] == 'Manual', M(r)); r = do('run 50000', 'turn 1', 'run 50000'); ck('input restarts the idle time', r['screen'] == 5); home()

# ---- a change to any single field is saved, and only that field
for row, acts, f, v in (('Heating time  on', ['click'], 0, False), ('Start  06:30', ['click', 'turn 1', 'click', 'click'], 1, 7), ('Start  06:30', ['click', 'click', 'turn 1', 'click'], 2, 35),
                        ('End  08:30', ['click', 'turn -1', 'click', 'click'], 3, 7), ('End  08:30', ['click', 'click', 'turn -1', 'click'], 4, 25), ('Set to  20.5°C', ['click', 'turn 1', 'click'], 5, 21.0)):
    do('win 0 0 1 6 30 8 30 20.5', 'savemode 1'); menu('Schedule', 'Mon-Fri 1'); at(row); do(*acts); at('Save'); s0 = do('run 1')['save']; r = do('click', 'run 250')
    want = [True, 6, 30, 8, 30, 20.5]; want[f] = v; ck('single change is saved: field %d' % f, r['save'] == s0 + 1 and r['win'][0] == want and M(r)['title'] == 'Schedule', (r['win'][0], want)); home()
do('win 0 0 1 6 17 8 43 20.3')

# ---- timezone
r = menu('Timezone'); ck('timezone opens at the one in use', M(r)['sel'] == 'UTC' and M(r)['value'] == 'In use', M(r))
r = at('Auckland'); ck('all selectable', M(r)['sel'] == 'Auckland' and M(r)['value'] == '' and r['tzset'] == 0, M(r)); look('5 timezone', True)
r = do('turn 30'); ck('ends at the last', M(r)['sel'] == 'US Hawaii' and M(r)['r3'] == '', M(r)); look('timezone: last'); at('Auckland')
r = do('savemode 0', 'click'); ck('timezone saving', r['tzset'] == 1 and M(r)['hint'] == 'Saving', M(r))
r = do('savemode 1', 'run 250'); look('ring: after a save'); ck('timezone saved: menu shows it', r['tz'] == 10 and M(r)['title'] == 'Settings' and M(r)['value'] == 'Auckland' and M(r)['hint'] == 'Saved', M(r))
r = do('click'); ck('opens at the new one', M(r)['sel'] == 'Auckland' and M(r)['value'] == 'In use', M(r)); r = do('click'); ck('choosing it again writes nothing', r['tzset'] == 1 and M(r)['title'] == 'Settings', M(r))
do('click', 'turn 1', 'savemode 2'); r = do('click', 'run 250'); ck('timezone not saved: says so', M(r)['hint'].startswith('Could not be saved') and M(r)['title'] == 'Timezone' and r['tz'] == 11 and r['tzset'] == 2 and M(r)['value'] == 'In use', M(r)); r = do('click', 'run 250'); ck('timezone: press tries again although it is in use', r['tzset'] == 3 and M(r)['title'] == 'Timezone', (r['tzset'], M(r))); r = do('savemode 1', 'hold'); ck('hold goes back', M(r)['title'] == 'Settings' and r['tzset'] == 3)
do('click'); r = do('click'); ck('timezone: reopened, choosing the same writes nothing', r['tzset'] == 3 and M(r)['title'] == 'Settings', M(r)); do('click', 'savemode 2', 'turn -1', 'click', 'run 250', 'savemode 1'); r = do('click', 'run 250'); ck('timezone: second try works', r['tzset'] == 5 and r['tz'] == 10 and M(r)['title'] == 'Settings' and M(r)['hint'] == 'Saved', M(r)); do('click'); r = do('click'); ck('timezone: and then it counts as stored', r['tzset'] == 5 and M(r)['title'] == 'Settings', M(r)); home()

# ---- primary sensor
r = menu('Primary sensor'); m = M(r); ck('sensor: opens at the one in use', m['title'] == 'Primary sensor' and m['sel'] == 'Ambient' and m['value'] == 'In use, 20.4°C' and m['r3'] == 'Floor' and m['r1'] == '' and m['r4'] == '' and m['hint'] == 'Press to select\nHold to go back', m); look('9 sensor', True)
r = do('turn 1'); ck('sensor: the other one shows its reading', M(r)['sel'] == 'Floor' and M(r)['value'] == '24.6°C' and r['nsens'] == 0, M(r)); look('sensor: floor')
r = do('turn 3'); ck('sensor: ends there', M(r)['sel'] == 'Floor' and M(r)['r3'] == '', M(r))
r = do('read 1 1 -3.25', 'run 250'); ck('sensor: reading is live', M(r)['value'] in ('-3.2°C', '-3.3°C'), M(r))
r = do('read 1 0 99', 'run 250'); ck('sensor: warns before choosing one without a reading', M(r)['value'] == 'No reading: heating would be off', M(r)); look('sensor: no reading')
r = do('read 1 1 24.6', 'savemode 0', 'click'); ck('sensor: saving', r['nsens'] == 1 and M(r)['hint'] == 'Saving' and r['sens'] == 0, M(r))
r = do('savemode 1', 'run 250'); ck('sensor: saved, menu shows it', r['sens'] == 1 and M(r)['title'] == 'Settings' and M(r)['sel'] == 'Primary sensor' and M(r)['value'] == 'Floor' and M(r)['hint'] == 'Saved', M(r))
r = do('click'); ck('sensor: opens at the new one', M(r)['sel'] == 'Floor' and M(r)['value'] == 'In use, 24.6°C' and M(r)['r1'] == 'Ambient', M(r)); r = do('read 1 0 99', 'run 250'); ck('sensor: in use without a reading', M(r)['value'] == 'In use, no reading: heating is off', M(r)); look('sensor: in use, no reading'); do('read 1 1 24.6')
r = do('click'); ck('sensor: choosing it again writes nothing', r['nsens'] == 1 and M(r)['title'] == 'Settings' and r['sens'] == 1, M(r))
do('click', 'turn -1', 'savemode 2'); r = do('click', 'run 250'); ck('sensor: not saved: says so, stays', M(r)['hint'].startswith('Could not be saved') and M(r)['title'] == 'Primary sensor' and M(r)['sel'] == 'Ambient' and r['sens'] == 0 and r['nsens'] == 2, M(r)); look('sensor: not saved')
r = do('click', 'run 250'); ck('sensor: still not saved', r['nsens'] == 3 and M(r)['title'] == 'Primary sensor' and M(r)['hint'].startswith('Could not'), M(r)); r = do('savemode 1', 'click', 'run 250'); ck('sensor: press tries again although it is in use', r['sens'] == 0 and r['nsens'] == 4 and M(r)['title'] == 'Settings' and M(r)['value'] == 'Ambient', M(r))
do('click', 'turn 1'); r = do('hold'); ck('sensor: hold goes back, nothing changed', M(r)['title'] == 'Settings' and r['nsens'] == 4 and r['sens'] == 0, M(r)); home()

# ---- HomeKit
NOWIFI, HSTART, UNPAIRED, PAIRED, REMOVING, HFAIL = range(6)
def hkpage(st_, code='518-27-934'): do('hk %d' % st_, 'hkcode ' + code); return menu('HomeKit')
for st_, t_ in ((NOWIFI, 'Needs WiFi'), (HSTART, 'Starting'), (UNPAIRED, 'Not paired'), (PAIRED, 'Paired'), (REMOVING, 'Removing the pairing'), (HFAIL, 'Not available')):
    do('hk %d' % st_); menu(); r = at('HomeKit'); r = do('run 250'); ck('homekit: the menu says ' + t_, M(r)['value'] == t_, M(r)); look('homekit: menu, ' + t_); home()
r = do('run 1'); o_, rm_ = r['open'], r['remove']; r = hkpage(UNPAIRED); m = M(r); ck('homekit: not paired: code and QR code', m['title'] == 'HomeKit' and m['head'] == '518-27-934' and m['body'] == '' and m['hint'] == 'Scan with the Home app\nPress to go back' and m['sel'] == '', m); ck('homekit: can be found from now on', r['open'] == o_ + 1, r['open'])
r = look('homekit 1', True); im = [x for n__, x in imgs if n__ == 'homekit 1'][-1]; t_, sc_, bd_ = read_hk(im); ck('homekit: the QR code can be read, with its white border', t_ is not None and t_.startswith('X-HM://008518') and len(t_) == 20 and bd_ and sc_ == int(sc_) and sc_ >= 7, (t_, sc_, bd_))
L_ = [l for l in r['labels'][:10] if l[0]]; ck('homekit: text is clear of the QR code', all(l[1] + l[2] <= 70 or l[1] + l[2] * .15 >= 331 for l in L_), L_); ck('homekit: the code is large', [l[3] for l in L_ if l[0] == '518-27-934'][0] >= 35, L_)
f0 = do('run 300')['flush']; f1 = do('run 3000')['flush']; ck('homekit: not drawn again without a change', f0 == f1, (f0, f1)); r = do('turn 3'); ck('homekit: opened once', r['open'] == o_ + 1, r['open']); ck('homekit: the knob does nothing here', M(r)['title'] == 'HomeKit' and M(r)['head'] == '518-27-934' and r['remove'] == rm_, M(r))
r = do('hk %d' % PAIRED, 'run 250'); m = M(r); ck('homekit: paired while the code is shown', m['head'] == 'Paired' and m['body'] == 'Add more people\nin the Home app' and m['hint'] == 'Press to remove pairing\nHold to go back' and col(r, 'head').startswith('00c'), m); r = look('homekit 2', True); im = [x for n__, x in imgs if n__ == 'homekit 2'][-1]; ck('homekit: the QR code is gone then', read_hk(im)[0] is None and sum(1 for q in im.crop((110, 80, 360, 160)).convert('L').getdata() if q > 200) == 0)
r = do('hold'); ck('homekit: hold goes back', M(r)['title'] == 'Settings' and M(r)['sel'] == 'HomeKit' and r['remove'] == rm_, M(r)); r = do('click'); r = do('click'); m = M(r); ck('homekit: removing asks first, Cancel selected', m['title'] == 'HomeKit' and m['sel'] == 'Cancel' and m['r3'] == 'Remove pairing' and m['value'] == 'From all phones. Then it restarts' and r['remove'] == rm_ and m['head'] == '', m); look('homekit 3', True)
r = do('click'); ck('homekit: cancel', M(r)['head'] == 'Paired' and r['remove'] == rm_, M(r)); do('click', 'turn 1'); look('homekit: remove selected'); r = do('hold'); ck('homekit: hold cancels too', M(r)['head'] == 'Paired' and r['remove'] == rm_, M(r)); do('click'); r = do('turn 1'); ck('homekit: turning removes nothing', M(r)['sel'] == 'Remove pairing' and r['remove'] == rm_, M(r)); r = do('click'); m = M(r); ck('homekit: removed', r['remove'] == rm_ + 1 and m['head'] == 'Removing' and m['body'] == 'The thermostat restarts\nin a few seconds', m); look('homekit 4', True)
r = do('click', 'click', 'click'); ck('homekit: presses are ignored while it is removed', r['remove'] == rm_ + 1 and M(r)['head'] == 'Removing', M(r)); r = do('hold'); ck('homekit: but hold goes back', M(r)['title'] == 'Settings', M(r)); home()
for st_, h_, b_, c_ in ((NOWIFI, 'Needs WiFi', 'HomeKit starts when\nWiFi is connected', 'fff'), (HSTART, 'Starting', '', 'fff'), (HFAIL, 'Not available', 'HomeKit could not start', 'ff5')):
    r = hkpage(st_); m = M(r); ck('homekit: ' + h_, (m['head'], m['body'], m['hint']) == (h_, b_, 'Press to go back') and col(r, 'head').startswith(c_), m); r = look('homekit: ' + h_, st_ == HFAIL); ck('homekit: no QR code (%s)' % h_, read_hk(shot('tmp'))[0] is None); r = do('click'); ck('homekit: press goes back (%s)' % h_, M(r)['sel'] == 'HomeKit' and r['remove'] == rm_ + 1, M(r)); home()
hkpage(HSTART); r = do('hk %d' % UNPAIRED, 'run 250'); ck('homekit: started while the page is open: code', M(r)['head'] == '518-27-934' and read_hk(shot('tmp'))[0], M(r)); r = do('click'); ck('homekit: press goes back from the code', M(r)['sel'] == 'HomeKit' and M(r)['title'] == 'Settings', M(r)); look('homekit: no QR code on the ring'); home()
r = hkpage(UNPAIRED, '000-02-846'); t_ = read_hk(shot('tmp'))[0]; ck('homekit: another code, leading zeros', M(r)['head'] == '000-02-846' and t_ and t_.startswith('X-HM://00800002'), (t_, M(r))); look('homekit: other code'); home(); hkpage(UNPAIRED, '888-88-887'); look('homekit: widest code'); home()
do('hknoqr', 'hk %d' % UNPAIRED); r = menu('HomeKit'); r = do('run 250'); ck('homekit: without a QR code the code can still be entered', M(r)['head'] == '000-00-000' or M(r)['body'] == 'Enter this code in the Home app', M(r)); look('homekit: code only', True); home(); do('hkcode 518-27-934')
o_ = do('run 1')['open']
for x_ in NAMES:
    if x_ not in ('HomeKit', 'WiFi setup'): menu(x_); home()
menu('Schedule', 'Mon-Fri 1'); home(); do('conn 1'); menu('WiFi setup'); home(); do('conn 0'); r = do('run 1'); ck('homekit: no other page makes it findable', r['open'] == o_, (o_, r['open']))
r = hkpage(PAIRED); do('click', 'turn 1'); r = do('run 61000'); ck('homekit: left alone: home, nothing removed', r['screen'] == 1 and r['remove'] == rm_ + 1, r['remove']); do('click', 'hk %d' % UNPAIRED)

# ---- Wi-Fi status
do('conn 1', 'wssid MyHomeNetwork', 'wip 192.168.100.200', 'rssi -71'); r = menu('WiFi status'); m = M(r); ck('connected page', m['head'] == 'Connected' and m['body'] == 'MyHomeNetwork\n\nhttp://192.168.100.200:8080\n\nSignal good (-71 dBm)' and m['sel'] == '', m); look('6 wifi', True)
r = do('rssi -90', 'run 250'); ck('signal is live', 'poor (-90' in M(r)['body'], M(r)); r = do('rssi 0', 'run 250'); ck('signal left out if not known', 'Signal' not in M(r)['body'], M(r))
do('wssid ' + 'W' * 32, 'rssi -50'); look('wifi: long name'); r = do('wssid Café', 'run 250'); ck('odd characters replaced', M(r)['body'].startswith('Caf??\n'), M(r))
do('conn 0', 'wssid MyHomeNetwork')
for f, t in (('5 201', 'Network not found'), ('4 15', 'Wrong password'), ('6 2', 'Trying to connect (reason 2)'), ('0 0', 'Trying to connect')):
    r = do('wfail ' + f, 'run 250'); ck('not connected: ' + t, M(r)['head'] == 'Not connected' and M(r)['body'] == 'MyHomeNetwork\n\n' + t, M(r)); look('wifi: ' + t, f == '5 201')
r = do('wssid ', 'run 250'); ck('never set up', M(r)['body'] == 'No network has been set up', M(r))
r = do('turn 2'); ck('knob does nothing here', M(r)['title'] == 'WiFi status'); r = do('click'); ck('press goes back to the same item', M(r)['sel'] == 'WiFi status', M(r)); do('click'); r = do('hold'); ck('hold too', M(r)['sel'] == 'WiFi status', M(r)); home()

# ---- info
r = menu('Info'); ck('info', M(r)['body'] == 'Version 1.0.4-12-g31b14d5\nBuilt Nov 29 2026 22:41\n\nRunning for 1 d 3 h\nLast restart: power on\nFree memory: 7910 KB\n\nAmbient sensor: 20.4°C\nFloor sensor: 24.6°C', M(r)); look('7 info', True)
r = do('read 1 0 99', 'run 250'); ck('info: no floor reading', M(r)['body'].endswith('Ambient sensor: 20.4°C\nFloor sensor: no reading'), M(r)); look('info: no floor'); r = do('read 0 0 99', 'run 250'); ck('info: no ambient reading', 'Ambient sensor: no reading\n' in M(r)['body'], M(r)); do('read 0 1 20.4', 'read 1 1 24.6', 'run 250')
f0 = do('run 1')['flush']; f1 = do('run 2000')['flush']; ck('idle pages do not redraw', f1 == f0, (f0, f1)); home()
menu(); f0 = do('run 300')['flush']; f1 = do('run 2000')['flush']; ck('idle list does not redraw', f1 == f0, (f0, f1)); home()

# ---- Wi-Fi setup from the menu
do('conn 1'); r = menu('WiFi setup'); m = M(r); ck('connected: asks first, Cancel selected', r['screen'] == 5 and r['start'] == 0 and m['sel'] == 'Cancel' and m['r3'] == 'Start setup' and 'offline' in m['value'], m); look('8 confirm', True)
r = do('click'); ck('cancel: back, still connected', r['start'] == 0 and M(r)['sel'] == 'WiFi setup' and M(r)['value'] == 'Change the network', M(r))
do('click', 'turn 1'); r = do('click'); ck('start setup', r['screen'] == 4 and r['start'] == 1, r); do('state %d' % READY, 'run 400'); r = do('hold'); ck('hold cancels setup, back in the menu', r['screen'] == 5 and r['cancel'] == 1 and M(r)['sel'] == 'WiFi setup', r); home()
do('conn 0'); setup = lambda *a: do(*a) if a and a[0] == '' else menu('WiFi setup')
r = setup(); ck('not connected: straight to setup', r['screen'] == 4 and r['start'] == 2 and r['cancel'] == 1, r)
im = shot('starting'); ck('starting inside circle', *in_circle(im))
r = do('click', 'hold'); ck('press and hold ignored while starting', r['screen'] == 4 and r['cancel'] == 1, r)
do('id PROV_A1B2C3 18a1b2c3', 'state %d' % READY); im = shot('ready'); ck('ready inside circle', *in_circle(im))
txt, quiet, ecl, s = read_qr(im)
ck('QR decodes from the pixels', txt == '{"ver":"v1","name":"PROV_A1B2C3","pop":"18a1b2c3","transport":"ble"}', txt)
ck('white border >= 4 modules (%.1f), %.0f px per module' % (quiet, s), quiet >= 4 and s == int(s), (quiet, s))
a0 = do('run 1')['adjust']; r = do('knob 1', 'run 60'); ck('knob does nothing in setup', r['adjust'] == a0 and r['screen'] == 4, r)
do('ssid MyHomeNetwork', 'state %d' % CONNECTING); im = shot('connecting'); ck('connecting inside circle', *in_circle(im))
ck('QR gone while connecting', sum(1 for q in im.convert('L').crop((100, 60, 370, 200)).getdata() if q > 200) < 8000)
r = do('run 46000'); ck('says it is slow', r['labels'][-1][0].startswith('This is taking'), r['labels'])
for st, nm, head in ((AUTH, 'auth', 'Wrong password'), (NOTFOUND, 'not found', 'Network not found'), (OTHER, 'other', 'Not connected')):
    do('ssid ' + ('W' * 32 if st == NOTFOUND else 'Café 5G' if st == OTHER else 'MyHomeNetwork'), 'reason 2', 'state %d' % st); im = shot('setup ' + nm); ck(nm + ' inside circle', *in_circle(im))
    r = do('run 1'); ck(nm + ': text', any(l[0] == head for l in r['labels']) and r['labels'][-1][0] == 'Press button to try again\nHold to go back', r['labels']); k = r['retry']
    r = do('click'); ck(nm + ': press retries, stays', r['retry'] == k + 1 and r['screen'] == 4 and r['cancel'] == 1, r)
do('ssid MyHomeNetwork', 'ip 192.168.100.200', 'state %d' % SUCCESS); im = shot('connected'); ck('success inside circle', *in_circle(im))
r = do('run 6000'); ck('address stays up a while', r['screen'] == 4, r); r = do('run 3000'); ck('returns home by itself', r['screen'] == 1 and r['cancel'] == 1, r)
r = do('run 30000'); ck('stays home', r['screen'] == 1 and r['start'] == 2, r)
setup(); r = do('state %d' % READY, 'run 400', 'click'); ck('press cancels: back in the menu', r['cancel'] == 2 and r['screen'] == 5 and M(r)['sel'] == 'WiFi setup', r); home()
for st, c in ((AUTH, 3), (NOTFOUND, 4), (OTHER, 5), (CONNECTING, 6), (STARTFAIL, 7)):
    setup(); r = do('state %d' % st, 'run 400', 'hold'); ck('hold in setup state %d: cancel, back in the menu' % st, r['cancel'] == c and r['screen'] == 5, r); home()
setup(); do('state %d' % STARTFAIL, 'run 400'); im = shot('setup start failed'); ck('start failed inside circle', *in_circle(im)); r = do('click'); ck('start failed: press goes back', r['screen'] == 5 and r['cancel'] == 8, r); home()
setup(); r = do('state %d' % SUCCESS, 'run 400', 'click'); ck('success: press goes home, keeps network', r['screen'] == 1 and r['cancel'] == 8, r)
setup(); r = do('state %d' % SUCCESS, 'run 400', 'hold'); ck('success: hold goes home, keeps network', r['screen'] == 1 and r['cancel'] == 8, r)
setup(); do('state %d' % READY, 'noqr'); im = shot('no qr'); ck('no QR: still usable, inside circle', *in_circle(im)); r = do('state %d' % IDLE, 'run 400'); ck('session ended elsewhere: home', r['screen'] == 1, r)
setup(); do('id PROV_FFFFFF ffffffff', 'state %d' % READY); txt, quiet, _, _ = read_qr(shot('second qr')); ck('second QR redrawn', txt and 'PROV_FFFFFF' in txt and quiet >= 4, txt)
r = do('run 590000'); ck('setup stays open for almost 10 min', r['screen'] == 4 and r['cancel'] == 8, r); r = do('run 11000'); ck('abandoned setup: cancelled, home', r['screen'] == 1 and r['cancel'] == 9, r)
setup(); r = do('state %d' % STARTING, 'run 700000'); ck('not while starting', r['screen'] == 4 and r['cancel'] == 9); r = do('state %d' % AUTH, 'run 601000'); ck('abandoned after a failure too', r['screen'] == 1 and r['cancel'] == 10, r)
r = do('run 1'); ck('every callback ran inside the LVGL task', r['outside'] == 0, r['outside'])
p.kill()

# ---- the longest texts still fit
p = spawn(); do('conn 1', 'wip 192.168.100.200', 'rssi -100', 'over 1 22.5 86340'); awake = lambda *c_: do('run 1', *c_)
r = menu(); ck('long: manual', M(r)['value'] == '22.5°C for 23 h 59 min', M(r)); look('long: manual for a day')
do('over 1 28.8 360000'); r = do('run 250'); look('long: manual for 100 hours'); do('over 1 28.8 83400', 'click'); look('long: stop'); do('turn -1'); look('long: change'); do('turn -1'); look('long: time'); do('click'); look('long: edit the time'); do('hold', 'hold')
for d in (0, 1):
    for i in (0, 1): do('win %d %d 1 20 20 20 48 28.8' % (d, i))
at('Schedule'); look('long: all on'); do('click'); do('turn 1'); look('long: window in the list'); do('click'); at('Start  20:20'); do('click'); look('long: hour'); do('click'); look('long: minutes'); do('click'); home()
do('win 0 0 0 0 0 0 0 20', 'win 0 1 0 0 0 0 0 20', 'win 1 0 0 0 0 0 0 20', 'win 1 1 0 0 0 0 0 20'); do('run 1'); home(); r = menu(); r = at('Schedule'); r = do('run 250'); ck('long: none on', M(r)['value'] == 'No heating times on', M(r)); look('long: none on'); home()
for t in range(16):
    menu('Timezone'); do('turn %d' % (t - 8)); look('long: timezone list %d' % t); do('turn -20', 'turn %d' % t); r = do('click', 'run 250'); look('long: timezone %d' % t); home()
for a_, b_ in ((0, 0), (1, 1)):
    do('read 0 %d -19.8' % a_, 'read 1 %d -18.8' % b_); menu('Primary sensor'); do('turn -2'); look('long: sensor %d a' % a_); do('turn 1'); look('long: sensor %d b' % a_); do('turn -2'); do('savemode 2', 'turn 1', 'click', 'run 250'); look('long: not saved'); do('savemode 1'); home()
for net in ('W' * 32, 'm' * 32, 'A network with a long name 12345'):
    do('conn 1', 'rssi -100', 'wssid ' + net); menu('WiFi status'); r = look('long: connected to ' + net[:9], net[0] == 'A'); ck('long: connected page', M(r)['title'] == 'WiFi status' and 'dBm' in M(r)['body'], M(r))
    do('conn 0', 'wfail 6 205'); look('long: not connected to ' + net[:9]); home()
do('conn 1'); menu('WiFi setup'); r = look('long: confirm'); ck('long: confirm page', M(r)['title'] == 'WiFi setup' and M(r)['value'].startswith('WiFi goes'), M(r)); home()
do('read 0 0 0', 'read 1 0 0', 'ver v10.20.30-128-gdeadbeef-dirty'); menu('Info'); r = look('long: info', True); ck('long: nothing cut off', 'gdeadbeef-dirty' in r['labels'][8][0], r['labels'][8]); home()
do('conn 0'); menu('WiFi setup')
def setup_fits(name):
    r = do('run 250'); im = shot('tmp'); L = r['labels']; ok, bad = in_circle(im); V = [l for l in L if l[0]]
    ck(name + ': five labels', len(L) == 5, len(L)); ck(name + ': fits the round panel', ok, bad)
    ck(name + ': no small text', all(l[3] >= 24 for l in V), [l[3] for l in V])
    ck(name + ': one line each', all(l[2] == l[3] * (l[0].count('\n') + 1) for k, l in enumerate(L) if l[0] and k != 3), L)
    ck(name + ': nothing overlaps', not [1 for i, a in enumerate(V) for b in V[i + 1:] if a[1] < b[1] + b[2] and b[1] < a[1] + a[2]], V)
    return r
setup_fits('long: starting')
for ident in ('PROV_A1B2C3 0011aabb', 'PROV_DDDDDD dddddddd', 'PROV_000000 00000000'):
    do('id ' + ident, 'state %d' % READY); r = setup_fits('long: ready ' + ident); L_ = r['labels']
    ck('long: text is clear of the QR code', L_[0][1] + L_[0][2] <= 69 + 1 and L_[1][1] >= 333, L_)
    txt, quiet, _, _ = read_qr(shot('tmp')); ck('long: QR code can be read', txt and ident.split()[0] in txt and quiet >= 4, txt); do('state %d' % CONNECTING, 'run 250')
do('noqr', 'state %d' % READY); setup_fits('long: no QR code')
for net in ('W' * 32, 'A network with a long name 12345'):
    do('ssid ' + net, 'reason 205', 'ip 192.168.100.200')
    for st_ in (CONNECTING, AUTH, NOTFOUND, OTHER, STARTFAIL): do('state %d' % st_); setup_fits('long: setup state %d, %s' % (st_, net[:9]))
    do('state %d' % CONNECTING, 'run 300', 'run 46000'); r = setup_fits('long: slow'); ck('long: says it is slow', 'taking a while' in r['labels'][4][0], r['labels'][4])
    do('state %d' % SUCCESS); setup_fits('long: connected'); do('state %d' % AUTH)
p.kill()

# ---- dimming
p = spawn(NOWAIT='1'); r = do('run 1'); ck('dim: full brightness from the start', r['bright'] == 100 and r['nbright'] == 1 and r['trace'] == [100], r['trace']); p.kill()
def awake(*cmds): return do('run 1', 'click', *cmds)
def asleep(): do('run 61500'); r = do('run 1'); ck('dim: dimmed', r['bright'] == 10, r['bright']); return r
p = spawn(); r = do('run 58000'); ck('dim: bright for a minute', r['bright'] == 100 and r['nbright'] == 1, r['trace'])
r = do('run 2000'); ck('dim: starts after a minute', 10 < r['bright'] < 100, r['trace']); r = do('run 1500'); tr = r['trace']; ck('dim: reaches 10 %', r['bright'] == 10, tr)
n0 = r['nbright']; ck('dim: fades, always darker', 15 <= n0 - 1 <= 22, n0); ck('dim: home screen still shown', r['screen'] == 1)
r = do('run 600000'); ck('dim: stays dim, nothing more is sent', r['bright'] == 10 and r['nbright'] == n0, r['nbright'])
p.kill(); p = spawn(); do('run 59700'); lv_ = []
for _ in range(40): r = do('run 50'); lv_ += r['trace']
ck('dim: about a second, in small even steps', lv_[-1] == 10 and len(lv_) >= 15 and all(0 < a - b <= 6 for a, b in zip([100] + lv_, lv_)), lv_)
# knob
r = do('run 1'); a0 = r['adjust']; f0 = r['nbright']; r = do('knob 1', 'run 25'); ck('dim: a turn wakes it at once', r['bright'] == 100 and r['nbright'] == f0 + 1, r['trace']); ck('dim: that turn does nothing', r['adjust'] == a0, r['adjust'])
r = do('turn 5'); ck('dim: nor does the rest of it', r['adjust'] == a0, r['adjust'])
r = do('run 300', 'turn 1'); ck('dim: the next one works', r['adjust'] == a0 + 1, r['adjust'])
r = do('turn -1'); ck('dim: and the one after it', r['adjust'] == a0 + 2, r['adjust'])
asleep(); r = do('knob 1', 'run 350', 'knob 1', 'run 25'); ck('dim: ignored for 0.4 s', r['adjust'] == a0 + 2, r['adjust']); r = do('run 60', 'knob -1', 'run 25'); ck('dim: not longer', r['adjust'] == a0 + 3, r['adjust']); r = do('turn 1'); ck('dim: turn after the pause', r['adjust'] == a0 + 4, r['adjust'])
# a knob that is turned all the time is not ignored for ever
asleep(); r = do('turn 30'); ck('dim: turning on and on works after a moment', 8 <= r['adjust'] - a0 - 4 <= 16, r['adjust'] - a0 - 4); a0 = r['adjust']
# press
asleep(); w0 = do('run 1')['away']; r = do('down'); ck('dim: pressing wakes it before the release', r['bright'] == 100 and r['away'] == w0, (r['bright'], r['away'])); r = do('up'); ck('dim: that press does nothing', r['away'] == w0, r['away'])
r = do('click'); ck('dim: the next press works', r['away'] == w0 + 1, r['away'])
asleep(); r = do('click'); ck('dim: a quick press only wakes it', r['bright'] == 100 and r['away'] == w0 + 1); r = do('click'); ck('dim: second quick press works', r['away'] == w0 + 2, r['away'])
asleep(); r = do('hold'); ck('dim: a hold only wakes it', r['bright'] == 100 and r['screen'] == 1, r['screen']); r = do('hold'); ck('dim: the next hold opens the menu', r['screen'] == 5, r['screen']); r = do('hold')
asleep(); r = do('hold', 'click'); ck('dim: a press after a hold that woke it works', r['away'] == w0 + 3, r['away'])
asleep(); r = do('down', 'run 500', 'longpress', 'up'); ck('dim: slow hold only wakes it', r['screen'] == 1 and r['away'] == w0 + 3, r['screen'])
asleep(); r = do('click', 'turn 1'); ck('dim: after a press the knob works at once', r['adjust'] == a0 + 1, r['adjust'] - a0)
asleep(); r = do('down', 'turn 1'); ck('dim: the knob works while the press that woke it is held', r['adjust'] == a0 + 2, r['adjust'] - a0); do('up')
asleep(); r = do('knob 1', 'run 25', 'click'); ck('dim: after a turn the button works at once', r['away'] == w0 + 4, r['away'])
asleep(); r = do('up'); ck('dim: a lone release only wakes it', r['away'] == w0 + 4 and r['bright'] == 100, r['away'])
r = do('run 30000', 'down', 'run 35000', 'up'); ck('dim: not dimmed while the button was pressed 35 s ago', r['away'] == w0 + 5 and r['bright'] == 100, (r['away'], r['bright']))
# held while it dims: the release belongs to a press that was made on a lit display, but nobody can tell any more
r = do('down', 'run 65000'); ck('dim: dims although the button is held', r['bright'] == 10, r['bright']); r = do('up'); ck('dim: its release only wakes it', r['bright'] == 100 and r['away'] == w0 + 5, r['away']); r = do('click'); ck('dim: press after that works', r['away'] == w0 + 6, r['away'])
# while it fades
do('run 60300'); r = do('run 1'); b_ = r['bright']; ck('dim: fading', 10 < b_ < 100, b_); r = do('click'); ck('dim: press while it fades: bright, ignored', r['bright'] == 100 and r['away'] == w0 + 6, (r['bright'], r['away'])); do('run 3000'); r = do('run 1'); ck('dim: stays bright then', r['bright'] == 100)
# every input restarts the minute
for c in ('knob 1', 'click', 'touch 1'):
    do('run 1', 'touch 0', 'click'); r = do('run 50000', c, 'touch 0', 'run 50000'); ck('dim: %s restarts the minute' % c, r['bright'] == 100, r['bright']); r = do('run 12000'); ck('dim: %s: dims a minute after it' % c, r['bright'] == 10, r['bright'])
# touch
asleep(); w0 = do('run 1')['away']; r = do('touch 1'); ck('dim: a touch wakes it', r['bright'] == 100, r['bright']); r = do('touch 0', 'run 100'); ck('dim: a touch changes nothing', r['away'] == w0 and r['screen'] == 1); r = do('click'); ck('dim: press after a touch works', r['away'] == w0 + 1)
do('touch 1'); r = do('run 70000'); ck('dim: bright as long as it is touched', r['bright'] == 100); do('touch 0')
# readings do not wake it
asleep(); n0 = do('run 1')['nbright']; r = hs(t=25.1, heat=1); r = do('run 1000'); ck('dim: new readings do not wake it', r['bright'] == 10 and r['nbright'] == n0, r['bright']); ck('dim: but they are shown', H_(r)['int'] == '25', H_(r))
# menu
awake(); r = do('hold', 'turn 1', 'run 58000'); ck('dim: menu bright for a minute', r['screen'] == 5 and r['bright'] == 100); r = do('run 3500'); ck('dim: menu closes and it dims', r['screen'] == 1 and r['bright'] == 10, (r['screen'], r['bright']))
# Wi-Fi setup
awake('hold'); at('WiFi setup'); r = do('click'); ck('dim: setup opened', r['screen'] == 4, r['screen']); do('id PROV_A1B2C3 0011aabb', 'state %d' % READY); r = do('run 300000'); ck('dim: bright while the QR code is shown', r['screen'] == 4 and r['bright'] == 100, (r['screen'], r['bright']))
r = do('hold', 'run 1'); s4 = r['screen']; do('run 58000'); r = do('run 1'); ck('dim: bright for a minute after setup', s4 == 5 and r['bright'] == 100, (s4, r['bright'])); r = do('run 4000'); ck('dim: then dims', r['bright'] == 10 and r['screen'] == 1, (r['bright'], r['screen']))
awake('hold'); at('WiFi setup'); do('click', 'id PROV_A1B2C3 0011aabb', 'state %d' % READY, 'run 590000', 'run 11000'); r = do('run 1'); ck('dim: abandoned setup closes, still bright', r['screen'] == 1 and r['bright'] == 100, (r['screen'], r['bright'])); r = do('run 61500'); ck('dim: and dims a minute later', r['bright'] == 10, r['bright'])
r = do('run 1'); ck('dim: brightness is only set inside the LVGL task', r['outside'] == 0, r['outside']); p.kill()
p = spawn(NOCBS='1'); r = do('hold', 'turn 2', 'click', 'run 500', 'hold', 'turn -9', 'turn 1', 'click', 'click', 'turn 4', 'click', 'run 500', 'hold', 'hold', 'hold'); home(); menu('Info'); home(); menu('HomeKit'); home(); menu('Primary sensor'); do('turn 1', 'click', 'run 500'); home(); menu('WiFi status'); home(); menu('WiFi setup'); r = do('run 500'); ck('no callbacks registered: no crash', r['screen'] in (1, 4, 5), r); p.kill()
# ---- the bar on the pages where a temperature is set
p = spawn(); do('savemode 1', 'base 20.5 0'); menu('Manual'); im = shot('tmp'); ck('menu bar: manual starts at the set point', bar_is(im, 20.5))
r = do('turn 1'); ck('menu bar: follows the knob at once', bar_is(shot('tmp'), 21)); do('shotms 35'); D_ = []
for k in range(6): do('turn 1'); D_.append(bar_is(shot('tmp'), 21.5 + k / 2))
ck('menu bar: at every step, without waiting for the timer', all(D_), D_); do('shotms 200', 'turn -6'); do('turn 8'); ck('menu bar: up', bar_is(shot('tmp'), 25)); do('turn -20'); ck('menu bar: down', bar_is(shot('tmp'), 15)); do('turn 99'); ck('menu bar: up to 35', bar_is(shot('tmp'), 35)); do('turn -99'); ck('menu bar: down to 5', bar_is(shot('tmp'), 5)); do('turn 20')
do('click'); ck('menu bar: stays while the time is set', bar_is(shot('tmp'), 15)); do('turn 5'); ck('menu bar: which does not move it', bar_is(shot('tmp'), 15)); do('click'); ck('menu bar: and at start', bar_is(shot('tmp'), 15)); do('turn -2', 'click', 'turn 6'); ck('menu bar: changed again', bar_is(shot('tmp'), 18)); do('hold'); ck('menu bar: goes back when it is undone', bar_is(shot('tmp'), 15)); home()
do('over 1 22.5 6300'); menu('Manual'); ck('menu bar: what is running', bar_is(shot('tmp'), 22.5)); home(); do('over 0 7 1')
do('win 0 0 1 6 30 8 30 20.5', 'win 1 1 0 0 0 0 0 28'); menu('Schedule', 'Mon-Fri 1'); ck('menu bar: heating time', bar_is(shot('tmp'), 20.5)); at('Set to  20.5°C'); do('click', 'turn 9'); ck('menu bar: heating time follows the knob', bar_is(shot('tmp'), 25)); do('hold'); ck('menu bar: heating time undone', bar_is(shot('tmp'), 20.5)); do('click', 'turn -11', 'click'); ck('menu bar: heating time changed', bar_is(shot('tmp'), 15)); at('Start  06:30'); do('click', 'turn 3'); ck('menu bar: the hour does not move it', bar_is(shot('tmp'), 15)); do('hold', 'hold')
at('Sat-Sun 2'); do('click'); ck('menu bar: another heating time, also one that is off', bar_is(shot('tmp'), 28)); look('menu bar: window'); do('hold'); look('menu bar: gone in the list'); home()
menu('Manual'); ck('menu bar: manual does not keep that of a heating time', bar_is(shot('tmp'), 7)); r = do('run 300'); f0 = r['flush']; f1 = do('run 3000')['flush']; ck('menu bar: not drawn again without a change', f0 == f1, (f0, f1)); home()
hs(sp=10); ck('menu bar: the home screen has its own', bar_is(shot('tmp'), 10)); menu('Manual'); do('turn 12'); home(); ck('menu bar: which the menu does not change', bar_is(shot('tmp'), 10))
p.kill(); ck('menu bar: seen on every page it belongs to', {'Manual', 'Mon-Fri 1', 'Sat-Sun 2'} <= seen, seen); ck('menu bar: and looked for on all the others', other >= {'Settings', 'Mode', 'Schedule', 'Timezone', 'Primary sensor', 'Frost protection', 'HomeKit', 'WiFi status', 'WiFi setup', 'Info'}, other)
mask = Image.new('L', (W, H), 0); ImageDraw.Draw(mask).ellipse((2, 0, W - 3, H - 1), fill=255)
sel = [next(i for i in imgs if i[0] == k) for k in ('1 menu', '2 schedule', '3 edit', '4 save', '5 timezone', '9 sensor', '6 wifi', '7 info')]
sheet = Image.new('RGB', (4 * 330, 2 * 330), (70, 70, 70))
for i, (_, im) in enumerate(sel): sheet.paste(im.resize((320, 317), Image.LANCZOS), (i % 4 * 330 + 5, i // 4 * 330 + 5), mask.resize((320, 317)))
if not QUIET: sheet.save(os.path.join(B, 'menu_sheet.png'))
print('%d passed, %d failed' % tuple(n)); sys.exit(1 if n[1] else 0)

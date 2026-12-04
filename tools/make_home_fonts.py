"""Generates main/ui/screens/ui_home_fonts.c: the digits and symbols of the home screen and the settings menu.

Only needed to change them; the firmware build does not run it. Needs Python with Pillow:

    python tools/make_home_fonts.py

Sources, both shipped with LVGL: Montserrat Medium (SIL OFL 1.1), made lighter and narrower here, and
Font Awesome 5 Free (icons CC BY 4.0, font SIL OFL 1.1) for most of the symbols. The flame, the drop, the
floor and the fan are drawn below, the first two in two layers so that each can have its own colour.
"""
import math
import os
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = os.path.join(ROOT, 'managed_components', 'lvgl__lvgl', 'scripts', 'built_in_font')
OUT = os.path.join(ROOT, 'main', 'ui', 'screens', 'ui_home_fonts.c')
S = 8  # drawn this many times larger, then reduced

# ---- shapes


def curve(start, *segments):
    pts = [start]
    for c1, c2, end in segments:
        a = pts[-1]
        for i in range(1, 33):
            t, u = i / 32, 1 - i / 32
            pts.append(tuple(u ** 3 * a[k] + 3 * u * u * t * c1[k] + 3 * u * t * t * c2[k] + t ** 3 * end[k] for k in (0, 1)))
    return pts


FLAME_OUTER = curve((54, 2), ((58, 22), (50, 32), (62, 46)), ((66, 50), (71, 46), (71, 36)), ((84, 48), (94, 62), (94, 80)),
                    ((94, 104), (74, 118), (50, 118)), ((26, 118), (6, 102), (6, 78)), ((6, 60), (16, 52), (21, 38)),
                    ((25, 46), (28, 52), (34, 54)), ((42, 44), (38, 22), (54, 2)))
FLAME_INNER = curve((49, 56), ((51, 68), (58, 70), (60, 78)), ((64, 76), (66, 72), (66, 68)), ((72, 74), (76, 82), (76, 91)),
                    ((76, 106), (64, 113), (50, 113)), ((36, 113), (25, 105), (25, 91)), ((25, 78), (44, 72), (49, 56)))
DROP_BODY = curve((50, 2), ((58, 30), (90, 50), (90, 80)), ((90, 103), (72, 118), (50, 118)), ((28, 118), (10, 103), (10, 80)),
                  ((10, 50), (42, 30), (50, 2)))
DROP_SHINE = curve((24, 78), ((24, 94), (36, 104), (50, 104)), ((52, 100), (50, 97), (48, 96)), ((38, 94), (32, 88), (31, 78)),
                   ((29, 75), (26, 75), (24, 78)))


def shape(points, height):  # points in a 100 x 120 box
    k = height * S / 120
    im = Image.new('L', (round(100 * k), height * S), 0)
    ImageDraw.Draw(im).polygon([(x * k, y * k) for x, y in points], fill=255)
    return im


def floor(height):  # three waves of heat above a slab
    k = height * S / 120
    im = Image.new('L', (round(120 * k), height * S), 0)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((4 * k, 98 * k, 116 * k, 115 * k), 6 * k, fill=255)
    for x in (30, 60, 90):
        for i in range(401):
            y = 12 + 70 * i / 400
            cx, cy, r = (x + 8 * math.sin((y - 12) / 70 * 2 * math.pi)) * k, y * k, 5.5 * k
            d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=255)
    return im


def fan(height):  # three swept blades around a hub; the version of Font Awesome shipped with LVGL has none
    n = height * S
    c = R = n / 2
    sweep = math.radians(-50)

    def at(r, th):  # r: of the radius
        th += sweep * (r - .24)
        return c + R * r * math.cos(th), c + R * r * math.sin(th)

    im = Image.new('L', (n, n), 0)
    d = ImageDraw.Draw(im)
    for k in range(3):
        a = math.radians(-90 + 120 * k)
        lead = [at(.24 + .62 * t, a - math.radians(58) * math.sin(math.pi / 2 * t)) for t in (i / 40 for i in range(41))]
        tip = [at(.86 + .12 * math.sin(math.pi * u), a - math.radians(58) + math.radians(54) * u) for u in (i / 20 for i in range(1, 20))]
        trail = [at(.98 - .74 * t, a - math.radians(4) + math.radians(4) * t) for t in (i / 20 for i in range(21))]
        d.polygon(lead + tip + trail, fill=255)
    for r, v in ((.31, 0), (.2, 255)):  # a gap around the hub
        d.ellipse((c - R * r, c - R * r, c + R * r, c + R * r), fill=v)
    return im


def symbol(cp, height):  # centred in a box of the given height
    f = ImageFont.truetype(os.path.join(FONTS, 'FontAwesome5-Solid+Brands+Regular.woff'), height * S)
    x0, y0, x1, y1 = f.getbbox(chr(cp))
    k = min(1, height * S / (y1 - y0))
    f = ImageFont.truetype(f.path, int(height * S * k))
    x0, y0, x1, y1 = f.getbbox(chr(cp))
    im = Image.new('L', (x1 - x0, height * S), 0)
    ImageDraw.Draw(im).text((-x0, (height * S - (y1 - y0)) // 2 - y0), chr(cp), font=f, fill=255)
    return im


def thin(im, r):  # takes r pixels off every edge (an octagon, close to a circle)
    for i in range(r):
        if i % 3 == 0:
            im = im.filter(ImageFilter.MinFilter(3))
        else:
            im = ImageChops.darker(ImageChops.darker(ImageChops.offset(im, 1, 0), ImageChops.offset(im, -1, 0)),
                                   ImageChops.darker(ImageChops.offset(im, 0, 1), ImageChops.offset(im, 0, -1)))
    return im


# ---- glyphs: (code point, 4-bit image, advance, x offset, y offset of the bottom edge from the baseline)


def glyph(cp, big, adv, left, base):
    """big: image at S times the size; left and base: position of its origin, also S times the size."""
    pad_x, pad_top = (-left) % S, (-base) % S  # keep whole pixels aligned to the origin
    im = Image.new('L', (big.width + pad_x + S, big.height + pad_top + S), 0)
    im.paste(big, (pad_x, pad_top))
    im = im.crop((0, 0, im.width // S * S, im.height // S * S))
    im = im.resize((im.width // S, im.height // S), Image.BOX).point(lambda v: (v * 15 + 127) // 255)
    box = im.getbbox()
    im = im.crop(box)
    x = (left - pad_x) // S + box[0]
    y = (base + pad_top) // S - box[3]
    if not (0 < im.width < 256 and 0 < im.height < 256):
        raise SystemExit('glyph %x is too large for LVGL' % cp)
    return cp, im, round(adv * 16), x, y


def text_font(name, chars, px, light, narrow):
    f = ImageFont.truetype(os.path.join(FONTS, 'Montserrat-Medium.ttf'), px * S)
    ascent, _ = f.getmetrics()
    out = []
    for ch in sorted(chars):
        x0, _, x1, _ = f.getbbox(ch)
        m = 4 * S
        big = Image.new('L', (x1 - x0 + 2 * m, int(px * S * 1.4)), 0)
        ImageDraw.Draw(big).text((m - x0, 0), ch, font=f, fill=255)
        big = thin(big.resize((round(big.width * narrow), big.height), Image.LANCZOS), round(light * S))
        # the characters got lighter on every side: move them together, and down to the baseline, by as much
        adv = f.getlength(ch) * narrow / S - 2 * light
        out.append(glyph(ord(ch), big, adv, round((x0 - m) * narrow - light * S), ascent - round(light * S)))
    return name, out


def icon_font(name, height, width, base, *icons):
    """width: the narrowest a symbol can be; base: from the top of the symbols to the baseline."""
    out = []
    for cp, big in icons:
        adv = max(width, big.width / S)
        out.append(glyph(cp, big, adv, round((adv * S - big.width) / 2), base * S))
    return name, out


# ---- output


def emit(name, glyphs):
    bitmap, dsc, index = [], [], 0
    top = max(y + im.height for _, im, _, _, y in glyphs)
    bottom = min(y for _, im, _, _, y in glyphs)
    for cp, im, adv, x, y in glyphs:
        dsc.append('    {.bitmap_index = %d, .adv_w = %d, .box_w = %d, .box_h = %d, .ofs_x = %d, .ofs_y = %d},  /* U+%04X */'
                   % (index, adv, im.width, im.height, x, y, cp))
        v = list(im.tobytes())
        v += [0] * (len(v) % 2)
        data = [v[i] << 4 | v[i + 1] for i in range(0, len(v), 2)]
        index += len(data)
        bitmap += data
    rows = ['    ' + ' '.join('0x%02x,' % b for b in bitmap[i:i + 24]) for i in range(0, len(bitmap), 24)]
    first = glyphs[0][0]
    print('%-16s %2d glyphs, %6d bytes, line %d, base %d' % (name, len(glyphs), len(bitmap), top - bottom, -bottom))
    return '\n'.join([
        'static const uint8_t %s_bitmap[] = {' % name, *rows, '};', '',
        'static const lv_font_fmt_txt_glyph_dsc_t %s_glyphs[] = {' % name,
        '    {0},  /* id 0 is reserved */', *dsc, '};', '',
        'static const uint16_t %s_list[] = {%s};' % (name, ', '.join('0x%x' % (g[0] - first) for g in glyphs)), '',
        'static const lv_font_fmt_txt_cmap_t %s_cmaps[] = {{' % name,
        '    .range_start = 0x%x, .range_length = %d, .glyph_id_start = 1, .unicode_list = %s_list,' % (first, glyphs[-1][0] - first + 1, name),
        '    .list_length = %d, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY,' % len(glyphs), '}};', '',
        'static lv_font_fmt_txt_glyph_cache_t %s_cache;' % name,
        'static const lv_font_fmt_txt_dsc_t %s_dsc = {' % name,
        '    .glyph_bitmap = %s_bitmap, .glyph_dsc = %s_glyphs, .cmaps = %s_cmaps, .cmap_num = 1, .bpp = 4,' % (name, name, name),
        '    .bitmap_format = LV_FONT_FMT_TXT_PLAIN, .cache = &%s_cache,' % name, '};', '',
        'const lv_font_t %s = {' % name,
        '    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,',
        '    .line_height = %d, .base_line = %d, .subpx = LV_FONT_SUBPX_NONE, .dsc = &%s_dsc,' % (top - bottom, -bottom, name), '};', ''])


def main():
    fonts = [text_font('ui_font_digits', '-0123456789', 186, 2, .86),
             text_font('ui_font_small_digits', '0123456789.C°', 78, .4, .92),
             icon_font('ui_font_icons', 48, 40, 48,
                       (0xE000, shape(FLAME_OUTER, 48)), (0xE001, shape(FLAME_INNER, 48)),
                       (0xE002, shape(DROP_BODY, 48)), (0xE003, shape(DROP_SHINE, 48)),
                       (0xE004, symbol(0xF015, 48)), (0xE005, symbol(0xF554, 48)),
                       (0xE006, symbol(0xF073, 48)), (0xE007, symbol(0xF256, 48)),
                       (0xE00A, symbol(0xF011, 48))),
             # in the middle of a line of text, whose capitals are about 22 px high
             icon_font('ui_font_sensors', 34, 34, 28, (0xE008, symbol(0xF2C9, 34)), (0xE009, floor(34)),
                       (0xE00B, symbol(0xF2DC, 32)), (0xE00C, fan(32))),
             # in the order of the settings menu: hand, power, calendar, globe, thermometer, snowflake, house, Wi-Fi,
             # QR code, info; and the fan
             *(icon_font(name, px, px, px, *((0xE010 + i, symbol(cp, px)) for i, cp in enumerate(
                 (0xF256, 0xF011, 0xF073, 0xF0AC, 0xF2C9, 0xF2DC, 0xF015, 0xF1EB, 0xF029, 0xF05A))), (0xE01A, fan(px)))
               for name, px in (('ui_font_menu', 44), ('ui_font_menu_small', 30)))]
    head = ('/* Generated by tools/make_home_fonts.py: do not edit. Contains Montserrat (SIL OFL 1.1, changed) and\n'
            '   Font Awesome 5 Free symbols (CC BY 4.0). */\n#include "ui_home_fonts.h"\n\n')
    with open(OUT, 'w', newline='\n') as f:
        f.write(head + '\n'.join(emit(*x) for x in fonts))


if __name__ == '__main__':
    main()

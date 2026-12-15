#!/usr/bin/env python3
"""يحوّل صور وموسيقى لعبة Amber إلى ملفات خام تقرؤها نسخة PS4 مباشرة (لا تحتاج فك PNG/MP3)."""
import os, sys, glob, subprocess, struct
from PIL import Image, ImageFont, ImageDraw

SRC = sys.argv[1]            # مجلد مشروع Amber (فيه assets)
OUT = sys.argv[2]            # مجلد assets الخاص بنسخة PS4
os.makedirs(OUT + '/gfx', exist_ok=True); os.makedirs(OUT + '/music', exist_ok=True)

BW, BH = 320, 180
pal = bytearray()
for w in range(1, 12):
    im = Image.open(f'{SRC}/assets/backgrounds/world{w}.jpg').convert('RGB')
    iw, ih = im.size; tr = BW / BH
    if iw / ih > tr:
        nw = int(ih * tr); im = im.crop(((iw - nw) // 2, 0, (iw - nw) // 2 + nw, ih))
    else:
        nh = int(iw / tr); im = im.crop((0, ih - nh, iw, ih))      # نحافظ على الجزء السفلي
    im = im.resize((BW, BH), Image.LANCZOS)
    open(f'{OUT}/gfx/bg{w:02d}.raw', 'wb').write(im.convert('RGBA').tobytes())
    px = im.resize((1, 1), Image.BOX).getpixel((0, 0))
    top = tuple(min(255, int(c * 1.0 + 40)) for c in px)
    fill = tuple(int(c * 0.35) for c in px)
    plat = tuple(min(255, int(c * 0.6 + 50)) for c in px)
    for c in (top, fill, plat): pal += bytes(c)
open(f'{OUT}/gfx/pal.raw', 'wb').write(bytes(pal))

# اللاعب: 6 حركات × 8 إطارات × 96x80
anims = ['idle_right', 'idle_left', 'run_right', 'run_left', 'attack1_right', 'attack1_left']
buf = bytearray()
for a in anims:
    for i in range(8):
        buf += Image.open(f'{SRC}/assets/player/{a}_{i:02d}.png').convert('RGBA').tobytes()
open(f'{OUT}/gfx/player.raw', 'wb').write(buf)

# الأعداء: لكل عالم 8 إطارات داخل خلية 48x48 (القدمان أسفل الوسط)
WP = f'{SRC}/assets/world_props'
dirs = {1:'world01_blue_cave',2:'world02_forest',3:'world03_mushroom',4:'world04_castle',5:'world05_lava',6:'world06_ice',
        7:'world07_graveyard',8:'world08_temple',9:'world09_crystal',10:'world10_dark_castle',11:'world11_floating_islands'}
pick = {1:'lizard_walk',2:'frog_walk',3:'mushroom_walk',4:'wizard_walk',5:'slime_orange',6:'bird_sheet',7:'ghost_sheet',
        8:'snake_idle',9:'snake_walk',10:'wizard_idle',11:'wizard_walk'}
CELL = 48
def frames_of(w):
    d = f'{WP}/{dirs[w]}/enemies'; p = pick[w]
    if p.endswith('_sheet'):
        sh = Image.open(f'{d}/{p}.png').convert('RGBA'); h = sh.size[1]; n = max(1, sh.size[0] // h)
        return [sh.crop((i * h, 0, i * h + h, h)) for i in range(n)]
    fs = sorted(glob.glob(f'{d}/{p}_*.png'))
    return [Image.open(f).convert('RGBA') for f in fs]
eb = bytearray()
for w in range(1, 12):
    fr = frames_of(w)
    if len(fr) > 8:
        step = len(fr) / 8.0; fr = [fr[int(i * step)] for i in range(8)]
    while len(fr) < 8: fr = fr + fr[:8 - len(fr)]
    # مقياس موحّد لكل العالم حسب أكبر إطار
    bb = [f.getbbox() or (0, 0, 1, 1) for f in fr]
    mw = max(b[2] - b[0] for b in bb); mh = max(b[3] - b[1] for b in bb)
    s = min(40.0 / mh, 44.0 / mw)
    for f, b in zip(fr, bb):
        c = f.crop(b); nw = max(1, round(c.size[0] * s)); nh = max(1, round(c.size[1] * s))
        c = c.resize((nw, nh), Image.NEAREST if s >= 1 else Image.LANCZOS)
        cell = Image.new('RGBA', (CELL, CELL), (0, 0, 0, 0))
        cell.paste(c, ((CELL - nw) // 2, CELL - nh), c)
        eb += cell.tobytes()
open(f'{OUT}/gfx/enemy.raw', 'wb').write(eb)

# الخط: 95 حرف ASCII، خلية 8x12 ألفا + عرض التقدّم
font = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf', 11)
GW, GH = 8, 12
fb = bytearray(); adv = bytearray()
for ch in range(32, 127):
    im = Image.new('L', (GW, GH), 0); ImageDraw.Draw(im).text((0, -1), chr(ch), font=font, fill=255)
    fb += im.point(lambda v: 255 if v > 90 else 0).tobytes(); adv.append(7)
open(f'{OUT}/gfx/font.raw', 'wb').write(bytes(adv) + bytes(fb))

# الموسيقى: 48kHz ستيريو S16LE خام
for f in sorted(glob.glob(f'{SRC}/assets/music/*.mp3')):
    n = os.path.basename(f)[:-4]
    subprocess.check_call(['ffmpeg', '-loglevel', 'error', '-y', '-i', f, '-ar', '48000', '-ac', '2', '-f', 's16le', f'{OUT}/music/{n}.raw'])
print('ok')

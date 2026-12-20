# Writes two button-icon packs for testing custom glyphs (docs/futureplans.md 7g) into
# <user data>/glyphs/:
#   testpad   base xbox:     south / east / west as labelled coloured squares (east is 512x512, so
#                            scaling is exercised), plus files that must be skipped or ignored: a
#                            corrupt PNG, an oversized one, and an unknown control name. north and
#                            the shoulders are missing, so they must come from the Xbox set.
#   testkeys  base keyboard, for = keyboard: space / enter / x as squares; the rest from the
#                            keyboard set.
# Usage: python make_test_glyph_pack.py <user data folder>   (a portable copy's UserData)
import os, sys
from PIL import Image, ImageDraw, ImageFont


def square(path, size, colour, text):
    im = Image.new('RGBA', (size, size), colour + (255,))
    d = ImageDraw.Draw(im)
    try:
        font = ImageFont.truetype('arialbd.ttf', size // 2)
    except OSError:
        font = ImageFont.load_default()
    d.rectangle((0, 0, size - 1, size - 1), outline=(0, 0, 0, 255), width=max(2, size // 32))
    d.text((size / 2, size / 2), text, fill=(255, 255, 255, 255), font=font, anchor='mm',
           stroke_width=max(1, size // 40), stroke_fill=(0, 0, 0, 255))
    im.save(path)


root = os.path.join(sys.argv[1], 'glyphs')
pad = os.path.join(root, 'testpad')
keys = os.path.join(root, 'testkeys')
os.makedirs(pad, exist_ok=True)
os.makedirs(keys, exist_ok=True)

with open(os.path.join(pad, 'glyphs.ini'), 'w') as f:
    f.write('name = Test pad\nbase = xbox\nfor = gamecube\n')
square(os.path.join(pad, 'south.png'), 128, (0, 160, 0), 'S')
square(os.path.join(pad, 'east.png'), 512, (200, 0, 0), 'E')
square(os.path.join(pad, 'west.png'), 64, (0, 0, 200), 'W')
with open(os.path.join(pad, 'left_trigger.png'), 'wb') as f:   # corrupt: must be skipped
    f.write(b'this is not a png')
Image.new('RGBA', (2000, 16), (255, 0, 255, 255)).save(os.path.join(pad, 'right_trigger.png'))  # too wide
square(os.path.join(pad, 'not_a_control.png'), 64, (90, 90, 90), '?')  # loaded, logged as unused

with open(os.path.join(keys, 'glyphs.ini'), 'w') as f:
    f.write('name = Test keys\nbase = keyboard\nfor = keyboard\n')
square(os.path.join(keys, 'space.png'), 128, (200, 120, 0), 'SP')
square(os.path.join(keys, 'enter.png'), 128, (130, 0, 160), 'EN')
square(os.path.join(keys, 'x.png'), 128, (0, 130, 130), 'X')
print('wrote', pad, 'and', keys)

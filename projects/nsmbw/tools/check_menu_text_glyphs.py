"""List the translated menu strings that need a glyph the game's fonts don't have.

Each language's fonts on the disc carry only that language's accents, and the Mario font (titles,
the rebind prompt's action name) fewer than the message font. Our menus draw a missing accented
letter as its plain letter (nsmbw_menu_art.cpp, Font::Find), so nothing breaks, but a word like
French "Fenetre" then reads without its accent. This lists every such case so a translation can be
reworded if the missing accent matters.

    python -I projects/nsmbw/tools/check_menu_text_glyphs.py [<disc files dir>]

The default disc folder is NSMBW-Files/files (PAL). Exit code 1 if a character has no fallback at all
(it would draw as a blank).
"""
import pathlib
import re
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
TEXT = ROOT / 'runtime/src/product/nsmbw_menu_text.cpp'
LANGS = {'de': 'Ger', 'fr': 'Fra', 'es': 'Spa', 'it': 'Ita'}
# Strings our menus draw in the Mario font (the rest use the message font).
MARIO = {'Options', 'Player %d buttons', 'Jump', 'Run / fireball', 'Spin jump', 'Bubble', 'Pause', '- button',
         'Up / enter door', 'Crouch / pipe', 'Left', 'Right', 'Tilt remote left', 'Tilt remote right',
         'Enter course', 'Items', 'Look around', 'Menu', 'Shake', 'Up', 'Down', 'Confirm', 'Back', 'A button',
         '+ button', 'Open / close options', 'Previous tab', 'Next tab'}


def codepoints(path):
    d = path.read_bytes()
    out, off = set(), 0x10
    while off + 8 <= len(d):
        magic, size = d[off:off + 4], struct.unpack('>I', d[off + 4:off + 8])[0]
        if magic == b'CMAP':
            b = off + 8
            lo, hi, method = struct.unpack('>HHH', d[b:b + 6])
            if method == 0:
                out.update(range(lo, hi + 1))
            elif method == 1:
                for i, c in enumerate(range(lo, hi + 1)):
                    if struct.unpack('>H', d[b + 12 + i * 2:b + 14 + i * 2])[0] != 0xFFFF:
                        out.add(c)
            else:
                n = struct.unpack('>H', d[b + 12:b + 14])[0]
                for i in range(n):
                    out.add(struct.unpack('>H', d[b + 14 + i * 4:b + 16 + i * 4])[0])
        if size == 0:
            break
        off += size
    return out


def base_letter(ch):
    import unicodedata
    if ch in 'œŒ':
        return ch.replace('œ', 'o').replace('Œ', 'O')
    d = unicodedata.normalize('NFD', ch)[0]
    return d if d != ch else None


def main():
    files = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'NSMBW-Files/files'
    src = TEXT.read_text(encoding='utf-8')
    rows = re.findall(r'\{\s*"((?:[^"\\]|\\.)*)",\s*"((?:[^"\\]|\\.)*)",\s*"((?:[^"\\]|\\.)*)",\s*"((?:[^"\\]|\\.)*)",\s*"((?:[^"\\]|\\.)*)"\}', src)
    blank = False
    for col, (lang, prefix) in enumerate(LANGS.items(), start=1):
        font_dir = next((files / r / f'{prefix}{r}' / 'Font' for r in ('EU', 'US')
                         if (files / r / f'{prefix}{r}' / 'Font').exists()), None)
        if font_dir is None:
            print(f'{lang}: no {prefix} font folder on this disc, skipped')
            continue
        message = codepoints(font_dir / 'mj2d00_MessageFont_32_I4.brfnt')
        mario = codepoints(font_dir / 'mj2d01_marioFont_64_IA4.brfnt')
        for row in rows:
            en, text = row[0], row[col]
            have = mario if en in MARIO else message
            missing = sorted({ch for ch in text if ord(ch) not in have})
            if not missing:
                continue
            shown = []
            for ch in missing:
                b = base_letter(ch)
                if b and ord(b) in have:
                    shown.append(f'{ch}->{b}')
                else:
                    shown.append(f'{ch}->BLANK')
                    blank = True
            font = 'Mario' if en in MARIO else 'message'
            print(f'{lang} ({font} font) "{text}": {" ".join(shown)}')
    return 1 if blank else 0


if __name__ == '__main__':
    sys.exit(main())

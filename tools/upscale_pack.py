"""Make the sharp texture pack on the player's own PC, from their own disc (nothing of the game's is shipped).

  python upscale_pack.py list  <game folder> <work folder>   pull out the textures, sort them, write a contact sheet
  python upscale_pack.py run   <game folder> <work folder> <realesrgan folder> [--all]   upscale 4x into the game's
        textures\\replace\\upscaled (HUD, menus and text by default; --all for every texture)

Which textures count as HUD / menus / text: the menu bundles (menu*.bin) and, in any bundle, names that start like
the game's own 2D art (ui_, hud, menu, logo, loading, font, text, icon, target, reticule, ESRB). The pack names come
from texture_extract.py (the SDK's texture pack hash), so the game finds the files by itself.
"""
import os
import re
import subprocess
import sys

import texture_extract as tx
from PIL import Image

HUD_NAME = re.compile(r'(?i)^(ui_|hud|menu|logo|loading|font|text|icon|target|reticul|esrb)')


def is_hud(name, bundle):
    return os.path.basename(bundle).lower().startswith('menu') or bool(HUD_NAME.match(name))


def collect(game, out, everything=False):
    bundles = sorted(os.path.join(game, f) for f in os.listdir(game) if f.lower().endswith('.bin'))
    os.makedirs(out, exist_ok=True)
    seen, picked = set(), []
    for b in bundles:
        for name, w, h, lv, fmt, levels in tx.textures(b):
            if fmt not in tx.FORMATS or w & (w - 1) or h & (h - 1) or name.startswith('__'):
                continue
            xfmt, kind = tx.FORMATS[fmt]
            hsh = tx.sdk_hash(b''.join(levels), xfmt | w << 8 | h << 24 | lv << 40)
            if hsh in seen:
                continue
            seen.add(hsh)
            if not everything and not is_hud(name, b):
                continue
            file = f'{w}x{h}_{hsh:016x}.png'
            path = os.path.join(out, file)
            if not os.path.exists(path):
                Image.fromarray(tx.decode(levels[0], w, h, kind), 'RGBA').save(path)
            picked.append((file, name, os.path.basename(b), w, h))
    with open(os.path.join(out, 'list.tsv'), 'w', encoding='utf-8') as f:
        f.writelines(f'{a}\t{n}\t{b}\t{w}x{h}\n' for a, n, b, w, h in picked)
    return picked


def contact_sheet(folder, picked, file, cell=96, cols=16):
    rows = (len(picked) + cols - 1) // cols
    sheet = Image.new('RGBA', (cols * cell, rows * cell), (40, 40, 48, 255))
    for i, (png, *_rest) in enumerate(picked):
        im = Image.open(os.path.join(folder, png)).convert('RGBA')
        im.thumbnail((cell - 4, cell - 4))
        x, y = (i % cols) * cell + (cell - im.width) // 2, (i // cols) * cell + (cell - im.height) // 2
        sheet.alpha_composite(im, (x, y))
    sheet.convert('RGB').save(file, quality=88)


def run(game, work, esrgan, everything):
    src = os.path.join(work, 'all' if everything else 'hud')
    picked = collect(game, src, everything)
    dst = os.path.join(os.path.dirname(os.path.abspath(sys.argv[0])), '..', 'textures', 'replace', 'upscaled')
    dst = os.environ.get('CS_PACK_OUT', dst)
    os.makedirs(dst, exist_ok=True)
    exe = os.path.join(esrgan, 'realesrgan-ncnn-vulkan.exe')
    model = 'realesrgan-x4plus-anime' if not everything else 'realesrgan-x4plus'
    # -t 128: the default tiles cut large pictures off (job 071); 4x, PNG out, same names
    r = subprocess.run([exe, '-i', src, '-o', dst, '-n', model, '-s', '4', '-t', '128', '-f', 'png'])
    print(f'{len(picked)} textures upscaled into {dst} (exit {r.returncode})')
    return r.returncode


def main():
    mode, game, work = sys.argv[1], sys.argv[2], sys.argv[3]
    if mode == 'list':
        picked = collect(game, os.path.join(work, 'hud'))
        contact_sheet(os.path.join(work, 'hud'), picked, os.path.join(work, 'hud_sheet.jpg'))
        print(f'{len(picked)} HUD / menu / text textures; sheet: {os.path.join(work, "hud_sheet.jpg")}')
    elif mode == 'run':
        sys.exit(run(game, work, sys.argv[4], '--all' in sys.argv))


if __name__ == '__main__':
    main()

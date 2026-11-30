# tools/button_prompt_data.py <glyphs folder> <out .h>: src/common/button_prompt_data.h from glyphs\ (Kenney, CC0).
# Makes button_prompt_data.h: Kenney's Input Prompts (CC0) as the game's own button textures (DXT1 / DXT5, every mip
# level the game's file has), for src/common/button_prompts.cpp to put in place of the Xbox ones as the files are read.
import sys, numpy as np
from PIL import Image
G = sys.argv[1]; out = sys.argv[2]

def to565(c):
    r, g, b = [int(round(x)) for x in c]
    return ((r * 31 + 127) // 255) << 11 | ((g * 63 + 127) // 255) << 5 | ((b * 31 + 127) // 255)
def from565(v):
    r = (v >> 11) & 31; g = (v >> 5) & 63; b = v & 31
    return np.array([(r * 255 + 15) // 31, (g * 255 + 31) // 63, (b * 255 + 15) // 31], float)

def color_block(px, a, dxt1):
    # px 16x3 float (straight colours), a 16 alpha; endpoints along the colours' main axis
    vis = a > 0.5 if dxt1 else a > 8
    pts = px[vis] if vis.any() else px
    mean = pts.mean(0)
    cov = np.cov((pts - mean).T) if len(pts) > 1 else np.eye(3)
    try:
        w, v = np.linalg.eigh(cov); axis = v[:, -1]
    except Exception:
        axis = np.array([1.0, 1.0, 1.0])
    proj = (pts - mean) @ axis
    c0 = np.clip(mean + axis * proj.max(), 0, 255); c1 = np.clip(mean + axis * proj.min(), 0, 255)
    e0, e1 = to565(c0), to565(c1)
    trans = dxt1 and (a < 128).any()
    if trans:
        if e0 > e1: e0, e1 = e1, e0          # e0 <= e1: three colours and transparent
        p0, p1 = from565(e0), from565(e1)
        pal = [p0, p1, (p0 + p1) / 2, None]
    else:
        if e0 < e1: e0, e1 = e1, e0
        if e0 == e1:
            if e0 > 0: e1 = e0 - 1
            else: e0 = 1
        p0, p1 = from565(e0), from565(e1)
        pal = [p0, p1, (2 * p0 + p1) / 3, (p0 + 2 * p1) / 3]
    idx = 0
    for i in range(16):
        if trans and a[i] < 128: k = 3
        else:
            k = min((j for j in range(4) if pal[j] is not None), key=lambda j: ((px[i] - pal[j]) ** 2).sum())
        idx |= k << (2 * i)
    return int(e0).to_bytes(2, 'little') + int(e1).to_bytes(2, 'little') + idx.to_bytes(4, 'little')

def alpha_block(a):
    a0, a1 = int(a.max()), int(a.min())
    if a0 == a1:
        return bytes([a0, a1]) + bytes(6)
    pal = [a0, a1] + [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)]
    bits = 0
    for i in range(16):
        k = min(range(8), key=lambda j: abs(pal[j] - a[i]))
        bits |= k << (3 * i)
    return bytes([a0, a1]) + bits.to_bytes(6, 'little')

def encode(img, dxt1):
    arr = np.asarray(img.convert('RGBA'), float)
    h, w = arr.shape[:2]
    bw, bh = max(1, (w + 3) // 4), max(1, (h + 3) // 4)
    o = b''
    for by in range(bh):
        for bx in range(bw):
            blk = np.zeros((4, 4, 4))
            for y in range(4):
                for x in range(4):
                    blk[y, x] = arr[min(by * 4 + y, h - 1), min(bx * 4 + x, w - 1)]
            blk = blk.reshape(16, 4)
            if dxt1: o += color_block(blk[:, :3], blk[:, 3], True)
            else: o += alpha_block(blk[:, 3]) + color_block(blk[:, :3], blk[:, 3], False)
    return o

def resize(img, size):
    # premultiplied, so clear pixels' colour does not bleed into the edges
    a = np.asarray(img.convert('RGBA'), float); a[..., :3] *= a[..., 3:4] / 255
    p = Image.fromarray(a.astype(np.uint8), 'RGBA')
    r = np.asarray(p.resize(size, Image.LANCZOS), float)
    al = r[..., 3:4]
    r[..., :3] = np.where(al > 0, np.clip(r[..., :3] * 255 / np.maximum(al, 1), 0, 255), 0)
    return Image.fromarray(r.astype(np.uint8), 'RGBA')

def levels(src, size, nlev, dxt1):
    # the picture fitted inside size x size (its shape kept), centred, then halved for each level
    im = Image.open(src).convert('RGBA'); w, h = im.size; k = min(size / w, size / h)
    fit = resize(im, (max(1, round(w * k)), max(1, round(h * k))))
    canvas = Image.new('RGBA', (size, size), (0, 0, 0, 0)); canvas.paste(fit, ((size - fit.width) // 2, (size - fit.height) // 2))
    out = []; cur = canvas
    for l in range(nlev):
        s = max(1, size >> l)
        out.append(encode(cur if l == 0 else resize(canvas, (s, s)), dxt1))
    return out

# the game's eight (job 251): name, size, levels, DXT1, the file for each kind (None: the game's own)
BUTTONS = [('a', 32, 6, False, 'a'), ('b', 32, 6, False, 'b'), ('x', 32, 6, False, 'x'), ('y', 32, 6, False, 'y'),
           ('xbutton', 32, 6, True, 'x'), ('white', 16, 5, False, 'lb'), ('black', 16, 5, False, 'rb'),
           ('dpad', 32, 6, False, 'dpad_all')]
KINDS = [(1, 'playstation'), (2, 'switch'), (3, 'xbox')]
lines = ['// Made by tools/button_prompt_data.py from glyphs\\ (Kenney\'s Input Prompts, CC0): the game\'s eight button',
         '// textures redrawn as each kind of controller, in the game\'s own formats and mip levels. Generated: not edited by hand.',
         '#pragma once', '#include <cstdint>', '', 'namespace cs::prompt_data {', '']
table = []
for style, kind in KINDS:
    for name, size, nlev, dxt1, f in BUTTONS:
        if style == 3 and name not in ('white', 'black'):
            table.append((style, name, None)); continue
        lv = levels(f'{G}/{kind}/{f}.png', size, nlev, dxt1)
        data = b''.join(lv)
        ident = f'k_{kind}_{name}'
        lines.append(f'constexpr uint8_t {ident}[{len(data)}] = {{')
        for i in range(0, len(data), 24):
            lines.append('    ' + ', '.join(f'0x{b:02X}' for b in data[i:i + 24]) + ',')
        lines.append('};')
        table.append((style, name, ident))
lines.append('')
lines.append('struct Entry { int style; const char* name; const uint8_t* data; uint32_t size; };')
lines.append('constexpr Entry kEntries[] = {')
for style, name, ident in table:
    lines.append(f'    {{{style}, "{name}", {ident if ident else "nullptr"}, {f"sizeof({ident})" if ident else 0}}},')
lines.append('};')
lines.append('')
lines.append('}  // namespace cs::prompt_data')
open(out, 'w').write('\n'.join(lines) + '\n')
print('ok', len(table))

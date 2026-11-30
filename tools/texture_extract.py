"""Pull every texture out of Crimson Skies' level bundles (*.bin) as PNG, named as the SDK's texture pack names them.

Bundle: a 16-byte header (8 in menu.bin), then entries: u32 type, u32 name length (with its 0), the name, u32 size, the data. A texture
(type 2): u16 width, u16 height, u8 levels, two flag bytes, u8 format, 3 bytes, then per level u32 size and the bytes
exactly as the game hands them to the GPU (job 147: 127 hashes matched the runtime dump). The pack name is
<w>x<h>_<hash> with the SDK's Hash over all levels, seeded with the Xbox format, size and levels.
Format byte -> Xbox D3DFORMAT: 1 DXT1 (0x0C), 3 DXT3 (0x0E), 5 DXT5 (0x0F), 14 R5G6B5 (0x05), 15 X8R8G8B8 (0x07),
16 A8R8G8B8 (0x06), 20 A8B8G8R8 (0x3A); the rest (render surfaces, lightmaps, 6) are skipped.
Usage: python texture_extract.py <out folder> <bundle.bin> ...   (writes PNGs, skips ones already there; a list.tsv)
"""
import os
import struct
import sys

import numpy as np
from PIL import Image

M = (1 << 64) - 1
K0, K1 = 0x9E3779B97F4A7C15, 0xE7037ED1A0B428DB


def _mix(a, b):
    r = a * b
    return (r & M) ^ (r >> 64)


def sdk_hash(b, h):
    seed = (h ^ K0) & M
    n = len(b)
    i = 0
    mv = memoryview(b)
    while i + 16 <= n:
        x, y = struct.unpack_from('<QQ', mv, i)
        seed = _mix(x ^ K1, y ^ seed)
        i += 16
    r = n - i
    if r:
        if r >= 8:
            x = struct.unpack_from('<Q', mv, i)[0]
            y = struct.unpack_from('<Q', mv, n - 8)[0]
        else:
            x, y = int.from_bytes(b[i:n], 'little'), 0
        seed = _mix(x ^ K1, y ^ seed ^ r)
    return _mix(seed ^ K0, (n ^ K1) & M)


FORMATS = {1: (0x0C, 'dxt1'), 3: (0x0E, 'dxt3'), 5: (0x0F, 'dxt5'), 14: (0x05, '565'), 15: (0x07, 'x888'),
           16: (0x06, 'a888'), 20: (0x3A, 'abgr')}


def textures(path):
    d = open(path, 'rb').read()
    o = 16
    # the header is 16 bytes in a level, 8 in menu.bin: start at the first offset that holds a plausible entry
    for start in (8, 16, 12, 4, 20, 24):
        t, nl = struct.unpack_from('<II', d, start)
        if t < 64 and 2 <= nl < 300 and d[start + 8 + nl - 1] == 0 and d[start + 8:start + 8 + nl - 1].isascii():
            o = start
            break
    while o + 8 <= len(d):
        t, nl = struct.unpack_from('<II', d, o)
        if nl == 0 or nl > 300:
            break
        name = d[o + 8:o + 8 + nl - 1].decode('latin1')
        sz = struct.unpack_from('<I', d, o + 8 + nl)[0]
        p = o + 12 + nl
        if t == 2 and sz >= 11:
            w, h, lv = struct.unpack_from('<HHB', d, p)
            fmt = d[p + 7]
            q, levels = p + 11, []
            for _ in range(lv):
                if q + 4 > p + sz:
                    break
                ls = struct.unpack_from('<I', d, q)[0]
                levels.append(d[q + 4:q + 4 + ls])
                q += 4 + ls
            if q == p + sz and len(levels) == lv:
                yield name, w, h, lv, fmt, levels
        o = p + sz


def unswizzle_index(w, h):
    # Xbox swizzle: x and y bits interleaved (x first) up to the smaller side, then the larger side's bits
    xs, ys = np.arange(w), np.arange(h)
    def spread(v, bits_mine, bits_other, first):
        out = np.zeros_like(v)
        pos = 0
        bm = bo = 0
        while bm < bits_mine or bo < bits_other:
            for who in ((0, 1) if first else (1, 0)):
                if who == 0 and bm < bits_mine:
                    out |= ((v >> bm) & 1) << pos
                    bm += 1
                    pos += 1
                elif who == 1 and bo < bits_other:
                    bo += 1
                    pos += 1
        return out
    bw, bh = int(np.log2(w)), int(np.log2(h))
    sx = spread(xs, bw, bh, True)
    sy = spread(ys, bh, bw, False)
    return sy[:, None] | sx[None, :]


def decode_dxt(data, w, h, kind):
    bw, bh = max(1, (w + 3) // 4), max(1, (h + 3) // 4)
    bs = 8 if kind == 'dxt1' else 16
    blk = np.frombuffer(data[:bw * bh * bs], np.uint8).reshape(bh * bw, bs)
    cb = blk[:, -8:]
    c0 = cb[:, 0].astype(np.uint32) | cb[:, 1].astype(np.uint32) << 8
    c1 = cb[:, 2].astype(np.uint32) | cb[:, 3].astype(np.uint32) << 8
    def rgb(c):
        return np.stack([((c >> 11) & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31], -1)
    p0, p1 = rgb(c0).astype(np.int32), rgb(c1).astype(np.int32)
    four = (c0 > c1) | (kind != 'dxt1')
    p2 = np.where(four[:, None], (2 * p0 + p1) // 3, (p0 + p1) // 2)
    p3 = np.where(four[:, None], (p0 + 2 * p1) // 3, 0)
    pal = np.stack([p0, p1, p2, p3], 1)  # n,4,3
    alpha_pal = np.full((len(blk), 4), 255, np.int32)
    if kind == 'dxt1':
        alpha_pal[:, 3] = np.where(four, 255, 0)
    bits = cb[:, 4].astype(np.uint32) | cb[:, 5].astype(np.uint32) << 8 | cb[:, 6].astype(np.uint32) << 16 | \
        cb[:, 7].astype(np.uint32) << 24
    idx = (bits[:, None] >> (2 * np.arange(16))) & 3  # n,16
    rgbpx = np.take_along_axis(pal, idx[:, :, None].repeat(3, 2), 1)
    if kind == 'dxt1':
        a = np.take_along_axis(alpha_pal, idx, 1)
    elif kind == 'dxt3':
        ab = blk[:, :8]
        nib = np.stack([ab & 15, ab >> 4], -1).reshape(len(blk), 16).astype(np.int32)
        a = nib * 17
    else:
        a0, a1 = blk[:, 0].astype(np.int32), blk[:, 1].astype(np.int32)
        ap = np.zeros((len(blk), 8), np.int32)
        ap[:, 0], ap[:, 1] = a0, a1
        big = a0 > a1
        for i in range(1, 7):
            ap[:, i + 1] = np.where(big, ((7 - i) * a0 + i * a1) // 7, 0)
        for i in range(1, 5):
            ap[:, i + 1] = np.where(big, ap[:, i + 1], ((5 - i) * a0 + i * a1) // 5)
        ap[:, 6] = np.where(big, ap[:, 6], 0)
        ap[:, 7] = np.where(big, ap[:, 7], 255)
        ab = blk[:, 2:8].astype(np.uint64)
        abits = np.zeros(len(blk), np.uint64)
        for i in range(6):
            abits |= ab[:, i] << np.uint64(8 * i)
        ai = ((abits[:, None] >> (np.uint64(3) * np.arange(16, dtype=np.uint64))) & np.uint64(7)).astype(np.int64)
        a = np.take_along_axis(ap, ai, 1)
    px = np.concatenate([rgbpx, a[:, :, None]], -1).astype(np.uint8)  # n,16,4
    img = px.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)
    return img[:h, :w]


def decode(level, w, h, kind):
    if kind.startswith('dxt'):
        return decode_dxt(level, w, h, kind)
    bpp = 2 if kind == '565' else 4
    raw = np.frombuffer(level[:w * h * bpp], np.uint8)
    idx = unswizzle_index(w, h).ravel()
    if bpp == 2:
        v = raw.view('<u2')[idx].reshape(h, w).astype(np.uint32)
        r, g, b = (v >> 11) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31
        return np.stack([r, g, b, np.full_like(r, 255)], -1).astype(np.uint8)
    p = raw.reshape(-1, 4)[idx].reshape(h, w, 4)  # bytes B G R A (ARGB little endian)
    if kind == 'abgr':
        out = p.copy()
    else:
        out = p[:, :, [2, 1, 0, 3]].copy()
    if kind == 'x888':
        out[:, :, 3] = 255
    return out


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    seen, rows, skipped, written = set(), [], 0, 0
    for bundle in sys.argv[2:]:
        for name, w, h, lv, fmt, levels in textures(bundle):
            if fmt not in FORMATS or w & (w - 1) or h & (h - 1):
                skipped += 1
                continue
            xfmt, kind = FORMATS[fmt]
            hsh = sdk_hash(b''.join(levels), xfmt | w << 8 | h << 24 | lv << 40)
            if hsh in seen:
                continue
            seen.add(hsh)
            file = f'{w}x{h}_{hsh:016x}.png'
            rows.append(f'{file}\t{name}\t{os.path.basename(bundle)}\t{kind}')
            path = os.path.join(out, file)
            if not os.path.exists(path):
                Image.fromarray(decode(levels[0], w, h, kind), 'RGBA').save(path)
                written += 1
    with open(os.path.join(out, 'list.tsv'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(rows) + '\n')
    print(f'{len(seen)} textures ({written} new PNGs), {skipped} skipped (other formats)')


if __name__ == '__main__':
    main()

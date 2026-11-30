"""Find the US default.xbe's address for each address of the Japanese one, by the code bytes there.

For each Japanese address: up to 64 bytes from it, with every 4-byte value that points into the image (absolute
addresses) and every call/jump distance (E8/E9 rel32, 0F 8x rel32) left as wildcards, searched in the US image's
code. Unique match: the US address; none or several: listed for a look by hand (then a longer pattern is tried).
Usage: python port_addresses.py <jp default.xbe> <us default.xbe> <address|@file> ...
  a file lists addresses as hex, one per line (anything after the first word is kept as a note)
"""
import re
import struct
import sys


class Xbe:
    def __init__(self, path):
        self.data = open(path, 'rb').read()
        d = self.data
        self.base = struct.unpack_from('<I', d, 0x104)[0]
        n = struct.unpack_from('<I', d, 0x11C)[0]
        sh = struct.unpack_from('<I', d, 0x120)[0] - self.base
        self.sections = []
        for i in range(n):
            flags, va, vsize, raw, rsize = struct.unpack_from('<IIIII', d, sh + i * 56)
            self.sections.append((va, vsize, raw, rsize, flags))
        self.lo = self.base
        self.hi = max(va + vs for va, vs, *_ in self.sections)
        # a flat picture of the image in memory
        self.mem = bytearray(self.hi - self.lo)
        for va, vsize, raw, rsize, flags in self.sections:
            self.mem[va - self.lo:va - self.lo + rsize] = d[raw:raw + rsize]

    def bytes_at(self, va, n):
        o = va - self.lo
        return bytes(self.mem[o:o + n])


def pattern(img, va, n):
    b = img.bytes_at(va, n)
    wild = [False] * len(b)
    i = 0
    while i < len(b):
        if b[i] in (0xE8, 0xE9):  # at the end, the cut-off distance too
            for k in range(1, 5):
                if i + k < len(b): wild[i + k] = True
            i += 5
            continue
        if b[i] == 0x0F and i + 1 < len(b) and 0x80 <= b[i + 1] <= 0x8F:
            for k in range(2, 6):
                if i + k < len(b): wild[i + k] = True
            i += 6
            continue
        i += 1
    for i in range(len(b) - 3):
        v = struct.unpack_from('<I', b, i)[0]
        if img.lo <= v < img.hi:
            for k in range(4): wild[i + k] = True
    rx = b''.join(b'.' if w else re.escape(bytes([c])) for c, w in zip(b, wild))
    return re.compile(b'(?=' + rx + b')', re.S), sum(not w for w in wild)  # overlapping: thunks repeat


def find(jp, us, va):
    hits = []
    if not jp.lo <= va < jp.hi:
        return None, 'outside the image'
    for n in (32, 64, 128, 256):
        rx, fixed = pattern(jp, va, n)
        if fixed < 12:
            continue
        hits = [m.start() + us.lo for m in rx.finditer(us.mem)]
        if len(hits) == 1:
            return hits[0], f'{n} bytes'
        if not hits:
            return None, f'no match ({n} bytes)'
    return None, f'{len(hits)} matches' if hits else 'pattern too plain'


def main():
    jp, us = Xbe(sys.argv[1]), Xbe(sys.argv[2])
    items = []
    for a in sys.argv[3:]:
        if a.startswith('@'):
            for line in open(a[1:], encoding='utf-8-sig'):
                w = line.split(None, 1)
                if w: items.append((int(w[0], 16), w[1].strip() if len(w) > 1 else ''))
        else:
            items.append((int(a, 16), ''))
    ok = 0
    for va, note in items:
        got, how = find(jp, us, va)
        ok += got is not None
        print(f'{va:08X} -> {got:08X}  ({how})  {note}' if got is not None else f'{va:08X} -> ?         ({how})  {note}')
    print(f'# {ok} of {len(items)} found')


if __name__ == '__main__':
    main()

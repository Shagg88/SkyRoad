"""Name DirectSound stream methods from the stream object's vtables (DSound_StreamVtable, DSound_StreamVtable2).
In each reference game whose config names both the vtable and the methods, read which slot holds which method
(a slot may point at the method or at a jmp to it). Then read the same slots in our game. Slots whose names we
already know must agree before anything is proposed; the result is written as a merged config only then.
Reads only. Usage: python vtable_names.py --target XBE CONFIG --ref NAME XBE CONFIG [--ref ...] --out DIR"""
import argparse, collections, os, re, struct

VTABLES = ('DSound_StreamVtable', 'DSound_StreamVtable2')
SLOTS = 40


class Img:
    def __init__(self, xbe, cfg):
        self.b = open(xbe, 'rb').read()
        base = struct.unpack_from('<I', self.b, 0x104)[0]
        ns, sa = struct.unpack_from('<II', self.b, 0x11C)
        self.secs = []
        for i in range(ns):
            fl, va, vs, ra, rs, na = struct.unpack_from('<6I', self.b, sa - base + 56 * i)
            self.secs.append((va, rs, ra))
        self.text = open(cfg, encoding='utf-8').read()
        self.sym = {n: int(a, 0) for n, a in re.findall(r'^\s*([A-Za-z_][\w@?$]*)\s*=\s*(0x[0-9A-Fa-f]+|0)\b', self.text, re.M)}

    def off(self, va):
        for s, n, r in self.secs:
            if s <= va < s + n:
                return r + va - s
        return None

    def u32(self, va):
        o = self.off(va)
        return struct.unpack_from('<I', self.b, o)[0] if o is not None and o + 4 <= len(self.b) else None

    def target(self, va):
        """follow one jmp rel32 (E9) thunk"""
        o = self.off(va)
        if o is not None and self.b[o] == 0xE9:
            return (va + 5 + struct.unpack_from('<i', self.b, o + 1)[0]) & 0xFFFFFFFF
        return va


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--target', nargs=2, required=True)
    ap.add_argument('--ref', nargs=3, action='append', default=[])
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    t = Img(*a.target)
    rep = []
    votes = collections.defaultdict(collections.Counter)   # (vtable, slot) -> name counts
    for rn, xbe, cfg in a.ref:
        r = Img(xbe, cfg)
        byaddr = {v: n for n, v in r.sym.items() if v and n.startswith(('CDirectSoundStream_', 'IDirectSoundStream_'))}
        for vt in VTABLES:
            base = r.sym.get(vt, 0)
            if not base:
                continue
            got = 0
            for i in range(SLOTS):
                v = r.u32(base + 4 * i)
                if v is None:
                    break
                n = byaddr.get(v) or byaddr.get(r.target(v))
                if n:
                    votes[(vt, i)][n] += 1
                    got += 1
            rep.append(f'reference {rn}: {vt} at {base:#x}, {got} named slots')
    slotname = {k: c.most_common(1)[0][0] for k, c in votes.items()}
    agree = disagree = 0
    proposals = {}
    for (vt, i), name in sorted(slotname.items()):
        base = t.sym.get(vt, 0)
        if not base:
            continue
        v = t.u32(base + 4 * i)
        if v is None:
            continue
        cands = {v, t.target(v)}
        known = t.sym.get(name, 0)
        if known:
            if known in cands:
                agree += 1
            else:
                disagree += 1
                rep.append(f'  DISAGREE {vt}[{i}] {name}: ours {known:#x}, slot {v:#x}')
        else:
            proposals[name] = t.target(v)
            rep.append(f'  PROPOSE {name} = {t.target(v):#x}   ({vt}[{i}] = {v:#x})')
    rep.insert(0, f'slots named by the references: {len(slotname)}; on our game {agree} agree with names we have, {disagree} disagree, {len(proposals)} proposed')
    ok = agree >= 3 and disagree == 0
    rep.append('result: ' + ('APPLIED to merged.toml (known slots all agree)' if ok else 'NOT applied (too few known slots agree, or a disagreement)'))
    lines = []
    for line in t.text.splitlines():
        m = re.match(r'([A-Za-z_][\w@?$]*)(\s*=\s*)0\s*$', line)
        if ok and m and m.group(1) in proposals:
            line = f'{m.group(1)}{m.group(2)}0x{proposals[m.group(1)]:X}  # stream vtable slot (vtable_names.py)'
        lines.append(line)
    open(os.path.join(a.out, 'merged.toml'), 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    open(os.path.join(a.out, 'vtable-report.txt'), 'w').write('\n'.join(rep) + '\n')
    print('\n'.join(rep))


if __name__ == '__main__':
    main()

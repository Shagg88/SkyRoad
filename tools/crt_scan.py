"""Find the C maths functions (sin, cos, tan, atan, log, log10, sqrt) by the x87 instructions they use and how
often the game calls them. Reads only. Usage: python crt_scan.py <xbe> <x86_func_mapping.cpp> <config.toml> <out.txt>"""
import bisect, collections, re, struct, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

KEY = {'fsin', 'fcos', 'fsincos', 'fsqrt', 'fptan', 'fpatan', 'fyl2x', 'fyl2xp1', 'f2xm1', 'fscale', 'fldlg2', 'fldln2', 'fldl2e', 'fprem', 'fprem1'}
WANT = {  # crt name: instructions that must be there, instructions that must not
    'crt_sin': ({'fsin'}, {'fcos', 'fsincos'}), 'crt_cos': ({'fcos'}, {'fsin', 'fsincos'}),
    'crt_tan': ({'fptan'}, set()), 'crt_atan': ({'fpatan'}, set()),
    'crt_log': ({'fyl2x', 'fldln2'}, {'fldlg2'}), 'crt_log10': ({'fyl2x', 'fldlg2'}, set()),
    'crt_sqrt': ({'fsqrt'}, {'fsin', 'fcos', 'fpatan', 'fptan', 'fyl2x'}),
}


def main():
    xbe, mp, cfg, out = sys.argv[1:5]
    b = open(xbe, 'rb').read()
    base = struct.unpack_from('<I', b, 0x104)[0]
    ns, sa = struct.unpack_from('<II', b, 0x11C)
    secs = []
    for i in range(ns):
        fl, va, vs, ra, rs, na = struct.unpack_from('<6I', b, sa - base + 56 * i)
        secs.append((b[na - base:b.index(b'\0', na - base)].decode(), va, rs, ra))
    funcs = sorted({int(x, 16) for x in re.findall(r'\{0x([0-9A-Fa-f]+)u,\s*sub_', open(mp).read())})
    known = dict(re.findall(r'^(crt_\w+|_CI\w+)\s*=\s*(0x[0-9A-Fa-f]+)', open(cfg).read(), re.M))
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    feats, size, calls = {}, {}, collections.Counter()
    for k, a in enumerate(funcs):
        sec = next((s for s in secs if s[1] <= a < s[1] + s[2]), None)
        if not sec:
            continue
        end = min(funcs[k + 1] if k + 1 < len(funcs) else a + 0x400, sec[1] + sec[2], a + 0x400)
        code = b[sec[3] + a - sec[1]: sec[3] + end - sec[1]]
        f, n = set(), 0
        for ins in md.disasm(code, a):
            n += 1
            if ins.mnemonic in KEY:
                f.add(ins.mnemonic)
            if ins.mnemonic in ('call', 'jmp') and re.fullmatch(r'0x[0-9a-f]+', ins.op_str):
                calls[int(ins.op_str, 16)] += 1
        if f:
            feats[a], size[a] = f, n
    kv = [int(v, 16) for v in known.values()]
    lo, hi = (min(kv) - 0x6000, max(kv) + 0x6000) if kv else (0, 0)
    rep = [f'functions with x87 maths instructions: {len(feats)}', f'already known: {known}',
           f'the C library sits near {lo:#x}-{hi:#x}; candidates there are marked LIBC, the rest are game code with the maths inlined', '']
    for name, (must, mustnot) in WANT.items():
        c = [a for a, f in feats.items() if must <= f and not (f & mustnot)]
        c.sort(key=lambda a: (not (lo <= a <= hi), -calls[a], size[a]))
        rep.append(f'{name}: {len(c)} candidates')
        for a in c[:6]:
            rep.append(f'   {a:#x} {"LIBC" if lo <= a <= hi else "    "} {size[a]:>4} instructions, called {calls[a]:>4} times, uses {",".join(sorted(feats[a]))}')
    open(out, 'w').write('\n'.join(rep) + '\n')
    print('\n'.join(rep))


if __name__ == '__main__':
    main()

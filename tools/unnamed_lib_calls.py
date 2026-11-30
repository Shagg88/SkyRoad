r"""Calls from the game's own code (.text) straight into a library the host REPLACES (D3D, DSOUND, XPP; XNET for
reference) at an address game.toml does not name. Each one runs the console's library code on host-made
objects, which is how jobs 019-024 crashed. A jmp thunk to a named function, or a call into a named function's
body, is fine and left out. Reads only. Usage: python unnamed_lib_calls.py <default.xbe> <game.toml> <out.txt>"""
import re, struct, sys

REPLACED = ('D3D', 'DSOUND', 'XPP', 'XNET')


def main():
    xbe, cfg, out = sys.argv[1:4]
    b = open(xbe, 'rb').read()
    base = struct.unpack_from('<I', b, 0x104)[0]
    ns, sa = struct.unpack_from('<II', b, 0x11C)
    secs = []
    for i in range(ns):
        fl, v, vs, r, rs, na = struct.unpack_from('<6I', b, sa - base + 56 * i)
        secs.append((b[na - base:na - base + 16].split(b'\0')[0].decode('latin1'), v, rs, r))
    named = {int(a, 16): n for n, a in re.findall(r'(?m)^\s*([A-Za-z_][\w@?$]*)\s*=\s*0x([0-9A-Fa-f]+)', open(cfg, encoding='utf-8-sig').read())}

    def sec_of(va):
        for n, v, rs, r in secs:
            if v <= va < v + rs:
                return n, v, r
        return None, 0, 0

    def u8(va):
        n, v, r = sec_of(va)
        return b[r + va - v] if n else None

    def jmp_target(va):
        """a thunk: the first jmp within its first 16 bytes (plain jmp, or mov ecx,[object] / push ebp first)"""
        n, v, r = sec_of(va)
        if not n:
            return None
        o = r + va - v
        for k in (0, 6, 4, 10):   # jmp | mov ecx,[x]; jmp | push ebp; mov ebp,esp; ... | push ebp; mov ebp,esp; mov ecx,[x]; pop ebp; jmp
            if b[o + k] == 0xE9:
                return (va + k + 5 + struct.unpack_from('<i', b, o + k + 1)[0]) & 0xFFFFFFFF
        return None

    tn, tv, trs, tr = next(s for s in secs if s[0] == '.text')
    calls = {}
    for i in range(trs - 5):
        if b[tr + i] == 0xE8:
            t = (tv + i + 5 + struct.unpack_from('<i', b, tr + i + 1)[0]) & 0xFFFFFFFF
            if sec_of(t)[0] in REPLACED:
                calls.setdefault(t, []).append(tv + i)
    rep = []
    for t in sorted(calls):
        if t in named or jmp_target(t) in named:
            continue
        rep.append(f'{t:08X}  {sec_of(t)[0]:7} called {len(calls[t])}x from ' + ' '.join(f'{c:08X}' for c in calls[t][:4]))
    rep.insert(0, f'# {len(rep)} unnamed entry points in replaced libraries that the game calls directly')
    open(out, 'w').write('\n'.join(rep) + '\n')
    print('\n'.join(rep[:60]))


if __name__ == '__main__':
    main()

"""Which library functions does the game's own code reach? Builds the direct call graph (call/jmp to a known
function start, plus pointers to function starts stored in data) from the game code in .text, then reports,
per library section, the reached functions that have a name in game.toml and those that do not (the
candidates for the names still missing). Reads only.
Usage: python reach.py <xbe> <x86_func_mapping.cpp> <game.toml> <out.txt>"""
import collections, re, struct, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

LIB = ('D3D', 'D3DX', 'XGRPH', 'DSOUND', 'XONLINE', 'XNET', 'XPP', 'DOLBY')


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
    fset = set(funcs)
    names = {}
    for n, a in re.findall(r'^\s*([A-Za-z_][\w@?$]*)\s*=\s*(0x[0-9A-Fa-f]+)', open(cfg, encoding='utf-8').read(), re.M):
        names.setdefault(int(a, 16), n)
    sec_of = lambda a: next((s for s in secs if s[1] <= a < s[1] + s[2]), None)
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    edges = collections.defaultdict(set)
    for k, a in enumerate(funcs):
        s = sec_of(a)
        if not s:
            continue
        end = min(funcs[k + 1] if k + 1 < len(funcs) else s[1] + s[2], s[1] + s[2])
        code = b[s[3] + a - s[1]: s[3] + end - s[1]]
        for ins in md.disasm(code, a):
            for v in re.findall(r'0x[0-9a-f]+', ins.op_str):
                t = int(v, 16)
                if t in fset and t != a:
                    edges[a].add(t)      # calls, jumps, and addresses of functions taken (callbacks, vtables)
    # function pointers stored in data (vtables, callback tables)
    data_refs = set()
    for n, va, rs, ra in secs:
        if n in ('.rdata', '.data', '.data1', 'XON_RD', 'BINKDATA') or n.startswith('.data'):
            blob = b[ra:ra + rs]
            for o in range(0, len(blob) - 3, 4):
                v = struct.unpack_from('<I', blob, o)[0]
                if v in fset:
                    data_refs.add(v)
    game = [a for a in funcs if (sec_of(a) or ('',))[0] == '.text']
    seen, stack = set(), list(game) + list(data_refs)
    while stack:
        a = stack.pop()
        if a in seen:
            continue
        seen.add(a)
        stack.extend(edges.get(a, ()))
    callers = collections.Counter(t for a in seen for t in edges.get(a, ()))
    rep = [f'functions {len(funcs)}, reached from game code or data pointers {len(seen)}', '']
    for secname in LIB + tuple(sorted({s[0] for s in secs if s[0].startswith('BINK')})):
        inside = [a for a in funcs if (sec_of(a) or ('',))[0] == secname]
        if not inside:
            continue
        reached = [a for a in inside if a in seen]
        named = [a for a in reached if a in names]
        unnamed = sorted((a for a in reached if a not in names), key=lambda a: -callers[a])
        rep.append(f'== {secname}: {len(inside)} functions, {len(reached)} reached, {len(named)} of those named, '
                   f'{len(unnamed)} reached without a name')
        for a in unnamed[:25]:
            rep.append(f'   {a:#010x}  called from {callers[a]:>3} places{"  (in a pointer table)" if a in data_refs else ""}')
    named_unreached = sorted(n for a, n in names.items() if a in fset and a not in seen)
    rep += ['', f'named library functions the game never reaches ({len(named_unreached)}): ' + ' '.join(named_unreached)]
    open(out, 'w').write('\n'.join(rep) + '\n')
    print('\n'.join(rep[:2] + [l for l in rep if l.startswith('==')]))


if __name__ == '__main__':
    main()

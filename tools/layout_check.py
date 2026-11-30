"""Check each XDK layout offset against Crimson Skies' own code. Every layout.toml entry names the library
function whose instruction proves it ("# D3DDevice_SetIndices 0x49B2C2 stores the new one"). We find that
function in game.toml and list the displacements and immediates its instructions use: the offset is
CONFIRMED when it appears there, CHECK when it does not (then the 5659 value may differ), NO FUNCTION when
we have no address for the function. Reads only. Usage: python layout_check.py <xbe> <layout.toml> <game.toml> <out.txt>"""
import re, struct, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone.x86 import X86_OP_MEM, X86_OP_IMM


def main():
    xbe, lay, cfg, out = sys.argv[1:5]
    b = open(xbe, 'rb').read()
    base = struct.unpack_from('<I', b, 0x104)[0]
    ns, sa = struct.unpack_from('<II', b, 0x11C)
    secs = []
    for i in range(ns):
        fl, va, vs, ra, rs, na = struct.unpack_from('<6I', b, sa - base + 56 * i)
        secs.append((va, rs, ra))
    addr = {n: int(a, 16) for n, a in re.findall(r'^\s*([A-Za-z_][\w@?$]*)\s*=\s*(0x[0-9A-Fa-f]+)', open(cfg, encoding='utf-8').read(), re.M)}
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = True

    def consts(a, size=0x600):
        s = next((s for s in secs if s[0] <= a < s[0] + s[1]), None)
        if not s:
            return set()
        code = b[s[2] + a - s[0]: s[2] + min(a + size, s[0] + s[1]) - s[0]]
        vals = set()
        for ins in md.disasm(code, a):
            for op in ins.operands:
                if op.type == X86_OP_MEM:
                    vals.add(op.mem.disp & 0xFFFFFFFF)
                elif op.type == X86_OP_IMM:
                    vals.add(op.imm & 0xFFFFFFFF)
            if ins.mnemonic == 'ret':
                break
        return vals

    rep, counts = [], {'CONFIRMED': 0, 'CHECK': 0, 'NO FUNCTION': 0}
    for line in open(lay, encoding='utf-8'):
        m = re.match(r'\s*([A-Za-z_]\w*)\s*=\s*(0x[0-9A-Fa-f]+|\d+)\s*#\s*(.*)', line)
        if not m:
            continue
        name, val, why = m.group(1), int(m.group(2), 0), m.group(3)
        fns = [w for w in re.findall(r'[A-Za-z_]\w+', why) if w in addr]
        if not fns:
            status = 'NO FUNCTION'
        else:
            found = [f for f in fns if val in consts(addr[f]) or (val * 4) in consts(addr[f])]
            status = 'CONFIRMED' if found else 'CHECK'
        counts[status] += 1
        rep.append(f'{status:<11} {name:<26} = {val:#x}   via {", ".join(fns) or "-"}   ({why[:70]})')
    rep.insert(0, ', '.join(f'{k} {v}' for k, v in counts.items()))
    open(out, 'w').write('\n'.join(rep) + '\n')
    print('\n'.join(rep))


if __name__ == '__main__':
    main()

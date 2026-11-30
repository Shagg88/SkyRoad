r"""Functions the game reaches only through a pointer (vtables, callback tables) that the recompiler did not
find: every 32-bit value in the XBE's data sections (and every push/mov of a constant in code) that points into code at a plausible function start
(right after int3/nop padding or a ret, with a usual first instruction byte) and is not in
generated\game\x86_func_mapping.cpp. Writes them as a [functions] list. Reads only.
Usage: python find_pointer_funcs.py <default.xbe> <x86_func_mapping.cpp> <out.txt>"""
import re, struct, sys


def main():
    xbe, mapping, out = sys.argv[1:4]
    b = open(xbe, 'rb').read()
    base = struct.unpack_from('<I', b, 0x104)[0]
    ns, sa = struct.unpack_from('<II', b, 0x11C)
    secs = []
    for i in range(ns):
        fl, v, vs, r, rs, na = struct.unpack_from('<6I', b, sa - base + 56 * i)
        name = b[na - base:na - base + 16].split(b'\0')[0].decode('latin1')
        secs.append((name, fl, v, rs, r))
    txt = open(mapping, encoding='utf-8').read()
    known = {int(x, 16) for x in re.findall(r'\{0x([0-9A-F]+)u, sub_', txt)}
    lo = int(re.search(r'X86CodeBase = 0x([0-9A-F]+)u', txt).group(1), 16)
    hi = int(re.search(r'X86CodeEnd = 0x([0-9A-F]+)u', txt).group(1), 16)

    def byte(va):
        for n, fl, v, rs, r in secs:
            if v <= va < v + rs:
                return b[r + va - v]
        return None

    prologue = {0x55, 0x53, 0x56, 0x57, 0x8B, 0x83, 0x81, 0x6A, 0x68, 0xB8, 0xE9, 0xA1, 0x33, 0xD9, 0x51, 0x52, 0x50,
                0xC2, 0xC3, 0x0F, 0x80, 0x8D, 0xB0, 0xF6, 0xFF, 0xE8, 0xC7, 0x64, 0x32, 0x2B, 0xDD, 0xF3, 0x66, 0x85}
    found = {}
    for n, fl, v, rs, r in secs:
        if n not in ('.rdata', '.data', '.data1', 'XON_RD', 'BINKDATA'):   # data sections only (XBE flags mark most as executable)
            continue
        for o in range(0, rs - 3, 4):
            t = struct.unpack_from('<I', b, r + o)[0]
            if not (lo <= t < hi) or t in known:
                continue
            prev, first = byte(t - 1), byte(t)
            if first is None or first not in prologue:
                continue
            # a function start follows padding or a ret (a 16-byte boundary alone is too weak: it also matches
            # constants such as 0x60000 and the middle of functions)
            # int3 padding before it; after nop or ret only on a 16-byte boundary (those bytes also occur
            # inside instructions)
            # or a member of a table of functions (vtables, factory tables), 16-byte aligned,
            # (job 031: 0x188DA0, a create function after a switch's jump table, so no padding before it)
            # whose neighbours right before and after are functions the recompiler already knows
            def known_at(k):
                return 0 <= k and k + 4 <= rs and struct.unpack_from('<I', b, r + k)[0] in known
            in_table = (t % 16 == 0 and known_at(o - 4) and known_at(o + 4)
                        and first in (0x68, 0x55, 0x53, 0x56, 0x57, 0x6A, 0x51, 0x83, 0xA1, 0xB8, 0xE9))  # a usual first instruction
            if prev == 0xCC or ((prev in (0x90, 0xC3) or byte(t - 3) == 0xC2) and t % 16 == 0) or in_table:
                found.setdefault(t, []).append(v + o)
    # code that takes a function's address as a constant: push imm32 (68), mov reg, imm32 (B8-BF), mov [..], imm32
    # (C7 ..): the same start test, int3 padding only (code bytes are noisier than tables)
    for n, fl, v, rs, r in secs:
        if n in ('.rdata', '.data', '.data1', 'XON_RD', 'BINKDATA', '$$XTIMAGE', '$$XSIMAGE'):
            continue
        for o in range(1, rs - 3):
            t = struct.unpack_from('<I', b, r + o)[0]
            if not (lo <= t < hi) or t in known or byte(t - 1) != 0xCC:
                continue
            op = b[r + o - 1]
            if op == 0x68 or 0xB8 <= op <= 0xBF or (o >= 2 and b[r + o - 2] == 0xC7) or (o >= 3 and b[r + o - 3] == 0xC7):
                if byte(t) in prologue:
                    found.setdefault(t, []).append(v + o - 1)
    rep = [f'# {len(found)} code addresses held in data that the recompiler did not make functions of',
           '# (address: where it is referenced)']
    for t in sorted(found):
        rep.append(f'0x{t:08X},  # ' + ' '.join(f'{x:08X}' for x in found[t][:4]))
    open(out, 'w').write('\n'.join(rep) + '\n')
    print(rep[0])
    print('\n'.join(rep[2:42]))


if __name__ == '__main__':
    main()

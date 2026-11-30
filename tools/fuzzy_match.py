"""Find the XDK library functions xbe_symbols missed, by comparing their code with the same functions in
games where they are known (the Athelas ports). Reads only; writes a report and a merged config.

  python fuzzy_match.py --target XBE CONFIG MAP --ref NAME XBE CONFIG MAP [--ref ...] --out DIR

XBE = default.xbe, CONFIG = the game.toml xbe_symbols wrote, MAP = generated x86_func_mapping.cpp.
Each function is compared as a list of instructions with addresses masked (mnemonic + operand shape,
small constants kept). A miss is filled only when the best candidate is clearly ahead: score >= ACCEPT
and at least MARGIN above the runner-up. The same method is first scored on the functions xbe_symbols
did find (calibration), so the report says how far to trust it."""
import argparse, difflib, os, re, struct, sys
from concurrent.futures import ProcessPoolExecutor
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

ACCEPT, MARGIN, MAXLEN = 0.80, 0.06, 6000
LONE, LONE_GAP = 0.55, 0.45   # a lone candidate: good enough when nothing else comes close

def accepted(sc, runner):
    return (sc >= ACCEPT and sc - runner >= MARGIN) or (sc >= LONE and runner < LONE_GAP)

md = Cs(CS_ARCH_X86, CS_MODE_32)


class Image:
    def __init__(self, xbe, config, mapping):
        self.b = open(xbe, 'rb').read()
        b = self.b
        self.base = struct.unpack_from('<I', b, 0x104)[0]
        ns, sa = struct.unpack_from('<II', b, 0x11C)
        self.secs = []
        for i in range(ns):
            fl, va, vs, ra, rs, na = struct.unpack_from('<6I', b, sa - self.base + 56 * i)
            o = na - self.base
            self.secs.append((b[o:b.index(b'\0', o)].decode(), va, rs, ra))
        txt = open(mapping, encoding='utf-8', errors='replace').read()
        self.funcs = sorted({int(m, 16) for m in re.findall(r'\{0x([0-9A-Fa-f]+)u,\s*sub_', txt)})
        self.funcset = set(self.funcs)
        self.syms = {}
        self.config_text = open(config, encoding='utf-8').read()
        sect = None
        for line in self.config_text.splitlines():
            s = line.strip()
            if s.startswith('['):
                sect = s
            elif sect in ('[symbols]', '[data]'):
                m = re.match(r'([A-Za-z_][\w@?$]*)\s*=\s*(0x[0-9A-Fa-f]+|0)\b', s)
                if m:
                    self.syms[m.group(1)] = (sect, int(m.group(2), 0))
        self._tok = {}

    def section_of(self, a):
        for n, va, rs, ra in self.secs:
            if va <= a < va + rs:
                return n, va, rs, ra
        return None

    def end_of(self, a):
        import bisect
        i = bisect.bisect_right(self.funcs, a)
        e = self.funcs[i] if i < len(self.funcs) else a + MAXLEN
        s = self.section_of(a)
        if s:
            e = min(e, s[1] + s[2])
        return min(e, a + MAXLEN)

    def tokens(self, a, deep=True):
        key = (a, deep)
        if key in self._tok:
            return self._tok[key]
        s = self.section_of(a)
        out = []
        if s:
            n, va, rs, ra = s
            code = self.b[ra + a - va: ra + self.end_of(a) - va]
            for ins in md.disasm(code, a):
                ops = ins.op_str
                if deep and ins.mnemonic in ('call', 'jmp') and re.fullmatch(r'0x[0-9a-f]+', ops):
                    t = int(ops, 16)
                    if t in self.funcset and not (a <= t < a + len(code)):
                        # a call is known by what it calls: a short fingerprint of the callee
                        import hashlib
                        h = hashlib.sha1('|'.join(self.tokens(t, False)[:48]).encode()).hexdigest()[:8]
                        out.append(f'{ins.mnemonic} F{h}')
                        continue
                ops = re.sub(r'0x[0-9a-f]{5,}', 'A', ops)          # addresses
                out.append(ins.mnemonic + ' ' + ops)
        self._tok[key] = out
        return out


def best_matches(ref_tokens, cands, timg, taken):
    scored = []
    n = len(ref_tokens)
    for a in cands:
        if a in taken:
            continue
        t = timg.tokens(a)
        if not t or not (0.5 * n <= len(t) <= 2.0 * n + 4):
            continue
        sm = difflib.SequenceMatcher(None, ref_tokens, t, autojunk=False)
        if sm.real_quick_ratio() < 0.6 or sm.quick_ratio() < 0.6:
            continue
        scored.append((sm.ratio(), a))
    scored.sort(reverse=True)
    return scored[:3]


def candidates(timg, secname):
    out = []
    for n, va, rs, ra in timg.secs:
        if n == secname or (secname.startswith('BINK') and n.startswith('BINK')):
            out += [a for a in timg.funcs if va <= a < va + rs]
    return out


def match_one(args):
    name, refs_info, tcfg = args
    return name, refs_info


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--target', nargs=3, required=True)
    ap.add_argument('--ref', nargs=4, action='append', default=[])
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    timg = Image(*a.target)
    refs = []
    for name, xbe, cfg, mp in a.ref:
        try:
            refs.append((name, Image(xbe, cfg, mp)))
        except Exception as e:
            print(f'reference {name} skipped: {e}')
    rep = [f'target: {a.target[0]}  functions {len(timg.funcs)}  symbols {len(timg.syms)}',
           'references: ' + ', '.join(f'{n} ({len(r.funcs)} functions)' for n, r in refs), '']
    found = {k: v for k, (s, v) in timg.syms.items() if s == '[symbols]' and v}
    missing = [k for k, (s, v) in timg.syms.items() if s == '[symbols]' and not v]
    taken = set(found.values())

    def run(name, exclude_taken=True):
        votes = []
        for rn, r in refs:
            ra = r.syms.get(name, (None, 0))[1]
            if not ra or ra not in r.funcs and r.section_of(ra) is None:
                continue
            sec = r.section_of(ra)
            if not sec:
                continue
            rt = r.tokens(ra)
            if len(rt) < 3:
                continue
            bm = best_matches(rt, candidates(timg, sec[0]), timg, taken if exclude_taken else set())
            if bm:
                votes.append((rn, sec[0], len(rt), bm))
        return votes

    # calibration on what xbe_symbols already found
    ok = bad = none = 0
    calib = []
    for name, addr in sorted(found.items()):
        votes = run(name, exclude_taken=False)
        if not votes:
            none += 1
            continue
        top = max(votes, key=lambda v: v[3][0][0])
        sc, ad = top[3][0]
        sec = top[3][1][0] if len(top[3]) > 1 else 0
        acc = accepted(sc, sec)
        if acc and ad == addr:
            ok += 1
        elif acc:
            bad += 1
            calib.append(f'  WRONG {name}: real {addr:#x}, matcher {ad:#x} ({sc:.2f}, runner-up {sec:.2f}, {top[0]})')
        else:
            calib.append(f'  unsure {name}: real {addr:#x}, best {ad:#x} {sc:.2f} runner-up {sec:.2f}')
    rep.append(f'calibration on {len(found)} functions xbe_symbols found: {ok} right, {bad} wrong, '
               f'{len(found) - ok - bad - none} not accepted (unsure), {none} with no reference')
    rep += calib[:80]
    rep.append('')

    fills = {}
    rep.append(f'misses: {len(missing)}')
    for name in missing:
        votes = run(name)
        if not votes:
            rep.append(f'  {name}: no reference has it')
            continue
        line = []
        picks = {}
        for rn, sec, n, bm in votes:
            sc, ad = bm[0]
            runner = bm[1][0] if len(bm) > 1 else 0
            line.append(f'{rn}:{ad:#x}@{sc:.2f}/{runner:.2f}')
            if accepted(sc, runner):
                picks.setdefault(ad, []).append((sc, rn))
        if len(picks) == 1:
            ad, who = next(iter(picks.items()))
            fills[name] = (ad, max(who)[0], '+'.join(w for _, w in who))
            taken.add(ad)
            rep.append(f'  FILLED {name} = {ad:#x}  ({", ".join(line)})')
        elif len(picks) > 1:
            rep.append(f'  CONFLICT {name}: {", ".join(line)}')
        else:
            rep.append(f'  unsure {name}: {", ".join(line)}')
    rep.append('')
    rep.append(f'filled {len(fills)} of {len(missing)}')

    out_cfg = []
    for line in timg.config_text.splitlines():
        m = re.match(r'([A-Za-z_][\w@?$]*)(\s*=\s*)0\s*$', line)
        if m and m.group(1) in fills:
            ad, sc, who = fills[m.group(1)]
            line = f'{m.group(1)}{m.group(2)}{ad:#X}'.replace('0X', '0x') + f'  # matched {who} {sc:.2f}'
        out_cfg.append(line)
    open(os.path.join(a.out, 'merged.toml'), 'w', encoding='utf-8').write('\n'.join(out_cfg) + '\n')
    open(os.path.join(a.out, 'fuzzy-report.txt'), 'w', encoding='utf-8').write('\n'.join(rep) + '\n')
    print('\n'.join(rep[:4] + [l for l in rep if l.startswith(('calibration', 'filled'))]))


if __name__ == '__main__':
    main()

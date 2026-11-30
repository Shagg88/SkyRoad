"""Cross-check our symbol config against XbSymbolDatabase's scan of the same XBE, and fill what only the
database knows. Reads only. Usage: python compare_xbsym.py <config.toml> <xbsymdb scan.txt> <out.toml> <report.txt>"""
import re, sys


def norm(n):
    n = n.strip()
    n = re.sub(r'^(D3D|DSOUND|XAPI|XNET)::', '', n)
    n = re.sub(r'^[A-Z0-9]+__', '', n)          # D3D8__, DSOUND__, XAPILIB__, XNETS__ ...
    return re.sub(r'(_\d+)+$', '', n)


def main():
    cfg, scan, out, rep_path = sys.argv[1:5]
    text = open(cfg, encoding='utf-8').read()
    ours, sect = {}, None
    for line in text.splitlines():
        s = line.strip()
        if s.startswith('['):
            sect = s
        elif sect in ('[symbols]', '[data]'):
            m = re.match(r'([A-Za-z_][\w@?$]*)\s*=\s*(0x[0-9A-Fa-f]+|0)\b', s)
            if m:
                ours[m.group(1)] = int(m.group(2), 0)
    db = {}
    for line in open(scan, encoding='utf-8', errors='replace'):
        m = re.match(r'\s*([A-Za-z_][\w@?$]*)\s*=\s*(0x[0-9A-Fa-f]+)', line)   # XbSymbolDatabaseCLI: LIB__name = 0x...
        if m:
            db.setdefault(norm(m.group(1)), set()).add(int(m.group(2), 16))
            continue
        toks = re.split(r'[\s,]+', line.strip())
        addr = next((t for t in toks if re.fullmatch(r'(0x)?[0-9A-Fa-f]{8}', t)), None)
        if not addr or len(toks) < 2:
            continue
        name = toks[-1]
        if re.fullmatch(r'(0x)?[0-9A-Fa-f]{8}', name):
            continue
        db.setdefault(norm(name), set()).add(int(addr, 16))
    rep = [f'database names: {len(db)}; our names: {len(ours)}']
    agree = disagree = 0
    fills = {}
    for name, addr in sorted(ours.items()):
        hits = db.get(norm(name))
        if not hits:
            continue
        if addr:
            if addr in hits:
                agree += 1
            else:
                disagree += 1
                rep.append(f'  DISAGREE {name}: ours {addr:#x}, database {", ".join(hex(h) for h in sorted(hits))}')
        elif len(hits) == 1:
            fills[name] = next(iter(hits))
            rep.append(f'  FILLED {name} = {fills[name]:#x} (database only)')
        else:
            rep.append(f'  AMBIGUOUS {name}: database {", ".join(hex(h) for h in sorted(hits))}')
    # two names on one address cannot both be replaced: report them (the database wins over a matcher guess)
    final = {**{n: a for n, a in ours.items() if a}, **fills}
    byaddr = {}
    for n, a in final.items():
        byaddr.setdefault(a, []).append(n)
    for a, ns in sorted(byaddr.items()):
        if len(ns) > 1:
            rep.append(f'  DUPLICATE {a:#x}: {", ".join(sorted(ns))}')
    still = [n for n, a in ours.items() if not a and n not in fills]
    rep.insert(1, f'agree {agree}, disagree {disagree}, filled {len(fills)}, still missing {len(still)}')
    rep.append('still missing: ' + ' '.join(sorted(still)))
    lines = []
    for line in text.splitlines():
        m = re.match(r'([A-Za-z_][\w@?$]*)(\s*=\s*)0\s*$', line)
        if m and m.group(1) in fills:
            line = f'{m.group(1)}{m.group(2)}0x{fills[m.group(1)]:X}  # XbSymbolDatabase'
        lines.append(line)
    open(out, 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    open(rep_path, 'w', encoding='utf-8').write('\n'.join(rep) + '\n')
    print('\n'.join(rep[:2]))


if __name__ == '__main__':
    main()

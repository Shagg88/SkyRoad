"""List every file of one or two extracted Xbox discs: sizes, SHA-256, type by extension and by header,
and (with two folders) which files differ. Reads only. Usage: python inventory.py <out_dir> <label=folder> [<label=folder>]"""
import collections, csv, hashlib, os, sys

MAGICS = [(b'BIK', 'bink'), (b'KB2', 'bink2'), (b'RIFF', 'riff'), (b'XBEH', 'xbe'), (b'XPR', 'xpr'),
          (b'DDS ', 'dds'), (b'\x89PNG', 'png'), (b'PK\x03\x04', 'zip'), (b'XWB', 'xwb'), (b'WBND', 'xwb'),
          (b'SDBK', 'xsb'), (b'XACT', 'xact'), (b'OggS', 'ogg'), (b'\x30\x26\xb2\x75', 'wma/asf')]


def sniff(head):
    for m, name in MAGICS:
        if head.startswith(m):
            return name
    return ''


def scan(root):
    rows = []
    for d, _, files in os.walk(root):
        for f in files:
            p = os.path.join(d, f)
            rel = os.path.relpath(p, root).replace('\\', '/')
            h = hashlib.sha256()
            with open(p, 'rb') as fh:
                head = fh.read(16)
                h.update(head)
                for chunk in iter(lambda: fh.read(8 << 20), b''):
                    h.update(chunk)
            rows.append({'path': rel, 'size': os.path.getsize(p), 'ext': os.path.splitext(f)[1].lower(),
                         'magic': sniff(head), 'head_hex': head[:8].hex(), 'sha256': h.hexdigest()})
    return sorted(rows, key=lambda r: r['path'].lower())


def main():
    out = sys.argv[1]
    sets = [a.split('=', 1) for a in sys.argv[2:]]
    os.makedirs(out, exist_ok=True)
    summary = []
    scanned = {}
    for label, root in sets:
        rows = scan(root)
        scanned[label] = rows
        with open(os.path.join(out, f'inventory-{label}.csv'), 'w', newline='', encoding='utf-8') as fh:
            w = csv.DictWriter(fh, fieldnames=list(rows[0].keys()))
            w.writeheader(); w.writerows(rows)
        total = sum(r['size'] for r in rows)
        summary.append(f'== {label}: {len(rows)} files, {total / 2**20:,.0f} MB  ({root})')
        by = collections.defaultdict(lambda: [0, 0, set()])
        for r in rows:
            k = r['ext'] or '(none)'
            by[k][0] += 1; by[k][1] += r['size']
            if r['magic']: by[k][2].add(r['magic'])
        summary.append('  extension    files        MB  header')
        for k, (n, s, m) in sorted(by.items(), key=lambda kv: -kv[1][1]):
            summary.append(f'  {k:<10} {n:>7} {s / 2**20:>9,.1f}  {",".join(sorted(m))}')
        dirs = collections.Counter(r['path'].split('/')[0] if '/' in r['path'] else '(root)' for r in rows)
        summary.append('  top-level folders: ' + ', '.join(f'{d} ({n})' for d, n in dirs.most_common()))
        binks = [r for r in rows if r['magic'].startswith('bink')]
        if binks:
            revs = collections.Counter(bytes.fromhex(r['head_hex'])[:4].decode('latin1') for r in binks)
            summary.append('  Bink headers: ' + ', '.join(f'{k!r} x{n}' for k, n in revs.items()))
        summary.append('')
    if len(sets) == 2:
        (a, ra), (b, rb) = [(l, {r['path'].lower(): r for r in scanned[l]}) for l, _ in sets]
        only_a = sorted(set(ra) - set(rb)); only_b = sorted(set(rb) - set(ra))
        diff = sorted(p for p in set(ra) & set(rb) if ra[p]['sha256'] != rb[p]['sha256'])
        same = len(set(ra) & set(rb)) - len(diff)
        summary.append(f'== {a} vs {b}: {same} identical, {len(diff)} differ, {len(only_a)} only in {a}, {len(only_b)} only in {b}')
        for title, lst, src in ((f'differ', diff, ra), (f'only in {a}', only_a, ra), (f'only in {b}', only_b, rb)):
            summary.append(f'  -- {title} ({len(lst)})')
            for p in lst[:400]:
                summary.append(f'     {src[p]["path"]}  {src[p]["size"]:,}')
            if len(lst) > 400:
                summary.append(f'     ... {len(lst) - 400} more')
    text = '\n'.join(summary)
    open(os.path.join(out, 'inventory-summary.txt'), 'w', encoding='utf-8').write(text)
    print(text)


if __name__ == '__main__':
    main()

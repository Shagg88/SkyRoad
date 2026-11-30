r"""One report for every launch: reads the run's log and writes report.txt next to it, sections in order of
usefulness. Reads only the run folder. Usage: python run_report.py <run folder> [game.toml] [default.xbe]
Watch list names come from config\game.toml's trace line comments (WATCH: addr=name)."""
import collections, os, re, struct, sys

NAMES = {}


def load_names(cfg):
    for m in re.finditer(r'#\s*WATCH\s+([0-9A-Fa-f]{8})\s*=\s*(.+)', open(cfg, encoding='utf-8').read()):
        NAMES[m.group(1).upper()] = m.group(2).strip()


def nm(a):
    return f'{a} {NAMES[a]}' if a in NAMES else a


class Xbe:
    """the game's XBE: what a return address on the stack called (names from config\\game.toml)"""
    def __init__(self, path, cfg_text):
        self.b = open(path, 'rb').read()
        base = struct.unpack_from('<I', self.b, 0x104)[0]
        ns, sa = struct.unpack_from('<II', self.b, 0x11C)
        self.secs = [struct.unpack_from('<6I', self.b, sa - base + 56 * i)[1:5] for i in range(ns)]
        self.sym = {int(a, 16): n for n, a in re.findall(r'^\s*([A-Za-z_][\w@?$]*)\s*=\s*0x([0-9A-Fa-f]+)', cfg_text, re.M)}
        # names that are only a fuzzy-matcher guess are marked, they were wrong before (job 020)
        for n, a2 in re.findall(r'^\s*([A-Za-z_][\w@?$]*)\s*=\s*0x([0-9A-Fa-f]+)\s*#\s*matched', cfg_text, re.M):
            self.sym[int(a2, 16)] = n + ' (FUZZY MATCH GUESS: check it)'

    def u8(self, va):
        for v, vs, r, rs in self.secs:
            if v <= va < v + rs:
                return self.b[r + va - v]
        return None

    def called(self, ret):
        """the call just before a return address: 'calls 0x... NAME' or ''"""
        if self.u8(ret - 5) == 0xE8:
            rel = struct.unpack('<i', bytes(self.u8(ret - 4 + i) for i in range(4)))[0]
            t = (ret + rel) & 0xFFFFFFFF
            if self.u8(t) == 0xE9:   # one jmp thunk
                t2 = (t + 5 + struct.unpack('<i', bytes(self.u8(t + 1 + i) for i in range(4)))[0]) & 0xFFFFFFFF
                if t2 in self.sym:
                    t = t2
            return f'calls {t:08X} {self.sym.get(t, "")}'.rstrip()
        if self.u8(ret - 6) == 0xFF or self.u8(ret - 3) == 0xFF or self.u8(ret - 2) == 0xFF:
            return 'indirect call'
        return ''


def main():
    run = sys.argv[1]
    cfg = sys.argv[2] if len(sys.argv) > 2 else None
    if cfg and os.path.exists(cfg):
        load_names(cfg)
    # the longer of the two: stderr.log has everything up to a crash, crimsonskies.log (flushed in diagnostic mode)
    # also carries on through a relaunch, which stderr does not follow
    logs = [os.path.join(run, f) for f in ('stderr.log', 'crimsonskies.log') if os.path.exists(os.path.join(run, f))]
    log = max(logs, key=lambda f: sum(1 for _ in open(f, encoding='utf-8', errors='replace')))
    lines = [l.rstrip('\n') for l in open(log, encoding='utf-8', errors='replace')]
    body = [l for l in lines if 'up prim' not in l and 'SetTransform' not in l]
    rep = [f'run: {run}', f'log: {os.path.basename(log)}, {len(lines)} lines']
    end = [l for l in lines if re.search(r'\] Exit \(', l)]
    rep.append('ended: ' + (end[-1].split('] ', 1)[1] if end else 'no Exit line (killed or crashed)'))
    dumps = [f for f in os.listdir(run) if f.lower().endswith('.dmp')] + \
            ([f for f in os.listdir(os.path.join(run, 'CrashDumps'))] if os.path.isdir(os.path.join(run, 'CrashDumps')) else [])
    rep.append('crash dumps: ' + (', '.join(dumps) if dumps else 'none'))

    def section(title, items, limit=60):
        rep.append('')
        rep.append(f'== {title} ({len(items)})')
        rep.extend('   ' + i for i in items[:limit])
        if len(items) > limit:
            rep.append(f'   ... {len(items) - limit} more')

    section('guest traps, errors, warnings', [l for l in body if re.search(r'trap|error|warn|cannot|no mapping|exception|unimplemented|privileged', l, re.I)])
    # crash stack: what each return address had just called (the newest call first)
    xbe_path = sys.argv[3] if len(sys.argv) > 3 else None
    if xbe_path and os.path.exists(xbe_path) and cfg:
        x = Xbe(xbe_path, open(cfg, encoding='utf-8').read())
        stack = []
        for l in body:
            m = re.search(r'\[esp\+([0-9A-F]+)\] ([0-9A-F]{8})', l)
            if m:
                stack.append(f'[esp+{m.group(1)}] {m.group(2)}  {x.called(int(m.group(2), 16))}')
        section('crash stack, decoded (return address: what it had just called)', stack)
    # the watch list: calls by function and caller, with the text arguments seen
    calls = collections.OrderedDict()
    for l in body:
        m = re.search(r'trace ([0-9A-F]{8}) from ([0-9A-F]{8}) \(([^)]*)\)[^"]*(.*)$', l)
        if m:
            k = (m.group(1), m.group(2))
            c = calls.setdefault(k, {'n': 0, 'first': l.split(']')[0] + ']', 'args': collections.Counter()})
            c['n'] += 1
            c['args'][(m.group(3).split(',')[0] + ' ' + m.group(4)).strip()] += 1
    items = []
    for (fn, frm), c in calls.items():
        items.append(f'{c["first"]} {nm(fn)} from {frm}: {c["n"]}x')
        for a, n in c['args'].most_common(6):
            items.append(f'      {n}x  {a}')
    section('watched functions: first time, caller, count, commonest first argument / text', items, 200)
    section('directory listings', [l for l in body if re.search(r'\] dir ', l)])
    miss = collections.Counter(l.split('missing ', 1)[1] for l in body if '] missing ' in l)
    section('files looked for but missing', [f'{n}x  {k}' for k, n in miss.items()])
    opened = collections.Counter(l.split('] open ', 1)[1] for l in body if '] open ' in l)
    section('files opened', [f'{n}x  {k}' for k, n in opened.items()], 80)
    section('last 40 lines', body[-40:], 40)
    shots = os.path.join(run, 'shots')
    rep.append('')
    rep.append('screenshots: ' + (', '.join(sorted(os.listdir(shots))) if os.path.isdir(shots) else 'none'))
    # what is new since the run before (the previous runs\<run> with a report): lines of the sections that compare
    # well across runs, timestamps and counts left out
    def keyset(lines):
        out, sect = set(), None
        for l in lines:
            if l.startswith('== '):
                sect = l.split(' (')[0][3:]
            elif sect in ('guest traps, errors, warnings', 'files looked for but missing', 'directory listings',
                          'watched functions: first time, caller, count, commonest first argument / text') and l.strip():
                k = re.sub(r'\[\s*[0-9.]+\]', '', l)
                k = re.sub(r'\b\d+x\b', '', k)
                k = re.sub(r'runs\\[^\\ ]+', 'runs\\<run>', k)
                k = re.sub(r'\b(esp|eax|ecx|edx|ebx|ebp|esi|edi) [0-9A-F]{8}', r'\1', k)
                out.add((sect, k.strip()))
        return out
    parent = os.path.dirname(os.path.abspath(run))
    earlier = sorted(d for d in os.listdir(parent) if d < os.path.basename(os.path.abspath(run))
                     and os.path.exists(os.path.join(parent, d, 'report.txt')))
    if earlier:
        prev = open(os.path.join(parent, earlier[-1], 'report.txt'), encoding='utf-8', errors='replace').read().splitlines()
        order = {'guest traps, errors, warnings': 0, 'files looked for but missing': 1}
        rank = lambda x: (order.get(x[0], 2), x)   # errors first, then missing files, then the rest
        new_items = sorted(keyset(rep) - keyset(prev), key=rank)
        gone = sorted(keyset(prev) - keyset(rep), key=rank)
        head = [f'== new since {earlier[-1]} ({len(new_items)} new, {len(gone)} gone)']
        head += [f'   + [{s}] {k}' for s, k in new_items[:40]]
        head += [f'   - [{s}] {k}' for s, k in gone[:20]]
        rep[4:4] = head + ['']
    open(os.path.join(run, 'report.txt'), 'w', encoding='utf-8').write('\n'.join(rep) + '\n')
    print('\n'.join(rep))


if __name__ == '__main__':
    main()

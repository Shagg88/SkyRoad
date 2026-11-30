r"""Add or remove addresses in config\game.toml's [xbe] trace list (the watch list), keeping the file byte for byte
otherwise, with a WATCH name comment for the run report. Usage:
  python trace_list.py <game.toml> add 0x0020D970 "Lock2DSurface (lock flags are the 6th argument)" [--check]
  python trace_list.py <game.toml> remove 0x0020D970 [--check]"""
import re, sys


def main():
    path, op, addr = sys.argv[1], sys.argv[2], int(sys.argv[3], 16)
    raw = open(path, 'rb').read()
    bom = raw.startswith(b'\xef\xbb\xbf')
    t = raw.decode('utf-8-sig')
    m = list(re.finditer(r'(?m)^trace = \[([^\]\r\n]*)\]', t))
    if len(m) != 1:
        sys.exit(f'expected one "trace = [...]" line, found {len(m)}')
    m = m[0]
    items = [int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]+)', m.group(1))]
    nl = '\r\n' if '\r\n' in t else '\n'
    tag = f'{addr:08X}'
    if op == 'add':
        if addr in items:
            sys.exit(f'{tag} is already traced')
        items.append(addr)
        name = sys.argv[4]
        line = 'trace = [' + ', '.join(f'0x{x:08X}' for x in items) + ']'
        t = t[:m.start()] + f'# WATCH {tag} = {name}' + nl + line + t[m.end():]
    elif op == 'remove':
        if addr not in items:
            sys.exit(f'{tag} is not traced')
        items.remove(addr)
        line = 'trace = [' + ', '.join(f'0x{x:08X}' for x in items) + ']'
        t = t[:m.start()] + line + t[m.end():]
        t = re.sub(r'(?m)^# WATCH ' + tag + r' = [^\r\n]*\r?\n', '', t)
    else:
        sys.exit('add or remove')
    print('  ' + line)
    if '--check' in sys.argv:
        print('check only, nothing written')
        return
    open(path, 'wb').write((b'\xef\xbb\xbf' if bom else b'') + t.encode('utf-8'))
    print('written')


if __name__ == '__main__':
    main()

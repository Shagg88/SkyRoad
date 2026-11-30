r"""Set names in config\game.toml: NAME=ADDR pairs; each name must appear exactly once with the expected old value
(default 0), and the rest of the file is kept byte for byte (BOM, CRLF). Prints each changed line.
A name that is not in the file at all is added after the line of --add-after=NAME (then required).
Usage: python set_symbols.py <game.toml> "comment" NAME=0x1234 [NAME=0x5678 ...] [--old=0x...] [--add-after=NAME] [--check]"""
import re, sys


def main():
    path, comment = sys.argv[1], sys.argv[2]
    pairs = [a.split('=', 1) for a in sys.argv[3:] if '=' in a and not a.startswith('--')]
    old = next((a.split('=', 1)[1] for a in sys.argv[3:] if a.startswith('--old=')), '0')
    after = next((a.split('=', 1)[1] for a in sys.argv[3:] if a.startswith('--add-after=')), None)
    raw = open(path, 'rb').read()
    t = raw.decode('utf-8-sig')
    bom = raw.startswith(b'\xef\xbb\xbf')
    for name, val in pairs:
        int(val, 16)
        r = re.compile(r'(?m)^(' + re.escape(name) + r'[ \t]*=[ \t]*)' + re.escape(old) + r'\b[^\r\n]*')
        m = r.findall(t)
        if not m and after and not re.search(r'(?m)^' + re.escape(name) + r'[ \t]*=', t):
            a = list(re.finditer(r'(?m)^' + re.escape(after) + r'[ \t]*=[^\r\n]*(\r?\n)', t))
            if len(a) != 1:
                sys.exit(f'{name}: not in the file, and --add-after={after} is not there exactly once')
            line = name.ljust(52) + ' = ' + val + '  # ' + comment + a[0].group(1)
            t = t[:a[0].end()] + line + t[a[0].end():]
            print('  added: ' + line.rstrip())
            continue
        if len(m) != 1:
            sys.exit(f'{name}: expected "{name} = {old}" once, found {len(m)}')
        t = r.sub(lambda mm: mm.group(1) + val + '  # ' + comment, t)
        print('  ' + re.search(r'(?m)^' + re.escape(name) + r'[ \t]*=[^\r\n]*', t).group(0))
    if '--check' in sys.argv:
        print('check only, nothing written')
        return
    open(path, 'wb').write((b'\xef\xbb\xbf' if bom else b'') + t.encode('utf-8'))
    print('written')


if __name__ == '__main__':
    main()

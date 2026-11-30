r"""SDK patch 0005, kernel fix, our sdk copy only: NtQueryDirectoryFile with an empty file-name mask must list
everything, as the real kernel does (XAPI's FindFirstFile("d:\*.*") passes an empty mask). Before this, the
game's scan of the disc found nothing, its own file list stayed empty and the first file it needed
(ConfigNames.bin) "failed to open", which shows the disc-error screen.
Usage: python patch_0005_dirmask.py <sdk/runtime> [--check]"""
import os, sys

OLD = '    std::string pat = mask ? ReadAnsiString(mask) : "*";\n'
NEW = ('    std::string pat = mask ? ReadAnsiString(mask) : "*";\n'
       '    if (pat.empty()) pat = "*";  // an empty mask lists everything (XAPI FindFirstFile of "x:\\*.*")\n')


def main():
    p = os.path.join(sys.argv[1], 'kernel', 'files.cpp')
    t = open(p, encoding='utf-8', newline='').read()
    crlf = '\r\n' in t
    u = t.replace('\r\n', '\n')
    n = u.count(OLD)
    if n != 1 or NEW in u:
        sys.exit(f'files.cpp: expected the mask line once and unpatched (found {n})')
    print('files.cpp: 1 edit matches')
    if '--check' in sys.argv:
        print('check only, nothing written')
        return
    u = u.replace(OLD, NEW)
    open(p, 'w', encoding='utf-8', newline='').write(u.replace('\n', '\r\n') if crlf else u)
    print('written')


if __name__ == '__main__':
    main()

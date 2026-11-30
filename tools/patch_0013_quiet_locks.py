r"""SDK patch 0013, diagnostics, our sdk copy only: patch 0008's per-lock log line, first 4000 -> first 300 (videos and
menus lock textures every frame: four-minute logs reached 9000 lines). Usage: python patch_0013_quiet_locks.py <sdk/runtime> [--check]"""
import os, sys
OLD = 'LOG_FIRST(4000, "tex: lock %08X'
NEW = 'LOG_FIRST(300, "tex: lock %08X'


def main():
    p = os.path.join(sys.argv[1], 'gpu', 'texture.cpp')
    t = open(p, encoding='utf-8', newline='').read()
    if t.count(OLD) != 1:
        sys.exit(f'texture.cpp: expected the 4000-line lock log once, found {t.count(OLD)}')
    print('texture.cpp: 1 edit matches')
    if '--check' in sys.argv:
        print('check only, nothing written')
        return
    open(p, 'w', encoding='utf-8', newline='').write(t.replace(OLD, NEW))
    print('written')


if __name__ == '__main__':
    main()

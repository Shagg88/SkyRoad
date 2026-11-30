r"""SDK patch 0011, Direct3D 8 replacement, our sdk copy only: every Lock2DSurface marks the texture changed.
A NOOVERWRITE lock skipped D3D_BlockOnResource, the only place a lock marked the texture's memory dirty, so the
renderer's in-frame re-check (patch 0007) missed labels the game wrote under such locks: job 030's frame capture
shows six different menu labels in the bytes as drawn, the screen showed item 1's text for item 2.
Usage: python patch_0011_lock_marks.py <sdk/runtime> [--check]"""
import os, sys

OLD = ('HLE_WRAP(Lock2DSurface, 6) {\n'
       '    uint32_t res = a[0];\n')
NEW = ('HLE_WRAP(Lock2DSurface, 6) {\n'
       '    uint32_t res = a[0];\n'
       '    gpu::MarkDirty(res);  // every lock: the CPU may write it (a NOOVERWRITE lock skips BlockOnResource, which marks too)\n')


def main():
    p = os.path.join(sys.argv[1], 'xdk', 'd3d8.cpp')
    t = open(p, encoding='utf-8', newline='').read()
    crlf = '\r\n' in t
    u = t.replace('\r\n', '\n')
    if NEW in u or u.count(OLD) != 1:
        sys.exit(f'd3d8.cpp: expected the Lock2DSurface wrapper once, unpatched (found {u.count(OLD)})')
    print('d3d8.cpp: 1 edit matches')
    if '--check' in sys.argv:
        print('check only, nothing written')
        return
    u = u.replace(OLD, NEW)
    open(p, 'w', encoding='utf-8', newline='').write(u.replace('\n', '\r\n') if crlf else u)
    print('written')


if __name__ == '__main__':
    main()

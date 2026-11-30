r"""SDK patch 0008, diagnostics (XBE_DIAG=1 only), our sdk copy only: texture locks and in-frame re-checks.
Logs (first 400 each) every lock of a texture (its data address, the epoch) and, in the Direct3D 12 renderer,
every re-check after a lock within a frame: the frame, the address, size and format, and whether the bytes had
changed (re-uploaded) or not. Needed for the menu labels (job 026: the title is right now, the items still
repeat one text). Applies after patch 0007. Usage: python patch_0008_texdiag.py <sdk/runtime> [--check]"""
import os, sys

EDITS = {
    'gpu/texture.cpp': [('#include <cstring>\n', '#include <cstdlib>\n#include <cstring>\n'), (
        '    std::lock_guard<std::mutex> lock(g_dirty_lock);\n'
        '    g_dirty[data] = ++g_epoch;\n',
        '    std::lock_guard<std::mutex> lock(g_dirty_lock);\n'
        '    g_dirty[data] = ++g_epoch;\n'
        '    static const bool diag = std::getenv("XBE_DIAG") != nullptr;  // diagnostic mode: every lock\n'
        '    if (diag) LOG_FIRST(4000, "tex: lock %08X (resource %08X), epoch %llu", data, res, (unsigned long long)g_epoch);\n')],
    'gpu/d3d12.cpp': [(
        '        if (tx.frame == presents_ + 1 && same && tx.epoch != epoch)\n'
        '            LOG_FIRST(8, "d3d12: texture %08X locked again within a frame, checked again", d.data);\n',
        '        const bool again = tx.frame == presents_ + 1 && same && tx.epoch != epoch;\n'
        '        if (again) LOG_FIRST(8, "d3d12: texture %08X locked again within a frame, checked again", d.data);\n'),
     ('            UploadTexture(tx, d, fi, p, palette.va ? palette.colours : nullptr, same);\n',
      '            UploadTexture(tx, d, fi, p, palette.va ? palette.colours : nullptr, same);\n'
      '            static const bool diag = std::getenv("XBE_DIAG") != nullptr;\n'
      '            if (diag && again)\n'
      '                LOG_FIRST(400, "tex: frame %llu, %08X %ux%u format %X re-uploaded after a lock", (unsigned long long)presents_,\n'
      '                          d.data, d.width, d.height, d.format);\n'),
     ('        g_perf.sig += PerfMs(perf_t);\n',
      '        g_perf.sig += PerfMs(perf_t);\n'
      '        static const bool diag_same = std::getenv("XBE_DIAG") != nullptr;\n'
      '        if (diag_same && again && sig == tx.sig)\n'
      '            LOG_FIRST(400, "tex: frame %llu, %08X locked but its bytes look the same: not re-uploaded",\n'
      '                      (unsigned long long)presents_, d.data);\n')],
}


def main():
    root = sys.argv[1]
    out = {}
    for rel, edits in EDITS.items():
        p = os.path.join(root, rel)
        t = open(p, encoding='utf-8', newline='').read()
        crlf = '\r\n' in t
        u = t.replace('\r\n', '\n')
        if 'tex: lock %08X' in u or 're-uploaded after a lock' in u:
            sys.exit(f'{rel}: already patched')
        for old, new in edits:
            n = u.count(old)
            if n != 1:
                sys.exit(f'{rel}: expected 1 match, found {n}: {old.splitlines()[0]!r}')
            u = u.replace(old, new)
        out[p] = u.replace('\n', '\r\n') if crlf else u
        print(f'{rel}: {len(edits)} edit(s) match')
    if '--check' in sys.argv:
        print('check only, nothing written')
        return
    for p, u in out.items():
        open(p, 'w', encoding='utf-8', newline='').write(u)
    print('written')


if __name__ == '__main__':
    main()

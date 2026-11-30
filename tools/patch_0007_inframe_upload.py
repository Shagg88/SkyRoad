r"""SDK patch 0007, Direct3D 12 renderer, our sdk copy only: a texture the game rewrites (locks) several times in
one frame is drawn with each version in turn, as on the console. Crimson Skies draws each menu label by writing
it into one small surface with the CPU (LockRect) and drawing it, many times a frame; the renderer checked a
texture for changes only once per frame, so every label showed the first one ("SINGLE PLAYER" everywhere,
others missing or in the wrong colour). Now a lock since the last check (the texture's dirty epoch) re-checks it
within the frame too. The copy is recorded in the frame's command list in draw order (with its barriers), so
earlier draws still read the earlier version. Logs the first few in-frame re-uploads.
Usage: python patch_0007_inframe_upload.py <sdk/runtime> [--check]"""
import os, sys

EDITS = [
    ('    uint64_t palette = 0;  // hash of the colours a P8 texture was decoded with\n',
     '    uint64_t palette = 0;  // hash of the colours a P8 texture was decoded with\n'
     '    uint64_t epoch = 0;    // dirty epoch (locks) at the last change check: a lock re-checks within the frame\n'),
    ('    // cheap change check once per frame: lock epochs plus a sample of the bytes\n'
     '    if (tx.frame != presents_ + 1 || !same || tx.palette != palette.hash) {\n'
     '        tx.frame = presents_ + 1;\n',
     '    // cheap change check once per frame: lock epochs plus a sample of the bytes; and again after every lock, since\n'
     '    // a game may rewrite a texture between draws of one frame (Crimson Skies\' menu labels, one surface)\n'
     '    const uint64_t epoch = DirtyEpoch(d.data);\n'
     '    if (tx.frame != presents_ + 1 || !same || tx.palette != palette.hash || tx.epoch != epoch) {\n'
     '        if (tx.frame == presents_ + 1 && same && tx.epoch != epoch)\n'
     '            LOG_FIRST(8, "d3d12: texture %08X locked again within a frame, checked again", d.data);\n'
     '        tx.epoch = epoch;\n'
     '        tx.frame = presents_ + 1;\n'),
]


def main():
    p = os.path.join(sys.argv[1], 'gpu', 'd3d12.cpp')
    t = open(p, encoding='utf-8', newline='').read()
    crlf = '\r\n' in t
    u = t.replace('\r\n', '\n')
    if 'locked again within a frame' in u:
        sys.exit('d3d12.cpp: already patched')
    for old, new in EDITS:
        n = u.count(old)
        if n != 1:
            sys.exit(f'd3d12.cpp: expected 1 match, found {n}: {old.splitlines()[0]!r}')
        u = u.replace(old, new)
    print(f'd3d12.cpp: {len(EDITS)} edits match')
    if '--check' in sys.argv:
        print('check only, nothing written')
        return
    open(p, 'w', encoding='utf-8', newline='').write(u.replace('\n', '\r\n') if crlf else u)
    print('written')


if __name__ == '__main__':
    main()

r"""SDK patch 0012, Vulkan renderer, our sdk copy only: patch 0007's change for Vulkan. A texture locked again within
a frame (the dirty epoch moved since its last check) is checked again and re-uploaded; the copy is recorded in the
frame's command buffer after its barrier (Barrier ends the rendering pass first), each upload from its own place in
the upload ring, so earlier draws keep reading the earlier contents.
Usage: python patch_0012_vk_inframe.py <sdk/runtime> [--check]"""
import os, sys

EDITS = [
    ('        uint64_t sig = 0, frame = 0, palette = 0;\n',
     '        uint64_t sig = 0, frame = 0, palette = 0;\n'
     '        uint64_t epoch = 0;  // dirty epoch (locks) at the last change check: a lock re-checks within the frame\n'),
    ('    // change check once per frame: lock epochs plus the bytes (fonts the CPU draws into, hashed whole)\n'
     '    if (tx.frame != presents_ + 1 || !same || tx.palette != pal_hash) {\n'
     '        tx.frame = presents_ + 1;\n',
     '    // change check once per frame: lock epochs plus the bytes (fonts the CPU draws into, hashed whole); and again\n'
     '    // after every lock, since a game may rewrite a texture between draws of one frame (Crimson Skies\' menu labels)\n'
     '    const uint64_t epoch = DirtyEpoch(d.data);\n'
     '    if (tx.frame != presents_ + 1 || !same || tx.palette != pal_hash || tx.epoch != epoch) {\n'
     '        tx.epoch = epoch;\n'
     '        tx.frame = presents_ + 1;\n'),
]


def main():
    p = os.path.join(sys.argv[1], 'gpu', 'vk.cpp')
    t = open(p, encoding='utf-8', newline='').read()
    crlf = '\r\n' in t
    u = t.replace('\r\n', '\n')
    if 'tx.epoch != epoch' in u:
        sys.exit('vk.cpp: already patched')
    for old, new in EDITS:
        n = u.count(old)
        if n != 1:
            sys.exit(f'vk.cpp: expected 1 match, found {n}: {old.splitlines()[0]!r}')
        u = u.replace(old, new)
    print(f'vk.cpp: {len(EDITS)} edits match')
    if '--check' in sys.argv:
        print('check only, nothing written')
        return
    open(p, 'w', encoding='utf-8', newline='').write(u.replace('\n', '\r\n') if crlf else u)
    print('written')


if __name__ == '__main__':
    main()

"""SDK patch 0016: no repeat path after a draw that read a texture rewritten within the frame (Direct3D 12).

Cause of Crimson Skies' repeated menu labels, from job 061's log: the menu draws 6 labels from one 512x64 text
surface, rewriting it before each, but only 3 draws a frame bound (and so checked) it. The other 3 went the repeat
path (same state as the draw before: the previous draw's views are reused, BindTexture is never called), so they
showed the label before them. Frame captures turn the repeat path off (!cap_), which is why job 030's capture saw
all 6 labels right. Patch 0015 (check a rewritten texture on every bind) only helps when the bind happens.

Fix: a draw that bound a texture marked rewritten (patch 0015) does not open a repeat run, so the next draw goes the
whole way and binds (checks, uploads) the texture again. Usage: python patch_0016_no_repeat_rewritten.py <sdk/runtime> [--check]
"""
import sys, pathlib

EDITS = [
    ('''    } rep_;
    bool SameLayout(const Assembled& a, bool quad) const {''',
     '''    } rep_;
    bool draw_rewritten_ = false;  // this draw bound a texture rewritten within frames (patch 0016): no repeat after it
    bool SameLayout(const Assembled& a, bool quad) const {'''),
    ('''    for (int i = 0; i < 4; i++) stages.res[i] = BindTexture(s, i, stages);''',
     '''    draw_rewritten_ = false;
    for (int i = 0; i < 4; i++) stages.res[i] = BindTexture(s, i, stages);'''),
    ('''    FillTextureView(tx, d, stages.sv[stage]);
    if (fi.depth) info.shadow = ShadowDepthKind(d.format);''',
     '''    if (tx.rewritten) draw_rewritten_ = true;  // patch 0016
    FillTextureView(tx, d, stages.sv[stage]);
    if (fi.depth) info.shadow = ShadowDepthKind(d.format);'''),
    ('''    rep_.ok = true;
    rep_.frame = frame_;''',
     '''    // patch 0016: after a draw that read a texture the game rewrites between draws, the next one binds it again
    rep_.ok = !draw_rewritten_;
    rep_.frame = frame_;'''),
]


def main():
    f = pathlib.Path(sys.argv[1]) / 'gpu/d3d12.cpp'
    check = '--check' in sys.argv
    raw = f.read_bytes().decode('utf-8')
    crlf = '\r\n' in raw
    text = raw.replace('\r\n', '\n')
    ok = True
    for i, (old, new) in enumerate(EDITS):
        n = text.count(old)
        if n != 1:
            print(f'd3d12.cpp: edit {i + 1} matches {n} times')
            ok = False
        else:
            text = text.replace(old, new)
    print('d3d12.cpp: %d edits match' % len(EDITS) if ok else 'd3d12.cpp: problems')
    if ok and not check:
        f.write_bytes((text.replace('\n', '\r\n') if crlf else text).encode('utf-8'))
    print('check only, nothing written' if check else ('written' if ok else 'NOT written'))
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()

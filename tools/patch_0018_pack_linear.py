"""SDK patch 0018: texture packs take linear textures too (dump and replace), and a dump says what it skips.

Job 070 dumped 141 textures and missed the main menu, every background, the logo and the HUD art: UploadTexture
left every linear texture out of packs ("never dumped"), and full-screen pictures (non power of two) are linear.
Now a linear texture is dumped and replaced like any other, except one whose contents keep changing (a movie, text
drawn afresh): after 3 different contents a texture is dumped no more. A texture in a format a PNG cannot hold
(or a cube, a volume) is logged once per size and format with the dump on, so nothing is left out unseen.
Usage: python patch_0018_pack_linear.py <sdk/runtime> [--check]
"""
import sys, pathlib

EDITS = [
    ('''    bool rewritten = false;  // rewritten within a frame before (patch 0015): hashed whole on every draw
''', '''    bool rewritten = false;  // rewritten within a frame before (patch 0015): hashed whole on every draw
    uint8_t dumps = 0;  // contents dumped for this texture (patch 0018): a linear one that keeps changing stops at 3
'''),
    ('''    // linear textures only for a game's own replacements (g_builtin_contents), never dumped
    bool packable = !d.cube && d.depth == 1 && (!d.linear || pack::g_builtin_contents) && pack::Supported(pf) &&''',
     '''    // linear textures too (patch 0018): full-screen pictures (menus, backgrounds, logos) are linear
    if (app::Get().texture_dump && (d.cube || d.depth != 1 || !pack::Supported(pf))) {
        static std::unordered_set<uint64_t> told;
        if (told.insert(uint64_t(d.format) | uint64_t(d.width) << 8 | uint64_t(d.height) << 24 | uint64_t(d.cube) << 40).second)
            LOGR("texture pack: not dumped: %ux%u xbox format %u%s%s (no PNG for it)", d.width, d.height, d.format,
                 d.cube ? " cube" : "", d.depth != 1 ? " volume" : "");
    }
    bool packable = !d.cube && d.depth == 1 && pack::Supported(pf) &&'''),
    ('''            if (packable && !d.linear && app::Get().texture_dump && f == 0 && l == 0) {''',
     '''            if (packable && (!d.linear || tx.dumps < 3) && app::Get().texture_dump && f == 0 && l == 0) {'''),
    ('''    if (!levels.empty() && dumped_.insert(h).second) {''',
     '''    if (!levels.empty() && dumped_.insert(h).second) {
        if (d.linear) tx.dumps++;'''),
]


def main():
    f = pathlib.Path(sys.argv[1]) / 'gpu/d3d12.cpp'
    check = '--check' in sys.argv
    raw = f.read_bytes().decode('utf-8')
    crlf = '\r\n' in raw
    text = raw.replace('\r\n', '\n')
    ok = True
    for old, new in EDITS:
        n = text.count(old)
        print(f'd3d12.cpp: {n} match: {old.strip().splitlines()[0][:70]}')
        ok &= n == 1
        text = text.replace(old, new)
    if not ok:
        sys.exit(1)
    if not check:
        f.write_bytes((text.replace('\n', '\r\n') if crlf else text).encode('utf-8'))
    print('check only, nothing written' if check else 'written')


if __name__ == '__main__':
    main()

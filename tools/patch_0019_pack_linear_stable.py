"""SDK patch 0019: a linear texture is dumped once its contents have stayed put for 15 frames, not on upload.

Job 075/076 (patch 0018): the game shows every full-screen picture through one 640x480 linear texture: the title
screen, the menus' backgrounds, the loading screens, fades and the intro movies, ~500 different contents in a few
minutes. Patch 0018 dumped a linear texture's first 3 contents; fades used them up, so the menus were missed. Now a
linear texture is dumped when it is drawn with the same contents it had 15 frames ago: every picture that is shown
(a background, a loading screen), and no movie frame or fade, which change every frame.
Usage: python patch_0019_pack_linear_stable.py <sdk/runtime> [--check]
"""
import sys, pathlib

EDITS = [
    ('''    uint8_t dumps = 0;  // contents dumped for this texture (patch 0018): a linear one that keeps changing stops at 3
''', '''    uint64_t changed_at = 0;  // the frame its contents last changed (patch 0019): a linear one is dumped when steady
'''),
    ('''            if (packable && (!d.linear || tx.dumps < 3) && app::Get().texture_dump && f == 0 && l == 0) {''',
     '''            if (packable && !d.linear && app::Get().texture_dump && f == 0 && l == 0) {'''),
    ('''    if (!levels.empty() && dumped_.insert(h).second) {
        if (d.linear) tx.dumps++;''',
     '''    if (!levels.empty() && dumped_.insert(h).second) {'''),
    ('''    tx.pack_hash = 0;
    if (packable) TexturePack(tx, d, p, colours, levels);''',
     '''    tx.pack_hash = 0;
    tx.changed_at = presents_;
    if (packable) TexturePack(tx, d, p, colours, levels);'''),
    ('''    if (tx.rewritten) draw_rewritten_ = true;  // patch 0016
''', '''    if (tx.rewritten) draw_rewritten_ = true;  // patch 0016
    // patch 0019: a linear texture (full-screen pictures) dumped once drawn with the same contents for 15 frames
    if (d.linear && tx.pack_hash && app::Get().texture_dump && presents_ >= tx.changed_at + 15 &&
        dumped_.insert(tx.pack_hash).second) {
        std::vector<uint8_t> px, rgba;
        uint32_t pitch;
        const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(d.data));
        DecodeLevel(d, 0, 0, p, palette.va ? palette.colours : nullptr, px, pitch);
        const pack::Format pf = pack::Format(tx.fmt);
        uint32_t rb = pack::RowBytes(pf, d.width), rows = pack::Rows(pf, d.height);
        std::vector<uint8_t> packed(size_t(rb) * rows, 0);
        for (uint32_t y = 0; y < rows && size_t(y + 1) * pitch <= px.size(); y++)
            std::memcpy(&packed[size_t(y) * rb], &px[size_t(y) * pitch], std::min(rb, pitch));
        std::filesystem::path file = app::TextureDir() / "dump" / pack::PngName(d.width, d.height, tx.pack_hash);
        std::error_code ec;
        if (!std::filesystem::exists(file, ec) && pack::ToRgba(pf, d.width, d.height, packed, rgba))
            pack::WritePngLater(file, d.width, d.height, std::move(rgba));
    }
'''),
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

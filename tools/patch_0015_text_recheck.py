"""SDK patch 0015: a texture the game rewrites between draws of one frame WITHOUT locking it again is checked on
every draw (Crimson Skies' menu text: one 512x64 surface, a new label written into it before each label's draw).

Evidence (job 030): the frame capture hashed the surface differently at each of 6 label draws in one frame (the
memory holds the right label when each draw runs), but only 2 re-uploads a frame happened, one per lock. So every
later label showed the first one again ("RESUME" six times, "Create a new player profile, or" twice).

Fix: once a texture has been re-uploaded after a lock within a frame (patch 0007's case) it is 'volatile': while
small (256 KB or less), every later draw that frame hashes it whole and uploads it when the bytes changed.
D3D12 and Vulkan alike. Usage: python patch_0015_text_recheck.py <sdk/runtime> [--check]
"""
import sys, pathlib

EDITS = {
    'gpu/d3d12.cpp': [
        ('''    uint64_t epoch = 0;    // dirty epoch (locks) at the last change check: a lock re-checks within the frame
    uint8_t flags = 0;  // Extension::Decoded's''',
         '''    uint64_t epoch = 0;    // dirty epoch (locks) at the last change check: a lock re-checks within the frame
    bool rewritten = false;  // rewritten within a frame before (patch 0015): hashed whole on every draw
    uint8_t flags = 0;  // Extension::Decoded's'''),
        ('''    if (tx.frame != presents_ + 1 || !same || tx.palette != palette.hash || tx.epoch != epoch) {
        const bool again = tx.frame == presents_ + 1 && same && tx.epoch != epoch;''',
         '''    // patch 0015: a texture rewritten within a frame before is checked on every draw, lock or not
    const bool volatile_tex = tx.rewritten && same && total <= (256u << 10);
    if (tx.frame != presents_ + 1 || !same || tx.palette != palette.hash || tx.epoch != epoch || volatile_tex) {
        const bool again = tx.frame == presents_ + 1 && same && (tx.epoch != epoch || volatile_tex);'''),
        ('''        uint64_t sig = (font_cache ? Hash(p, total, total) : MemSig(d.data, total)) ^ DirtyEpoch(d.data) ^ palette.hash;
        g_perf.sig += PerfMs(perf_t);''',
         '''        uint64_t sig = (font_cache || tx.rewritten ? Hash(p, total, total) : MemSig(d.data, total)) ^ DirtyEpoch(d.data) ^ palette.hash;
        g_perf.sig += PerfMs(perf_t);'''),
        ('''            UploadTexture(tx, d, fi, p, palette.va ? palette.colours : nullptr, same);
            static const bool diag = std::getenv("XBE_DIAG") != nullptr;''',
         '''            UploadTexture(tx, d, fi, p, palette.va ? palette.colours : nullptr, same);
            if (again && !tx.rewritten) {
                tx.rewritten = true;
                LOG_FIRST(16, "d3d12: texture %08X rewritten within a frame: checked on every draw from now on", d.data);
            }
            static const bool diag = std::getenv("XBE_DIAG") != nullptr;'''),
    ],
    'gpu/vk.cpp': [
        ('''        uint64_t epoch = 0;  // dirty epoch (locks) at the last change check: a lock re-checks within the frame
        // a texture pack's file''',
         '''        uint64_t epoch = 0;  // dirty epoch (locks) at the last change check: a lock re-checks within the frame
        bool rewritten = false;  // rewritten within a frame before (patch 0015): hashed whole on every draw
        // a texture pack's file'''),
        ('''    if (tx.frame != presents_ + 1 || !same || tx.palette != pal_hash || tx.epoch != epoch) {
        tx.epoch = epoch;''',
         '''    // patch 0015: a texture rewritten within a frame before is checked on every draw, lock or not
    const bool volatile_tex = tx.rewritten && same && TotalSize(d) <= (256u << 10);
    if (tx.frame != presents_ + 1 || !same || tx.palette != pal_hash || tx.epoch != epoch || volatile_tex) {
        const bool again = tx.frame == presents_ + 1 && same && (tx.epoch != epoch || volatile_tex);
        tx.epoch = epoch;'''),
        ('''        uint64_t sig = (font_cache ? Hash(p, total, total) : MemSig(d.data, total)) ^ DirtyEpoch(d.data) ^ pal_hash;
        if (sig != tx.sig || !same) {
            tx.sig = UploadTexture(tx, p, pal_va ? colours : nullptr) ? sig : 0;  // a failed one is tried again
        }''',
         '''        uint64_t sig = (font_cache || tx.rewritten ? Hash(p, total, total) : MemSig(d.data, total)) ^ DirtyEpoch(d.data) ^ pal_hash;
        if (sig != tx.sig || !same) {
            tx.sig = UploadTexture(tx, p, pal_va ? colours : nullptr) ? sig : 0;  // a failed one is tried again
            if (again && !tx.rewritten) {
                tx.rewritten = true;
                LOG_FIRST(16, "vulkan: texture %08X rewritten within a frame: checked on every draw from now on", d.data);
            }
        }'''),
    ],
}


def main():
    root = pathlib.Path(sys.argv[1])
    check = '--check' in sys.argv
    ok = True
    for rel, edits in EDITS.items():
        f = root / rel
        raw = f.read_bytes().decode('utf-8')
        crlf = '\r\n' in raw
        text = raw.replace('\r\n', '\n')
        for i, (old, new) in enumerate(edits):
            n = text.count(old)
            if n != 1:
                print(f'{rel}: edit {i + 1} matches {n} times')
                ok = False
                continue
            text = text.replace(old, new)
        print(f'{rel}: {len(edits)} edits match' if ok else f'{rel}: problems')
        if ok and not check:
            f.write_bytes((text.replace('\n', '\r\n') if crlf else text).encode('utf-8'))
    print('check only, nothing written' if check else ('written' if ok else 'NOT written'))
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()

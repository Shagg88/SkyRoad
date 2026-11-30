"""SDK patch 0023: GameInfo.file_data, a game hook that sees the bytes of each plain read.

After NtReadFile reads into one buffer (not the page-list form), file_data(name, offset, data, length) is called with
the file's Xbox name, the offset in the file the data came from, a host pointer to the bytes and how many were read.
A game can change them in place (Crimson Skies: menu text inside data.zip). Null: nothing changes.
Usage: python patch_0023_file_data_hook.py <sdk/runtime> [--check]
"""
import sys, pathlib

EDITS = {
    'app/app.h': [
        ('''    void (*file_read)(const char* name) = nullptr;    // each read from a file (any thread): a game's movie streaming
''', '''    void (*file_read)(const char* name) = nullptr;    // each read from a file (any thread): a game's movie streaming
    // the bytes of each plain read (patch 0023): file name, offset in the file, the data (may be changed), length
    void (*file_data)(const char* name, uint64_t offset, uint8_t* data, uint32_t length) = nullptr;
'''),
    ],
    'kernel/files.cpp': [
        ('''    uint32_t r = Transfer(a, false, pages);
    auto f = FileFromHandle(a[0]);
    CountRead(WorkNow() - t, a[6], f ? f->xbox : std::string());
    if (f && app::kGame.file_read) app::kGame.file_read(f->xbox.c_str());
    return r;''', '''    auto f = FileFromHandle(a[0]);
    uint64_t at = 0;
    if (f && app::kGame.file_data && !pages) {
        std::lock_guard<std::mutex> lock(f->io);
        at = a[7] ? R64(a[7]) : ~0ull;  // ByteOffset, else (or -2: FILE_USE_FILE_POINTER_POSITION) the position
        if (at >= ~1ull) at = f->pos;
    }
    uint32_t r = Transfer(a, false, pages);
    CountRead(WorkNow() - t, a[6], f ? f->xbox : std::string());
    if (f && app::kGame.file_read) app::kGame.file_read(f->xbox.c_str());
    if (f && app::kGame.file_data && !pages && r == kSuccess && a[4]) {  // patch 0023
        uint32_t got = R32(a[4] + 4);  // IoStatusBlock.Information
        if (got && got <= a[6]) app::kGame.file_data(f->xbox.c_str(), at, static_cast<uint8_t*>(HostPtr(a[5])), got);
    }
    return r;'''),
    ],
}


def main():
    root = pathlib.Path(sys.argv[1])
    check = '--check' in sys.argv
    ok = True
    out = {}
    for name, edits in EDITS.items():
        f = root / name
        raw = f.read_bytes().decode('utf-8')
        crlf = '\r\n' in raw
        text = raw.replace('\r\n', '\n')
        for old, new in edits:
            n = text.count(old)
            print(f'{name}: {n} match: {old.strip().splitlines()[0][:70]}')
            ok &= n == 1
            text = text.replace(old, new)
        out[f] = (text.replace('\n', '\r\n') if crlf else text).encode('utf-8')
    if not ok:
        sys.exit(1)
    if not check:
        for f, b in out.items():
            f.write_bytes(b)
    print('check only, nothing written' if check else 'written')


if __name__ == '__main__':
    main()

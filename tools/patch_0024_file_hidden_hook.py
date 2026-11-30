"""SDK patch 0024: GameInfo.file_hidden, a game hook that makes a file look missing.

file_hidden(name) is asked with the Xbox name of each file the game opens (NtCreateFile for an existing file, NtOpenFile);
true answers "not found" (STATUS_OBJECT_NAME_NOT_FOUND) as if the file were not on the disc. Crimson Skies: the intro
logo films, when the player skips them. Null: nothing is hidden.
Usage: python patch_0024_file_hidden_hook.py <sdk/runtime> [--check]
"""
import sys, pathlib

EDITS = {
    'app/app.h': [
        ('''    void (*file_data)(const char* name, uint64_t offset, uint8_t* data, uint32_t length) = nullptr;
''', '''    void (*file_data)(const char* name, uint64_t offset, uint8_t* data, uint32_t length) = nullptr;
    // true: the file looks missing to the game (patch 0024), asked as each file is opened
    bool (*file_hidden)(const char* name) = nullptr;
'''),
    ],
    'kernel/files.cpp': [
        ('''    std::string name = ObjectName(attrs, &root);
    if (disposition == 1 || disposition == 3)
        if (FileData m = Provided(name, root)) return OpenInMemory(std::move(m), name, handle_out, iosb, options);''',
         '''    std::string name = ObjectName(attrs, &root);
    if ((disposition == 1 || disposition == 3) && app::kGame.file_hidden && app::kGame.file_hidden(name.c_str())) {
        IoStatus(iosb, kObjectNameNotFound, 5);  // patch 0024: the game hides this one
        return kObjectNameNotFound;
    }
    if (disposition == 1 || disposition == 3)
        if (FileData m = Provided(name, root)) return OpenInMemory(std::move(m), name, handle_out, iosb, options);'''),
        ('''    std::string name = ObjectName(attrs, &root);
    if (FileData m = Provided(name, root)) return OpenInMemory(std::move(m), name, handle_out, iosb, options);
    Target t = Resolve(name, root);
    if (t.disc) return OpenOnDisc(t.entry, name, handle_out, iosb, 1, options);''',
         '''    std::string name = ObjectName(attrs, &root);
    if (app::kGame.file_hidden && app::kGame.file_hidden(name.c_str())) {
        IoStatus(iosb, kObjectNameNotFound, 5);  // patch 0024: the game hides this one
        return kObjectNameNotFound;
    }
    if (FileData m = Provided(name, root)) return OpenInMemory(std::move(m), name, handle_out, iosb, options);
    Target t = Resolve(name, root);
    if (t.disc) return OpenOnDisc(t.entry, name, handle_out, iosb, 1, options);'''),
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

r"""SDK patch 0004, diagnostic mode (XBE_DIAG=1), applied to our sdk copy only:
  1 log.cpp       every line is flushed at once, so a killed or crashed run keeps its whole log
  2 dispatch.cpp  traced calls also show any argument that points at text, e.g. a file name: "d:\x.bin"
  3 files.cpp     every directory listing is logged: folder, pattern, how many entries matched
Each edit must match exactly once or nothing is written. Usage: python patch_0004_diag.py <sdk/runtime> [--check]"""
import os, sys

EDITS = {
    'core/log.cpp': [(
        '        if (lv >= Level::Warn) std::fflush(g_file);',
        '        // XBE_DIAG: flush every line, so a run that is killed or crashes keeps its whole log\n'
        '        static const bool diag = std::getenv("XBE_DIAG") != nullptr;\n'
        '        if (lv >= Level::Warn || diag) std::fflush(g_file);')],
    'cpu/dispatch.cpp': [(
        'uint32_t x86_trace(X86Context& ctx, uint32_t va, uint32_t ret) {\n'
        '    using kernel::R32;\n'
        '    if (!ret) {\n'
        '        ret = R32(ctx.esp);\n'
        '        LOGI("trace %08X from %08X (%08X, %08X, %08X, %08X) ecx %08X", va, ret, R32(ctx.esp + 4), R32(ctx.esp + 8),\n'
        '             R32(ctx.esp + 12), R32(ctx.esp + 16), ctx.ecx);',
        '// an argument that points at printable text (3 or more characters), quoted; empty otherwise\n'
        'static std::string TraceText(uint32_t p) {\n'
        '    std::string s;\n'
        '    for (uint32_t i = 0; i < 120; i++) {\n'
        '        if (!mem::IsCommitted(p + i)) return {};\n'
        '        uint8_t c = *reinterpret_cast<uint8_t*>(kernel::HostPtr(p + i));\n'
        '        if (!c) break;\n'
        '        if (c < 0x20 || c > 0x7E) return {};\n'
        '        s += char(c);\n'
        '    }\n'
        '    return s.size() >= 3 ? " \\"" + s + "\\"" : std::string();\n'
        '}\n\n'
        'uint32_t x86_trace(X86Context& ctx, uint32_t va, uint32_t ret) {\n'
        '    using kernel::R32;\n'
        '    if (!ret) {\n'
        '        ret = R32(ctx.esp);\n'
        '        std::string text;\n'
        '        for (int i = 1; i <= 4; i++) text += TraceText(R32(ctx.esp + 4 * i));\n'
        '        LOGI("trace %08X from %08X (%08X, %08X, %08X, %08X) ecx %08X%s", va, ret, R32(ctx.esp + 4), R32(ctx.esp + 8),\n'
        '             R32(ctx.esp + 12), R32(ctx.esp + 16), ctx.ecx, text.c_str());')],
    'kernel/files.cpp': [(
        '        f->next = 0;\n'
        '        f->listed = true;\n',
        '        f->next = 0;\n'
        '        f->listed = true;\n'
        '        LOG_FIRST(400, "dir %s pattern %s: %zu found", f->entry ? f->entry->name.c_str() : f->host.string().c_str(),\n'
        '                  pat.c_str(), f->entry ? f->disc_entries.size() : f->entries.size());\n')],
}


def main():
    root = sys.argv[1]
    check = '--check' in sys.argv
    out = {}
    for rel, edits in EDITS.items():
        p = os.path.join(root, rel)
        t = open(p, encoding='utf-8', newline='').read()
        crlf = '\r\n' in t
        t = t.replace('\r\n', '\n')
        for old, new in edits:
            n = t.count(old)
            if n != 1:
                sys.exit(f'{rel}: expected 1 match, found {n}: {old.splitlines()[0]!r}')
            t = t.replace(old, new)
        out[p] = t.replace('\n', '\r\n') if crlf else t
        print(f'{rel}: {len(edits)} edit(s) match')
    if check:
        print('check only, nothing written')
        return
    for p, t in out.items():
        open(p, 'w', encoding='utf-8', newline='').write(t)
    print('written')


if __name__ == '__main__':
    main()

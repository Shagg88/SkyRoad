r"""SDK patch 0010, diagnostics, our sdk copy only:
  1 dispatch.cpp  traced calls show six arguments, not four (Lock2DSurface's lock flags are its sixth)
  2 d3d12.cpp     a frame capture names, for each texture a draw reads, a hash of its bytes as the draw read them
                  (h########): two draws of one texture with the same hash drew the same picture
Applies after 0004. Usage: python patch_0010_diag2.py <sdk/runtime> [--check]"""
import os, sys

EDITS = {
    'cpu/dispatch.cpp': [(
        '        for (int i = 1; i <= 4; i++) text += TraceText(R32(ctx.esp + 4 * i));\n'
        '        LOGI("trace %08X from %08X (%08X, %08X, %08X, %08X) ecx %08X%s", va, ret, R32(ctx.esp + 4), R32(ctx.esp + 8),\n'
        '             R32(ctx.esp + 12), R32(ctx.esp + 16), ctx.ecx, text.c_str());',
        '        for (int i = 1; i <= 4; i++) text += TraceText(R32(ctx.esp + 4 * i));\n'
        '        LOGI("trace %08X from %08X (%08X, %08X, %08X, %08X, %08X, %08X) ecx %08X%s", va, ret, R32(ctx.esp + 4),\n'
        '             R32(ctx.esp + 8), R32(ctx.esp + 12), R32(ctx.esp + 16), R32(ctx.esp + 20), R32(ctx.esp + 24), ctx.ecx,\n'
        '             text.c_str());')],
    'gpu/d3d12.cpp': [(
        '        fprintf(cap_, " | t%d %08X fmt %X %ux%u%s%s", i, d.data, d.format, d.width, d.height, tg ? " target" : "",\n'
        '                res ? "" : " unbound");\n',
        '        fprintf(cap_, " | t%d %08X fmt %X %ux%u%s%s h%08X", i, d.data, d.format, d.width, d.height, tg ? " target" : "",\n'
        '                res ? "" : " unbound", uint32_t(Hash(kernel::HostPtr(d.data), TotalSize(d), 0)));\n')],
}


def main():
    root = sys.argv[1]
    out = {}
    for rel, edits in EDITS.items():
        p = os.path.join(root, rel)
        t = open(p, encoding='utf-8', newline='').read()
        crlf = '\r\n' in t
        u = t.replace('\r\n', '\n')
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

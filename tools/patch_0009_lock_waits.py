r"""SDK patch 0009, Direct3D 8 replacement (render thread), our sdk copy only: a lock waits for the draws that read
the texture, as on the console. D3D_BlockOnResource (which every lock without NOOVERWRITE calls) only read back
surfaces the GPU had drawn into; for a texture the GPU only reads it returned at once. With the renderer on its
own thread, Crimson Skies wrote all six menu labels into its one text surface before the render thread drew any
of them, so every item showed the last text (job 028's frame capture: six draws of 8163E000 a frame).
Now BlockOnResource first waits for the draws already recorded that use the resource (by its header) or its
memory (by data address, since a texture and its surface level have different headers over the same bytes).
Usage: python patch_0009_lock_waits.py <sdk/runtime> [--check]"""
import os, sys

EDITS = {
    'gpu/backend.h': [(
        '    virtual void WaitResource(uint32_t /*resource*/) {}\n',
        '    virtual void WaitResource(uint32_t /*resource*/) {}\n'
        '    // the draws already recorded that read this memory (a texture by its data address): done before it returns\n'
        '    virtual void WaitData(uint32_t /*data*/) {}\n')],
    'gpu/render_thread.cpp': [
        ('        for (uint32_t tex : s.textures) Use(tex);\n',
         '        for (uint32_t tex : s.textures) Use(tex);\n'
         '        for (uint32_t tex : s.textures)  // by memory too: a lock may name the texture\'s surface level instead\n'
         '            if (tex) last_use_data_[mem::VirtualFromPhysical(kernel::R32(tex + 4))] = cur_->id;\n'),
        ('    void WaitResource(uint32_t resource) override {\n'
         '        auto it = last_use_.find(resource);\n'
         '        if (it != last_use_.end()) Wait(it->second, WaitFor::Resource, "resource");\n'
         '    }\n',
         '    void WaitResource(uint32_t resource) override {\n'
         '        auto it = last_use_.find(resource);\n'
         '        if (it != last_use_.end()) Wait(it->second, WaitFor::Resource, "resource");\n'
         '    }\n'
         '    void WaitData(uint32_t data) override {\n'
         '        auto it = last_use_data_.find(data);\n'
         '        if (it != last_use_data_.end()) Wait(it->second, WaitFor::Resource, "texture memory");\n'
         '    }\n'),
        ('    std::unordered_map<uint32_t, uint64_t> last_use_;\n',
         '    std::unordered_map<uint32_t, uint64_t> last_use_;\n'
         '    std::unordered_map<uint32_t, uint64_t> last_use_data_;  // the last batch drawing with each texture, by data address\n')],
    'xdk/d3d8.cpp': [(
        '            g_backend->Sync(data, 0);\n'
        '        } else {\n'
        '            g_backend->WaitResource(res);\n',
        '            // the pending GPU reads first (the console blocks until it is done with the resource), then what it drew\n'
        '            g_backend->WaitResource(res);\n'
        '            g_backend->WaitData(data);\n'
        '            g_backend->Sync(data, 0);\n'
        '        } else {\n'
        '            g_backend->WaitResource(res);\n')],
}


def main():
    root = sys.argv[1]
    out = {}
    for rel, edits in EDITS.items():
        p = os.path.join(root, rel)
        t = open(p, encoding='utf-8', newline='').read()
        crlf = '\r\n' in t
        u = t.replace('\r\n', '\n')
        if 'WaitData' in u:
            sys.exit(f'{rel}: already patched')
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

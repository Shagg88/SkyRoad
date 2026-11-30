"""Read an original-Xbox default.xbe and print what Phase 0 needs: certificate, library versions,
sections, code-section hash. Reads the file only. Usage: python xbe_info.py <xbe> [<xbe> ...] [--json out.json]"""
import hashlib, json, struct, sys

ENTRY_KEYS = {'retail': 0xA8FC57AB, 'debug': 0x94859D4B}
THUNK_KEYS = {'retail': 0x5B6D40B6, 'debug': 0xEFB1F152}
SEC_FLAGS = {0x1: 'write', 0x2: 'preload', 0x4: 'exec', 0x8: 'inserted', 0x10: 'head-ro', 0x20: 'tail-ro'}


def u32(b, o): return struct.unpack_from('<I', b, o)[0]
def u16(b, o): return struct.unpack_from('<H', b, o)[0]


def cstr(b, o, limit=260):
    end = b.find(b'\0', o, o + limit)
    return b[o:end if end >= 0 else o + limit].decode('ascii', 'replace')


def wstr(b, o, nchars):
    return b[o:o + nchars * 2].decode('utf-16-le', 'replace').split('\0')[0]


def parse(path):
    b = open(path, 'rb').read()
    if b[:4] != b'XBEH':
        raise ValueError(f'{path}: not an XBE')
    base = u32(b, 0x104)
    hdr_size = u32(b, 0x108)

    def at(addr):  # header-area address -> file offset
        off = addr - base
        if not 0 <= off < hdr_size:
            raise ValueError(f'address {addr:#x} outside headers')
        return off

    info = {'file': path, 'size': len(b), 'sha256_file': hashlib.sha256(b).hexdigest(), 'base': base}
    info['timedate'] = u32(b, 0x114)
    raw_entry, raw_thunk = u32(b, 0x128), u32(b, 0x158)
    kind = 'retail' if 0x10000 <= raw_entry ^ ENTRY_KEYS['retail'] < 0x4000000 else 'debug'
    info['build_kind'] = kind
    info['entry'] = raw_entry ^ ENTRY_KEYS[kind]
    info['kernel_thunk'] = raw_thunk ^ THUNK_KEYS[kind]
    info['tls_addr'] = u32(b, 0x12C)
    dbg = u32(b, 0x14C)
    info['debug_path'] = cstr(b, at(dbg)) if dbg else ''

    c = at(u32(b, 0x118))
    info['cert'] = {
        'timedate': u32(b, c + 4), 'title_id': f'{u32(b, c + 8):08X}', 'title': wstr(b, c + 0x0C, 40),
        'allowed_media': f'{u32(b, c + 0x9C):08X}', 'region': f'{u32(b, c + 0xA0):08X}',
        'ratings': f'{u32(b, c + 0xA4):08X}', 'disk_number': u32(b, c + 0xA8), 'version': u32(b, c + 0xAC),
    }

    libs = []
    n, la = u32(b, 0x160), u32(b, 0x164)
    for i in range(n):
        o = at(la) + 16 * i
        name = b[o:o + 8].rstrip(b'\0').decode('ascii', 'replace')
        major, minor, build, flags = struct.unpack_from('<4H', b, o + 8)
        libs.append({'name': name, 'version': f'{major}.{minor}.{build}', 'qfe': flags & 0x1FFF,
                     'approved': (flags >> 13) & 3, 'debug': bool(flags & 0x8000), 'flags': f'{flags:#06x}'})
    info['libraries'] = libs

    secs, code = [], hashlib.sha256()
    ns, sa = u32(b, 0x11C), u32(b, 0x120)
    for i in range(ns):
        o = at(sa) + 56 * i
        flags, vaddr, vsize, raddr, rsize, name_addr = struct.unpack_from('<6I', b, o)
        name = cstr(b, at(name_addr), 16) if name_addr else ''
        data = b[raddr:raddr + rsize]
        s = {'name': name, 'vaddr': vaddr, 'vsize': vsize, 'raw_size': rsize,
             'flags': [v for k, v in SEC_FLAGS.items() if flags & k], 'sha256': hashlib.sha256(data).hexdigest()}
        if flags & 0x4:
            code.update(name.encode() + b'\0' + data)
        secs.append(s)
    info['sections'] = secs
    info['sha256_code_sections'] = code.hexdigest()
    return info


def report(info):
    c = info['cert']
    out = [f"== {info['file']}",
           f"  title {c['title']!r}  id {c['title_id']}  version {c['version']}  region {c['region']}  disc {c['disk_number']}",
           f"  {info['build_kind']} build, {info['size']:,} bytes, base {info['base']:#x}, entry {info['entry']:#x}",
           f"  debug path: {info['debug_path']}",
           f"  sha256 file:          {info['sha256_file']}",
           f"  sha256 code sections: {info['sha256_code_sections']}",
           '  libraries:']
    for l in info['libraries']:
        out.append(f"    {l['name']:<9} {l['version']:<10} QFE {l['qfe']:<3} approved {l['approved']} {'DEBUG' if l['debug'] else ''}")
    out.append(f"  sections ({len(info['sections'])}):")
    for s in info['sections']:
        out.append(f"    {s['name']:<10} {s['vaddr']:#010x} {s['raw_size']:>9,}  {','.join(s['flags'])}")
    return '\n'.join(out)


if __name__ == '__main__':
    args = sys.argv[1:]
    js = None
    if '--json' in args:
        i = args.index('--json'); js = args[i + 1]; del args[i:i + 2]
    infos = [parse(p) for p in args]
    for i in infos:
        print(report(i)); print()
    if js:
        json.dump(infos, open(js, 'w'), indent=1)

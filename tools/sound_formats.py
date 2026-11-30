"""Identify the audio formats inside the game's sound ZIPs and XACT banks. Reads only.
Usage: python sound_formats.py <extracted game folder> <out.txt>"""
import collections, glob, io, os, struct, sys, zipfile

TAGS = {0x0001: 'PCM', 0x0002: 'MS ADPCM', 0x0011: 'IMA ADPCM', 0x0069: 'Xbox ADPCM', 0x0161: 'WMA',
        0x0055: 'MP3', 0x0166: 'XMA'}


def wav_info(head):
    if head[:4] != b'RIFF' or head[8:12] != b'WAVE':
        return None
    o = 12
    while o + 8 <= len(head):
        cid, size = head[o:o + 4], struct.unpack_from('<I', head, o + 4)[0]
        if cid == b'fmt ':
            tag, ch, rate, _, align, bits = struct.unpack_from('<HHIIHH', head, o + 8)
            return f'{TAGS.get(tag, hex(tag))} {ch}ch {rate}Hz {bits}bit'
        o += 8 + size + (size & 1)
    return 'RIFF/WAVE (no fmt in first bytes)'


def main():
    root, out = sys.argv[1], sys.argv[2]
    lines = []
    for zp in sorted(glob.glob(os.path.join(root, '*sound*.zip')) + glob.glob(os.path.join(root, 'misc.zip'))):
        z = zipfile.ZipFile(zp)
        kinds = collections.Counter(); exts = collections.Counter(); comp = collections.Counter()
        total = 0
        for i in z.infolist():
            if i.is_dir():
                continue
            total += i.file_size
            exts[os.path.splitext(i.filename)[1].lower()] += 1
            comp['stored' if i.compress_type == 0 else f'compressed({i.compress_type})'] += 1
            with z.open(i) as fh:
                head = fh.read(256)
            kinds[wav_info(head) or head[:4].hex()] += 1
        lines.append(f'== {os.path.basename(zp)}: {sum(exts.values())} files, {total / 2**20:,.1f} MB unpacked')
        lines.append('   extensions: ' + ', '.join(f'{k} x{n}' for k, n in exts.most_common()))
        lines.append('   zip storage: ' + ', '.join(f'{k} x{n}' for k, n in comp.items()))
        for k, n in kinds.most_common(8):
            lines.append(f'   {n:>5} x {k}')
        sample = [i.filename for i in z.infolist()][:5]
        lines.append('   e.g. ' + ', '.join(sample))
    for bank in glob.glob(os.path.join(root, '**', '*.xwb'), recursive=True):
        with open(bank, 'rb') as fh:
            h = fh.read(64)
        ver = struct.unpack_from('<I', h, 4)[0]
        lines.append(f'== {os.path.relpath(bank, root)}: XACT wave bank, header version {ver}, {os.path.getsize(bank):,} bytes')
    text = '\n'.join(lines)
    open(out, 'w', encoding='utf-8').write(text)
    print(text)


if __name__ == '__main__':
    main()

# tools/menu_text.tsv -> src/common/menu_text_data.h: the in-game settings menu's words in thirteen languages
# (python tools/menu_text.py tools/menu_text.tsv src/common/menu_text_data.h)
import sys

def c(s):
    out = '"'
    for ch in s:
        if ch in '\\"': out += '\\' + ch
        elif ch == '\n': out += '\\n'
        elif ord(ch) < 0x80: out += ch
        else: out += ''.join('\\x%02X' % b + '""' for b in ch.encode('utf8'))
    return out + '"'

rows = []
for line in open(sys.argv[1], encoding='utf8'):
    line = line.rstrip('\n')
    if not line or line.startswith('#'): continue
    p = [x.replace('\\n', '\n') for x in line.split('\t')]
    if len(p) != 14: sys.exit('menu_text: %d columns in %r' % (len(p), p[0]))
    rows.append(p)
rows.sort(key=lambda p: p[0].encode('utf8'))
for a, b in zip(rows, rows[1:]):
    if a[0] == b[0]: sys.exit('menu_text: twice: %r' % a[0])
with open(sys.argv[2], 'w', encoding='ascii', newline='\n') as f:
    f.write('// made by tools/menu_text.py from tools/menu_text.tsv; sorted by the English (strcmp order)\n#pragma once\n')
    f.write('struct MenuLine { const char* en; const char* tr[13]; };  // fr de es it pt ru pl ja es-419 zh zh-TW ko tr\n')
    f.write('static const MenuLine kMenuLines[] = {\n')
    for p in rows:
        f.write('    {' + c(p[0]) + ', {' + ', '.join(c(x) for x in p[1:]) + '}},\n')
    f.write('};\n')
print('menu_text: %d lines' % len(rows))

#!/usr/bin/env python3
"""tools/game_text/<language>.txt -> src/common/game_text_data.h: the game's text in the languages the game itself
lacks (Spanish, Italian, Brazilian Portuguese, Polish, Russian, Latin American Spanish, Turkish), keyed by the FNV-1a 64 of the English line (UTF-8,
ends trimmed, a player's name as {P}), so no game text is kept here. Run after changing a translation."""
import pathlib
root = pathlib.Path(__file__).resolve().parent.parent
langs = ['es', 'it', 'pt', 'pl', 'ru', 'es419', 'tr']
out = ['// made by tools/game_text.py from tools/game_text/*.txt: do not edit', '#pragma once', '#include <cstdint>', '',
       'namespace cs::text {', 'struct Line { uint64_t hash; const char* text; };']
for l in langs:
    rows = []
    for line in (root / 'tools' / 'game_text' / (l + '.txt')).read_text(encoding='utf-8').splitlines():
        if not line or line.startswith('#'):
            continue
        h, t = line.split('\t', 1)
        if '"' in t:   # the game's text file ends each line at its last quote mark: one inside would cut it (review)
            raise SystemExit('game_text: %s.txt %s has a " in it; use the language\'s own quote marks' % (l, h))
        # UTF-8 bytes; anything past ASCII as octal escapes (no compiler source-encoding question)
        lit = ''.join(chr(b) if 32 <= b < 127 and b not in (34, 92, 63) else '\\%03o' % b for b in t.encode('utf-8'))
        rows.append('    {0x%sull, "%s"},' % (h, lit))
    out.append('inline const Line k_%s[] = {' % l)
    out += rows
    out.append('};')
out.append('}  // namespace cs::text')
(root / 'src' / 'common' / 'game_text_data.h').write_text('\n'.join(out) + '\n', encoding='utf-8')
print('game_text_data.h:', ', '.join(langs))

"""Sort the names still at 0 in game.toml by what the SDK runtime does with them (from its source):
  REQUIRED  listed in an XDK_REQUIRE(...): the runtime stops when the game reaches that code (like XPP_GamepadType)
  REPLACED  the runtime has its own version (HLE_STDCALL/FASTCALL/CDECL/WRAP): while the name is 0 the game's
            original library code runs instead, which is wrong for anything that touches Xbox hardware
  BY ADDRESS used through SYM(name) only (lists, checks)
  UNUSED    not in the runtime at all
Reads only. Usage: python classify_missing.py <game.toml> <sdk/runtime> <out.txt>"""
import os, re, sys


def main():
    cfg, runtime, out = sys.argv[1:4]
    missing, sect = [], None
    for line in open(cfg, encoding='utf-8'):
        s = line.strip()
        if s.startswith('['):
            sect = s
        elif sect in ('[symbols]', '[data]'):
            m = re.match(r'([A-Za-z_][\w@?$]*)\s*=\s*0\b(?!x)', s)
            if m:
                missing.append(m.group(1))
    src = ''
    for root, _, files in os.walk(runtime):
        for f in files:
            if f.endswith(('.cpp', '.h')):
                src += open(os.path.join(root, f), encoding='utf-8', errors='replace').read() + '\n'
    required = set()
    for block in re.findall(r'XDK_REQUIRE\((.*?)\);', src, re.S):
        required |= set(re.findall(r'XDK_(?:DATA|FUNC|SYM)\((\w+)\)', block))
    replaced = set(re.findall(r'HLE_(?:STDCALL|FASTCALL|CDECL|WRAP)\((\w+)', src))
    byaddr = set(re.findall(r'\b(?:SYM|GUEST|GUEST_ORIG|HAS)\((\w+)\)', src)) | set(re.findall(r'\bHAS_(\w+)', src))
    groups = {'REQUIRED': [], 'REPLACED': [], 'BY ADDRESS': [], 'UNUSED': []}
    for n in missing:
        k = 'REQUIRED' if n in required else 'REPLACED' if n in replaced else 'BY ADDRESS' if n in byaddr else 'UNUSED'
        groups[k].append(n)
    rep = [f'{len(missing)} names at 0 in {os.path.basename(cfg)}']
    for k, v in groups.items():
        rep.append(f'{k} ({len(v)}): ' + ' '.join(sorted(v)))
    open(out, 'w').write('\n'.join(rep) + '\n')
    print('\n'.join(rep))


if __name__ == '__main__':
    main()

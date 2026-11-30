"""Crimson Skies (JP, recomp) save editor.

CrimsonData.txt = "name=value\n" lines, a 0x00 byte, then a 20-byte signature:
HMAC-SHA1(key = 16 zero bytes, everything before the signature incl. the 0x00).
(Found by matching a real save from job 035; zero key because our kernel's XboxHDKey is zero.)

  python save_tool.py show  CrimsonData.txt
  python save_tool.py set   CrimsonData.txt out.txt NAME=VALUE ...
  python save_tool.py full  CrimsonData.txt out.txt      # the 100% preset
  python save_tool.py check CrimsonData.txt               # signature OK?
"""
import hashlib, hmac, re, sys

KEY = bytes(16)


def load(path):
    d = open(path, 'rb').read()
    i = d.index(b'\0')
    body, sig = d[:i + 1], d[i + 1:]
    pairs = [l.split('=', 1) for l in body[:-1].decode('latin-1').split('\n') if l]
    return pairs, body, sig


def sign(body):
    return hmac.new(KEY, body, hashlib.sha1).digest()


def save(pairs, path):
    body = ''.join(f'{k}={v}\n' for k, v in pairs).encode('latin-1') + b'\0'
    open(path, 'wb').write(body + sign(body))


# 100% preset: every finished/unlocked flag on. Story "status"/"counter"/"state" values are
# left alone because they are step counters, not yes/no (guessing them could break a level).
ON = re.compile(r'(_done|complete|compleate|Complete|Done|_Boss|UPGRADE\d+|^g_PF_|_unlock_|'
                r'_open_for_business|_destroyed|_silenced|_saved_town|_Scouting\d?|^g_SH_|^g_CH_|'
                r'^g_LC\d?_|^g_AX_(Maria|Navajo)$|^g_Final_Boss$|^g_unlockdifficulty$)', re.I)
SKIP = re.compile(r'(status|counter|state|_count|Volume|BestTime|^g_SH_informant$)', re.I)
SET = {'g_SPLevelsUnlocked': '99', 'g_SPPlanesUnlocked': '99', 'g_MPPlanesUnlocked': '99',
       'g_Unlocked_Planes': '99', 'g_Player0UpgradeTokens': '99'}


def full(pairs):
    out = []
    for k, v in pairs:
        if k in SET:
            v = SET[k]
        elif v in ('0', '1') and ON.search(k) and not SKIP.search(k):
            v = '1'
        out.append([k, v])
    return out


def main(a):
    if a[0] == 'show':
        for k, v in load(a[1])[0]:
            print(f'{k}={v}')
    elif a[0] == 'check':
        _, body, sig = load(a[1])
        print('signature OK' if sign(body) == sig else 'signature BAD')
    elif a[0] == 'full':
        p = full(load(a[1])[0])
        save(p, a[2])
        print('wrote', a[2])
    elif a[0] == 'set':
        p = load(a[1])[0]
        d = dict((k, i) for i, (k, _) in enumerate(p))
        for kv in a[3:]:
            k, v = kv.split('=', 1)
            if k in d:
                p[d[k]][1] = v
            else:
                p.append([k, v])
        save(p, a[2])
        print('wrote', a[2])


if __name__ == '__main__':
    main(sys.argv[1:])

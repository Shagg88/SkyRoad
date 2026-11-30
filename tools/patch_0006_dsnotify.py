r"""SDK patch 0006, DirectSound (replaced by the host under our boundary), our sdk copy only:
IDirectSoundBuffer_SetNotificationPositions. Crimson Skies streams sound through a buffer split in halves and
asks to be told (events) when the play cursor reaches each half; the Athelas games never did, so the SDK had
no replacement and the game's own console code ran on a host buffer and crashed (job 020). The mixer now
signals each event whose offset the play cursor passed, and the stop events (DSBPN_OFFSETSTOP).
Usage: python patch_0006_dsnotify.py <sdk/runtime> [--check]"""
import os, sys

EDITS = [
    ('#ifndef SYM_IDirectSoundStream_SetEG\n',
     '#ifndef SYM_IDirectSoundBuffer_SetNotificationPositions\n'
     '#define SYM_IDirectSoundBuffer_SetNotificationPositions FFFFFF0D\n'
     '#define HAS_IDirectSoundBuffer_SetNotificationPositions 0\n'
     '#endif\n'
     '#ifndef SYM_IDirectSoundStream_SetEG\n'),
    ('    int16_t decoded[65 * 8];\n',
     '    int16_t decoded[65 * 8];\n'
     '    // SetNotificationPositions: byte offset (0xFFFFFFFF = on stop), event handle\n'
     '    std::vector<std::pair<uint32_t, uint32_t>> notify;\n'),
    ('void Render(float* out, uint32_t frames) {\n',
     '// signal each notification event whose byte offset the play cursor passed in this mix (wrapping at the loop),\n'
     '// and the stop events (DSBPN_OFFSETSTOP) when the buffer stopped\n'
     'void Notifications(Voice& v, double from, bool was_playing) {\n'
     '    auto fire = [](uint32_t h) {\n'
     '        if (kernel::ObjectRef o = kernel::FromHandle(h)) kernel::SetEvent(*o);\n'
     '    };\n'
     '    uint32_t b0 = v.play_start + BytesOf(v, uint32_t(from)), b1 = v.play_start + BytesOf(v, uint32_t(v.pos));\n'
     '    bool stopped = was_playing && !v.playing;\n'
     '    for (auto& [off, ev] : v.notify) {\n'
     '        if (off == 0xFFFFFFFFu) {\n'
     '            if (stopped) fire(ev);\n'
     '            continue;\n'
     '        }\n'
     '        bool hit = stopped ? off > b0 : b1 >= b0 ? (off > b0 && off <= b1) : (off > b0 || off <= b1);\n'
     '        if (hit) fire(ev);\n'
     '    }\n'
     '}\n\n'
     'void Render(float* out, uint32_t frames) {\n'),
    ('        if (v.paused || v.sync || (!v.stream && !v.playing)) continue;\n',
     '        if (v.paused || v.sync || (!v.stream && !v.playing)) continue;\n'
     '        const double notify_from = v.pos;\n'
     '        const bool notify_was = v.playing;\n'),
    ('            v.pos += step;\n        }\n    }\n    static const bool stats',
     '            v.pos += step;\n        }\n'
     '        if (!v.stream && !v.notify.empty()) Notifications(v, notify_from, notify_was);\n'
     '    }\n    static const bool stats'),
    ('        SYM(IDirectSoundBuffer_StopEx),\n',
     '        SYM(IDirectSoundBuffer_StopEx), SYM(IDirectSoundBuffer_SetNotificationPositions),\n'),
    ('BUFFER(SetDistanceFactor, 3) { return 0; }\n',
     'BUFFER(SetDistanceFactor, 3) { return 0; }\n'
     '// (this, count, DSBPOSITIONNOTIFY array of {offset, event handle}): signalled by the mixer (Notifications)\n'
     'BUFFER(SetNotificationPositions, 3) {\n'
     '    v.notify.clear();\n'
     '    for (uint32_t i = 0; i < a[1]; i++) v.notify.emplace_back(R32(a[2] + 8 * i), R32(a[2] + 8 * i + 4));\n'
     '    return 0;\n'
     '}\n'),
]


def main():
    p = os.path.join(sys.argv[1], 'xdk', 'dsound.cpp')
    t = open(p, encoding='utf-8', newline='').read()
    crlf = '\r\n' in t
    u = t.replace('\r\n', '\n')
    if 'SetNotificationPositions' in u:
        sys.exit('dsound.cpp: already patched')
    for old, new in EDITS:
        n = u.count(old)
        if n != 1:
            sys.exit(f'dsound.cpp: expected 1 match, found {n}: {old.splitlines()[0]!r}')
        u = u.replace(old, new)
    print(f'dsound.cpp: {len(EDITS)} edits match')
    if '--check' in sys.argv:
        print('check only, nothing written')
        return
    open(p, 'w', encoding='utf-8', newline='').write(u.replace('\n', '\r\n') if crlf else u)
    print('written')


if __name__ == '__main__':
    main()

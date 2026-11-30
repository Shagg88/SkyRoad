"""SDK patch 0017: a relaunch ends the old process as Shutdown does when Streamline (DLSS) is loaded.

Job 045 (DLSS Quality): DLSS ran in the menus (1280x960 drawn, 1920x1440 shown); at the relaunch into the level the
OLD process crashed 3.5 s later (C0000005 in the driver's downloaded sl.common, NGX\\models\\sl_common_0\\...\\
170_E658703.dll + 0x3E060), in Streamline's own clean-up at exit. kernel::Shutdown already skips DLL clean-up with
sl.interposer.dll loaded (TerminateProcess) for exactly this; Relaunch ended with std::_Exit(0), which runs it.
Usage: python patch_0017_relaunch_sl_exit.py <sdk/runtime> [--check]
"""
import sys, pathlib

OLD = '''    } else {
        LOGE("relaunch: cannot start %s.exe (%lu)", exe, GetLastError());
    }
    std::_Exit(0);
#else'''
NEW = '''    } else {
        LOGE("relaunch: cannot start %s.exe (%lu)", exe, GetLastError());
    }
    // as Shutdown: with Streamline (DLSS) loaded its clean-up at exit crashes, so no DLL clean-up (patch 0017)
    if (GetModuleHandleW(L"sl.interposer.dll")) TerminateProcess(GetCurrentProcess(), 0);
    std::_Exit(0);
#else'''


def main():
    f = pathlib.Path(sys.argv[1]) / 'kernel/boot.cpp'
    check = '--check' in sys.argv
    raw = f.read_bytes().decode('utf-8')
    crlf = '\r\n' in raw
    text = raw.replace('\r\n', '\n')
    n = text.count(OLD)
    print(f'boot.cpp: {n} match')
    if n != 1:
        sys.exit(1)
    text = text.replace(OLD, NEW)
    if not check:
        f.write_bytes((text.replace('\n', '\r\n') if crlf else text).encode('utf-8'))
    print('check only, nothing written' if check else 'written')


if __name__ == '__main__':
    main()

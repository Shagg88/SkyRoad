// the host: window, message loop, crash dumps; the game is described by app::kGame
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <windows.h>
#include <dbghelp.h>
#include <shellapi.h>
#include <timeapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cwchar>
#include <thread>

#include <imgui.h>
#include <backends/imgui_impl_win32.h>

#include "app/app.h"
#include "core/diag.h"
#include "core/input.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "image_symbols.h"
#include "kernel/kernel.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace app {

namespace {

HWND g_hwnd = nullptr;
constexpr UINT kApplyDisplay = WM_APP + 1, kOpenWindow = WM_APP + 2;
bool g_mode_changed = false;
bool g_apply_posted = false;  // a display apply is waiting in the queue or running
// Alt+Enter (Shagg 2026-11-29): this session's flip between a window and the screen; [display] mode as set stays as
// it is, so a save from the in-game menu doesn't keep the flip (review)
bool g_alt_flip = false;
DisplayMode Shown() {
    DisplayMode m = Get().display_mode;
    if (!g_alt_flip) return m;
    return m == DisplayMode::Windowed ? DisplayMode::Borderless : DisplayMode::Windowed;
}

std::filesystem::path LogDir() { return LogFolder(); }

// crash dump in CrashDumps beside the exe, or beside the log when --log puts it elsewhere
LONG WINAPI WriteCrashDump(EXCEPTION_POINTERS* e) {
    // patch 0030 (Crimson Skies, job 207/211): while the old copy waits in kernel::Relaunch for the new one, its game
    // threads still run (on a console they would have stopped), and one of them can read memory the game already let
    // go (exception C0000005 on guest thread 14, the same place every time). The new copy is already running, so the
    // old one ends here quietly: no crash dump, no error for the player.
    if (kernel::g_relaunching) {
        LOGR("relaunch: the old copy stopped while handing over to the new one (a game thread ran on); nothing lost");
        logx::Flush();
        TerminateProcess(GetCurrentProcess(), 0);
    }
    // the dump holds no guest memory: the guest registers and return addresses go to the log
    if (kernel::Thread* t = kernel::Current(); e && t && t->ctx) {
        auto* r = e->ExceptionRecord;
        LOGE("exception %08lX at %p on guest thread %X", r->ExceptionCode, r->ExceptionAddress, t->id);
        if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
            uint64_t va = r->ExceptionInformation[1], g = uint64_t(reinterpret_cast<uintptr_t>(kernel::g_base));
            LOGE("  %s %llX, guest %08llX", r->ExceptionInformation[0] ? "write" : "read", (unsigned long long)va,
                 (unsigned long long)(va - g));
        }
        kernel::LogGuestStack(*t->ctx, 256);
        if (g_crash_note) g_crash_note(t->id);  // what the game was doing on that thread, when it says
    }
    auto dir = Args().log.empty() ? ExeDir() / "CrashDumps" : LogDir() / "CrashDumps";
    CreateDirectoryW(dir.c_str(), nullptr);
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf(name, 64, L"%ls.%04u.%02u.%02u_%02u.%02u.%02u.dmp", kGame.name, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
             t.wSecond);
    HANDLE f = CreateFileW((dir / name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return EXCEPTION_CONTINUE_SEARCH;
    MINIDUMP_EXCEPTION_INFORMATION info{GetCurrentThreadId(), e, FALSE};
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f,
                      MINIDUMP_TYPE(MiniDumpWithDataSegs | MiniDumpWithHandleData | MiniDumpWithThreadInfo |
                                    MiniDumpWithUnloadedModules | MiniDumpWithIndirectlyReferencedMemory),
                      e ? &info : nullptr, nullptr, nullptr);
    CloseHandle(f);
    logx::Flush();
    input::ReleaseAtCrash();  // no controller left rumbling (review 2026-11-27); after the log and dump (review 2026-11-27, second)
    return EXCEPTION_CONTINUE_SEARCH;
}

void DumpThreads() {
    gpu::g_capture = true;
    for (auto& t : kernel::Threads())
        if (t->ctx) {
            LOGI("thread %X", t->id);
            kernel::LogGuestStack(*t->ctx, 32);
        }
}

// window thread only
// the highest refresh rate the screen offers for a size, 0 when it has none
DWORD BestRefresh(const wchar_t* device, DWORD w, DWORD h) {
    DWORD best = 0;
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    for (DWORD i = 0; EnumDisplaySettingsW(device, i, &dm); i++)
        if (dm.dmPelsWidth == w && dm.dmPelsHeight == h && dm.dmBitsPerPel == 32) best = std::max(best, dm.dmDisplayFrequency);
    return best;
}

void ApplyNow() {
    const Settings& s = Get();
    // the chosen screen, read from it alone: its own modes and refresh rates, not the main screen's
    HMONITOR mon = static_cast<HMONITOR>(ScreenMonitor());
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    if (g_mode_changed) {
        ChangeDisplaySettingsExW(mi.szDevice, nullptr, nullptr, 0, nullptr);
        g_mode_changed = false;
        GetMonitorInfoW(mon, &mi);   // the desktop's size again (review: Alt+Enter out of a changed mode)
    }
    Mode out = Output();
    LONG_PTR visible = IsWindowVisible(g_hwnd) ? WS_VISIBLE : 0;  // a window held back for a splash or handover stays so
    DEVMODEW desktop{};
    desktop.dmSize = sizeof(desktop);
    EnumDisplaySettingsW(mi.szDevice, ENUM_REGISTRY_SETTINGS, &desktop);
    // fullscreen at another size or refresh rate switches the screen's mode; the desktop's own mode is no change,
    // switching to it anyway blanks the screen for nothing
    DWORD fw = s.width && s.height ? s.width : desktop.dmPelsWidth, fh = s.width && s.height ? s.height : desktop.dmPelsHeight;
    bool other_size = fw != desktop.dmPelsWidth || fh != desktop.dmPelsHeight;
    DWORD hz = s.refresh ? s.refresh : other_size ? BestRefresh(mi.szDevice, fw, fh) : 0;
    bool other_rate = hz && hz != desktop.dmDisplayFrequency;
    // gamescope (Steam Deck Game Mode, Steam Big Picture on Linux) scales the game itself and owns the screen: a display
    // mode change there does nothing useful, and stepping aside minimized on focus loss could leave the game hidden
    // (Wine / Proton review): the desktop mode is kept
    static const bool gamescope = std::getenv("GAMESCOPE_WAYLAND_DISPLAY") || std::getenv("SteamDeck");
    const DisplayMode shown = Shown();
    if (gamescope && shown == DisplayMode::Fullscreen && (other_size || other_rate))
        LOGR("display: under gamescope (Steam Deck / Steam's Game Mode): the screen's own mode is kept, gamescope scales");
    if (!gamescope && shown == DisplayMode::Fullscreen && (other_size || other_rate)) {
        DEVMODEW dm{};
        dm.dmSize = sizeof(dm);
        dm.dmPelsWidth = fw;
        dm.dmPelsHeight = fh;
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        if (hz) {
            dm.dmDisplayFrequency = hz;
            dm.dmFields |= DM_DISPLAYFREQUENCY;
        }
        LONG r = ChangeDisplaySettingsExW(mi.szDevice, &dm, nullptr, CDS_FULLSCREEN, nullptr);
        if (r != DISP_CHANGE_SUCCESSFUL && hz) {  // a rate the screen does not take: the size alone
            dm.dmFields &= ~DWORD(DM_DISPLAYFREQUENCY);
            r = ChangeDisplaySettingsExW(mi.szDevice, &dm, nullptr, CDS_FULLSCREEN, nullptr);
        }
        g_mode_changed = r == DISP_CHANGE_SUCCESSFUL;
        LOGR("display: %ls %lux%lu at %lu Hz%s", mi.szDevice, fw, fh, hz, g_mode_changed ? "" : " failed, the desktop mode kept");
        GetMonitorInfoW(mon, &mi);
    }
    if (shown == DisplayMode::Windowed) {
        RECT r{0, 0, LONG(out.width), LONG(out.height)};
        // the frame at the window's own scaling (150%, 200%), so the picture inside is the size asked for
        AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForWindow(g_hwnd));
        int w = r.right - r.left, h = r.bottom - r.top;
        const RECT& a = mi.rcWork;
        // (review) a window that doesn't fit the screen's free area (the screen's own size, as Alt+Enter from full
        // screen gives): 80% of that area, the picture's shape kept, so its title bar can be reached
        if (w > a.right - a.left || h > a.bottom - a.top) {
            float k = std::min(0.8f * (a.right - a.left) / std::max(1u, out.width), 0.8f * (a.bottom - a.top) / std::max(1u, out.height));
            r = RECT{0, 0, LONG(out.width * k), LONG(out.height * k)};
            AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForWindow(g_hwnd));
            w = r.right - r.left;
            h = r.bottom - r.top;
        }
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | visible);
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, a.left + (a.right - a.left - w) / 2, a.top + (a.bottom - a.top - h) / 2, w, h,
                     SWP_FRAMECHANGED);
    } else {
        const RECT& m = mi.rcMonitor;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_POPUP | visible);
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED);
    }
    // Windows 11 draws its own thin grey border and rounds the corners of every window, ours too (Shagg 2026-11-29:
    // a grey outline at the screen's edges): none for the borderless / full screen window
    if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
        using SetAttr = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        if (auto set = reinterpret_cast<SetAttr>(reinterpret_cast<void*>(GetProcAddress(dwm, "DwmSetWindowAttribute")))) {
            const bool frameless = shown != DisplayMode::Windowed;
            DWORD colour = frameless ? 0xFFFFFFFEu : 0xFFFFFFFFu;   // DWMWA_COLOR_NONE / DWMWA_COLOR_DEFAULT
            DWORD corner = frameless ? 1u : 0u;                       // DWMWCP_DONOTROUND / DWMWCP_DEFAULT
            set(g_hwnd, 34 /*DWMWA_BORDER_COLOR*/, &colour, sizeof(colour));
            set(g_hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));
        }
    }
    {
        DEVMODEW cur{};
        cur.dmSize = sizeof(cur);
        if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &cur))
            LOGR("display: the screen at %lux%lu, %lu Hz", cur.dmPelsWidth, cur.dmPelsHeight, cur.dmDisplayFrequency);
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    // Alt+Enter is the window switch below, not an Enter for the in-game menu (review)
    const bool alt_enter = (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP || msg == WM_SYSCHAR) &&
                           (wp == VK_RETURN || wp == '\r') && (lp & (1 << 29));
    if (!alt_enter) {
        std::lock_guard lock(UiLock());
        if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;
    }
    if (intptr_t result = 0; OverlayMessage(hwnd, msg, wp, lp, &result)) return result;
    if (intptr_t result = 0; kGame.message && kGame.message(hwnd, msg, wp, lp, &result)) return result;
    switch (msg) {
        case WM_KEYDOWN:
            // M: a frame capture and a thread dump, for testing only (XBE_CAPTURE_DIR set, capture.bat): a player who
            // presses it by accident would otherwise find alarming "error:" lines in the log
            if (wp == 'M' && !(lp & (1 << 30)) && !diag::CaptureDir().empty()) DumpThreads();
            // \, the key above Enter on a US keyboard (VK_OEM_5): a screenshot, once a press
            if (wp == VK_OEM_5 && !(lp & (1 << 30))) gpu::g_screenshot = true;
            // F8: texture packs off and on, to compare; F7: a pair of screenshots, with and without them
            if (wp == VK_F8 && !(lp & (1 << 30))) {
                bool off = !gpu::g_pack_off;
                gpu::g_pack_off = off;
                LOGR("texture packs %s (F8)", off ? "off" : "on");
            }
            if (wp == VK_F7 && !(lp & (1 << 30))) gpu::g_pack_pair = true;
            // ] (VK_OEM_6): the next colour look, as ROTK Fix
            if (wp == VK_OEM_6 && !(lp & (1 << 30))) {
                static const char* const kNames[] = {"original", "film", "vivid", "dark fantasy"};
                uint32_t n = (gpu::g_colour_look + 1) % gpu::kColourLooks;
                gpu::g_colour_look = n;
                LOGR("colour look %s (])", kNames[n]);
            }
            // [ (VK_OEM_4): sharpening off and on, to compare, as ROTK Fix
            if (wp == VK_OEM_4 && !(lp & (1 << 30)) && Get().sharpening) {
                bool off = !gpu::g_sharpen_off;
                gpu::g_sharpen_off = off;
                LOGR("sharpening %s ([)", off ? "off" : "on");
            }
            return 0;
        // Alt+Enter (Shagg 2026-11-29): a window and back to the screen mode it was in, for this session (Shown; the
        // settings file keeps its own); WM_SYSCHAR's Enter is eaten too, or Windows beeps
        case WM_SYSKEYDOWN:
            if (wp == VK_RETURN && (lp & (1 << 29))) {
                if (!(lp & (1 << 30))) {
                    g_alt_flip = !g_alt_flip;
                    LOGR("display: %s (Alt+Enter)", Shown() == DisplayMode::Windowed ? "a window" : "the screen again");
                    PostMessageW(hwnd, kApplyDisplay, 0, 0);
                }
                return 0;
            }
            break;
        case WM_SYSCHAR:
            if (wp == '\r') return 0;
            break;
        case WM_ACTIVATE:
            SetFocus(LOWORD(wp) != WA_INACTIVE);
            if (LOWORD(wp) == WA_INACTIVE) {
                // a changed display mode steps aside for the desktop, minimized, and comes back on return; not while
                // handing over to the next instance, which runs in the same mode
                if (g_mode_changed && !kernel::g_relaunching) {
                    MONITORINFOEXW mi{};
                    mi.cbSize = sizeof(mi);
                    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
                    ChangeDisplaySettingsExW(mi.szDevice, nullptr, nullptr, 0, nullptr);
                    g_mode_changed = false;
                    ShowWindow(hwnd, SW_MINIMIZE);
                }
            } else if (Shown() == DisplayMode::Fullscreen && ((Get().width && Get().height) || Get().refresh) && !g_mode_changed &&
                       IsWindowVisible(hwnd) && !g_apply_posted) {
                // once: restoring the window activates it again from inside the apply, and a second apply switched
                // the mode back and forth, after which presents were not taken for a while (the game stood still
                // until the next alt-tab)
                g_apply_posted = true;
                PostMessageW(hwnd, kApplyDisplay, 0, 0);
            }
            break;
        case kApplyDisplay:
            if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
            ApplyNow();
            g_apply_posted = false;
            return 0;
        case kOpenWindow:
            CloseSplash();
            if (wp) ApplyNow();
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

std::filesystem::path ExeDir() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return std::filesystem::path(p).parent_path();
}

const CommandLine& Args() {
    static const CommandLine c = [] {
        CommandLine c;
        int n = 0;
        wchar_t** v = CommandLineToArgvW(GetCommandLineW(), &n);
        for (int i = 1; v && i < n; i++) {
            std::wstring a = v[i];
            auto next = [&]() -> std::filesystem::path { return i + 1 < n ? std::filesystem::path(v[++i]) : std::filesystem::path(); };
            if (a == L"--game") c.game = next();
            else if (a == L"--config") c.config = next();
            else if (a == L"--textures") c.textures = next();
            else if (a == L"--log") c.log = next();
            else if (a == L"--saves") c.saves = next();
            else if (a == L"--shader-cache") c.shader_cache = next();
            else if (a == L"--screenshots") c.screenshots = next();
            else if (a == L"--instance") c.instance = std::max(0, std::min(8, _wtoi(next().c_str())));
            else if (a == L"--no-dialogs") c.no_dialogs = true;
            else if (a == L"--any-release") c.any_release = true;
            else if (a == L"--version") c.version = true;
            else if (a == L"--describe-settings") c.describe = true;
        }
        if (v) LocalFree(v);
        // relative paths are taken from where the launcher started us, before anything changes the directory
        std::error_code ec;
        for (auto* p : {&c.game, &c.config, &c.textures, &c.log, &c.saves, &c.shader_cache, &c.screenshots})
            if (!p->empty()) *p = std::filesystem::absolute(*p, ec);
        return c;
    }();
    return c;
}

int Instance() { return Args().instance; }

std::filesystem::path TextureDir() { return Args().textures.empty() ? ExeDir() / "textures" : Args().textures; }

std::filesystem::path LogFolder() { return Args().log.empty() ? ExeDir() / "logs" : Args().log.parent_path(); }

std::filesystem::path SavesDir() {
    // started on its own: the saves Athelas keeps beside the exe (saves) when it has played the game, else hdd
    std::error_code ec;
    std::filesystem::path base = !Args().saves.empty()                              ? Args().saves
                                 : std::filesystem::is_directory(ExeDir() / "saves", ec) ? ExeDir() / "saves"
                                                                                      : ExeDir() / "hdd";
    // a second copy for system link tests keeps a disk of its own
    if (Instance() > 1) base += std::to_wstring(Instance());
    return base;
}

std::filesystem::path ScreenshotDir() { return Args().screenshots.empty() ? ExeDir() / "Screenshots" : Args().screenshots; }

std::filesystem::path ShaderCacheDir() {
    return Args().shader_cache.empty() ? ExeDir() / "shadercache" : Args().shader_cache;
}

static std::atomic<int> g_exiting_with{-1};
int ExitingWith() { return g_exiting_with.load(); }

void Fail(int code, const std::wstring& message) {
    std::string narrow;
    int n = WideCharToMultiByte(CP_UTF8, 0, message.c_str(), int(message.size()), nullptr, 0, nullptr, nullptr);
    narrow.resize(size_t(std::max(n, 0)));
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, message.c_str(), int(message.size()), narrow.data(), n, nullptr, nullptr);
    LOGE("Exit (%d): %s", code, narrow.c_str());
    logx::Flush();
    if (!Args().no_dialogs) {
        // the game's full-screen window would cover the box (it is shown from any thread, the renderer's for a lost
        // device): the window hidden first, and the box kept on top
        if (g_hwnd) ShowWindowAsync(static_cast<HWND>(g_hwnd), SW_HIDE);
        MessageBoxW(nullptr, message.c_str(), kGame.short_title, MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
    }
    // as kernel::Shutdown: NVIDIA's Streamline crashes in its own clean-up at exit, so with it loaded no DLL clean-up
    g_exiting_with = code;   // only now (after the box): the renderer's teardown then doesn't wait for a thread the exit ends
    if (kGame.exiting) kGame.exiting();
    logx::Flush();   // its last line kept (review 2026-11-28)
    ach::Flush();
    input::Release();
    std::fflush(nullptr);  // (review 2026-11-27, as kernel::Shutdown)
    // ncnn too, as kernel::Shutdown (review 2026-11-26: an error with the live HUD upscaler on crashed at exit)
    if (GetModuleHandleW(L"sl.interposer.dll") || GetModuleHandleW(L"ncnn.dll")) TerminateProcess(GetCurrentProcess(), UINT(code));
    ExitProcess(UINT(code));
}

void* Window() { return g_hwnd; }

std::recursive_mutex& UiLock() {
    static std::recursive_mutex m;
    return m;
}

void OpenGameWindow(bool apply) { SendMessageW(g_hwnd, kOpenWindow, apply, 0); }

bool FastForward() { return kernel::Speed() > 1; }

namespace {
std::atomic<bool> g_ff_on{false};        // fast forward turned on (F9 in toggle mode, or the controller's combination)
std::atomic<uint32_t> g_game_speed{1};   // SetGameSpeed
}  // namespace

void ToggleFastForward() {
    bool on = !g_ff_on.load();
    g_ff_on = on;
    LOGR("fast forward: %s", on ? "on" : "off");
}

void SetGameSpeed(uint32_t times) { g_game_speed = std::max(1u, std::min(8u, times)); }

void Pace() {
    using clock = std::chrono::steady_clock;
    static clock::time_point next = clock::now();
    // fast forward: F9 held in the game window while it isn't paused (or, with [system] fast_forward_toggle, pressed
    // once to turn it on and again to turn it off); the guest's clocks run faster (kernel::SetSpeed) and the frame
    // limit, the vertical blanks and V-Sync let that many more frames through
    bool f9 = Focused() && (GetAsyncKeyState(VK_F9) & 0x8000);
    static bool f9_was = false;
    // toggle mode switched off from the menu while fast forward was on: off with it, or it would stay on with no F9
    // press left to end it (review of 1.8.0)
    static bool toggle_was = Get().fast_forward_toggle;
    if (toggle_was && !Get().fast_forward_toggle && g_ff_on.load()) ToggleFastForward();
    toggle_was = Get().fast_forward_toggle;
    if (Get().fast_forward_toggle && f9 && !f9_was && !Paused()) ToggleFastForward();
    f9_was = f9;
    bool ff = g_ff_on.load() || (!Get().fast_forward_toggle && f9);
    uint32_t times = 1;
    if (!Paused()) {
        if (ff) times = std::max(2u, std::min(8u, Get().fast_forward_speed));
        // the game's own speed-up (its battles) when fast forward isn't faster
        times = std::max(times, g_game_speed.load());
    }
    static bool told = false;
    if (ff && times > 1 && !told) {
        told = true;
        LOGR("fast forward: %ux (sound off while it runs)", times);
    }
    kernel::SetSpeed(times);
    uint32_t cap = Get().fps_cap * times;
    auto now = clock::now();
    if (!cap) {
        next = now;
        return;
    }
    auto period = std::chrono::nanoseconds(1000000000ull / cap);
    next += period;
    if (next < now - period) next = now;
    // Windows 10 1803 and later: a high resolution timer wakes within about half a millisecond, so only the last
    // quarter millisecond is spun (at 240 fps the 1 ms sleeps left up to 2 ms of each 4 ms frame spinning a core)
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
    static HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (timer) {
        for (;;) {
            auto left = next - clock::now() - std::chrono::microseconds(250);
            if (left <= std::chrono::microseconds(100)) break;
            LARGE_INTEGER due;
            due.QuadPart = -std::max<int64_t>(1, std::chrono::duration_cast<std::chrono::nanoseconds>(left).count() / 100);
            if (!SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE) || WaitForSingleObject(timer, 50) != WAIT_OBJECT_0)
                break;
        }
    }
    while (clock::now() + std::chrono::milliseconds(2) < next) Sleep(1);
    while (clock::now() < next) std::this_thread::yield();
}

}  // namespace app

namespace {

// a line for whoever started us: a launcher's pipe, or the console it was typed in
void Print(const std::string& text) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!out || out == INVALID_HANDLE_VALUE) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) out = GetStdHandle(STD_OUTPUT_HANDLE);
    }
    if (!out || out == INVALID_HANDLE_VALUE) return;
    DWORD written;
    WriteFile(out, text.data(), DWORD(text.size()), &written, nullptr);
}

}  // namespace

#ifdef XBE_PGO_GEN
// a PGO measuring build (XBE_PGO=GEN): the counts so far written every 20 s and at exit, over the same file (a
// killed or crashed run keeps what it measured). LLVM_PROFILE_FILE chooses the file, else <exe>-<pid>.profraw.
extern "C" int __llvm_profile_write_file(void);
extern "C" void __llvm_profile_set_filename(const char*);
namespace {
void PgoStart() {
    static char name[MAX_PATH];
    if (!std::getenv("LLVM_PROFILE_FILE")) {
        char exe[MAX_PATH];
        GetModuleFileNameA(nullptr, exe, MAX_PATH);
        char* dot = std::strrchr(exe, '.');
        if (dot) *dot = 0;
        std::snprintf(name, sizeof name, "%s-%lu.profraw", exe, GetCurrentProcessId());
        __llvm_profile_set_filename(name);
    }
    std::thread([] {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(20));
            __llvm_profile_write_file();
        }
    }).detach();
}
}  // namespace
#endif

// play time (Shagg 2026-11-15, as COGBox and Athelas): the seconds played in all, in play_time.txt beside the exe for
// the launcher to show. Every 15 s each running copy adds 15 to the file, under a named lock: the game starts itself
// again as it loads (handover), so a copy can't keep its own total (a second copy, the --instance tests, adds none)
static void PlayTimeStart() {
    if (app::Instance() > 1) return;
    std::thread([] {
        const std::filesystem::path file = app::ExeDir() / "play_time.txt", part = app::ExeDir() / "play_time.txt.new";
        HANDLE lock = CreateMutexW(nullptr, FALSE, (std::wstring(app::kGame.name) + L"_play_time").c_str());
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(15));
            // the lock, or this round is left out (never written without it, nor released unheld - review)
            const DWORD got = lock ? WaitForSingleObject(lock, 5000) : WAIT_FAILED;
            if (got != WAIT_OBJECT_0 && got != WAIT_ABANDONED) continue;
            unsigned long long v = 0;
            if (FILE* f = _wfopen(file.c_str(), L"r")) {
                if (std::fscanf(f, "%llu", &v) != 1) v = 0;
                std::fclose(f);
            }
            if (FILE* f = _wfopen(part.c_str(), L"w")) {
                std::fprintf(f, "%llu\n", v + 15);
                std::fclose(f);
                MoveFileExW(part.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
            }
            ReleaseMutex(lock);
        }
    }).detach();
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
#ifdef XBE_PGO_GEN
    PgoStart();
#endif
    // a launcher's questions, answered before anything else starts
    if (app::Args().version) {
        Print(std::string(app::kGame.version) + "\n");
        return app::kExitOk;
    }
    if (app::Args().describe) {
        Print(cfg::Describe(app::SettingsList(), app::kGame.presets));
        return app::kExitOk;
    }
    // only through its launcher (Shagg 2026-11-27: "it needs the launcher to start"): the launcher sets XBE_LAUNCHED,
    // and the game's own restart into another image inherits it
    if (app::kGame.launcher) {
        wchar_t v[8] = {};
        if (GetEnvironmentVariableW(L"XBE_LAUNCHED", v, 8) == 0 || std::wcscmp(v, L"1") != 0) {
            if (!app::Args().no_dialogs)
                MessageBoxW(nullptr, (std::wstring(L"Please start ") + app::kGame.launcher + L" to play.").c_str(),
                            app::kGame.short_title, MB_ICONINFORMATION);
            return app::kExitNoLauncher;
        }
    }
    SetUnhandledExceptionFilter(app::WriteCrashDump);
    std::signal(SIGABRT, [](int) { app::WriteCrashDump(nullptr); });
    timeBeginPeriod(1);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // one log a session: a relaunch into another image carries on its predecessor's
    bool relaunched = std::wcsstr(GetCommandLineW(), L"--relaunched") != nullptr;
    std::string log = app::kGame.log;
    if (app::Instance() > 1) log += "-" + std::to_string(app::Instance());
    if (!app::Args().log.empty()) log = app::Args().log.stem().string();
    logx::Init(app::LogDir().string(), log, relaunched);
    app::Load();
    if (app::kGame.init) app::kGame.init();
    if (relaunched && !logx::kVerbose) LOGR("Relaunched: %s", IMAGE_XBE);
    else app::LogSystem();

    app::GameFiles game;
    if (!app::FindGame(game)) return app::kExitNoGame;

    bool splash = app::OpenSplash(), handover = app::StartHandover();

    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = app::WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = app::kGame.name;
    RegisterClassExW(&wc);
    app::g_hwnd = CreateWindowExW(0, wc.lpszClassName, app::kGame.title, WS_POPUP, 0, 0, 1280, 720,
                                  nullptr, nullptr, inst, nullptr);
    // behind a splash the window stays hidden until the game's first frame; handed over, it is set up hidden
    if (handover) {
        app::ApplyNow();
    } else if (!splash) {
        app::ApplyNow();
        ShowWindow(app::g_hwnd, SW_SHOW);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    ImGui_ImplWin32_Init(app::g_hwnd);
    app::OverlayInit();

    input::Init();
    ach::Start();
    discord::Start();
    PlayTimeStart();
    if (app::kGame.window) app::kGame.window(app::g_hwnd);
    if (app::Instance())
        SetWindowTextW(app::g_hwnd, (std::wstring(app::kGame.title) + L" [" + std::to_wstring(app::Instance()) + L"]").c_str());
    if (app::Get().one_core) {
        uint64_t m = app::OneCoreMask();
        kernel::SetGuestAffinity(m);
        LOGR("system: the game's threads on one core (mask %llX)", (unsigned long long)m);
    }
    if (!kernel::Boot(std::move(game.xbe), IMAGE_XBE, game.dir.string(), app::SavesDir().string())) {
        // another version of the game (started anyway after the launcher's warning): say so in plain words, with the
        // exit code the launcher shows in the player's language, not the log's addresses (a Reddit report, 1 Nov)
        if (kernel::g_boot_wrong_release)
            app::Fail(app::kExitWrongRelease,
                      L"This copy of the game is a different version from the one this port was made from, so it can't "
                      L"start. Check that the disc's files are in the folder for that disc (see the README).");
        MessageBoxW(app::g_hwnd, L"The game failed to start, see the log in the logs folder.", app::kGame.short_title,
                    MB_ICONERROR);
        return 1;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (app::g_mode_changed) ChangeDisplaySettingsW(nullptr, 0);
    ach::Flush();
    logx::Flush();
    kernel::Shutdown(0);
}

// Game Demos (Shagg, 2026-11-01: choosing it froze the game). The menu item runs 0x7B820 (US 0x7ACA0, thiscall, one
// argument): it shuts the game's sound and display down (0x7AFB0, 0x3DC50) and launches d:\cdx.xbe, Microsoft's demo
// disc menu. That program is not recompiled, so the SDK refuses the launch ("not recompiled"); the game, already shut
// down, then only shows "Error launching CDX" and stops. Now the item exits the game cleanly (Shagg: "Exit Game"):
// the window is closed as its X button does, so settings and achievements are written as on a normal exit.
// Its label and help line are renamed as data.zip is read (SDK patch 0023's file_data; main_screen.db is stored
// uncompressed, its strings end in 0 and the new ones are shorter, so they are padded with 0).
#include <cctype>
#include <cstdint>
#include <cstring>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

#ifdef _WIN32  // last, and without its min/max macros (they break the SDK headers)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace cs {
void MenuText(const char* name, uint64_t, uint8_t* data, uint32_t length) {
    size_t n = std::strlen(name);
    if (n < 8) return;
    char tail[9] = {};
    for (int i = 0; i < 8; i++) tail[i] = char(std::tolower(static_cast<unsigned char>(name[n - 8 + i])));
    if (std::strcmp(tail, "data.zip") != 0) return;
    static const struct { const char* from; const char* to; } kText[] = {
        {"GAME DEMOS", "EXIT GAME"},
        {"See demonstrations of other Xbox games.", "Close the game and return to Windows."},
    };
    for (const auto& t : kText) {
        size_t fl = std::strlen(t.from) + 1, tl = std::strlen(t.to);  // with the from string's ending 0
        if (length < fl) continue;
        for (uint32_t i = 0; i + fl <= length; i++) {
            if (data[i] != uint8_t(t.from[0]) || std::memcmp(data + i, t.from, fl) != 0) continue;
            std::memset(data + i, 0, fl);
            std::memcpy(data + i, t.to, tl);
            LOGR("game demos: menu text \"%s\" is now \"%s\"", t.from, t.to);
        }
    }
}
}  // namespace cs

namespace {
template <class Ctx>
void NoDemos(Ctx& ctx) {
    LOGR("game demos: used as Exit Game, closing the window");
#ifdef _WIN32
    if (void* w = app::Window()) PostMessageW(static_cast<HWND>(w), WM_CLOSE, 0, 0);
#endif
    ::kernel::Return(ctx, 0, 1);  // thiscall, one stack argument
}
}  // namespace

#ifdef CS_US
X86_FUNC(sub_0007ACA0) { NoDemos(ctx); (void)base; }
#else
X86_FUNC(sub_0007B820) { NoDemos(ctx); (void)base; }
#endif

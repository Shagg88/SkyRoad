// [network] host_upload (Shagg 2026-11-14, from COGBox 0.6.1's release notes: the games' Xbox-era network limits held
// matches back). Crimson Skies plans a match's traffic from the host's upload budget (found 2026-11-14 in both
// default.xbe; the US functions are the same code at other addresses):
//  - 0x1ace10 (US 0x1a87e0): the budget in bit/s: 256,000 on system link (network +0x224 set, +0x228 clear), else the
//    console's measured Xbox Live upload (config +0x11ee8); never under 64,000.
//  - 0x1ace50 (US 0x1a8820), thiscall: 1 when this+0xf4 bytes a second are past the budget (the debug overlay's
//    colour).
//  - 0x1aceb0 (US 0x1a8880), stdcall (plan*, players): fills {budget, players sent to in full, send rate, overloaded}.
//    Per player 3,840 bit/s; at 256,000 a match of 15 or 16 sends to only 13 of the others in full.
// What the review of 2026-11-14 found the game does with them on system link: almost nothing. The rate adjuster
// (0x1ae2a0) and the send rate's reader (0x1ae266) run only online (Xbox Live), the overloaded flag only shows Xbox
// Live's quality warning, and 0x1ace50 only colours the debug overlay. The one use on system link: 0x1a5a6c asks the
// plan for 16 players and keeps "sent to in full" (0x1b13d0: max(1, full/15 * 15)), which this raises from 13 to 15.
// So the setting matters only in matches of 15 or 16 players, if at all; the log line "plan for 16 players: 15 sent
// to in full" in a system link match shows that it took. 0 (the default) leaves the game as it is.
#include <algorithm>
#include <cstdint>

#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

namespace cs {
extern uint32_t g_host_upload;  // game_info.cpp, kbit/s; 0 the game's own 256
}

using kernel::R32;

namespace {

#ifdef CS_US
constexpr uint32_t kGame = 0x3219C8;
#else
constexpr uint32_t kGame = 0x326B68;
#endif
constexpr uint32_t kLanBudget = 256000;  // the game's own, bit/s

// the new budget when the game is on its system link branch and a setting is made; 0 otherwise
uint32_t Budget() {
    uint32_t kbps = cs::g_host_upload;
    if (!kbps) return 0;
    uint32_t game = R32(kGame);
    if (!game) return 0;
    uint32_t net = R32(game + 0x100);
    if (!net || !R32(net + 0x224) || kernel::G<uint8_t>(net + 0x228)) return 0;
    uint32_t b = std::min(kbps, 100000u) * 1000;   // a hand-edited file's number can't wrap round (review)
    static bool told = false;
    if (!told) {
        told = true;
        LOGR("network: host upload budget %u kbit/s (the game's own: 256)", kbps);
    }
    return b < 64000 ? 64000 : b;
}

template <auto Orig, class Ctx, class Base>
void UploadBudget(Ctx& ctx, Base base) {
    Orig(ctx, base);
    if (uint32_t b = Budget(); b && ctx.eax == kLanBudget) ctx.eax = b;
}

template <auto Orig, class Ctx, class Base>
void PastBudget(Ctx& ctx, Base base) {
    uint32_t self = ctx.ecx;
    Orig(ctx, base);
    if (uint32_t b = Budget(); b && self) ctx.eax = R32(self + 0xf4) * 8 >= b ? 1 : 0;
}

// the game's plan worked out again with the new budget, step by step as 0x1aceb0 does (unsigned as there)
template <auto Orig, class Ctx, class Base>
void Plan(Ctx& ctx, Base base) {
    uint32_t out = R32(ctx.esp + 4);
    int32_t players = int32_t(R32(ctx.esp + 8));
    Orig(ctx, base);
    uint32_t b = Budget();
    if (!b || !out) return;
    int32_t n = players >= 16 ? 16 : players <= 0 ? 0 : players;
    uint32_t full = b * 20 / 100 / 3840;
    uint32_t last = uint32_t(n) - 1;
    uint32_t low = full >= last ? last : full;
    if (low <= 1) full = 1;
    else if (full >= last) full = last;
    if (n <= 4) full = last;
    else if (n <= 8 && full <= 2) full = 2;
    uint32_t reserved = full * 0xF00;
    if (reserved >= b) reserved = b;
    uint32_t steps = (b - reserved) / 5968;
    uint32_t hz = steps < 15 ? 8 : steps < 30 ? 15 : 30;
    bool over = n > 4 && hz * 5968 + reserved > b * 80 / 100;
    kernel::W32(out, b);
    kernel::W32(out + 4, full);
    kernel::G<uint8_t>(out + 0xC) = over ? 1 : 0;
    static int told = 0;
    if (told < 3 && n > 1) {
        told++;
        LOGR("network: plan for %d players: %u sent to in full, %u updates a second%s", n, full, hz, over ? ", overloaded" : "");
    }
}

}  // namespace

#ifdef CS_US
X86_EXTERN_FUNC(__imp__sub_001A87E0);
X86_FUNC(sub_001A87E0) { UploadBudget<__imp__sub_001A87E0>(ctx, base); }
X86_EXTERN_FUNC(__imp__sub_001A8820);
X86_FUNC(sub_001A8820) { PastBudget<__imp__sub_001A8820>(ctx, base); }
X86_EXTERN_FUNC(__imp__sub_001A8880);
X86_FUNC(sub_001A8880) { Plan<__imp__sub_001A8880>(ctx, base); }
#else
X86_EXTERN_FUNC(__imp__sub_001ACE10);
X86_FUNC(sub_001ACE10) { UploadBudget<__imp__sub_001ACE10>(ctx, base); }
X86_EXTERN_FUNC(__imp__sub_001ACE50);
X86_FUNC(sub_001ACE50) { PastBudget<__imp__sub_001ACE50>(ctx, base); }
X86_EXTERN_FUNC(__imp__sub_001ACEB0);
X86_FUNC(sub_001ACEB0) { Plan<__imp__sub_001ACEB0>(ctx, base); }
#endif

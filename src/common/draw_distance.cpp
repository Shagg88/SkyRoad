// [graphics] draw_distance (Shagg, 2026-11-05: things popping in in the distance). The level's far clip distance,
// "BackClipDist" (default 5000), is read from the level settings by 0x48290 (US 0x47C50, thiscall) into this+0x68
// (FrontClipDist into +0x64). After it runs, +0x68 is multiplied by the setting (percent). Read each level load.
#include <cstdint>
#include <cstring>

#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

namespace cs {
extern uint32_t g_draw_distance;  // game_info.cpp, percent: 100 the original
}

namespace {
template <auto Orig, class Ctx, class Base>
void LoadClip(Ctx& ctx, Base base) {
    uint32_t self = ctx.ecx;
    Orig(ctx, base);
    uint32_t pct = cs::g_draw_distance;
    if (pct <= 100 || !self) return;
    uint32_t raw = kernel::R32(self + 0x68);
    float d;
    std::memcpy(&d, &raw, 4);
    if (!(d > 0.0f && d < 1.0e7f)) return;
    float nd = d * float(pct) / 100.0f;
    std::memcpy(&raw, &nd, 4);
    kernel::W32(self + 0x68, raw);
    LOGR("draw distance: %.0f -> %.0f (%u%%)", d, nd, pct);
}
}  // namespace

#ifdef CS_US
X86_EXTERN_FUNC(__imp__sub_00047C50);
X86_FUNC(sub_00047C50) { LoadClip<__imp__sub_00047C50>(ctx, base); }
#else
X86_EXTERN_FUNC(__imp__sub_00048290);
X86_FUNC(sub_00048290) { LoadClip<__imp__sub_00048290>(ctx, base); }
#endif

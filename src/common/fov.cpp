// [graphics] fov (Shagg, 2026-11-05): a wider field of view, in degrees added to the original's normal 60.
//
// The game's cameras take their angles from tunables when a plane or a turret is set up, in radians:
//   0xD81B0  (US 0xD5A50,  thiscall) the plane: NormalViewFov +0xB68, BrakeViewFov +0xB6C, BoostViewFov +0xB64,
//            NitroViewFov +0xB70 (it blends between them as you fly)
//   0x10E670 (US 0x10AC40, thiscall) another vehicle: NormalViewFov +0xB48
//   0x113040 (US 0x110080, thiscall) a turret camera: ViewFov +0xB24
// After each of those runs, every angle there is widened by the same ratio (the tangent of half the angle times
// tan((60 + extra) / 2) / tan(30)), so boost and brake keep their feel and nothing compounds: the game sets the
// fields afresh each time. The picture, the view box (view_cull.cpp) and the HUD's world markers all follow the
// game's own camera, so they stay in step; widescreen's Hor+ is on top of it.
#include <cmath>
#include <cstdint>
#include <cstring>

#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

namespace cs {
extern uint32_t g_fov_extra;  // game_info.cpp: degrees added to 60, 0 the original
}

namespace {
float Widened(float a, double k) {
    if (!(a > 0.01f && a < 3.0f)) return a;  // not an angle in radians: left alone
    double w = 2.0 * std::atan(std::tan(a / 2.0) * k);
    return float(std::fmin(w, 150.0 * 3.14159265358979 / 180.0));
}

void Widen(uint32_t self, const uint32_t* offsets, int n, const char* what) {
    uint32_t extra = cs::g_fov_extra;
    if (!extra || !self) return;
    const double deg = 3.14159265358979 / 180.0;
    double k = std::tan((60.0 + extra) / 2.0 * deg) / std::tan(30.0 * deg);
    for (int i = 0; i < n; i++) {
        uint32_t raw = kernel::R32(self + offsets[i]);
        float a;
        std::memcpy(&a, &raw, 4);
        float w = Widened(a, k);
        std::memcpy(&raw, &w, 4);
        kernel::W32(self + offsets[i], raw);
        if (i == 0) LOGR("fov: %s %.1f -> %.1f degrees (+%u at 60)", what, a / deg, w / deg, extra);
    }
}

const uint32_t kPlane[] = {0xB68, 0xB6C, 0xB64, 0xB70};
const uint32_t kVehicle[] = {0xB48};
const uint32_t kTurret[] = {0xB24};

template <auto Orig, const uint32_t* Off, int N, class Ctx, class Base>
void SetUp(Ctx& ctx, Base base, const char* what) {
    uint32_t self = ctx.ecx;
    Orig(ctx, base);
    Widen(self, Off, N, what);
}
}  // namespace

#ifdef CS_US
X86_EXTERN_FUNC(__imp__sub_000D5A50);
X86_EXTERN_FUNC(__imp__sub_0010AC40);
X86_EXTERN_FUNC(__imp__sub_00110080);
X86_FUNC(sub_000D5A50) { SetUp<__imp__sub_000D5A50, kPlane, 4>(ctx, base, "plane"); }
X86_FUNC(sub_0010AC40) { SetUp<__imp__sub_0010AC40, kVehicle, 1>(ctx, base, "vehicle"); }
X86_FUNC(sub_00110080) { SetUp<__imp__sub_00110080, kTurret, 1>(ctx, base, "turret"); }
#else
X86_EXTERN_FUNC(__imp__sub_000D81B0);
X86_EXTERN_FUNC(__imp__sub_0010E670);
X86_EXTERN_FUNC(__imp__sub_00113040);
X86_FUNC(sub_000D81B0) { SetUp<__imp__sub_000D81B0, kPlane, 4>(ctx, base, "plane"); }
X86_FUNC(sub_0010E670) { SetUp<__imp__sub_0010E670, kVehicle, 1>(ctx, base, "vehicle"); }
X86_FUNC(sub_00113040) { SetUp<__imp__sub_00113040, kTurret, 1>(ctx, base, "turret"); }
#endif

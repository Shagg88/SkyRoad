// Crimson Skies (US, version 1): the chase camera's sway at frame rates above the console's (issue #1: "the plane wobbles more
// the higher the frame rate").
//
// Found in default.xbe by this project (2026-12-03, no emulator involved):
//  - 0x626B0 (cdecl: out, &frequencies, amplitude, phase time) makes a sway vector: three sines of the phase time, scaled
//    to the amplitude. Three callers; two use it as a fixed offset.
//  - The chase camera's update calls it from 0xD41AD (returning to 0xD41B2) and ADDS the vector to its three angles
//    ([this+0xB24], +0xB28, +0xB2C), once per game update, while the restoring pull works by the frame's time.
//    At 30 fps that is 30 pushes a second, the sway the game was tuned for; at 144 fps, 144 pushes a second.
//  - The frame's time in seconds is the float at 0x3219BC (0 when paused).
//
// The fix: when the frame rate isn't the console's 30, that one call's vector is scaled by the frame's time against
// a 30 fps frame (30 x seconds, at most 1), so the same sway reaches the angles per second at any rate. The other
// callers, and 30 fps, are left exactly as they were.
// (TODO #61) [graphics] camera_sway, 0-100%, scales that call's vector too, at 30 fps as well.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

namespace cs {
extern uint32_t g_fps;  // game_info.cpp: [graphics] fps (0 = no limit)
extern uint32_t g_camera_sway;  // game_info.cpp: [graphics] camera_sway, percent (TODO #61)
}

X86_EXTERN_FUNC(__imp__sub_000626B0);
X86_FUNC(sub_000626B0) {
    const uint32_t ret = ::kernel::R32(ctx.esp), out = ::kernel::R32(ctx.esp + 4);
    __imp__sub_000626B0(ctx, base);
    if (ret != 0xD41B2) return;
    // (TODO #61) [graphics] camera_sway: the player's share of the sway (100 = the console's), at any frame rate
    const float share = float(std::min<uint32_t>(cs::g_camera_sway, 100)) / 100.0f;
    float k = share;
    if (cs::g_fps != 30) {
        float dt;
        const uint32_t raw = ::kernel::R32(0x3219BC);
        std::memcpy(&dt, &raw, 4);
        if (std::isfinite(dt) && dt > 0) k *= std::min(1.0f, 30.0f * dt);
    }
    if (k == 1.0f) return;
    static bool told = false;
    if (!told) {
        told = true;
        LOGR("camera: chase-camera sway scaled (%u%% of the original; above 30 fps each push is also 30 x the frame's seconds)",
             cs::g_camera_sway);
    }
    for (uint32_t i = 0; i < 3; i++) {
        float v;
        const uint32_t w = ::kernel::R32(out + 4 * i);
        std::memcpy(&v, &w, 4);
        v *= k;
        uint32_t back;
        std::memcpy(&back, &v, 4);
        ::kernel::W32(out + 4 * i, back);
    }
}

// Crimson Skies (US, version 1): frame rate. The same as src/game/framerate.cpp, the Japanese one, at the US
// addresses (tools\port_addresses.py: 0x132F60 -> 0x12FB70, 0x133770 -> 0x130380, 0x133A2D -> 0x13063D).
// Crimson Skies: frame rate ([graphics] fps: 30 the console's, 60, 90, 120, 144, 180, or 0 for no limit).
//
// Found in default.xbe (2026-11-01, no emulator involved):
//  - 0x133770, before each frame's Swap, loops on the frame timer 0x132F60 until it says the frame is due.
//  - 0x132F60 (thiscall, ecx = the timer at app+8): elapsed = (rdtsc - [t+0x10]) / [t+8] (the 733 MHz tick rate);
//    while the minimum frame time [t] (1/30 s, set at 0x133CC9; 1/25 in PAL) is more than that, it returns 1 (too
//    early); else [t+0x10] = now, [t+0x18] = elapsed in whole milliseconds, and 0.
//  - The game takes [t+0x18] as the frame's time (0x133A2D stores it in [0x326B4C]), so it already moves by real
//    time; the console's 30 fps is only that minimum frame time. CreateDevice asks for presentation interval 1.
//
// At 30 fps the game's own function runs. Any other rate: the same timer with 1/fps as its minimum frame time, and
// the milliseconds keep their fraction from frame to frame.
#include <cmath>
#include <cstdint>
#include <string>
#include <thread>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

namespace cs {
extern uint32_t g_fps;  // game_info.cpp: [graphics] fps
}

using kernel::R32;
using kernel::W32;

X86_EXTERN_FUNC(__imp__sub_0012FB70);
X86_FUNC(sub_0012FB70) {
    static bool told = false;
    const bool unlocked = cs::g_fps != 30;
    if (!told) {
        told = true;
        LOGR("framerate: %s (the console's is 30)", unlocked ? (cs::g_fps ? std::to_string(cs::g_fps).c_str() : "no limit") : "30");
    }
    if (!unlocked) {
        __imp__sub_0012FB70(ctx, base);
        return;
    }
    // the game's own timer, run on the host clock with the chosen minimum frame time. The game asks it twice a
    // frame: before Swap (0x133789, looping while it says too early) and right after the frame (0x133A5C/0x133AFC,
    // where "too early" leaves the frame's time alone); so it must keep saying too early, as the console's does.
    // No limit: 1 ms at least, so that second ask never takes the frame's time.
    const uint32_t t = ctx.ecx;
    const double min_ms = cs::g_fps ? 1000.0 / double(cs::g_fps) : 1.0;
    static int64_t last = ::kernel::GuestNs();  // the guest clock: fast forward counted, pauses left out
    static double carry = 0;
    int64_t now = ::kernel::GuestNs();
    double ms = double(now - last) / 1e6;
    if (ms < min_ms) {
        std::this_thread::yield();  // the caller spins on this; give the core back between asks
        ::kernel::Return(ctx, 1, 0);
        return;
    }
    last = now;
    ms += carry;
    if (ms > 100.0) ms = 100.0;  // a load or a stall: at most a tenth of a second
    double whole = std::floor(ms);
    carry = ms - whole;  // truncated as the console does, a 144 fps frame (6.94 ms) counted 6 and the game ran slow
    // [t+0x10] (the console's last count) is left: only this function and the reset (0x132FD0) use it
    W32(t + 0x18, uint32_t(whole));
    // speed check: the milliseconds handed to the game against the real time, every 5 s (1.000 = right speed)
    static int64_t check_t0 = now;
    static double given = 0;
    static uint64_t frames = 0;
    given += whole;
    frames++;
    if (double span = double(now - check_t0) / 1e6; span >= 5000.0) {
        LOGR("framerate: game time %.3f x real (%.0f ms given in %.0f ms, %llu frames)", given / span, given, span,
             (unsigned long long)frames);
        check_t0 = now;
        given = 0;
        frames = 0;
    }
    ::kernel::Return(ctx, 0, 0);  // thiscall, no stack arguments
    (void)base;
}

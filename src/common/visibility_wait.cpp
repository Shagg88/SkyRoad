// The freeze at a mission's start (play test 2026-11-29: "A Ship without a Captain", both renderers, render thread on
// or off, every new switch off): the game thread spun in 0x936C0 (US; JP 0x94400) for good. Found that day, and
// checked by the reviewer in both default.xbe:
//  - Each light or flare object keeps two visibility tests (0x93520 builds the 0x1C-byte queues: pending indices at
//    +4, count +8; free indices at +0x10, count +0x14). Each frame 0x93470 starts one (BeginVisibilityTest, 0x203850;
//    JP 0x208010) and 0x934C0 asks for the oldest result once (GetVisibilityTestResult, 0x202920; JP 0x2070E0); the
//    pixels it reports, against the object's own count, set how strongly the flare is drawn (0x18BB42 on: none, 0
//    pixels, draws nothing). When no index is free, 0x936C0 waits for the oldest result, calling the same function
//    until it says done.
//  - A test's report: device [0x210BE8] (JP [0x2153E8]), page [device + 0x7D0 + (index >> 8) * 4] (JP 0x7D4), 16 bytes
//    an index (index & 0xFF): +8 the pixels counted, +0xC set to -1 by Begin until the console's GPU writes it. Nothing
//    here writes GPU reports, so no test ever finished: flares never showed, and the third test on an object hung.
// So each test is finished as soon as it begins: everything visible (as the runtime's own visibility tests answer when
// a renderer cannot count, xdk/d3d8.cpp; the game clamps the count to the object's, so the flare shows in full). The
// wait gets the same answer for a test begun before this ran. (With bit 4 of [device+8] set, Begin leaves +0xC as it
// was and so does this: never -1 in practice.)
#include <cstdint>

#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

using kernel::R32;
using kernel::W32;

namespace {
#ifdef CS_US
constexpr uint32_t kDevicePtr = 0x210BE8, kPages = 0x7D0;
#else
constexpr uint32_t kDevicePtr = 0x2153E8, kPages = 0x7D4;
#endif
constexpr uint32_t kVisiblePixels = 640 * 480;

// a pending test's report finished as everything visible; true if it was pending
bool Finish(uint32_t index) {
    const uint32_t dev = R32(kDevicePtr);
    const uint32_t page = dev ? R32(dev + kPages + (index >> 8) * 4) : 0;
    if (!page) return false;
    const uint32_t rep = page + (index & 0xFF) * 16;
    if (R32(rep + 0xC) != 0xFFFFFFFFu) return false;
    W32(rep + 8, kVisiblePixels);
    W32(rep + 0xC, 0);
    return true;
}

// BeginVisibilityTest(index), stdcall: the report finished once the library has set it up
template <auto Orig, class Ctx, class Base>
void Begin(Ctx& ctx, Base base) {
    const uint32_t index = R32(ctx.esp + 4);
    Orig(ctx, base);
    if (Finish(index)) {
        static bool told = false;
        if (!told) { told = true; LOGR("visibility: tests answered as visible (no GPU reports here)"); }
    }
}

// the wait for the oldest test (thiscall, the queue)
template <auto Orig, class Ctx, class Base>
void Wait(Ctx& ctx, Base base) {
    const uint32_t q = ctx.ecx;
    if (q && R32(q + 0x14) == 0 && int32_t(R32(q + 8)) > 0 && Finish(kernel::G<uint16_t>(q + 4))) {
        static int told = 0;
        if (told++ < 3) LOGR("visibility: a waited-for test answered as visible");
    }
    Orig(ctx, base);
}
}  // namespace

#ifdef CS_US
X86_EXTERN_FUNC(__imp__sub_00203850);
X86_FUNC(sub_00203850) { Begin<__imp__sub_00203850>(ctx, base); }
X86_EXTERN_FUNC(__imp__sub_000936C0);
X86_FUNC(sub_000936C0) { Wait<__imp__sub_000936C0>(ctx, base); }
#else
X86_EXTERN_FUNC(__imp__sub_00208010);
X86_FUNC(sub_00208010) { Begin<__imp__sub_00208010>(ctx, base); }
X86_EXTERN_FUNC(__imp__sub_00094400);
X86_FUNC(sub_00094400) { Wait<__imp__sub_00094400>(ctx, base); }
#endif

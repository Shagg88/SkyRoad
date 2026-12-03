// Widescreen pop-in at the sides (Shagg, 2026-11-05): the game decides what to draw with its own view box, built
// from the camera's field of view and the viewport's 4:3 shape; widescreen.cpp widens only the picture (at the GPU),
// so things at the left and right of a 16:9 or 21:9 screen were thrown away until they reached the old 4:3 edge.
//
// Found in both default.xbe (2026-11-05): 0x7BA30 (US 0x7AEB0, thiscall, 2 arguments) builds the view box: from the
// camera (2nd argument) it takes the field of view (+0x44), the viewport rectangle in pixels (ints: left +0x34,
// top +0x38, right +0x3C, bottom +0x40) and the far distance (+0x50), makes the box's corners with the width/height
// ratio and turns them into the planes things are tested against. It is called by the level camera (0x68D60) and
// one other (0x2DB43).
//
// With widescreen on, the viewport is made as much wider as the screen is (around the same centre) only while the
// box is built, so the box covers what the screen shows; the picture itself does not change. Env CS_WIDE_CULL=0
// turns it off (for comparing).
#include <cstdint>
#include <cstdlib>
#include <chrono>
#include <cstring>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

using kernel::R32;

namespace {
// how much wider than 4:3 the frame is; 1 without widescreen
float Widen() {
    static const bool off = [] {
        const char* e = std::getenv("CS_WIDE_CULL");
        return e && e[0] == '0';
    }();
    if (off || !app::Widescreen()) return 1.0f;
    float a = app::FrameAspect();
    return a > 4.0f / 3.0f + 0.01f ? a / (4.0f / 3.0f) : 1.0f;
}

uint32_t g_logged = 0;

// (TODO #62) pop-in reports at wide screens: the view box as the level camera builds it (its viewport, how much it
// was widened, the field of view and the far distance), logged each time one of those changes (at most 60 lines a
// run), so a report shows whether the sides were covered and how far ahead things were drawn when it happened
// (review 465) kept per camera (two build the box) and at most one line a second, so a zoom can't use it all up
void LogBox(uint32_t cam, float widen, int32_t l, int32_t r, int32_t extra) {
    static uint32_t lines = 0;
    static uint32_t cams[4] = {};
    static float lasts[4][4] = {};
    static uint64_t said = 0;
    if (lines >= 60 || !cam) return;
    int slot = -1;
    for (int i = 0; i < 4 && slot < 0; i++)
        if (cams[i] == cam || !cams[i]) { cams[i] = cam; slot = i; }
    if (slot < 0) {   // (review 465) a new camera (a new level): the slots taken in turn, never run out
        static int next = 0;
        slot = next++ & 3;
        cams[slot] = cam;
        std::memset(lasts[slot], 0, sizeof lasts[slot]);
    }
    float* last = lasts[slot];
    float fov, fardist;
    const uint32_t f1 = R32(cam + 0x44), f2 = R32(cam + 0x50);
    std::memcpy(&fov, &f1, 4);
    std::memcpy(&fardist, &f2, 4);
    const float now[4] = {widen, float(r - l), fov, fardist};
    if (std::memcmp(now, last, sizeof now) == 0) return;
    const uint64_t ms = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    if (said && ms - said < 1000) return;   // (left as it was: the change is said once the second is up)
    said = ms;
    std::memcpy(last, now, sizeof now);
    lines++;
    LOGR("view box: viewport %d..%d widened %.3fx to %d..%d, field of view %.4f, far %.0f, screen %.3f:1%s", l, r, widen,
         l - extra, r + extra, fov, fardist, app::FrameAspect(), app::Widescreen() ? "" : " (widescreen off)");
}

template <auto Orig, class Ctx, class Base>
void BuildBox(Ctx& ctx, Base base) {
    float s = Widen();
    uint32_t cam = R32(ctx.esp + 8);
    if (s == 1.0f || !cam) {
        if (cam) LogBox(cam, 1.0f, int32_t(R32(cam + 0x34)), int32_t(R32(cam + 0x3C)), 0);
        Orig(ctx, base);
        return;
    }
    int32_t l = int32_t(R32(cam + 0x34)), r = int32_t(R32(cam + 0x3C));
    int32_t w = r - l;
    if (w <= 0) {
        Orig(ctx, base);
        return;
    }
    int32_t extra = int32_t(float(w) * (s - 1.0f) / 2.0f + 0.5f);
    LogBox(cam, s, l, r, extra);
    kernel::W32(cam + 0x34, uint32_t(l - extra));
    kernel::W32(cam + 0x3C, uint32_t(r + extra));
    Orig(ctx, base);
    kernel::W32(cam + 0x34, uint32_t(l));
    kernel::W32(cam + 0x3C, uint32_t(r));
    if (g_logged++ == 0)
        LOGR("widescreen: view box widened %.3fx (viewport %d..%d drawn as %d..%d)", s, l, r, l - extra, r + extra);
}
}  // namespace

#ifdef CS_US
X86_EXTERN_FUNC(__imp__sub_0007AEB0);
X86_FUNC(sub_0007AEB0) { BuildBox<__imp__sub_0007AEB0>(ctx, base); }
#else
X86_EXTERN_FUNC(__imp__sub_0007BA30);
X86_FUNC(sub_0007BA30) { BuildBox<__imp__sub_0007BA30>(ctx, base); }
#endif

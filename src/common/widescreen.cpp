// True widescreen for Crimson Skies (Shagg: 16:9 and 21:9 that show more at the sides, gauges kept round).
// The game draws a 4:3 picture. With [graphics] widescreen on, the SDK makes the frame as wide as the screen
// (app::FrameAspect, 16:9 up to g_max_frame_aspect), and these hooks:
//  - 3D: narrow every perspective projection by 4:3 / frame shape (fixed function: the projection hook; vertex
//    programs: g_program_widen), so the same height shows more world at the sides (Hor+).
//  - 2D: the HUD and menus in screen space (XYZRHW) or under an orthographic projection keep their 4:3 shape; what
//    sits in the left third goes to the left edge, the right third to the right edge, the middle stays centred.
//    Draws as wide as the screen (fades, backgrounds) are left full width.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cmath>
#include <cstdio>

#include "app/app.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "gpu/state.h"
#include "gpu/vertex.h"


namespace cs {
bool g_hud_at_edges = true;   // [graphics] hud_at_edges: the gauge and radar at the screen's edges (off: in the 4:3 middle)
namespace {

// the widescreen hooks' own lines, in the normal log (they also went to a file at a fixed path on the
// development PC, there only to prove the hooks ran in job 044; review 2026-11-05: a player has no such folder)
void Diag(const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    LOGR("%s", buf);
}

// an FVF with position XYZRHW (as vertex.cpp's own Pretransformed, which is private to it)
bool Xyzrhw(const gpu::State& s) { return !(s.vs_handle & 1) && (s.vs_handle & 0xE) == 0x4; }

// the share of the frame's width a 4:3 picture takes: 1 off, 0.75 at 16:9, about 0.5625 at 21:9
float Squeeze() {
    if (!app::Widescreen()) return 1.0f;
    float a = app::FrameAspect();
    return a > 4.0f / 3.0f + 0.01f ? (4.0f / 3.0f) / a : 1.0f;
}

std::atomic<bool> g_in_level{false};
std::atomic<uint32_t> g_proj{0}, g_ss{0}, g_ortho{0};

// the menus and films (Shagg, job 056: they must fill a 16:9 screen as the console's widescreen mode showed them):
// left as wide as 16:9, so nothing is squeezed on a 16:9 screen; on a wider one they are kept 16:9 with side bars
float MenuSqueeze() {
    if (!app::Widescreen()) return 1.0f;
    return std::min(1.0f, (16.0f / 9.0f) / app::FrameAspect());
}

std::atomic<uint32_t> g_proj_any{0};

void Projection(float* m) {
    float f = Squeeze();
    if (g_proj_any++ == 0) Diag("widescreen: projection hook called (m11 %.3f m34 %.3f m44 %.3f)", m[0], m[11], m[15]);
    gpu::g_program_widen = f == 1.0f ? 0.0f : f;
    // perspective: _34 = 1 (or -1) and _44 = 0
    if (f == 1.0f || m[11] == 0.0f || m[15] != 0.0f) return;
    if (g_proj++ == 0) Diag("widescreen: 3D camera narrowed to %.3f of its width (frame %.3f wide)", f, app::FrameAspect());
    m[0] *= f;
    m[8] *= f;  // an off-centre projection's x shift scales with it
}

std::atomic<uint32_t> g_calls{0}, g_prog_calls{0};

// (g_in_level is declared at the top)
// in a level or in the menus: a level draws almost everything with vertex programs (job 050: 98%), the menus
// mostly not (8%). Measured over a quarter second; the HUD is pinned to the corners only in a level, the menus stay
// one centred 4:3 block (pinning tore their boxes apart, job 052).
std::atomic<uint32_t> g_win_all{0}, g_win_prog{0};
std::atomic<int64_t> g_win_start{0};

void CountDraw(bool prog) {
    g_win_all++;
    if (prog) g_win_prog++;
    int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now().time_since_epoch()).count();
    int64_t start = g_win_start.load();
    if (now - start >= 250 && g_win_start.compare_exchange_strong(start, now)) {
        uint32_t all = g_win_all.exchange(0), p = g_win_prog.exchange(0);
        bool level = all > 50 && p * 2 > all;
        if (g_in_level.exchange(level) != level) Diag("widescreen: %s (%u of %u draws by programs)", level ? "in a level" : "in the menus", p, all);
    }
}

float ScreenSpace(const gpu::State& s) {
    CountDraw(s.vs_handle & 1);
    // in a level the 4:3 squeeze (more world at the sides); in the menus and films the 16:9 one (job 056: the
    // menus' cloth and the films are drawn by vertex programs, and the level's squeeze boxed them in at 4:3)
    float f = g_in_level ? Squeeze() : MenuSqueeze();
    gpu::g_program_widen = f == 1.0f ? 0.0f : f;
    // films: 1.2x on 16:9 (thinner bars, Shagg's pick); none on 21:9 and wider, which show the whole 2.4:1 film.
    // Set here, on every draw, because the settings are not read yet when the program loads.
    gpu::g_movie_fit_zoom = app::Widescreen() && app::FrameAspect() < 2.0f ? 1.2f : 1.0f;
    // diagnostics: how this game draws (job 042 showed none of the hooks firing)
    uint32_t n = ++g_calls;
    if (s.vs_handle & 1) g_prog_calls++;
    if (n == 1 || n == 1000 || n == 100000)
        Diag("widescreen: %u draws seen, %u by vertex programs, squeeze %.3f, program widen %.3f", n, g_prog_calls.load(), f,
             gpu::g_program_widen.load());
    if (f == 1.0f || !Xyzrhw(s)) return 1.0f;
    if (g_ss++ == 0) Diag("widescreen: screen space 2D (HUD, menus) kept 4:3, squeeze %.3f", f);
    return f;
}

bool IsScreenSpace(const gpu::State& s) { return Xyzrhw(s); }

// the pause menu's top bar, last seen (ms, steady clock)
std::atomic<int64_t> g_bar_seen{-100000};
int64_t Now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// x' = a * x + b in pixels; the left third anchored left, the right third anchored right
// (Shagg 2026-11-30: the films' black bars stopped 3 pixels short of the right edge and 2 of the bottom) the game
// draws a bar across the whole 640x480 frame to x 639 / y 479, not 640 / 480: a draw within a console pixel and a
// half of an edge is stretched to it, so nothing shows past it
void SnapToEdges(float x0, float x1, float y0, float y1, float width, float& a, float& b, float& c, float& d) {
    const float height = gpu::g_screen_space_height > 0 ? gpu::g_screen_space_height : width * 0.75f;
    const float ux = 1.5f * width / 640.0f, uy = 1.5f * height / 480.0f;
    // x, after this draw's own a and b
    float l = a * x0 + b, r = a * x1 + b;
    float nl = l > 0 && l < ux ? 0 : l, nr = r < width && r > width - ux ? width : r;
    if ((nl != l || nr != r) && r > l) {
        float k = (nr - nl) / (r - l);
        b = nl + k * (b - l);
        a *= k;
    }
    float t = c * y0 + d, bt = c * y1 + d;
    float nt = t > 0 && t < uy ? 0 : t, nb = bt < height && bt > height - uy ? height : bt;
    if ((nt != t || nb != bt) && bt > t) {
        float k = (nb - nt) / (bt - t);
        d = nt + k * (d - t);
        c *= k;
    }
}

void Place(float x0, float x1, float y0, float y1, float width, float f, float& a, float& b, float& c, float& d) {
    // a band right across the top of the screen in a level: the pause menu's bar (Shagg 2026-11-06); while one is
    // drawn the gauges stay in the 4:3 block, so the pop-up boxes over them keep their corners
    if (g_in_level && x1 - x0 >= width * 0.9f && y0 <= width * 0.75f * 0.02f && y1 <= width * 0.75f * 0.3f)
    {
        if (Now() - g_bar_seen.load() > 1000) Diag("widescreen: pause bar seen (gauges kept in the 4:3 block)");
        g_bar_seen = Now();
    }
    a = f;
    if (f == 1.0f) {
        // as wide as the screen: in the menus a full-screen picture (the loading and controls art), kept 4:3 and
        // centred with dark sides instead of stretched (job 053, 21:9); in a level left alone (fades, flashes)
        // Shagg (job 056): on 16:9 the menus and films must fill the screen as before, so a full-screen menu
        // picture is shown at most 16:9 wide (as the console's widescreen mode did): side bars only on screens
        // wider than 16:9; never for films (their own placement, movie_display)
        float sq = MenuSqueeze();
        b = 0;

        if (!g_in_level && !gpu::g_movie && sq < 0.99f) {
            a = sq;
            b = width / 2 * (1 - sq);
            gpu::g_frame_sides = sq;
        } else {
            SnapToEdges(x0, x1, y0, y1, width, a, b, c, d);
        }
        return;
    }
    // the HUD's corners: only pieces in the top band or the bottom strip are pinned (the gauges, radar, prompts);
    // a pop-up box in the middle stays whole (its end caps flew to the edges, job 053). Height from the target's
    // 4:3 layout: width / (4/3) * squeeze back out = the target's height
    // job 055's capture: the HUD's screen space quads are in the guest's own 640x480 frame (width is 640 here, not
    // the host's), so the height is simply 3/4 of it; and with the console told "widescreen TV" the game already
    // lays its gauges out inward (left dial x 160-232, radar 412-484), so the side test is wider. A piece wider than
    // a quarter of the screen (a text strip: the money, the objective box) is never pinned.
    float height = width * 3.0f / 4.0f;
    bool band = y1 <= height * 0.35f || y0 >= height * 0.85f;
    bool small = x1 - x0 <= width * 0.25f;
    // job 050: anchoring by the middle third tore menu boxes apart (their pieces landed in different thirds) and
    // moved the money counter. Only a piece wholly in the outer quarter goes to its edge; the rest stays centred
    // as one 4:3 block.
    // job 052: by the outer quarter, a gauge's big pieces (radar disc, dial centre) stayed in the middle while its
    // ring went to the edge. Now by the piece's centre, so every piece of a gauge goes the same way; and only in a
    // level (menus: all centred)
    float mid = (x0 + x1) / 2;
    // pinned by moving the whole side together: the game's own left HUD edge (x 47 of 640, the missile icon) goes to 5%
    // of the screen, its right edge (x 593, the target marker) to 95%, every piece of that side by the same amount, kept
    // 4:3 in shape (a = f), so a gauge's ring, face and numbers stay together
    // job 066: a target bracket near the top was taken for a gauge and pinned. Job 068 measured every 2D piece in
    // a level (640x480 frame): the left gauge's ring x 36-164 y 18-146 (centre 100,82) with its icon and ammo digits
    // inside it, and the radar's ring x 484-612 y 18-146 (centre 548,82), its sweep a turning square 369-727 around
    // the same centre and its marker 540-556. So a piece belongs to a gauge when its centre lies inside that gauge's
    // circle (radius 70); then ring, sweep, dots and digits all move together. Brackets, arrows and labels that
    // follow the world keep the 3D picture's squeeze about the middle.
    const float sx = 640.0f / width, sy = 480.0f / height;
    const float cx = (x0 + x1) / 2 * sx, cy = (y0 + y1) / 2 * sy;
    auto inside = [&](float gx, float gy) { return (cx - gx) * (cx - gx) + (cy - gy) * (cy - gy) <= 70.0f * 70.0f; };
    // Shagg 2026-11-06: the pause menu's pop-up boxes (Abort Mission's "Do you wish to continue?", the objective
    // panel) lost corner pieces to the edges: their centres fell inside a gauge's circle. A gauge piece must now also
    // lie wholly within that gauge's ring (x 36-164 or 484-612, y 18-146, a few pixels' slack), or be centred on the
    // gauge (the radar's sweep, a square turning about the centre, reaches past the ring)
    const float gx0 = x0 * sx, gx1 = x1 * sx, gy0 = y0 * sy, gy1 = y1 * sy;
    auto within = [&](float rx0, float rx1) { return gx0 >= rx0 - 6 && gx1 <= rx1 + 6 && gy0 >= 12.0f && gy1 <= 152.0f; };
    auto centred = [&](float gx, float gy) { return std::fabs(cx - gx) <= 10.0f && std::fabs(cy - gy) <= 10.0f; };
    const bool paused = Now() - g_bar_seen.load() < 250 || !g_hud_at_edges;
    const bool left_gauge = !paused && inside(100.0f, 82.0f) && (within(36.0f, 164.0f) || centred(100.0f, 82.0f));
    const bool radar = !paused && inside(548.0f, 82.0f) && (within(484.0f, 612.0f) || centred(548.0f, 82.0f));
    (void)band;
    (void)small;
    (void)mid;
    if (g_in_level && left_gauge) b = width * 0.05f - 36.0f / 640.0f * width * f;  // the gauge ring's left edge at 5%
    else if (g_in_level && radar) b = width * 0.95f - 612.0f / 640.0f * width * f;  // the radar ring's right edge at 95%
    else b = width / 2 * (1 - f);
    // job 057 at 21:9: the radar went past the right edge. No pinned piece may leave the screen (3% margin)
    if (g_in_level && (left_gauge || radar)) {
        // by the ring's own extent, not the piece's (the sweep's corners reach past the ring)
        const float rx0 = (left_gauge ? 36.0f : 484.0f) / sx, rx1 = (left_gauge ? 164.0f : 612.0f) / sx;
        b = std::max(b, width * 0.03f - f * rx0);
        b = std::min(b, width * 0.97f - f * rx1);
    }
}

// the same for a fixed function 2D draw under an orthographic projection, in clip space (-1..1): x' = a * x + b
std::atomic<uint32_t> g_ortho_any{0};

bool Ortho(const gpu::State&, float x0, float x1, float, float, float& a, float& b) {
    float f = g_in_level ? Squeeze() : MenuSqueeze();
    if (g_ortho_any++ == 0) Diag("widescreen: ortho hook called");
    if (f == 1.0f || x1 - x0 >= 1.8f) return false;
    if (g_ortho++ == 0) Diag("widescreen: orthographic 2D kept 4:3, squeeze %.3f", f);
    a = f;
    float mid = (x0 + x1) / 2;
    if (g_in_level && mid < -0.4f) b = -(1 - f);
    else if (g_in_level && mid > 0.4f) b = 1 - f;
    else b = 0;
    return true;
}

}  // namespace

void WidescreenInit() {
    app::g_max_frame_aspect = 32.0f / 9.0f;  // up to super ultrawide; the screen's own shape decides
    app::g_min_frame_aspect = 16.0f / 10.0f;  // a 16:10 screen (the Steam Deck's 1280x800) filled, not 16:9 with bars
    gpu::g_projection_hook = Projection;
    gpu::g_screen_space_hook = ScreenSpace;
    gpu::g_screen_space_place = Place;
    gpu::g_screen_space_test = IsScreenSpace;
    gpu::g_ortho_place = Ortho;
    // the films are about 2.4:1 inside the 4:3 frame (job 042's shot): a 21:9 screen shows them at their own width,
    // a 16:9 one zooms them 1.2x, so the bars above and below are thinner and a little of the sides is cut
    gpu::g_movie_fit_max = 2.4f;
    gpu::g_movie_fit_zoom = app::FrameAspect() < 2.0f ? 1.2f : 1.0f;
    // set now as well: this game's 3D is drawn by vertex programs, which take it from here (every draw reads it)
    float f = Squeeze();
    gpu::g_program_widen = f == 1.0f ? 0.0f : f;
    Diag("widescreen: on=%d frame aspect %.3f squeeze %.3f", app::Widescreen() ? 1 : 0, app::FrameAspect(), f);
}

namespace {
// job 048: GameInfo.init never ran (no log line, no ws_diag.txt, though the code is in the exe). Installed as the
// program loads instead; the settings are read later, so Squeeze() is asked again on every hook call.
struct AtLoad {
    AtLoad() {
        gpu::g_projection_hook = Projection;
        gpu::g_screen_space_hook = ScreenSpace;
        gpu::g_screen_space_place = Place;
        gpu::g_screen_space_test = IsScreenSpace;
        gpu::g_ortho_place = Ortho;
        // job 051: these lived in WidescreenInit (never called), so 21:9 stayed capped at 16:9 with side bars
        app::g_max_frame_aspect = 32.0f / 9.0f;
        app::g_min_frame_aspect = 16.0f / 10.0f;  // a 16:10 screen (the Steam Deck's 1280x800) filled, not 16:9 with bars
        // job 065: targets at the shape the frame is shown at, not the guest's 4:3 stretched sideways. DLSS took a
        // 4:3 frame (1280x960) to a 16:9 screen and ghosted the plane; it is also sharper without an upscaler
        gpu::g_wide_targets = true;
        gpu::g_movie_fit_max = 2.4f;
    }
} g_at_load;
}  // namespace

}  // namespace cs

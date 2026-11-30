// Crimson Skies: live AI upscaling of the HUD, menus and text ([graphics] live_upscale; Shagg 2026-11-06, after sharp
// text was taken out: it redrew text on the processor and dropped 180 fps to 30).
//
// Which textures go to the upscaler (SDK patch 0026, gpu::pack::g_live; the upscaler runs on a thread of its own, so
// a frame never waits for it):
//  - the text strips the game writes each line of text into: linear, 512x64, A4R4G4B4 (format 0x1D; jobs 150-151);
//  - the HUD and menu pictures by their texture-pack hash, listed in realesrgan\live_list.txt beside the exe (made from
//    the bundles by tools/texture_extract.py and tools/upscale_pack.py list, job 148: hashes only, no game data).
// Each picture is upscaled once; the result is kept under textures\live and loaded as a texture pack file after that.
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_set>

#include "app/app.h"
#include "core/log.h"
#include "gpu/texture_pack.h"

namespace cs {
extern bool g_live_upscale;  // game_info.cpp
}

namespace {
std::once_flag g_once;
std::unordered_set<uint64_t> g_list;

void LoadList() {
    std::ifstream f(app::ExeDir() / "realesrgan" / "live_list.txt");
    std::string line;
    while (std::getline(f, line)) {
        // a pack file name (<w>x<h>_<16 hex>.png) or the 16 hex digits alone
        size_t us = line.rfind('_');
        std::string hex = line.substr(us == std::string::npos ? 0 : us + 1, 16);
        if (hex.size() != 16) continue;
        uint64_t h = 0;
        if (std::sscanf(hex.c_str(), "%16llx", reinterpret_cast<unsigned long long*>(&h)) == 1) g_list.insert(h);
    }
    LOGR("live upscale: %zu HUD and menu pictures listed", g_list.size());
}

bool Pick(uint64_t hash, uint32_t width, uint32_t height, uint32_t format, bool linear) {
    if (!cs::g_live_upscale) return false;
    // the first texture the game loads (the title screen): the upscaler's model loaded now, not in flight
    static std::once_flag warm;
    std::call_once(warm, gpu::pack::LiveWarm);
    if (linear) return format == 0x1D && width == 512 && height == 64;  // a line of text
    std::call_once(g_once, LoadList);
    return g_list.count(hash) != 0;
}

bool Enabled() { return cs::g_live_upscale; }

struct Install {
    Install() {
        gpu::pack::g_live = Pick;
        gpu::pack::g_live_enabled = Enabled;  // (review 2026-11-27) off: the renderers don't hash for it at all
    }
} g_install;
}  // namespace

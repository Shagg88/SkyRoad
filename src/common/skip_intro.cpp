// [display] skip_intro (Shagg, 2026-11-05): the two logo films at start (d:\bink1\ms_game_studios.bik, about 10 s, and
// fasalogo.bik, about 7 s) look missing to the game (SDK patch 0024, file_hidden), so it goes on to the title screen.
#include <cctype>
#include <cstdint>
#include <cstring>

#include "core/log.h"

namespace cs {
extern bool g_skip_intro;  // game_info.cpp

bool HiddenFile(const char* name) {
    if (!g_skip_intro) return false;
    const char* slash = std::strrchr(name, '\\');
    const char* base = slash ? slash + 1 : name;
    char low[64] = {};
    for (size_t i = 0; i + 1 < sizeof low && base[i]; i++) low[i] = char(std::tolower(static_cast<unsigned char>(base[i])));
    if (std::strcmp(low, "ms_game_studios.bik") && std::strcmp(low, "fasalogo.bik")) return false;
    LOGR("skip intro: %s not shown", name);
    return true;
}
}  // namespace cs

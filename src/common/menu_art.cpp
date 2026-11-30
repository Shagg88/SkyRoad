// Crimson Skies: the in-game menu's pictures, from the player's own copy of the game (SDK patch 0032, app::g_menu_art;
// Shagg 2026-11-14: "use the high resolution game art in the in game menu and the launcher... pull the art from the
// users game files, so the art is never shipped online").
//
// menu.bin on the disc holds the game's menu textures: an 8-byte header, then entries of u32 type, u32 name length
// (with its 0), the name, u32 size and the data. A texture (type 2): u16 width, u16 height, u8 levels, two flag bytes,
// u8 format (1 DXT1, 5 DXT5), three bytes, then per level u32 size and its blocks (as tools/texture_extract.py reads
// the level bundles). Each picture the menu uses is decoded, cut to what is drawn, redrawn larger (cubic, sharpened)
// and stretched to the shape the game shows it at (its 640 x 480 screen is 4:3; the pictures are 512 wide), then
// written as PNG into the menu art folder beside the textures. Nothing of the game's is in this code or the release:
// only the names of its textures. The launcher reads the same folder.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "gpu/texture_pack.h"

namespace {

namespace fs = std::filesystem;
namespace pack = gpu::pack;

// a version of how the files are made, and the game's release they were made from (the Japanese and US exes share
// the folder): written beside them, and the files made again when it differs (review: else one release's pictures
// stayed for the other)
#ifdef CS_US
constexpr const char* kVersion = "1 us";
#else
constexpr const char* kVersion = "1 jp";
#endif

struct Want {
    const char* texture;  // its name in menu.bin
    const char* file;     // look::PictureFile's name
    uint32_t keep_h;      // rows kept from the top (0: all); the splash has a dark strip at the bottom
    bool trim;            // cut to the texels that show (the logo's picture has empty room around it)
    uint32_t times;       // redrawn this many times larger
    bool wide;            // stretched 4:3, as the game shows it on its 640 x 480 screen
};
constexpr Want kWant[] = {
    {"UI_mp_summary_splash.tga", "backdrop.png", 480, false, 2, true},  // the sepia planes, 512 x 512
    {"ui_mainmenu_logo.tga", "logo.png", 0, true, 4, true},             // the main menu's logo, 512 x 256
    {"ui_icon_a.tga", "button_a.png", 0, false, 4, false},              // the controller's buttons, 32 x 32
    {"ui_icon_b.tga", "button_b.png", 0, false, 4, false},
    {"ui_icon_x.tga", "button_x.png", 0, false, 4, false},
    {"ui_icon_y.tga", "button_y.png", 0, false, 4, false},
};

uint32_t U32(const std::vector<uint8_t>& d, size_t at) {
    uint32_t v;
    std::memcpy(&v, &d[at], 4);
    return v;
}
uint16_t U16(const std::vector<uint8_t>& d, size_t at) {
    uint16_t v;
    std::memcpy(&v, &d[at], 2);
    return v;
}

bool SameName(const std::string& a, const char* b) {
    if (a.size() != std::strlen(b)) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

// a texture's level 0 as RGBA: false when missing or in another format
bool Texture(const std::vector<uint8_t>& d, const char* want, uint32_t& w, uint32_t& h, std::vector<uint8_t>& rgba) {
    size_t o = 8;
    while (o + 8 <= d.size()) {
        const uint32_t type = U32(d, o), nl = U32(d, o + 4);
        if (nl == 0 || nl > 300 || o + 12 + nl > d.size()) break;
        const std::string name(reinterpret_cast<const char*>(&d[o + 8]), nl - 1);
        const uint32_t size = U32(d, o + 8 + nl);
        const size_t p = o + 12 + nl;
        if (p + size > d.size()) break;
        if (type == 2 && size >= 15 && SameName(name, want)) {
            w = U16(d, p);
            h = U16(d, p + 2);
            const uint8_t fmt = d[p + 7];
            const uint32_t ls = U32(d, p + 11);
            if (fmt != 1 && fmt != 5) return false;
            if (!w || !h || w > 2048 || h > 2048 || size_t(ls) + 15 > size) return false;
            std::vector<uint8_t> level(d.begin() + std::ptrdiff_t(p + 15), d.begin() + std::ptrdiff_t(p + 15 + ls));
            return pack::ToRgba(fmt == 1 ? pack::Format::BC1 : pack::Format::BC3, w, h, level, rgba);
        }
        o = p + size;
    }
    return false;
}

// rows y0..y1 and columns x0..x1 of a picture
void Cut(std::vector<uint8_t>& rgba, uint32_t& w, uint32_t& h, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    std::vector<uint8_t> out(size_t(x1 - x0) * (y1 - y0) * 4);
    for (uint32_t y = y0; y < y1; y++)
        std::memcpy(&out[size_t(y - y0) * (x1 - x0) * 4], &rgba[(size_t(y) * w + x0) * 4], size_t(x1 - x0) * 4);
    rgba.swap(out);
    w = x1 - x0;
    h = y1 - y0;
}

// the box of texels that show, with a little room
void Trim(std::vector<uint8_t>& rgba, uint32_t& w, uint32_t& h) {
    uint32_t x0 = w, y0 = h, x1 = 0, y1 = 0;
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++)
            if (rgba[(size_t(y) * w + x) * 4 + 3] > 8) {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x + 1);
                y1 = std::max(y1, y + 1);
            }
    if (x0 >= x1 || y0 >= y1) return;
    x0 = x0 >= 2 ? x0 - 2 : 0;
    y0 = y0 >= 2 ? y0 - 2 : 0;
    Cut(rgba, w, h, x0, y0, std::min(w, x1 + 2), std::min(h, y1 + 2));
}

// a third wider, each row blended between its two nearest texels (premultiplied, so clear texels do not bleed)
void Widen(std::vector<uint8_t>& rgba, uint32_t& w, uint32_t h) {
    const uint32_t nw = (w * 4 + 2) / 3;
    std::vector<uint8_t> out(size_t(nw) * h * 4);
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < nw; x++) {
            const float f = std::clamp((x + 0.5f) * float(w) / float(nw) - 0.5f, 0.f, float(w - 1));
            const uint32_t a = uint32_t(f), b = std::min(a + 1, w - 1);
            const float t = f - float(a);
            const uint8_t* pa = &rgba[(size_t(y) * w + a) * 4];
            const uint8_t* pb = &rgba[(size_t(y) * w + b) * 4];
            const float aa = pa[3] * (1 - t), ab = pb[3] * t, al = aa + ab;
            uint8_t* o = &out[(size_t(y) * nw + x) * 4];
            for (int c = 0; c < 3; c++) o[c] = al > 0 ? uint8_t(std::clamp((pa[c] * aa + pb[c] * ab) / al + 0.5f, 0.f, 255.f)) : 0;
            o[3] = uint8_t(std::clamp(al + 0.5f, 0.f, 255.f));
        }
    rgba.swap(out);
    w = nw;
}

void Write(const fs::path& folder) {
    std::error_code ec;
    std::string have;
    {
        std::ifstream v(folder / "version.txt");
        std::getline(v, have);
    }
    const bool again = have != kVersion;
    bool all = true;
    for (const Want& want : kWant)
        if (again || !fs::exists(folder / want.file, ec)) all = false;
    if (all) return;  // made before

    std::vector<uint8_t> bin;
    if (!app::ReadGameFile("menu.bin", bin)) {
        LOGR("menu art: menu.bin is not among the game's files; the menu draws its own stand-ins");
        return;
    }
    int made = 0;
    for (const Want& want : kWant) {
        const fs::path file = folder / want.file;
        if (!again && fs::exists(file, ec)) continue;
        uint32_t w = 0, h = 0;
        std::vector<uint8_t> rgba;
        if (!Texture(bin, want.texture, w, h, rgba)) {
            LOGR("menu art: %s not found in menu.bin", want.texture);
            continue;
        }
        if (want.keep_h && want.keep_h < h) Cut(rgba, w, h, 0, 0, w, want.keep_h);
        if (want.trim) Trim(rgba, w, h);
        if (want.times > 1) {
            std::vector<uint8_t> big;
            pack::Upscale(rgba, w, h, want.times, big);
            rgba.swap(big);
            w *= want.times;
            h *= want.times;
        }
        if (want.wide) Widen(rgba, w, h);
        if (pack::WritePng(file, w, h, rgba)) made++;
        else LOGW("menu art: %s could not be written", file.string().c_str());
    }
    std::ofstream(folder / "version.txt", std::ios::trunc) << kVersion << "\n";
    LOGR("menu art: %d of the game's pictures written from its menu.bin (they stay on this PC)", made);
}

struct Install {
    Install() { app::g_menu_art = Write; }
} g_install;

}  // namespace

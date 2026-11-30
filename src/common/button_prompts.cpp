// Crimson Skies: the game's button pictures as the controller in use (Shagg 2026-11-15: PlayStation prompts, "look in
// COGBox for button prompts... then just take those"). The game draws its buttons from eight small textures (the
// Xbox's A B X Y, its blue X, the White and Black buttons and the D-pad; in menu.bin and every level, the same
// contents; the menus load them linear, matched by their bytes, the levels swizzled). By their texture-pack hashes (tools/texture_extract.py: hashes only, no game data) each is drawn as the
// matching picture under glyphs\ beside the exe (Kenney's Input Prompts, CC0, the set COGBox uses) when
// [input] button_prompts or player 1's controller asks for PlayStation or Nintendo buttons (SDK patch 0041:
// gpu::pack::g_builtin_salt, input::PromptStyle). White and Black are the shoulder buttons on today's pads (input.cpp
// reads LB as White, RB as Black), so they show as L1 / R1, L / R, or LB / RB. The game's own pictures otherwise.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include <cctype>
#include <cstring>
#include <string>

#include "app/app.h"
#include "core/input.h"
#include "core/log.h"
#include "gpu/texture_pack.h"
#include "button_prompt_data.h"

namespace {

struct Button {
    uint64_t hash;      // the texture's pack hash (a swizzled copy, as the levels load it)
    uint64_t fnv;       // FNV-1a of its first level's bytes (a linear copy, as the menus load it: job 254)
    uint32_t size, level0;  // its width (and height) and first level's bytes
    const char* name;   // the game's texture
    const char* file;   // its picture under glyphs\<kind>\ (for today's Xbox only the shoulders: no file, the game's)
    bool shoulder;
};
constexpr Button kButtons[] = {
    {0xba5b1f7deebe6952ull, 0x7f6418acefeabc6aull, 32, 1024, "ui_icon_a", "a.png", false},
    {0x92f7ceccf40ca625ull, 0x022d116b61f1f023ull, 32, 1024, "ui_icon_b", "b.png", false},
    {0x9ba4837e83db889eull, 0x6a64dc2ce3301cbdull, 32, 1024, "ui_icon_x", "x.png", false},
    {0x799f7d41c09d9250ull, 0xe773a0cef966449bull, 32, 1024, "ui_icon_y", "y.png", false},
    {0x99b488ea41f22b38ull, 0xcbb385f586f96abaull, 32, 512, "ui_icon_xbutton", "x.png", false},
    {0x6db438610da61983ull, 0x573c4f9c082b0d43ull, 16, 256, "ui_icon_white", "lb.png", true},
    {0xab8670ea2d7429ebull, 0x5d8b62538d7efd8full, 16, 256, "ui_icon_black", "rb.png", true},
    {0xdac75c70bd1f8afaull, 0x085cdb99a12407a8ull, 32, 1024, "ui_icon_dpad", "dpad_all.png", false},
};

const Button* Find(uint64_t hash) {
    for (const Button& b : kButtons)
        if (b.hash == hash) return &b;
    return nullptr;
}

uint64_t Fnv(const uint8_t* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

// a linear texture (the menus' copies) by its first level's bytes
const Button* FindContents(const gpu::pack::Contents& t) {
    if (!t.data || t.width != t.height || (t.width != 32 && t.width != 16)) return nullptr;
    for (const Button& b : kButtons)
        if (b.size == t.width && t.size >= b.level0 && Fnv(t.data, b.level0) == b.fnv) return &b;
    return nullptr;
}

// the folder of the pictures wanted now for this button, or null for the game's own
const char* Kind(const Button& b, int style) {
    switch (style) {
        case 1: return "playstation";
        case 2: return "switch";
        case 3: return b.shoulder ? "xbox" : nullptr;  // today's Xbox: the game's A B X Y, LB / RB for White / Black
        default: return nullptr;
    }
}

uint64_t Salt(uint64_t hash) {
    const Button* b = Find(hash);
    if (!b) return 0;
    const int style = input::PromptStyle();
    return Kind(*b, style) ? 0x9E3779B97F4A7C15ull * uint64_t(style + 1) : 0;
}

bool Load(const Button* b, gpu::pack::Image& out) {
    if (!b) return false;
    const char* kind = Kind(*b, input::PromptStyle());
    if (!kind) return false;
    const auto file = app::ExeDir() / "glyphs" / kind / b->file;
    if (!gpu::pack::ReadPng(file, out)) {
        LOG_FIRST(4, "button pictures: %s is missing; the game's own %s drawn", file.string().c_str(), b->name);
        return false;
    }
    LOG_FIRST(16, "button pictures: %s drawn as %s\\%s", b->name, kind, b->file);
    return true;
}

// XBE_BUTTON_DIAG=1 (test runs): every picture the renderer asks about is logged once, to find the buttons
const bool g_diag = std::getenv("XBE_BUTTON_DIAG") != nullptr;

bool Picture(uint64_t hash, uint32_t w, uint32_t h, gpu::pack::Image& out) {
    if (g_diag) LOGR("button pictures: asked by hash: %ux%u %016llx", w, h, (unsigned long long)hash);
    return Load(Find(hash), out);
}
bool Contents(const gpu::pack::Contents& tex, gpu::pack::Image& out) {
    const Button* b = FindContents(tex);
    if (g_diag && tex.data)
        LOGR("button pictures: asked by bytes: linear %ux%u format %02X, %zu bytes, fnv %016llx", tex.width,
                  tex.height, tex.format, tex.size, (unsigned long long)Fnv(tex.data, std::min<size_t>(tex.size, 1024)));
    if (!b && tex.data && tex.width == tex.height && (tex.width == 32 || tex.width == 16))   // what else is that size
        LOG_FIRST(12, "button pictures: a linear %ux%u picture, format %02X, %zu bytes, not a button", tex.width,
                  tex.height, tex.format, tex.size);
    return Load(b, out);
}

// the game's own files as they are read (SDK patch 0023's file_data, game_info.cpp): the menus are drawn by the game
// itself into whole 640 x 480 pictures (job 257: no button texture reaches the renderer from them), from the button
// textures' bytes as menu.bin loads them; so those bytes are put in place as the file is read, in the game's own
// format and mip levels (button_prompt_data.h, made from glyphs\ by tools/button_prompt_data.py). Each texture is
// found by its name in the file and checked by its first level's FNV-1a before anything is written; a texture split
// across two reads is left as it is (logged). Read at the start (menu.bin) and as each level loads, so the game's
// own menus follow the controller of the moment the game started; the levels, the one as each loads.
const char* const kNames[] = {"a", "b", "x", "y", "xbutton", "white", "black", "dpad"};

uint32_t R32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

}  // namespace

namespace cs {
void ButtonData(const char* name, uint64_t, uint8_t* data, uint32_t length) {
    const size_t n = std::strlen(name);
    if (n < 4 || !data || length < 64) return;
    char ext[5] = {};
    for (int i = 0; i < 4; i++) ext[i] = char(std::tolower(static_cast<unsigned char>(name[n - 4 + i])));
    if (std::strcmp(ext, ".bin") != 0) return;
    const int style = input::PromptStyle();
    if (style == 0) return;
    int done = 0;
    static const char kKey[] = "ui_icon_";
    for (uint32_t at = 8; at + 40 < length; at++) {
        if ((data[at] | 0x20) != 'u') continue;
        bool key = true;   // the name in any case ("UI_icon_..." in some files)
        for (int i = 0; i < 8 && key; i++) key = std::tolower(data[at + i]) == kKey[i];
        if (!key) continue;
        // the entry: u32 type 2, u32 the name's length (with its 0), the name, u32 size, the texture
        const uint32_t type = R32(data + at - 8), nl = R32(data + at - 4);
        if (type != 2 || nl < 10 || nl > 40 || at + nl + 4 + 15 > length || data[at + nl - 1] != 0) continue;
        const std::string tex(reinterpret_cast<const char*>(data + at + 8), nl - 1 - 8);   // "a.tga"
        for (size_t k = 0; k < sizeof(kButtons) / sizeof(kButtons[0]); k++) {
            const Button& b = kButtons[k];
            const std::string want = std::string(kNames[k]) + ".tga";
            if (tex.size() != want.size() ||
                !std::equal(tex.begin(), tex.end(), want.begin(), [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == y; }))
                continue;
            const uint8_t* q = data + at + nl + 4;   // width, height, levels, two flag bytes, format, three bytes
            const uint32_t w = q[0] | q[1] << 8, h = q[2] | q[3] << 8, levels = q[4];
            const uint32_t ls0 = R32(q + 11);
            if (w != b.size || h != b.size || ls0 != b.level0) break;
            if (q + 15 + ls0 > data + length) {
                LOG_FIRST(8, "button pictures: %s split across two reads of %s; left as the game's", b.name, name);
                break;
            }
            if (Fnv(q + 15, ls0) != b.fnv) break;   // not the game's own (another version): left alone
            const prompt_data::Entry* e = nullptr;
            for (const auto& x : prompt_data::kEntries)
                if (x.style == style && std::strcmp(x.name, kNames[k]) == 0) e = &x;
            if (!e || !e->data) break;   // today's Xbox: the game's A B X Y stay
            // each level in turn: its size as the file has it, the same as the data's (DXT1 8, DXT5 16 bytes a block)
            const uint32_t block = ls0 / (((b.size + 3) / 4) * ((b.size + 3) / 4));
            // every level checked first (in this read, its size as expected, the data there for it), then written: a
            // texture is changed whole or not at all (review: not mixed levels)
            bool fits = true;
            {
                const uint8_t* src = e->data;
                const uint8_t* lp = q + 11;
                for (uint32_t l = 0; l < levels && fits; l++) {
                    const uint32_t s = std::max(1u, b.size >> l), bytes = ((s + 3) / 4) * ((s + 3) / 4) * block;
                    fits = lp + 4 + bytes <= data + length && R32(lp) == bytes && src + bytes <= e->data + e->size;
                    src += bytes;
                    lp += 4 + bytes;
                }
            }
            if (!fits) {
                LOG_FIRST(8, "button pictures: %s in %s not as expected; left as the game's", b.name, name);
                break;
            }
            const uint8_t* src = e->data;
            uint8_t* lp = const_cast<uint8_t*>(q) + 11;
            for (uint32_t l = 0; l < levels; l++) {
                const uint32_t s = std::max(1u, b.size >> l), bytes = ((s + 3) / 4) * ((s + 3) / 4) * block;
                std::memcpy(lp + 4, src, bytes);
                src += bytes;
                lp += 4 + bytes;
            }
            done++;
            break;
        }
    }
    if (done) LOGR("button pictures: %d of the game's buttons in %s drawn as %s", done, name,
                   style == 1 ? "PlayStation" : style == 2 ? "Nintendo" : "Xbox");
}
}  // namespace cs

namespace {

struct Install {
    Install() {
        if (g_diag) std::fprintf(stderr, "button pictures: hooks set\n");
        gpu::pack::g_builtin = Picture;
        gpu::pack::g_builtin_contents = Contents;
        gpu::pack::g_builtin_salt = Salt;
    }
} g_install;

}  // namespace

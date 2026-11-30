// The game's text in the languages it lacks (Shagg 2026-11-15: "Do all the languages I've asked for"): Spanish,
// Italian, Brazilian Portuguese, Polish and Russian. The game keeps nearly all its words (menus, help, mission goals,
// the lines of the films and missions, which it shows as subtitles itself) in one UTF-16 table, ca/res/config/
// unicode.dat in data.zip: lines of `key = "text"`. With [system] game_text set, data.zip is served from memory
// (SDK SetFileProvider) as the player's own copy with that table's texts translated: each line's English, ends
// trimmed and a player's name as {P}, is looked up by its FNV-1a 64 in game_text_data.h (tools/game_text.py); lines
// without a translation stay English. Every file in data.zip is stored (not compressed), so the zip is rebuilt by
// copying each entry and replacing that one. Polish and Russian letters (and a few others) the game's English fonts
// lack are added to them the same way, in fonts.zip (game_font_data.h, tools/game_font.py). Built once, at the first
// opening; nothing is written to disk.
//
// Mods (Shagg 2026-11-15, as COGBox and Athelas): [system] mods names folders in mods\ beside the exe, in order (a
// later one wins). A mod is laid out like the game's files: a file there is served in place of the game's own; a
// folder named as one of the game's zips (data.zip\...) holds entries put into that zip (replaced or added). Nothing
// on the disc or in the player's copy changes, and programs (.exe, .dll, .xbe) are never taken from a mod.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "game_font_data.h"
#include "game_text_data.h"

namespace cs {
std::string g_mods;        // [system] mods: the mods\ folders in use, comma separated, in order (game_info.cpp)
uint32_t g_game_text = 0;  // [system] game_text: 0 the game's own, 1 es, 2 it, 3 pt, 4 pl, 5 ru, 6 es419, 7 tr
                           // (game_info.cpp)
}

namespace {

uint64_t Fnv(const std::string& s) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (unsigned char c : s) { h ^= c; h *= 0x100000001b3ull; }
    return h;
}

uint32_t Crc32(const uint8_t* p, size_t n) {
    // made once, thread-safe (two callers hold different locks - review)
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

uint16_t U16(const std::vector<uint8_t>& d, size_t at) { return uint16_t(d[at] | d[at + 1] << 8); }
uint32_t U32(const std::vector<uint8_t>& d, size_t at) { return uint32_t(U16(d, at) | uint32_t(U16(d, at + 2)) << 16); }
void Put16(std::vector<uint8_t>& d, size_t at, uint16_t v) { d[at] = uint8_t(v); d[at + 1] = uint8_t(v >> 8); }
void Put32(std::vector<uint8_t>& d, size_t at, uint32_t v) { Put16(d, at, uint16_t(v)); Put16(d, at + 2, uint16_t(v >> 16)); }

// UTF-16 (the table) <-> UTF-8 (the lookup and the translations)
std::string Utf8(const std::u16string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        uint32_t c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size()) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
        if (c < 0x80) o += char(c);
        else if (c < 0x800) { o += char(0xC0 | c >> 6); o += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += char(0xE0 | c >> 12); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
        else { o += char(0xF0 | c >> 18); o += char(0x80 | (c >> 12 & 63)); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
    }
    return o;
}
std::u16string Utf16(const std::string& s) {
    std::u16string o;
    for (size_t i = 0; i < s.size();) {
        uint32_t c = uint8_t(s[i]);
        int n = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
        c = n == 0 ? c : n == 1 ? c & 31 : n == 2 ? c & 15 : c & 7;
        for (int k = 1; k <= n && i + k < s.size(); k++) c = c << 6 | (uint8_t(s[i + k]) & 63);
        i += 1 + n;
        if (c >= 0x10000) { c -= 0x10000; o += char16_t(0xD800 + (c >> 10)); o += char16_t(0xDC00 + (c & 1023)); }
        else o += char16_t(c);
    }
    return o;
}

const cs::text::Line* Table(uint32_t lang, size_t& n) {
    switch (lang) {
        case 1: n = std::size(cs::text::k_es); return cs::text::k_es;
        case 2: n = std::size(cs::text::k_it); return cs::text::k_it;
        case 3: n = std::size(cs::text::k_pt); return cs::text::k_pt;
        case 4: n = std::size(cs::text::k_pl); return cs::text::k_pl;
        case 5: n = std::size(cs::text::k_ru); return cs::text::k_ru;
        case 6: n = std::size(cs::text::k_es419); return cs::text::k_es419;
        case 7: n = std::size(cs::text::k_tr); return cs::text::k_tr;
        default: n = 0; return nullptr;
    }
}

// a player's name mark, ~[var_PlayerNName], as {P} for the lookup; the mark found, to put back
std::string NoPlayer(const std::string& s, std::string& mark) {
    size_t a = s.find("~[var_Player");
    if (a == std::string::npos) return s;
    size_t b = s.find(']', a);
    if (b == std::string::npos) return s;
    mark = s.substr(a, b - a + 1);
    return s.substr(0, a) + "{P}" + s.substr(b + 1);
}

// the table with its texts translated; counts what was
std::vector<uint8_t> Translate(const uint8_t* p, size_t size, uint32_t lang, int& done, int& lines) {
    size_t n;
    const cs::text::Line* t = Table(lang, n);
    std::unordered_map<uint64_t, const char*> by;
    for (size_t i = 0; i < n; i++) by[t[i].hash] = t[i].text;
    std::u16string all;
    size_t i = (size >= 2 && p[0] == 0xFF && p[1] == 0xFE) ? 2 : 0;
    for (; i + 1 < size; i += 2) all += char16_t(p[i] | p[i + 1] << 8);
    std::u16string out;
    size_t at = 0;
    while (at <= all.size()) {
        size_t end = all.find(u"\r\n", at);
        std::u16string line = all.substr(at, end == std::u16string::npos ? std::u16string::npos : end - at);
        size_t eq = line.find(u" = \"");
        size_t close = line.rfind(u'"');
        if (eq != std::u16string::npos && close != std::u16string::npos && close > eq + 3) {
            lines++;
            std::u16string text = line.substr(eq + 4, close - eq - 4);
            size_t a = text.find_first_not_of(u" "), b = text.find_last_not_of(u" ");
            if (a != std::u16string::npos) {
                std::string mark, key = NoPlayer(Utf8(text.substr(a, b - a + 1)), mark);
                auto f = by.find(Fnv(key));
                if (f != by.end()) {
                    std::string tr = f->second;
                    if (!mark.empty())
                        if (size_t q = tr.find("{P}"); q != std::string::npos) tr.replace(q, 3, mark);
                    line = line.substr(0, eq + 4) + text.substr(0, a) + Utf16(tr) + text.substr(b + 1) + line.substr(close);
                    done++;
                }
            }
        }
        out += line;
        if (end == std::u16string::npos) break;
        out += u"\r\n";
        at = end + 2;
    }
    std::vector<uint8_t> o = {0xFF, 0xFE};
    for (char16_t c : out) { o.push_back(uint8_t(c)); o.push_back(uint8_t(c >> 8)); }
    return o;
}

// a font (.bmf, the XFONT format: "TN", version 2, the glyph count, the range count, the default character, six
// metrics; a u32 offset per glyph from the file's start; ranges of 16-character blocks, u16 first block, count, index
// into the blocks; blocks, u16 first glyph and a u16 mask of the characters present; the glyphs) with the letters it
// lacks added from game_font_data.h; the game's own glyphs as they were. Empty when it is not as expected
std::vector<uint8_t> MergeFont(const std::vector<uint8_t>& d, const cs::font::Added& add, int& added) {
    if (d.size() < 16 || d[0] != 'T' || d[1] != 'N' || U16(d, 2) != 2) return {};
    uint32_t n = U16(d, 4), nr = U16(d, 6);
    size_t ro = 16 + 4 * size_t(n), bo = ro + 6 * size_t(nr);
    if (bo > d.size()) return {};
    std::vector<uint32_t> offs(n);
    for (uint32_t i = 0; i < n; i++) offs[i] = U32(d, 16 + 4 * i);
    std::vector<uint32_t> sorted(offs);
    std::sort(sorted.begin(), sorted.end());
    std::map<uint32_t, std::vector<uint8_t>> glyphs;  // character -> its glyph
    for (uint32_t r = 0; r < nr; r++) {
        uint32_t first = U16(d, ro + 6 * r), count = U16(d, ro + 6 * r + 2), bi = U16(d, ro + 6 * r + 4);
        for (uint32_t b = 0; b < count; b++) {
            size_t at = bo + 4 * size_t(bi + b);
            if (at + 4 > d.size()) return {};
            uint32_t base = U16(d, at), mask = U16(d, at + 2), k = 0;
            for (uint32_t low = 0; low < 16; low++) {
                if (!(mask >> low & 1)) continue;
                uint32_t gi = base + k++;
                if (gi >= n || offs[gi] >= d.size()) return {};
                auto next = std::upper_bound(sorted.begin(), sorted.end(), offs[gi]);
                size_t end = next == sorted.end() ? d.size() : *next;
                glyphs[(first + b) * 16 + low].assign(d.begin() + offs[gi], d.begin() + end);
            }
        }
    }
    for (uint32_t i = 0; i < add.count; i++)
        if (!glyphs.count(add.glyphs[i].code)) {
            glyphs[add.glyphs[i].code].assign(add.glyphs[i].data, add.glyphs[i].data + add.glyphs[i].size);
            added++;
        }
    // blocks of 16 characters, ranges of consecutive blocks, the glyphs in character order
    std::vector<std::pair<uint32_t, uint32_t>> blocks;  // block number, mask
    for (auto& [ch, g] : glyphs) {
        if (blocks.empty() || blocks.back().first != ch >> 4) blocks.push_back({ch >> 4, 0});
        blocks.back().second |= 1u << (ch & 15);
    }
    std::vector<std::array<uint32_t, 3>> ranges;  // first block, count, first index into the blocks
    for (uint32_t i = 0; i < blocks.size(); i++)
        if (ranges.empty() || blocks[i].first != ranges.back()[0] + ranges.back()[1]) ranges.push_back({blocks[i].first, 1, i});
        else ranges.back()[1]++;
    uint32_t gn = uint32_t(glyphs.size());
    if (gn > 0xFFFF || ranges.size() > 0xFFFF) return {};
    std::vector<uint8_t> o(16 + 4 * size_t(gn) + 6 * ranges.size() + 4 * blocks.size());
    std::copy(d.begin(), d.begin() + 16, o.begin());
    Put16(o, 4, uint16_t(gn));
    Put16(o, 6, uint16_t(ranges.size()));
    size_t at = 16 + 4 * size_t(gn);
    for (auto& r : ranges) { Put16(o, at, uint16_t(r[0])); Put16(o, at + 2, uint16_t(r[1])); Put16(o, at + 4, uint16_t(r[2])); at += 6; }
    uint32_t gi = 0;
    for (auto& b : blocks) {
        Put16(o, at, uint16_t(gi)); Put16(o, at + 2, uint16_t(b.second)); at += 4;
        for (uint32_t m = b.second; m; m &= m - 1) gi++;
    }
    gi = 0;
    for (auto& [ch, g] : glyphs) {
        Put32(o, 16 + 4 * size_t(gi++), uint32_t(o.size()));
        o.insert(o.end(), g.begin(), g.end());
    }
    return o;
}

const cs::font::Added* FontAdds(const std::string& name) {
    std::string base = name.substr(name.find_last_of('/') + 1);
    for (char& ch : base) ch = char(std::tolower(uint8_t(ch)));
    for (const auto& a : cs::font::k_added)
        if (base == a.name) return &a;
    return nullptr;
}

// a zip again with some of its entries changed (change: the entry's name, its data; true when changed); empty when it
// is not as expected (the game's own then). Every entry the discs hold is stored, not compressed
using Adds = std::vector<std::pair<std::string, std::vector<uint8_t>>>;
Adds NoAdds() { return {}; }

// more: the entries to add, asked after every entry has been seen (a mod's ones the zip doesn't have)
template <class Change, class More = Adds (*)()>
std::vector<uint8_t> Rebuild(const std::vector<uint8_t>& z, Change change, More more = NoAdds) {
    // the end record, then the central directory
    if (z.size() < 22) return {};   // too short for a zip (review)
    size_t e = z.size() >= 22 ? z.size() - 22 : 0;
    while (e > 0 && U32(z, e) != 0x06054b50) e--;
    if (U32(z, e) != 0x06054b50) return {};
    uint16_t count = U16(z, e + 10);
    size_t cd = U32(z, e + 16);
    std::vector<uint8_t> out, dir;
    out.reserve(z.size() + 400000);
    bool any = false;
    size_t c = cd;
    for (uint16_t k = 0; k < count; k++) {
        if (c + 46 > z.size() || U32(z, c) != 0x02014b50) return {};
        uint16_t method = U16(z, c + 10), nl = U16(z, c + 28), xl = U16(z, c + 30), cl = U16(z, c + 32);
        uint32_t csize = U32(z, c + 20), local = U32(z, c + 42);
        if (c + 46 + size_t(nl) + xl + cl > z.size()) return {};   // a name or extra past the end (review)
        std::string name(reinterpret_cast<const char*>(&z[c + 46]), nl);
        if (local + 30 > z.size() || U32(z, local) != 0x04034b50) return {};
        size_t lh = 30 + U16(z, local + 26) + U16(z, local + 28);
        if (local + lh + csize > z.size()) return {};
        std::vector<uint8_t> entry(z.begin() + local, z.begin() + local + lh);
        std::vector<uint8_t> data(z.begin() + local + lh, z.begin() + local + lh + csize);
        std::vector<uint8_t> head(z.begin() + c, z.begin() + c + 46 + nl + xl + cl);
        if (method == 0 && change(name, data)) {
            uint32_t crc = Crc32(data.data(), data.size());
            Put32(entry, 14, crc); Put32(entry, 18, uint32_t(data.size())); Put32(entry, 22, uint32_t(data.size()));
            Put32(head, 16, crc); Put32(head, 20, uint32_t(data.size())); Put32(head, 24, uint32_t(data.size()));
            any = true;
        }
        Put32(head, 42, uint32_t(out.size()));
        out.insert(out.end(), entry.begin(), entry.end());
        out.insert(out.end(), data.begin(), data.end());
        dir.insert(dir.end(), head.begin(), head.end());
        c += 46 + nl + xl + cl;
    }
    // entries the zip doesn't have (a mod's new files): stored, as the game's own are
    const Adds adds = more();
    for (const auto& [name, data] : adds) {
        uint32_t crc = Crc32(data.data(), data.size());
        std::vector<uint8_t> entry(30 + name.size()), head(46 + name.size());
        Put32(entry, 0, 0x04034b50); Put16(entry, 4, 10); Put32(entry, 14, crc);
        Put32(entry, 18, uint32_t(data.size())); Put32(entry, 22, uint32_t(data.size())); Put16(entry, 26, uint16_t(name.size()));
        std::copy(name.begin(), name.end(), entry.begin() + 30);
        Put32(head, 0, 0x02014b50); Put16(head, 4, 20); Put16(head, 6, 10); Put32(head, 16, crc);
        Put32(head, 20, uint32_t(data.size())); Put32(head, 24, uint32_t(data.size())); Put16(head, 28, uint16_t(name.size()));
        Put32(head, 42, uint32_t(out.size()));
        std::copy(name.begin(), name.end(), head.begin() + 46);
        out.insert(out.end(), entry.begin(), entry.end());
        out.insert(out.end(), data.begin(), data.end());
        dir.insert(dir.end(), head.begin(), head.end());
        count++;
        any = true;
    }
    if (!any) return {};
    std::vector<uint8_t> end(z.begin() + e, z.begin() + e + 22);
    Put16(end, 8, count);
    Put16(end, 10, count);
    Put32(end, 12, uint32_t(dir.size()));
    Put32(end, 16, uint32_t(out.size()));
    Put16(end, 20, 0);  // no comment
    out.insert(out.end(), dir.begin(), dir.end());
    out.insert(out.end(), end.begin(), end.end());
    return out;
}

bool Is(const std::string& path, const char* file) {
    size_t n = std::strlen(file);
    if (path.size() < n || path.compare(path.size() - n, n, file) != 0) return false;
    if (path.size() == n) return true;
    char before = path[path.size() - n - 1];
    return before == '\\' || before == '/' || before == ':';
}

std::vector<uint8_t> Made(const std::string& path, const std::vector<uint8_t>& z) {
    static const char* kLang[] = {"", "Spanish", "Italian", "Brazilian Portuguese", "Polish", "Russian",
                                   "Latin American Spanish", "Turkish"};
    if (Is(path, "data.zip")) {
        int done = 0, lines = 0;
        auto o = Rebuild(z, [&](const std::string& name, std::vector<uint8_t>& data) {
            std::string lower = name;
            for (char& ch : lower) ch = char(std::tolower(uint8_t(ch)));
            if (lower != "ca/res/config/unicode.dat") return false;
            data = Translate(data.data(), data.size(), cs::g_game_text, done, lines);
            return true;
        });
        if (!o.empty()) LOGR("game text: %d of the game's %d lines in %s", done, lines, kLang[cs::g_game_text]);
        return o;
    }
    int fonts = 0, added = 0;
    auto o = Rebuild(z, [&](const std::string& name, std::vector<uint8_t>& data) {
        const cs::font::Added* a = FontAdds(name);
        if (!a) return false;
        std::vector<uint8_t> m = MergeFont(data, *a, added);
        if (m.empty()) return false;
        data = std::move(m);
        fonts++;
        return true;
    });
    if (!o.empty()) LOGR("game text: %d letters added to %d of the game's fonts", added, fonts);
    return o;
}

kernel::FileData Translated(const std::string& path) {
    if (cs::g_game_text < 1 || cs::g_game_text > 7) return nullptr;
    int which = Is(path, "data.zip") ? 0 : Is(path, "fonts.zip") ? 1 : -1;
    if (which < 0) return nullptr;
    static std::mutex lock;
    static kernel::FileData made[2];
    static bool tried[2] = {};
    std::lock_guard<std::mutex> g(lock);
    if (!tried[which]) {
        tried[which] = true;
        std::vector<uint8_t> z;
        if (!kernel::ReadGameFile(path, z)) { LOGR("game text: %s could not be read; the game's own", path.c_str()); return nullptr; }
        std::vector<uint8_t> o = Made(path, z);
        if (o.empty()) LOGR("game text: %s is not as expected; the game's own", path.c_str());
        else made[which] = std::make_shared<const std::vector<uint8_t>>(std::move(o));
    }
    return made[which];
}

// ---- mods
namespace fs = std::filesystem;
std::unordered_map<std::string, fs::path> g_mod_files;                          // "ca\x.bik" -> a mod's file
std::map<std::string, std::map<std::string, fs::path>> g_mod_entries;           // "data.zip" -> {"ca/res/a.dat" -> file}

std::string U8(const fs::path& p) {
    auto u = p.u8string();
    return std::string(u.begin(), u.end());
}
fs::path FromU8(const std::string& s) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(s.begin(), s.end()));
#else
    return fs::u8path(s);
#endif
}

std::string Lower(std::string t) {
    for (char& ch : t) ch = char(std::tolower(uint8_t(ch)));
    return t;
}

// the game's path without its drive ("d:\data.zip" -> "data.zip")
std::string Relative(const std::string& path) {
    std::string r = path;
    size_t colon = r.find(':');
    if (colon != std::string::npos && colon < 4) r = r.substr(colon + 1);
    while (!r.empty() && (r[0] == '\\' || r[0] == '/')) r.erase(0, 1);
    for (char& ch : r) if (ch == '/') ch = '\\';
    return Lower(r);
}

// a mod's mod.ini [Mod] keys (COGBox's layout): Name, Requires, Enabled; lower-case keys
std::map<std::string, std::string> ModIni(const fs::path& dir) {
    std::map<std::string, std::string> d;
    std::ifstream f(dir / "mod.ini");
    std::string l;
    bool in = false;
    auto trim = [](std::string x) {
        while (!x.empty() && (x.back() == ' ' || x.back() == '\r' || x.back() == '\t')) x.pop_back();
        size_t i = x.find_first_not_of(" \t");
        return i == std::string::npos ? std::string() : x.substr(i);
    };
    while (std::getline(f, l)) {
        l = trim(l);
        if (!l.empty() && l[0] == '[') { in = Lower(l) == "[mod]"; continue; }
        size_t eq = l.find('=');
        if (!in || eq == std::string::npos || l[0] == ';' || l[0] == '#') continue;
        std::string v = l.substr(eq + 1);
        if (size_t c = v.find(';'); c != std::string::npos) v = v.substr(0, c);
        d[Lower(trim(l.substr(0, eq)))] = trim(v);
    }
    return d;
}

void IndexMods() {
    if (cs::g_mods.empty()) return;
    const fs::path root = app::ExeDir() / "mods";
    // the ticked ones first, by folder and by mod.ini Name, for "Requires"
    std::vector<std::string> ticked;
    std::map<std::string, bool> known;
    for (size_t a = 0; a <= cs::g_mods.size();) {
        size_t c = cs::g_mods.find(',', a);
        std::string n = cs::g_mods.substr(a, c == std::string::npos ? std::string::npos : c - a);
        a = c == std::string::npos ? cs::g_mods.size() + 1 : c + 1;
        while (!n.empty() && n.front() == ' ') n.erase(0, 1);
        while (!n.empty() && n.back() == ' ') n.pop_back();
        if (n.empty()) continue;
        ticked.push_back(n);
    }
    // (review 2026-11-27) "Requires" counts only mods that will load: a missing folder or Enabled=false doesn't count,
    // and a mod left out for its own Requires doesn't count for the next (repeated until nothing more is left out)
    std::map<std::string, std::map<std::string, std::string>> loads;   // folder name -> its mod.ini
    for (const std::string& n : ticked) {
        if (n.find("..") != std::string::npos || n.find_first_of("\\/:") != std::string::npos) continue;
        std::error_code ec;
        if (!fs::is_directory(root / FromU8(n), ec)) continue;
        auto ini = ModIni(root / FromU8(n));
        if (ini.count("enabled") && Lower(ini["enabled"]) == "false") continue;
        loads[n] = ini;
    }
    for (bool changed = true; changed;) {
        changed = false;
        known.clear();
        for (auto& [n, ini] : loads) {
            known[Lower(n)] = true;
            if (ini.count("name")) known[Lower(ini.at("name"))] = true;
        }
        for (auto it = loads.begin(); it != loads.end();) {
            bool ok = true;
            if (it->second.count("requires")) {
                const std::string need = it->second.at("requires");
                for (size_t a = 0; a <= need.size();) {
                    size_t c = need.find(',', a);
                    std::string r = need.substr(a, c == std::string::npos ? std::string::npos : c - a);
                    a = c == std::string::npos ? need.size() + 1 : c + 1;
                    while (!r.empty() && r.front() == ' ') r.erase(0, 1);
                    while (!r.empty() && r.back() == ' ') r.pop_back();
                    if (!r.empty() && !known.count(Lower(r))) ok = false;
                }
            }
            if (ok) {
                ++it;
            } else {
                it = loads.erase(it);
                changed = true;
            }
        }
    }
    size_t from = 0;
    while (from <= cs::g_mods.size()) {
        size_t comma = cs::g_mods.find(',', from);
        std::string name = cs::g_mods.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
        from = comma == std::string::npos ? cs::g_mods.size() + 1 : comma + 1;
        while (!name.empty() && name.front() == ' ') name.erase(0, 1);
        while (!name.empty() && name.back() == ' ') name.pop_back();
        if (name.empty() || name.find("..") != std::string::npos || name.find_first_of("\\/:") != std::string::npos) continue;
        const fs::path dir = root / FromU8(name);
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) { LOGR("mods: %s is not in the mods folder", name.c_str()); continue; }
        auto ini = ModIni(dir);
        if (ini.count("enabled") && Lower(ini["enabled"]) == "false") { LOGR("mods: %s is off in its mod.ini", name.c_str()); continue; }
        if (ini.count("requires")) {
            std::string need = ini["requires"], missing;
            for (size_t a = 0; a <= need.size();) {
                size_t c = need.find(',', a);
                std::string r = need.substr(a, c == std::string::npos ? std::string::npos : c - a);
                a = c == std::string::npos ? need.size() + 1 : c + 1;
                while (!r.empty() && r.front() == ' ') r.erase(0, 1);
                while (!r.empty() && r.back() == ' ') r.pop_back();
                if (!r.empty() && !known.count(Lower(r))) missing += (missing.empty() ? "" : ", ") + r;
            }
            if (!missing.empty()) { LOGR("mods: %s left out: it needs %s, which is not ticked or not loading", name.c_str(), missing.c_str()); continue; }
        }
        int files = 0;
        for (auto it = fs::recursive_directory_iterator(dir, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) break;
            if (!it->is_regular_file(ec)) continue;
            std::string rel = Lower(U8(fs::relative(it->path(), dir, ec)));
            for (char& ch : rel) if (ch == '/') ch = '\\';
            std::string ext = rel.size() > 4 ? rel.substr(rel.size() - 4) : "";
            if (ext == ".exe" || ext == ".dll" || ext == ".xbe") continue;   // never a program
            if (rel == "mod.ini") continue;                                   // the mod's own description
            size_t z = rel.find(".zip\\");
            if (z != std::string::npos) {
                std::string member = rel.substr(z + 5);
                for (char& ch : member) if (ch == '\\') ch = '/';
                g_mod_entries[rel.substr(0, z + 4)][member] = it->path();
            } else {
                g_mod_files[rel] = it->path();
            }
            files++;
        }
        LOGR("mods: %s, %d files", name.c_str(), files);
    }
}

bool ReadHost(const fs::path& p, std::vector<uint8_t>& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

kernel::FileData Provide(const std::string& path) {
    const std::string rel = Relative(path);
    if (auto it = g_mod_files.find(rel); it != g_mod_files.end()) {   // a whole file from a mod
        static std::mutex lock;
        static std::unordered_map<std::string, kernel::FileData> kept;
        std::lock_guard<std::mutex> g(lock);
        if (auto k = kept.find(rel); k != kept.end()) return k->second;
        std::vector<uint8_t> d;
        kernel::FileData r;
        if (ReadHost(it->second, d)) r = std::make_shared<const std::vector<uint8_t>>(std::move(d));
        else LOGR("mods: %s could not be read", U8(it->second).c_str());
        kept[rel] = r;
        return r;
    }
    kernel::FileData base = Translated(path);
    auto me = g_mod_entries.find(rel);
    if (me == g_mod_entries.end()) return base;
    static std::mutex lock;
    static std::unordered_map<std::string, kernel::FileData> made;
    std::lock_guard<std::mutex> g(lock);
    if (auto k = made.find(rel); k != made.end()) return k->second;
    std::vector<uint8_t> z;
    if (base) z = *base;
    else if (!kernel::ReadGameFile(path, z)) { made[rel] = nullptr; return nullptr; }
    std::map<std::string, fs::path> left = me->second;   // the ones the zip doesn't have yet are added
    int replaced = 0;
    // the zip's own names, stored or not: a mod's entry for a compressed one can't replace it, and isn't added beside it
    std::map<std::string, bool> there;
    {
        size_t e = z.size() >= 22 ? z.size() - 22 : 0;
        while (e > 0 && U32(z, e) != 0x06054b50) e--;
        if (U32(z, e) == 0x06054b50) {
            size_t c = U32(z, e + 16);
            for (uint16_t k = 0, n = U16(z, e + 10); k < n && c + 46 <= z.size() && U32(z, c) == 0x02014b50; k++) {
                uint16_t nl = U16(z, c + 28);
                if (c + 46 + nl > z.size()) break;
                there[Lower(std::string(reinterpret_cast<const char*>(&z[c + 46]), nl))] = true;
                c += 46 + nl + U16(z, c + 30) + U16(z, c + 32);
            }
        }
    }
    auto o = Rebuild(z, [&](const std::string& name, std::vector<uint8_t>& data) {
        auto f = left.find(Lower(name));
        if (f == left.end()) return false;
        bool ok = ReadHost(f->second, data);
        left.erase(f);
        if (ok) replaced++;
        return ok;
    }, [&] {
        Adds adds;
        for (auto& [member, file] : left) {
            if (there.count(member)) { LOGR("mods: %s in %s is compressed there and can't be replaced", member.c_str(), rel.c_str()); continue; }
            std::vector<uint8_t> d;
            if (ReadHost(file, d)) adds.emplace_back(member, std::move(d));
        }
        return adds;
    });
    kernel::FileData r = base;
    if (!o.empty()) {
        r = std::make_shared<const std::vector<uint8_t>>(std::move(o));
        LOGR("mods: %s with %d entries replaced", rel.c_str(), replaced);
    } else {
        LOGR("mods: %s is not as expected; the mod's entries for it are not used", rel.c_str());
    }
    made[rel] = r;
    return r;
}

}  // namespace

namespace cs {
// after the settings load (game_info.cpp's Init): the translated table served from then on
void GameTextInit() {
    IndexMods();
    if ((g_game_text >= 1 && g_game_text <= 7) || !g_mod_files.empty() || !g_mod_entries.empty()) kernel::SetFileProvider(Provide);
}
}  // namespace cs

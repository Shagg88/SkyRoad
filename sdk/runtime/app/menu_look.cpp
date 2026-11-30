// The in-game menu's look: see menu_look.h. Crimson Skies: High Road to Revenge (patch 0032, Shagg 2026-11-14): the
// Athelas menu's workings, drawn the way the game draws its own menus (main menu, multiplayer, game setup, lobby,
// pause): the game's own sepia picture behind (Shagg 2026-11-14: "use the high resolution game art... pull the art from
// the users game files, so the art is never shipped"; "not so red"), darkened towards the menu's side; a dark band
// along the top with the game's logo and the screen's name in slanted gold letters; thin metal lines under the band
// and over the hint bar; cream capitals, the chosen one gold behind a small gold arrow over the game's yellow
// underline; dark boxes edged in gold; values between gold arrows; the black hint bar with the game's own round
// button pictures and narrow spaced capitals. The pictures come from the player's game files at run time (game code
// writes them, the overlay hands them in: SetPicture); none is in this code or the release. Without them: a plain
// dark backdrop and drawn buttons. Text sizes up a step (Shagg: "the text can be bigger").
// Fonts: free (SIL Open Font Licence) files beside the exe in fonts\ (fetched by the build from Google Fonts' GitHub,
// checked, never committed): Racing Sans One, Archivo Black, Arimo, Saira Condensed. Missing: the menu's earlier
// font. Our code (MIT).
#include "app/menu_look.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "app/app.h"

namespace app::look {

namespace {

ImU32 Rgb(int r, int g, int b, float a = 1) { return IM_COL32(r, g, b, int(std::clamp(a, 0.f, 1.f) * 255.f + 0.5f)); }
ImVec4 Rgb4(int r, int g, int b, float a = 1) { return ImVec4(r / 255.f, g / 255.f, b / 255.f, a); }
ImVec2 V(float x, float y) { return ImVec2(x, y); }

// the colours: the game's gold and metal; dark neutral browns where it had rust and maroon (the pictures bring the
// colour); cream for the words
ImU32 Sepia(float a = 1) { return Rgb(34, 28, 22, a); }      // the backdrop without a picture
ImU32 Band(float a = 1) { return Rgb(10, 8, 6, a); }         // the band along the top
ImU32 Box(float a = 1) { return Rgb(16, 12, 9, a); }         // the boxes (the game's frame: near black, see-through)
ImU32 Metal(float a = 1) { return Rgb(150, 146, 140, a); }   // the thin lines
ImU32 White(float a = 1) { return Rgb(248, 240, 224, a); }   // cream, as the game's parchment
ImU32 Shadow(float a = 1) { return Rgb(6, 4, 2, a); }
ImU32 Underline(float a = 1) { return Rgb(255, 236, 0, a); }  // the game's selection bar (ui_mainmenu_BUTTONsurround)

struct Picture {
    ImTextureRef tex;
    float w = 0, h = 0;
};
Picture g_pics[int(Pic::Count)];
const Picture* Pict(Pic p) {
    const Picture& q = g_pics[int(p)];
    return q.w > 0 ? &q : nullptr;
}

// the controllers' own button pictures (SetGlyph), by style and name; the style drawn now (SetPadStyle)
std::vector<std::pair<std::string, Picture>> g_glyphs[4];
int g_pad_style = 0;
const Picture* GlyphPict(int style, const std::string& name) {
    if (style < 0 || style > 3) return nullptr;
    for (const auto& [n, p] : g_glyphs[style])
        if (n.size() == name.size() && std::equal(n.begin(), n.end(), name.begin(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            }))
            return &p;
    return nullptr;
}

// a font file beside the exe (fonts\<name>), kept for the atlas; empty when missing
const std::vector<char>& FontFile(const char* name) {
    static std::vector<std::vector<char>> kept;
    kept.reserve(8);
    kept.emplace_back();
    std::ifstream f(app::ExeDir() / "fonts" / name, std::ios::binary);
    if (f) kept.back().assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return kept.back();
}
ImFont* AddFile(ImFontAtlas* atlas, const char* name, float size) {
    const std::vector<char>& d = FontFile(name);
    if (d.empty()) return nullptr;
    ImFontConfig c;
    c.OversampleH = 2;
    c.FontDataOwnedByAtlas = false;
    return atlas->AddFontFromMemoryTTF((void*)d.data(), int(d.size()), size, &c);
}

ImVec2 TextAt(ImDrawList* dl, ImFont* f, float size, ImVec2 p, ImU32 col, const char* text, float wrap = 0, bool shadow = true) {
    ImVec2 s = f->CalcTextSizeA(size, FLT_MAX, wrap, text);
    p = V(std::round(p.x), std::round(p.y));
    if (shadow) dl->AddText(f, size, V(p.x + size * 0.06f, p.y + size * 0.07f), Shadow(0.85f), text, nullptr, wrap);
    dl->AddText(f, size, p, col, text, nullptr, wrap);
    return s;
}

// letters spread apart (the hint bar's SELECT / BACK); its width
// capitals of UTF-8 text: ASCII, the Latin-1 and Extended-A letters (French, German, Polish...) and Cyrillic; others
// as they are (Japanese has none)
std::string Upper(const std::string& t) {
    std::string o;
    o.reserve(t.size());
    for (size_t i = 0; i < t.size();) {
        const unsigned char b = static_cast<unsigned char>(t[i]);
        uint32_t c = b;
        size_t n = 1;
        if (b >= 0xC0 && b < 0xE0 && i + 1 < t.size()) { c = ((b & 0x1Fu) << 6) | (static_cast<unsigned char>(t[i + 1]) & 0x3Fu); n = 2; }
        if (n == 1) {
            o += char(b >= 'a' && b <= 'z' ? b - 32 : b);
            i++;
            continue;
        }
        if ((c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x430 && c <= 0x44F)) c -= 0x20;
        else if (c >= 0x450 && c <= 0x45F) c -= 0x50;
        else if (((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177)) && (c & 1)) c -= 1;
        else if (((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) && !(c & 1)) c -= 1;
        o += char(0xC0 | (c >> 6));
        o += char(0x80 | (c & 0x3F));
        i += 2;
    }
    return o;
}

float Spaced(ImDrawList* dl, ImFont* f, float size, ImVec2 p, ImU32 col, const char* text, float gap, bool draw = true) {
    float x = p.x;
    char one[5] = {};
    for (const char* c = text; *c;) {   // a letter at a time: one to four bytes of UTF-8 (Russian, Japanese)
        const unsigned char b = static_cast<unsigned char>(*c);
        int n = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
        int k = 0;
        for (; k < n && c[k]; k++) one[k] = c[k];
        one[k] = 0;
        c += k;
        if (draw) dl->AddText(f, size, V(std::round(x), std::round(p.y)), col, one);
        x += f->CalcTextSizeA(size, FLT_MAX, 0, one).x + gap;
    }
    return x - p.x - (*text ? gap : 0);
}

// the game's slanted gold title: an outline, then gold that runs light at the top to deep orange at the bottom
ImVec2 GoldTitle(ImDrawList* dl, ImFont* f, float size, ImVec2 p, const char* text) {
    p = V(std::round(p.x), std::round(p.y));
    const float o = std::max(1.f, size * 0.035f);
    for (int dx = -1; dx <= 1; dx++)
        for (int dy = -1; dy <= 1; dy++)
            if (dx || dy) dl->AddText(f, size, V(p.x + dx * o, p.y + dy * o), Rgb(40, 12, 4), text);
    dl->AddText(f, size, V(p.x + o * 1.5f, p.y + o * 2.f), Rgb(30, 8, 2, 0.8f), text);
    ImVec2 s = f->CalcTextSizeA(size, FLT_MAX, 0, text);
    const int v0 = dl->VtxBuffer.Size;
    dl->AddText(f, size, p, IM_COL32_WHITE, text);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, V(p.x, p.y + s.y * 0.15f), V(p.x, p.y + s.y * 0.9f),
                                                  Rgb(255, 222, 92), Rgb(232, 138, 18));
    return s;
}

// the game's pointer: a small gold triangle pointing right
void Arrow(ImDrawList* dl, ImVec2 c, float h, ImU32 col) {
    dl->AddTriangleFilled(V(c.x - h * 0.45f, c.y - h * 0.5f), V(c.x + h * 0.55f, c.y), V(c.x - h * 0.45f, c.y + h * 0.5f), col);
}

// worn canvas: fixed pseudo-random fibres and blotches over the rust (the same every frame)
void Canvas(ImDrawList* dl, ImVec2 a, ImVec2 b, float u) {
    uint32_t s = 0x9E3779B9u;
    auto rnd = [&s]() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float(s & 0xFFFF) / 65535.f; };
    const float w = b.x - a.x, h = b.y - a.y;
    for (int i = 0; i < 70; i++) {  // dark and light blotches
        const ImVec2 c(a.x + rnd() * w, a.y + rnd() * h);
        const float r = (40 + rnd() * 160) * u;
        dl->AddCircleFilled(c, r, rnd() < 0.6f ? Rgb(10, 8, 6, 0.12f) : Rgb(140, 120, 90, 0.05f), 24);
    }
    for (int i = 0; i < 900; i++) {  // the weave: short threads, mostly level or upright
        const ImVec2 c(a.x + rnd() * w, a.y + rnd() * h);
        const float len = (4 + rnd() * 14) * u;
        const bool level = rnd() < 0.5f;
        dl->AddLine(c, V(c.x + (level ? len : 0), c.y + (level ? 0 : len)), rnd() < 0.5f ? Rgb(8, 6, 4, 0.22f) : Rgb(160, 140, 104, 0.10f),
                    std::max(1.f, 0.9f * u));
    }
}

// a controller button (round, its Xbox colour) or a key (a small dark plate); its width (draw false: only measured)
float Glyph(ImDrawList* dl, const Look& L, ImVec2 left_mid, float h, const std::string& name, bool draw = true) {
    ImFont* f = L.fonts.head;
    // two buttons together ("Back+Start"): each drawn, a little room between
    if (const size_t plus = name.find('+'); plus != std::string::npos && plus > 0 && plus + 1 < name.size()) {
        auto trim = [](std::string t) {   // "Back + Start": the names without the spaces
            while (!t.empty() && t.front() == ' ') t.erase(t.begin());
            while (!t.empty() && t.back() == ' ') t.pop_back();
            return t;
        };
        const float w1 = Glyph(dl, L, left_mid, h, trim(name.substr(0, plus)), draw);
        const float gap = h * 0.25f;
        return w1 + gap + Glyph(dl, L, V(left_mid.x + w1 + gap, left_mid.y), h, trim(name.substr(plus + 1)), draw);
    }
    // the controller's own picture (PlayStation, Nintendo; today's Xbox for what the game has no picture of: LB, Start)
    const Picture* own = GlyphPict(g_pad_style, name);
    const bool game_face = name.size() == 1 && std::strchr("ABXY", name[0]);
    if (!own && g_pad_style == 0 && !game_face) own = GlyphPict(3, name);
    if (own) {
        if (!draw) return h;
        const float s = h * 1.12f;
        dl->AddImage(own->tex, V(left_mid.x + (h - s) * 0.5f, left_mid.y - s * 0.5f), V(left_mid.x + (h + s) * 0.5f, left_mid.y + s * 0.5f));
        return h;
    }
    const bool face = game_face;
    if (face) {
        if (!draw) return h;
        const Pic which = name[0] == 'A' ? Pic::ButtonA : name[0] == 'B' ? Pic::ButtonB : name[0] == 'X' ? Pic::ButtonX : Pic::ButtonY;
        if (const Picture* p = Pict(which)) {  // the game's own button (32 x 32, a little room around it)
            const float s = h * 1.18f;
            dl->AddImage(p->tex, V(left_mid.x + (h - s) * 0.5f, left_mid.y - s * 0.5f), V(left_mid.x + (h + s) * 0.5f, left_mid.y + s * 0.5f));
            return h;
        }
        const float r = h * 0.5f;
        const ImVec2 c(left_mid.x + r, left_mid.y);
        ImU32 k = name[0] == 'A' ? Rgb(84, 168, 48) : name[0] == 'B' ? Rgb(212, 40, 32) : name[0] == 'X' ? Rgb(40, 104, 196) : Rgb(236, 190, 30);
        dl->AddCircleFilled(c, r, Rgb(230, 230, 224), 24);   // the silver rim
        dl->AddCircleFilled(c, r * 0.80f, k, 24);
        const float fs = h * 0.56f;
        ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, name.c_str());
        dl->AddText(f, fs, V(std::round(c.x - ts.x * 0.5f), std::round(c.y - ts.y * 0.52f)), White(), name.c_str());
        return h;
    }
    const float fs = h * 0.50f;
    ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, name.c_str());
    const float w = std::max(h * 1.1f, ts.x + h * 0.7f);
    if (!draw) return w;
    const ImVec2 a(left_mid.x, left_mid.y - h * 0.5f), b(left_mid.x + w, left_mid.y + h * 0.5f);
    dl->AddRectFilled(a, b, Rgb(52, 50, 48), h * 0.2f);
    dl->AddRect(a, b, Metal(0.9f), h * 0.2f, 0, std::max(1.f, L.u));
    dl->AddText(f, fs, V(std::round(a.x + (w - ts.x) * 0.5f), std::round(left_mid.y - ts.y * 0.52f)), White(), name.c_str());
    return w;
}

// the two thin metal lines the game draws under its title band and over its hint bar
void MetalLines(ImDrawList* dl, float x0, float x1, float y, float u) {
    dl->AddLine(V(x0, y), V(x1, y), Metal(0.85f), std::max(1.f, 1.5f * u));
    dl->AddLine(V(x0, y + 2 * u), V(x1, y + 2 * u), Rgb(10, 4, 2, 0.8f), std::max(1.f, 1.5f * u));
}

}  // namespace

// "Gold" is the game's gold (the overlay draws its accents with it)
ImU32 Gold(float a) { return Rgb(232, 168, 32, a); }
ImU32 GoldLight(float a) { return Rgb(252, 206, 70, a); }
ImU32 Text(float a) { return White(a); }
ImU32 Dim(float a) { return Rgb(208, 196, 174, a); }

const char* PictureFile(Pic p) {
    switch (p) {
        case Pic::Backdrop: return "backdrop.png";
        case Pic::Logo: return "logo.png";
        case Pic::ButtonA: return "button_a.png";
        case Pic::ButtonB: return "button_b.png";
        case Pic::ButtonX: return "button_x.png";
        case Pic::ButtonY: return "button_y.png";
        default: return "";
    }
}
void SetGlyph(int style, const std::string& name, ImTextureRef tex, int width, int height) {
    if (style < 0 || style > 3) return;
    g_glyphs[style].push_back({name, {tex, float(width), float(height)}});
}
void SetPadStyle(int style) { g_pad_style = style; }
const char* ButtonName(const std::string& name) {
    static const struct { const char* xbox; const char* ps; const char* ns; } kNames[] = {
        {"A", "Cross", "B"}, {"B", "Circle", "A"}, {"X", "Square", "Y"}, {"Y", "Triangle", "X"},
        {"LB", "L1", "L"}, {"RB", "R1", "R"}, {"LT", "L2", "ZL"}, {"RT", "R2", "ZR"},
        {"Back", "Share", "-"}, {"Start", "Options", "+"}, {"LS", "L3", "L stick"}, {"RS", "R3", "R stick"}};
    for (const auto& k : kNames)
        if (name == k.xbox) return g_pad_style == 1 ? k.ps : g_pad_style == 2 ? k.ns : k.xbox;
    return name.c_str();
}
void SetPicture(Pic p, ImTextureRef tex, int width, int height) {
    if (int(p) < 0 || p >= Pic::Count) return;
    g_pics[int(p)] = {tex, float(width), float(height)};
}
bool HasPicture(Pic p) { return int(p) >= 0 && p < Pic::Count && Pict(p); }

Fonts AddFonts(ImFontAtlas* atlas, ImFont* fallback) {
    Fonts f;
    f.title = AddFile(atlas, "RacingSansOne-Regular.ttf", 64.f);
    f.head = AddFile(atlas, "ArchivoBlack-Regular.ttf", 32.f);
    f.body = AddFile(atlas, "Arimo-Regular.ttf", 32.f);
    f.hint = AddFile(atlas, "SairaCondensed-SemiBold.ttf", 32.f);
    // letters these fonts don't have (Cyrillic, say): from the menu's earlier font, merged in behind
    if (fallback && fallback->Sources.Size) {
        for (ImFont* to : {f.title, f.head, f.body, f.hint}) {
            if (!to) continue;
            // a fresh config with the earlier font's data (a copy of its own would carry the loader's state, which
            // AddFont refuses, and its 48 px size: merged letters 1.5 times the text's - review)
            const ImFontConfig* src = fallback->Sources[0];
            ImFontConfig m;
            m.FontData = src->FontData;
            m.FontDataSize = src->FontDataSize;
            m.GlyphRanges = src->GlyphRanges;
            m.OversampleH = 2;
            m.MergeMode = true;
            m.DstFont = to;
            m.FontDataOwnedByAtlas = false;
            atlas->AddFont(&m);
        }
    }
    if (!f.head) f.head = fallback;
    if (!f.body) f.body = fallback;
    if (!f.title) f.title = f.head;
    if (!f.hint) f.hint = f.body;
    return f;
}

Look MakeLook(ImVec2 display, const Fonts& fonts, bool pad) {
    Look L;
    L.display = display;
    L.u = std::max(0.5f, display.y / 1080.f);
    const float w = std::min(display.x, display.y * 16.f / 9.f);
    L.c0 = V(std::floor((display.x - w) * 0.5f), 0.f);
    L.c1 = V(L.c0.x + w, display.y);
    L.pad = pad;
    L.fonts = fonts;
    return L;
}

void PushStyle(const Look& L) {
    const float u = L.u;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, V(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, V(14 * u, 8 * u));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, V(10 * u, 6 * u));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3 * u);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8 * u);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 2 * u);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, std::max(1.f, u));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, std::max(1.f, 1.5f * u));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 10 * u);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 22 * u);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, Rgb4(20, 16, 12, 0.97f));
    ImGui::PushStyleColor(ImGuiCol_Text, Rgb4(248, 240, 224));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, Rgb4(150, 138, 118));
    ImGui::PushStyleColor(ImGuiCol_Border, Rgb4(232, 168, 32, 0.9f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Rgb4(28, 22, 16, 0.9f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, Rgb4(52, 40, 26));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, Rgb4(72, 54, 30));
    ImGui::PushStyleColor(ImGuiCol_Button, Rgb4(28, 22, 16, 0.9f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Rgb4(58, 44, 28));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, Rgb4(84, 62, 32));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, Rgb4(252, 206, 70));
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, Rgb4(232, 168, 32));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, Rgb4(252, 206, 70));
    ImGui::PushStyleColor(ImGuiCol_Header, Rgb4(120, 92, 40, 0.45f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, Rgb4(150, 114, 48, 0.65f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, Rgb4(170, 128, 52));
    ImGui::PushStyleColor(ImGuiCol_Separator, Rgb4(150, 146, 140, 0.5f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0.15f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, Rgb4(110, 90, 56));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, Rgb4(170, 130, 60));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, Rgb4(232, 168, 32));
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));  // the rows and buttons show focus themselves
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0, 0, 0, 0.55f));
}
void PopStyle() {
    ImGui::PopStyleColor(25);
    ImGui::PopStyleVar(13);
}

void Backdrop(ImDrawList* dl, const Look& L) {
    const ImVec2 d = L.display;
    dl->PushClipRectFullScreen();
    if (const Picture* p = Pict(Pic::Backdrop)) {
        // the game's picture, filling the screen (cut at the sides or top and bottom to keep its shape), dimmed a
        // little, and darker still on the left where the settings are
        const float s = std::max(d.x / p->w, d.y / p->h), w = p->w * s, h = p->h * s;
        const ImVec2 a(std::round((d.x - w) * 0.5f), std::round((d.y - h) * 0.42f));
        dl->AddRectFilled(V(0, 0), d, Rgb(0, 0, 0));
        dl->AddImage(p->tex, a, V(a.x + w, a.y + h), V(0, 0), V(1, 1), Rgb(236, 228, 216));
        const ImU32 dark = Rgb(6, 4, 2, 0.62f), light = Rgb(6, 4, 2, 0.16f);
        dl->AddRectFilledMultiColor(V(0, 0), V(d.x * 0.68f, d.y), dark, light, light, dark);
        dl->AddRectFilledMultiColor(V(d.x * 0.68f, 0), d, light, Rgb(6, 4, 2, 0.0f), Rgb(6, 4, 2, 0.0f), light);
    } else {
        // no picture: a dark sepia canvas over the game, which shows through a little
        dl->AddRectFilled(V(0, 0), d, Sepia(0.94f));
        Canvas(dl, V(0, 0), d, L.u);
    }
    // a soft darkening at the edges
    const ImU32 none = IM_COL32(0, 0, 0, 0), edge = IM_COL32(0, 0, 0, 110);
    dl->AddRectFilledMultiColor(V(0, d.y * 0.7f), d, none, none, edge, edge);
    dl->PopClipRect();
}

// the line under the title band (the name kept from the Athelas look)
void ElfRule(ImDrawList* dl, const Look& L, float x0, float x1, float y) {
    (void)x0;
    (void)x1;
    MetalLines(dl, 0, L.display.x, y, L.u);
}

float Header(ImDrawList* dl, const Look& L, const char* game, const char* right) {
    const float u = L.u, x = L.c0.x + 64 * u, x1 = L.c1.x - 64 * u;
    const float band = 124 * u, ts = 66 * u;
    // the dark band, full width, as the game's
    dl->AddRectFilled(V(0, 0), V(L.display.x, band), Band(0.82f));
    // the game's logo (its main menu's), then the screen's name as the game's own pause screen ("GAME PAUSED"); the
    // game's name small at the right when there is no logo
    (void)right;
    float tx = x;
    const Picture* logo = Pict(Pic::Logo);
    if (logo) {
        // the logo (cut to its edges by the game code): the words in the band, the wings hanging just below it
        const float lh = band * 1.06f, lw = lh * logo->w / logo->h, top = 8 * u;
        dl->AddImage(logo->tex, V(x, top), V(x + lw, top + lh));
        tx = x + lw + 36 * u;
    }
    GoldTitle(dl, L.fonts.title, ts, V(tx, band - ts * 1.14f), app::Tr("GAME PAUSED"));
    if (game && *game && !logo) {
        const float rs = 22 * u;
        std::string g = game;
        g = Upper(g);
        const float w = Spaced(dl, L.fonts.hint, rs, V(0, 0), 0, g.c_str(), 2 * u, false);
        Spaced(dl, L.fonts.hint, rs, V(x1 - w, band - rs * 1.7f), Dim(0.9f), g.c_str(), 2 * u);
    }
    MetalLines(dl, 0, L.display.x, band, u);
    return band + 3 * u;
}

void Panel(ImDrawList* dl, ImVec2 a, ImVec2 b, const Look& L) {
    const float u = L.u, r = 10 * u;
    // the game's box (UI_live_signin_frame): near black, see-through, edged in a thin gold line with rounded corners
    dl->AddRectFilled(a, b, Box(0.74f), r);
    dl->AddRect(a, b, Gold(0.95f), r, 0, std::max(1.f, 2.f * u));
    dl->AddRect(V(a.x + 4 * u, a.y + 4 * u), V(b.x - 4 * u, b.y - 4 * u), Gold(0.18f), r * 0.7f, 0, std::max(1.f, u));
}

float Heading(ImDrawList* dl, const Look& L, ImVec2 p, const char* text, float size, float max_w) {
    float s = L.px(size * 1.25f);
    std::string up = text;
    up = Upper(up);
    if (max_w > 0) {  // a long name in a narrow box (4:3): smaller, to stay inside it
        float w = L.fonts.head->CalcTextSizeA(s, FLT_MAX, 0, up.c_str()).x;
        if (w > max_w) s = std::max(s * 0.6f, s * max_w / w);
    }
    TextAt(dl, L.fonts.head, s, p, Gold(), up.c_str());  // the game's gold headings ("PLAYER NAME")
    return s * 1.3f;
}

int Tabs(const Look& L, ImVec2 a, ImVec2 b, const std::vector<std::string>& names, int current, const char* prev,
         const char* next) {
    // the game's top-line choices (the lobby's GAME SETTINGS / QUIT GAME): capitals in a row, the chosen one gold
    // behind the gold arrow; the buttons that step through them at each end
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float u = L.u, h = b.y - a.y, gh = h * 0.56f;
    float x0 = a.x, x1 = b.x;
    if (prev && *prev) x0 += Glyph(dl, L, V(a.x, (a.y + b.y) * 0.5f), gh, prev) + 24 * u;
    if (next && *next) {
        const float w = Glyph(dl, L, V(0, 0), gh, next, false);
        Glyph(dl, L, V(b.x - w, (a.y + b.y) * 0.5f), gh, next);
        x1 -= w + 24 * u;
    }
    const int n = int(names.size());
    if (!n) return -1;
    const float fs = 34 * u, gap = 52 * u, arrow = 26 * u;
    std::vector<std::string> up(names);
    float total = 0;
    for (auto& s : up) {
        s = Upper(s);
        total += arrow + L.fonts.head->CalcTextSizeA(fs, FLT_MAX, 0, s.c_str()).x + gap;
    }
    total -= gap;
    float x = std::max(x0, x0 + ((x1 - x0) - total) * 0.5f);
    int clicked = -1;
    for (int i = 0; i < n; ++i) {
        const ImVec2 ts = L.fonts.head->CalcTextSizeA(fs, FLT_MAX, 0, up[size_t(i)].c_str());
        const ImVec2 ta(x, a.y), tb(x + arrow + ts.x, b.y);
        ImGui::SetCursorScreenPos(ta);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tab", V(tb.x - ta.x, tb.y - ta.y))) clicked = i;
        const bool hov = ImGui::IsItemHovered(), sel = i == current;
        ImGui::PopID();
        const float my = (a.y + b.y) * 0.5f;
        if (sel) {
            Arrow(dl, V(x + arrow * 0.4f, my), 14 * u, GoldLight());
            const float ly = my + ts.y * 0.5f + 4 * u;  // the game's yellow underline, with its shadow
            dl->AddRectFilled(V(x + arrow + 2 * u, ly + 2 * u), V(x + arrow + ts.x + 2 * u, ly + 6 * u), Shadow(0.9f));
            dl->AddRectFilled(V(x + arrow, ly), V(x + arrow + ts.x, ly + 4 * u), Underline());
        }
        TextAt(dl, L.fonts.head, fs, V(x + arrow, my - ts.y * 0.5f), sel ? GoldLight() : hov ? Text() : Dim(0.85f),
               up[size_t(i)].c_str());
        x = tb.x + gap;
    }
    return clicked;
}

bool Button(const Look& L, const char* label, ImVec2 size, bool primary) {
    // the game's menu line: white capitals; the chosen one gold behind the small gold arrow
    ImGui::PushID(label);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton("##b", size, ImGuiButtonFlags_EnableNav);
    const bool hov = ImGui::IsItemHovered() || (ImGui::IsItemFocused() && GImGui->NavCursorVisible);
    const bool held = ImGui::IsItemActive();
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float u = L.u, fs = std::min(36 * u, size.y * 0.56f), arrow = 28 * u;
    const char* end = ImGui::FindRenderedTextEnd(label);
    std::string text(label, end);
    text = Upper(text);
    ImVec2 ts = L.fonts.head->CalcTextSizeA(fs, FLT_MAX, 0, text.c_str());
    const float my = a.y + size.y * 0.5f;
    const bool lit = hov || held;
    if (lit) {
        Arrow(dl, V(a.x + arrow * 0.35f, my), 15 * u, GoldLight());
        const float ly = my + ts.y * 0.5f + 3 * u;  // the game's yellow underline under the chosen line, with its shadow
        dl->AddRectFilled(V(a.x + arrow + 2 * u, ly + 2 * u), V(a.x + arrow + ts.x + 2 * u, ly + 6 * u), Shadow(0.9f));
        dl->AddRectFilled(V(a.x + arrow, ly), V(a.x + arrow + ts.x, ly + 4 * u), Underline());
    }
    (void)primary;  // the game draws every line alike
    TextAt(dl, L.fonts.head, fs, V(a.x + arrow, my - ts.y * 0.5f + (held ? u : 0)), lit ? GoldLight() : Text(), text.c_str());
    return pressed;
}

bool Toggle(const Look& L, const char* id, bool* v, ImVec2 size) {
    // the game's value chooser ("< Dogfight >"): the value in gold between two small gold arrows, at the right
    const float u = L.u, fs = 34 * u, ar = 11 * u;
    const char *on = app::Tr("On"), *off = app::Tr("Off");   // in the menu's language
    const char* word = *v ? on : off;
    const float ww = std::max(L.fonts.head->CalcTextSizeA(fs, FLT_MAX, 0, off).x, L.fonts.head->CalcTextSizeA(fs, FLT_MAX, 0, on).x);
    const float w = std::min(size.x, ww + 4 * ar + 40 * u);
    const ImVec2 c = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(V(c.x + size.x - w, c.y));
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, V(w, size.y), ImGuiButtonFlags_EnableNav);
    if (clicked) *v = !*v;
    const bool hov = ImGui::IsItemHovered() || (ImGui::IsItemFocused() && GImGui->NavCursorVisible);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float my = a.y + size.y * 0.5f;
    const ImU32 col = hov ? GoldLight() : Gold();
    dl->AddTriangleFilled(V(a.x + ar * 1.6f, my - ar * 0.6f), V(a.x + ar * 0.6f, my), V(a.x + ar * 1.6f, my + ar * 0.6f), col);
    dl->AddTriangleFilled(V(a.x + w - ar * 1.6f, my - ar * 0.6f), V(a.x + w - ar * 0.6f, my), V(a.x + w - ar * 1.6f, my + ar * 0.6f), col);
    ImVec2 ts = L.fonts.head->CalcTextSizeA(fs, FLT_MAX, 0, word);
    TextAt(dl, L.fonts.head, fs, V(a.x + (w - ts.x) * 0.5f, my - ts.y * 0.5f), *v ? GoldLight() : Dim(), word);
    return clicked;
}

void Hints(ImDrawList* dl, const Look& L, const std::vector<Hint>& hints) {
    // the game's black bar along the bottom, a metal line over it, round buttons and narrow spaced capitals
    const float u = L.u, bar = 60 * u, y0 = L.display.y - bar - 30 * u, y = y0 + bar * 0.5f;
    const float gh = 36 * u, fs = 30 * u, gap = 50 * u, sp = 2.5f * u;
    dl->PushClipRectFullScreen();
    MetalLines(dl, 0, L.display.x, y0 - 4 * u, u);
    dl->AddRectFilled(V(0, y0), V(L.display.x, y0 + bar), Rgb(0, 0, 0, 0.92f));
    std::vector<std::string> up;
    float total = 0;
    for (const Hint& h : hints) {
        std::string s = h.label;
        s = Upper(s);
        up.push_back(s);
        total += Glyph(dl, L, V(0, 0), gh, h.glyph, false) + 10 * u + Spaced(dl, L.fonts.hint, fs, V(0, 0), 0, s.c_str(), sp, false) + gap;
    }
    total -= gap;
    float x = std::max(L.c0.x + 64 * u, (L.c0.x + L.c1.x - total) * 0.5f);
    for (size_t i = 0; i < hints.size(); i++) {
        x += Glyph(dl, L, V(x, y), gh, hints[i].glyph) + 10 * u;
        const float th = L.fonts.hint->CalcTextSizeA(fs, FLT_MAX, 0, "S").y;
        x += Spaced(dl, L.fonts.hint, fs, V(x, y - th * 0.52f), White(0.95f), up[i].c_str(), sp) + gap;
    }
    dl->PopClipRect();
}

}  // namespace app::look

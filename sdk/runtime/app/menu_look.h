// The in-game menu's look (menu_look.cpp): Crimson Skies: High Road to Revenge's own menus (patch 0032): the game's
// own pictures behind (read from the player's copy of the game at run time, never shipped: SetPicture), a dark band
// with the game's logo and the screen's name in slanted gold, cream capitals with the chosen one gold over the game's
// yellow underline, dark boxes edged in gold, and the black bar of button hints with the game's own button pictures.
// Without the pictures the same is drawn with Dear ImGui's shapes on a plain dark backdrop.
// Only ImGui: overlay.cpp decides what is on it, and a
// preview program can draw it without a game (sdk/harness/menu_preview.cpp).
#pragma once

#include <imgui.h>

#include <string>
#include <vector>

namespace app::look {

struct Fonts {
    ImFont* title = nullptr;  // Racing Sans One: the screen's name, slanted gold (the game's "MAIN MENU")
    ImFont* head = nullptr;   // Archivo Black: headings, tabs, buttons (the game's white capitals)
    ImFont* body = nullptr;   // Arimo: the text (the game's small plain lines)
    ImFont* hint = nullptr;   // Saira Condensed: SELECT / BACK in the bar
};
// the three fonts, added to the atlas (once); the text font gets fallback for letters it lacks
Fonts AddFonts(ImFontAtlas* atlas, ImFont* fallback);

// the frame's measures: u is one pixel of a 1080-line screen; c0..c1 the 16:9 area in the middle (ultrawide: the sides
// are dimmed only)
struct Look {
    ImVec2 display{0, 0};
    float u = 1;
    ImVec2 c0{0, 0}, c1{0, 0};
    bool pad = false;  // a controller is in use: its buttons in the hints, else the keys
    Fonts fonts;
    float px(float v) const { return v * u; }
};
Look MakeLook(ImVec2 display, const Fonts& fonts, bool pad);

// the game's own pictures, as files under the menu art folder (written from the player's game files at run time, by
// game code: app::g_menu_art); each drawn once SetPicture has it, else its stand-in
enum class Pic : int { Backdrop, Logo, ButtonA, ButtonB, ButtonX, ButtonY, Count };
const char* PictureFile(Pic p);  // "backdrop.png"...
void SetPicture(Pic p, ImTextureRef tex, int width, int height);
bool HasPicture(Pic p);
// a controller's own button pictures (glyphs\<kind>\ beside the exe: Kenney's Input Prompts, CC0): style as
// input::PromptStyle (1 PlayStation, 2 Nintendo, 3 today's Xbox), name as Hint::glyph ("A", "LB", "Start"...)
void SetGlyph(int style, const std::string& name, ImTextureRef tex, int width, int height);
// the button pictures drawn now (input::PromptStyle): 0 the game's own; the hints' and tabs' buttons follow it
void SetPadStyle(int style);
// a button's name as that controller calls it ("A" is "Cross" on a PlayStation pad), for text
const char* ButtonName(const std::string& name);

// the colours (the launcher's, app.h)
ImU32 Gold(float a = 1);
ImU32 GoldLight(float a = 1);
ImU32 Text(float a = 1);
ImU32 Dim(float a = 1);

// Dear ImGui's own widgets (sliders, lists) in the same colours, for as long as the menu draws
void PushStyle(const Look& L);
void PopStyle();

void Backdrop(ImDrawList* dl, const Look& L);
// "Athelas" and the game's name, the words on the right; returns the y under the line beneath them
float Header(ImDrawList* dl, const Look& L, const char* game, const char* right);
// a panel of dark stone with a gold edge, notched at the corners
void Panel(ImDrawList* dl, ImVec2 a, ImVec2 b, const Look& L);
// the elvish line: tapering gold ending in a scroll
void ElfRule(ImDrawList* dl, const Look& L, float x0, float x1, float y);
// a heading: a gold diamond and the words in Cinzel; returns its height
float Heading(ImDrawList* dl, const Look& L, ImVec2 p, const char* text, float size = 24, float max_w = 0);

// the tabs between a and b; the clicked one, or -1. prev / next: the buttons or keys that step through them
int Tabs(const Look& L, ImVec2 a, ImVec2 b, const std::vector<std::string>& names, int current, const char* prev,
         const char* next);
// a button: primary is the gold one (Back to the game)
bool Button(const Look& L, const char* label, ImVec2 size, bool primary);
// an on / off switch, right-aligned in size, with its word beside it
bool Toggle(const Look& L, const char* id, bool* v, ImVec2 size);

// the hints along the bottom: each a button or key picture and what it does
struct Hint {
    std::string glyph;  // "A", "B", "LB", "Back+Start", "Esc", "F10"...
    std::string label;
};
void Hints(ImDrawList* dl, const Look& L, const std::vector<Hint>& hints);

}  // namespace app::look

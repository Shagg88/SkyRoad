// SkyRoad's launcher (Shagg 2026-11-29: "the launcher looks like something out of Windows ME or XP. Let's modernize
// it a bit. Use Athelas and COGBox as references"; "Rebuild like Athelas/COGBox", "Same size as Athelas/COGBox").
// SDL3 and Dear ImGui as Athelas and COGBox are made, drawn with Direct3D 11 (the SDK builds SDL without its
// renderer, for the game), in the in-game F10 menu's look (sdk/runtime/app/menu_look.cpp): the launcher and the
// game's menu are one design.
//
// It reads and writes settings.toml exactly as the C# launcher (the old Launcher.cs, before 2026-11-29) did: the same keys, the
// same quoting, the same files beside it (launcher.ini, launcher_version.txt, launcher_language.txt), and starts the
// game the same way (--game, --config, XBE_LAUNCHED=1). Step 2 (Shagg 2026-11-29 "Start Step 2 now. Make sure we
// build an auto updater as well. There doesn't need to be a view tab, combine that with display. For controller tab,
// can you utilize the button glyphs ... in the More tab, can't you find a home for most of the things"): five pages,
// the updater (it looks at start and offers a newer release), Online, mods, saves, the tools, controllers.
//
// For a build job's screenshots: XBE_LAUNCHER_PAGE (0-4), XBE_LAUNCHER_LANG, XBE_LAUNCHER_SCROLL (pixels),
// XBE_LAUNCHER_ICONS (a button pictures choice), XBE_LAUNCHER_PAD=1 (the controller's hints) and
// XBE_LAUNCHER_SHOT=<file.bmp>: the window's picture saved after a few frames, then the launcher closes; nothing is
// written, asked or fetched in that mode.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>   // WinMain, calling main()
#include <imgui.h>
#include <imgui_internal.h>   // the D-pad between the two columns: FocusWindow, SetFocusID
#include <imgui_impl_sdl3.h>
#include <imgui_impl_dx11.h>
#include <d3d11.h>
#include <dxgi.h>

#include "launcher.h"

#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <fstream>
#include <set>
#include <sstream>
#include <thread>

#include "app/menu_look.h"

namespace look = app::look;
static ImVec2 V(float x, float y) { return ImVec2(x, y); }
static bool g_shotMode = false;
static int g_padDowns = 0;   // a build job's D-pad test
static SDL_Gamepad* g_pad = nullptr;   // the controller the launcher reads (the first plugged in)   // a build job's screenshot: nothing written, asked or fetched

// a build job's trace (XBE_LAUNCHER_SHOT set): each step of starting, beside the picture
static void Trace(const char* what) {
    static const std::string f = Env("XBE_LAUNCHER_SHOT");
    if (f.empty()) return;
    std::ofstream o(f + ".txt", std::ios::app);
    o << GetTickCount64() << " " << what << "\n";
}

// ---------------------------------------------------------------------------------------------------------------
// the rows: every setting, with its key, quoting and default (as the C# launcher's pages)
enum class Kind { Head, Combo, Check, Num, Text, Key, Presets, KeyReset, Mods, Buttons, Note, Online };
enum Special { kNone, kVersion, kLang, kAspect, kRes, kTex, kFrameGen, kBright, kUpscaler };
struct Opt { std::string label, value; };
struct Act { std::string label, tip; std::function<void()> run; };
struct Row {
    int page = 0;
    Kind kind = Kind::Combo;
    std::string sec, key, label, tip, def;
    std::vector<Opt> opts;
    std::vector<Act> acts;
    bool quote = false;
    bool always = false;   // written at every save (the C# main pages' rows); else only when changed (its More page's)
    bool pad = false;      // a controller button: its choices drawn with the buttons' pictures
    int special = kNone;
    int mn = 0, mx = 100, step = 1;
    // what it shows now, and what it showed when read
    int sel = 0, sel0 = 0;
    bool on = false, on0 = false;
    int num = 0, num0 = 0;
    std::string text, text0;
    char buf[4096] = {};   // a typed list of addresses (review: 255 bytes cut a long one)
    std::string Val() const { return sel >= 0 && sel < int(opts.size()) ? opts[size_t(sel)].value : ""; }
};
static std::vector<Row> g_rows;

static std::vector<Opt> C(std::initializer_list<const char*> pairs) {   // label, value, label, value... (labels translated)
    std::vector<Opt> o;
    for (auto it = pairs.begin(); it != pairs.end(); it += 2) o.push_back({Ts(*it), *(it + 1)});
    return o;
}
static Row& Add(Row r) { g_rows.push_back(std::move(r)); return g_rows.back(); }
static void Head(int page, const char* t) { Row r; r.page = page; r.kind = Kind::Head; r.label = Ts(t); Add(r); }
static Row& Combo(int page, const char* sec, const char* key, const char* label, std::vector<Opt> opts, const char* def,
                  const char* tip, bool quote, bool always = true) {
    Row r;
    r.page = page; r.kind = Kind::Combo; r.sec = sec; r.key = key; r.label = Ts(label); r.tip = Ts(tip);
    r.opts = std::move(opts); r.def = def; r.quote = quote; r.always = always;
    return Add(r);
}
static Row& Check(int page, const char* sec, const char* key, const char* label, const char* tip, bool def = false) {
    Row r;
    r.page = page; r.kind = Kind::Check; r.sec = sec; r.key = key; r.label = Ts(label); r.tip = Ts(tip); r.def = def ? "true" : "false";
    return Add(r);
}
static Row& Num(int page, const char* sec, const char* key, const char* label, int mn, int mx, int step, const char* def, const char* tip) {
    Row r;
    r.page = page; r.kind = Kind::Num; r.sec = sec; r.key = key; r.label = Ts(label); r.tip = Ts(tip); r.def = def;
    r.mn = mn; r.mx = mx; r.step = step;
    return Add(r);
}
struct ActDef { const char* label; const char* tip; std::function<void()> run; };
static void Buttons(int page, std::initializer_list<ActDef> acts) {
    Row r;
    r.page = page; r.kind = Kind::Buttons;
    for (const auto& a : acts) r.acts.push_back({Ts(a.label), Ts(a.tip), a.run});
    r.label = r.acts.empty() ? "" : r.acts[0].label;
    Add(r);
}

static const char* kKeyKeys[] = {"move_up", "move_down", "move_left", "move_right", "walk", "a", "b", "x", "y", "black", "white",
                                 "left_trigger", "right_trigger", "start", "back", "left_stick", "right_stick", "dpad_up",
                                 "dpad_down", "dpad_left", "dpad_right", "right_up", "right_down", "right_left", "right_right"};
static const char* kKeyNames[] = {"Steer: stick forward", "Steer: stick back", "Steer: left", "Steer: right", "Steer gently (hold)",
                                  "Use / accept (A)", "Brake (B)", "Steal a plane (X)", "Turbo boost (Y)", "Camera lock (Black)",
                                  "Broadcast, online (White)", "Fire secondary weapon (LT)", "Fire guns (RT)", "Pause menu (Start)",
                                  "Back (Back)", "Left stick click", "Stunts: right stick click", "View / menus: up",
                                  "View / menus: down", "View / menus: left", "View / menus: right", "Right stick up (stunts)",
                                  "Right stick down (stunts)", "Roll left", "Roll right"};
static const char* kKeyDefs[] = {"W", "S", "A", "D", "LAlt", "Mouse1, Enter", "LCtrl, Backspace", "Q", "Mouse2", "E", "Tab",
                                 "LShift", "Space, Mouse3", "Esc", "Grave", "F5", "", "Up", "Down", "Left", "Right", "R", "F", "Z", "C"};

// five pages (Shagg 2026-11-29: no View page, joined to Display; More's settings in their own pages)
enum Page { kDisplay, kGraphics, kControls, kLink, kMore, kPages };
static bool g_dlss = false;
static void CheckForUpdate(bool asked);

// the action alone: "Brake (B)" -> "Brake" (the button is in the list beside it), as the C# launcher shows it
static std::string NoButton(std::string s) {
    size_t p = s.rfind('(');
    if (p == std::string::npos) p = s.rfind("\xEF\xBC\x88");   // a full-width bracket (Japanese, Chinese)
    if (p != std::string::npos && (s.back() == ')' || (s.size() >= 3 && s.substr(s.size() - 3) == "\xEF\xBC\x89"))) {
        s = s.substr(0, p);
        while (!s.empty() && s.back() == ' ') s.pop_back();
    }
    return s;
}


static void MakeRows() {
    const bool wine = OnWine();
    // Display
    Row& ver = Combo(kDisplay, "", "", "Game version", C({"Japanese disc (v4)", "jp", "US / European disc (v1)", "us"}), "jp",
                     "Which copy of the game to play: the Japanese or the US / European disc. For system link everyone must pick the same one, unless the Japanese-disc players turn on 'Play with the US version' (the System link page). The European disc is the same game as the US one.", false);
    ver.special = kVersion;
    std::vector<Opt> langs{{Ts("Automatic (as Windows)"), "auto"}};
    for (size_t i = 0; i < std::size(kLangCodes); i++) langs.push_back({kLangNames[i], kLangCodes[i]});
    Combo(kDisplay, "", "", "Language", langs, "auto",
          "The launcher's language. The game uses it too where it can: its menus, mission text and subtitles.", false).special = kLang;
    Combo(kDisplay, "", "", "Aspect ratio", C({"4:3 (original)", "4:3", "Widescreen (fills your screen)", "16:9"}), "16:9",
          "4:3 keeps the original picture with bars at the sides. Widescreen fits your screen's shape (16:9, 21:9 or wider) and shows more of the world at the sides.", false).special = kAspect;
    Combo(kDisplay, "display", "", "Resolution",
          C({"Screen's own size", "0x0", "1280 x 720 (720p)", "1280x720", "1920 x 1080 (1080p)", "1920x1080", "2560 x 1440 (1440p)", "2560x1440",
             "3840 x 2160 (4K)", "3840x2160", "2560 x 1080 (21:9)", "2560x1080", "3440 x 1440 (21:9)", "3440x1440", "5120 x 2160 (21:9 4K)", "5120x2160",
             "1280 x 800 (Steam Deck)", "1280x800", "1920 x 1200 (16:10)", "1920x1200", "2560 x 1600 (16:10)", "2560x1600",
             "1024 x 768 (4:3)", "1024x768", "1600 x 1200 (4:3)", "1600x1200"}),
          "0x0", "The size of the picture. 'Screen's own size' matches your monitor.", false).special = kRes;
    Combo(kDisplay, "display", "mode", "Display mode", C({"Borderless (recommended)", "borderless", "Fullscreen", "fullscreen", "Windowed", "windowed"}),
          "borderless", "Borderless fills the screen and Alt-Tabs instantly.", true);
    Combo(kDisplay, "display", "vsync", "V-Sync", C({"On", "true", "Off", "false"}), "true", "Prevents tearing.", false);
    // (the View page joined Display: Shagg 2026-11-29)
    Combo(kDisplay, "graphics", "fps", "Frame rate",
          C({"30 (original)", "30", "40 (Steam Deck)", "40", "45", "45", "60", "60", "90", "90", "120", "120", "144", "144", "180", "180", "No limit", "0"}), "30",
          "Higher is smoother at the same game speed. V-Sync caps it at your screen's refresh rate.", true);
    Combo(kDisplay, "graphics", "fov", "Field of view", C({"Original", "0", "+5", "5", "+10", "10", "+15", "15", "+20", "20", "+30", "30"}), "0",
          "How wide the camera sees. Original is the console's view; more shows more around you.", true);
    // (TODO #61) how much the chase camera sways (issue #1); 100% is the console's sway at any frame rate
    Combo(kDisplay, "graphics", "camera_sway", "Camera sway", C({"100% (original)", "100", "75%", "75", "50%", "50", "25%", "25", "Off", "0"}), "100",
          "How much the chase camera sways behind your plane. 100% is the original at any frame rate; less is steadier.", true);   // (review 479) quoted, as the game and RecompLauncher write it
    Combo(kDisplay, "graphics", "draw_distance", "Draw distance", C({"100% (original)", "100", "150%", "150", "200%", "200", "300%", "300"}), "100",
          "How far ahead the world is drawn. More shows distant things sooner (less pop-in), at some cost in speed.", true);
    Combo(kDisplay, "graphics", "movie_display", "Cutscene display", C({"Small zoom (recommended)", "zoom", "Fit", "fit", "Stretch", "stretch", "4:3 (original)", "4:3"}),
          "zoom", "How the 640x480 movies fill a wide screen.", true);
    Combo(kDisplay, "display", "show_fps", "Frame rate counter", C({"Off", "false", "On", "true"}), "false", "Shows FPS in the corner.", false);
    Combo(kDisplay, "graphics", "low_latency", "Low latency", C({"Off", "false", "On", "true"}), "false",
          "Less delay between your controls and the screen: NVIDIA Reflex on an NVIDIA card, AMD Anti-Lag 2 on an AMD one (with a recent driver). Direct3D 12 only.", false);
    Combo(kDisplay, "graphics", "hud_at_edges", "HUD on wide screens", C({"At the edges", "true", "In the middle (4:3)", "false"}), "true",
          "With widescreen on: the gauge and the radar at the screen's edges, or kept where they are in the original 4:3 picture.", false);
    { Row r; r.page = kDisplay; r.kind = Kind::Presets; r.label = Ts("Preset"); Add(r); }
    // Graphics
    Combo(kGraphics, "display", "render_percent", "Render scale",
          C({"50%", "50", "75%", "75", "100% (native)", "100", "125%", "125", "150%", "150", "200% (supersampling)", "200", "300% (supersampling)", "300"}),
          "100", "Above 100% draws the game bigger then shrinks it: a much cleaner picture, costs speed.", true);
    Combo(kGraphics, "graphics", "anti_aliasing", "Anti-aliasing (MSAA)", C({"Off", "0", "2x", "2", "4x", "4", "8x", "8"}), "0", "Smooths jagged edges.", true);
    Combo(kGraphics, "graphics", "smaa", "SMAA edge smoothing", C({"On", "true", "Off", "false"}), "true", "Cheap extra edge smoothing, works with MSAA.", false);
    Combo(kGraphics, "graphics", "anisotropic_filtering", "Anisotropic filtering", C({"Off", "0", "2x", "2", "4x", "4", "8x", "8", "16x", "16"}), "16",
          "Keeps the ground, sea and runways sharp at an angle.", true);
    Combo(kGraphics, "graphics", "", "Texture detail", C({"Sharp (PC)", "sharp", "High", "high", "Original (console softness)", "original"}), "high",
          "Sharp uses the most detailed texture levels at a distance. Original matches the Xbox.", false).special = kTex;
    Combo(kGraphics, "graphics", "renderer", "Graphics API", C({"Direct3D 12 (recommended)", "0", "Vulkan (experimental)", "1"}), "0",
          wine ? "Steam Deck / Linux / Mac: Direct3D 12 is the one tested there. Vulkan has every option but DLSS, FSR and frame generation."
               : "Direct3D 12 has every option. Vulkan has every option but DLSS, FSR and frame generation.", true);
    g_dlss = HasRtx() && !wine;
    Combo(kGraphics, "graphics", "upscaler", "Upscaler", C({"Off", "0", "AMD FSR (any card)", "1"}), "0", "", true).special = kUpscaler;
    Combo(kGraphics, "graphics", "upscaler_quality", "Upscaler quality",
          C({"Native (DLAA / FSR AA)", "0", "Quality", "1", "Balanced", "2", "Performance", "3", "Ultra performance", "4"}), "1",
          "Native: full size, only smoothing. Quality is the best balance.", true);
    Row& dm = Combo(kGraphics, "graphics", "dlss_model", "DLSS model",
                    C({"Default (NVIDIA's choice)", "0", "K: best all-round (transformer)", "11", "J: like K, less ghosting, more flicker", "10",
                       "M: sharper, close to K's speed", "13", "L: sharpest and steadiest, slowest", "12",
                       "E: older model (CNN), fastest", "5", "F: older model (CNN), for Ultra performance", "6"}), "0",
                    "Which DLSS model draws the picture. Default lets NVIDIA pick for each quality mode (it may change with driver updates). K is the best all-round; L and M are sharper and steadier but slower. E and F are the older, lighter models (CNN): faster, and for older drivers. Only with DLSS on; experimental.", true);
    dm.mn = -1;   // shown only where DLSS is offered (set in Read)
    Combo(kGraphics, "graphics", "", "Frame generation (experimental)", C({"Off", "off", "2x", "2", "3x", "3", "4x", "4"}), "off",
          "Shows made-up frames between the game's own, for smoother motion: FSR's on any card, DLSS's on an RTX 40 or 50 (3x and 4x on an RTX 50 only). Adds a little control delay. Direct3D 12 only; needs the Upscaler set to FSR or DLSS.", true).special = kFrameGen;
    // System link
    auto text = [](int page, const char* sec, const char* key, const char* label, const char* tip) {
        Row r; r.page = page; r.kind = Kind::Text; r.sec = sec; r.key = key; r.label = Ts(label); r.tip = Ts(tip); r.quote = true; r.always = true;
        Add(r);
    };
    text(kLink, "network", "join_ip", "System link players",
         "Other players' addresses for system link past your own network (Radmin VPN, NordVPN Meshnet, ZeroTier), comma separated. Empty: your local network only.");
    text(kLink, "network", "interface_ip", "Network adapter address",
         "This PC's address on the VPN used for system link. Empty picks Radmin VPN or Hamachi if present, else your normal network.");
    Combo(kLink, "network", "host_upload", "Host upload",
          C({"Game's own (256 kbit/s)", "0", "512 kbit/s", "512", "1 Mbit/s", "1000", "2 Mbit/s", "2000"}), "0",
          "The game plans a match's traffic for 2003 home internet (256 kbit/s): with 15 or 16 players it sends to only 13 of them in full. 512 or more sends to them all. Only the host's setting counts; smaller matches don't change.", true);
    // Controls: the controller
    Head(kControls, "Controller");
    Combo(kControls, "input", "button_prompts", "Button pictures",
          C({"Automatic", "auto", "The game's own", "original", "Xbox", "xbox", "PlayStation", "playstation", "Nintendo", "nintendo"}), "auto",
          "The buttons shown as on your controller, here and in the game (the in-game menu has the same setting). Automatic: as the controller plugged in, PlayStation's for a Sony one, Nintendo's for a Nintendo one, Xbox's for any other.", true);
    static const char* ctlKeys[] = {"a", "b", "x", "y", "black", "white", "left_trigger", "right_trigger"};
    static const char* ctlNames[] = {"Use / accept (A)", "Brake (B)", "Steal a plane (X)", "Turbo boost (Y)", "Camera lock (Black)",
                                     "Broadcast, online (White)", "Fire secondary weapon (LT)", "Fire guns (RT)"};
    static const char* ctlDefs[] = {"A", "B", "X", "Y", "RB", "LB", "LT", "RT"};
    for (int i = 0; i < 8; i++) {
        Row& r = Combo(kControls, "controls", ctlKeys[i], ctlNames[i],
                       C({"A", "A", "B", "B", "X", "X", "Y", "Y", "LB", "LB", "RB", "RB", "LT", "LT", "RT", "RT", "Left stick click", "LS",
                          "Right stick click", "RS", "Nothing", "none"}),
                       ctlDefs[i], "The button on your controller that does this. As on the Xbox by default (the Xbox's Black and White buttons are the bumpers). The in-game menu changes the same setting.", true);
        r.label = NoButton(r.label);
        r.pad = true;   // each choice shown with its button picture
    }
    // (the More page's controller settings, moved in under it as the C# launcher moves them)
    Num(kControls, "input", "vibration", "Vibration (%)", 0, 100, 10, "100", "Controller rumble. 0 turns it off.");
    Num(kControls, "input", "stick_deadzone", "Stick deadzone (%)", 0, 50, 1, "0", "How far a stick must move before it counts. 0 leaves it to the game; raise it if your plane drifts.");
    Num(kControls, "input", "trigger_threshold", "Trigger sensitivity (%)", 0, 90, 5, "0", "How far a trigger must be pulled to count. 0 leaves it to the game.");
    Check(kControls, "input", "adaptive_triggers", "DualSense adaptive triggers", "A PlayStation 5 controller's triggers push back: the left one steadily, the right one vibrates as it is pulled.");
    Check(kControls, "input", "impulse_triggers", "Xbox impulse triggers", "An Xbox One or Xbox Series controller's triggers buzz: the right while it is pulled (the guns), the left with the game's rumble while it is held (rockets). The controller may then stop while the game isn't in front; turn it off if an older controller isn't found.");
    Check(kControls, "input", "tilt_steering", "Tilt to steer", "Tilting a controller with motion sensors (DualSense, DualShock 4, Switch Pro, Joy-Con) steers like the left stick. However you hold it when this turns on is the centre; Back + left stick click centres it again. On a Steam Deck, set up its gyro in Steam Input instead. Experimental.");
    Num(kControls, "input", "tilt_range", "Tilt range", 10, 60, 5, "30", "How far you tilt, in degrees, for a full push of the stick. Smaller is more sensitive.");
    Check(kControls, "window", "background_input", "Controller works in the background", "Controllers still play the game while another window is in front.", true);
    // the flight stick
    Head(kControls, "Flight stick");
    const std::string axisTip = Ts(" The game numbers the axes from 1 (a HOTAS's separate throttle carries on the count); its log names each one as you first move it.");
    auto axes = [](const std::string& key, const char* def) {
        std::vector<Opt> l{{Ts("None"), "0"}};
        for (int i = 1; i <= 32; i++) l.push_back({Ts("Axis ") + std::to_string(i), std::to_string(i)});
        int cur = int(Dec(Get("flight_stick", key, def), 0));
        if (cur > 32 && cur <= 64) l.push_back({Ts("Axis ") + std::to_string(cur), std::to_string(cur)});
        return l;
    };
    Combo(kControls, "flight_stick", "enabled", "Flight stick", C({"On", "true", "Off", "false"}), "true",
          "Play with a flight stick or HOTAS (Thrustmaster, Logitech, Saitek, VKB, Virpil...) as well as a controller. It is found when you plug it in.", false);
    Combo(kControls, "flight_stick", "player", "Plays as", C({"Player 1", "1", "Player 2", "2", "Player 3", "3", "Player 4", "4"}), "1",
          "Which player the stick flies for. With a controller on the same player, both work.", true);
    Combo(kControls, "flight_stick", "steer_x", "Steer left / right", axes("steer_x", "1"), "1", "", false).tip = Ts("The stick's side to side axis (usually Axis 1).") + axisTip;
    Combo(kControls, "flight_stick", "steer_y", "Steer up / down", axes("steer_y", "2"), "2", "", false).tip = Ts("The stick's forward and back axis (usually Axis 2).") + axisTip;
    Combo(kControls, "flight_stick", "roll", "Roll", axes("roll", "0"), "0", "", false).tip = Ts("Rolls the plane, as the right stick does: a twist grip or rudder pedals.") + axisTip;
    Combo(kControls, "flight_stick", "throttle", "Throttle", axes("throttle", "0"), "0", "", false).tip = Ts("The throttle lever: fly with it in the middle; pushed far forward it boosts, pulled far back it brakes.") + axisTip;
    Combo(kControls, "flight_stick", "invert_y", "Invert up / down", C({"Off", "false", "On", "true"}), "false", "Pushing the stick forward pulls the nose up instead of down.", false);
    // the keyboard and mouse
    Head(kControls, "Keyboard and mouse");
    Combo(kControls, "keyboard", "player", "Keyboard player", C({"Player 1", "1", "Player 2", "2"}), "1",
          "Which player the keyboard and mouse play as. Player 2 lets one person use the keyboard in split screen while another uses a controller.", false);
    Check(kControls, "keyboard", "enabled", "Keyboard and mouse on", "Play with the keyboard and mouse as well as a controller.", true);
    Num(kControls, "keyboard", "mouse_sensitivity", "Mouse sensitivity (%)", 10, 400, 10, "100", "How far a mouse movement steers while the left trigger's key is held (the mouse steers only then). 100 is the default.");
    Check(kControls, "keyboard", "mouse_invert_y", "Invert mouse up/down", "For mouse steering: moving the mouse forward points the nose down.");
    Check(kControls, "keyboard", "mouse_menus", "Mouse in the menus", "Wheel moves up and down, left click chooses, right click goes back.", true);
    for (size_t i = 0; i < std::size(kKeyKeys); i++) {
        Row r;
        r.page = kControls; r.kind = Kind::Key; r.sec = "keyboard"; r.key = kKeyKeys[i]; r.label = Ts(kKeyNames[i]); r.def = kKeyDefs[i];
        r.tip = Ts("Click, then press the key or mouse button for this (click again for the left mouse button). Click elsewhere to leave it as it was.");
        r.quote = true; r.always = true;
        Add(r);
    }
    { Row r; r.page = kControls; r.kind = Kind::KeyReset; r.label = Ts("Reset to defaults"); Add(r); }
    // More
    Head(kGraphics, "Picture");
    Num(kGraphics, "graphics", "brightness", "Brightness", 50, 200, 5, "1.00", "100 is the game's own picture. Higher lifts dark scenes.").special = kBright;
    Combo(kGraphics, "graphics", "colour_look", "Colour look", C({"Original", "original", "Film", "film", "Vivid", "vivid", "Dark fantasy", "dark"}), "original",
          "Original: the game's colours. Film: richer contrast. Vivid: stronger colour. Dark fantasy: cooler and moodier. ] switches while playing.", true, false);
    Num(kGraphics, "graphics", "look_strength", "Look strength (%)", 0, 100, 10, "100", "How strongly the colour look is applied.");
    Combo(kGraphics, "graphics", "colour_blind", "Colour-blind help",
          C({"Off", "0", "Red-weak (protanopia)", "1", "Green-weak (deuteranopia)", "2", "Blue-weak (tritanopia)", "3"}), "0",
          "Shifts the colours your eyes mix up towards ones they tell apart, for red-weak (protanopia), green-weak (deuteranopia) or blue-weak (tritanopia) colour vision.", true, false);
    Num(kGraphics, "graphics", "sharpening", "Sharpening", 0, 100, 5, "0", "Crisper picture. 0 is off. [ toggles it while playing.");
    Check(kGraphics, "graphics", "smooth_2d", "Smooth menus and HUD", "Menu pictures, icons and text are upscaled smoothly instead of turning blocky.", true);
    Check(kGraphics, "graphics", "hdr", "HDR (HDR screens with Windows HDR on)", "Fire, sky and lights shine brighter on an HDR screen.");
    Head(kDisplay, "Sound");
    Combo(kDisplay, "audio", "output", "Sound output", C({"Stereo", "0", "5.1 surround (experimental)", "1"}), "0",
          "Stereo, or 5.1 surround for surround speakers or a receiver: the game's sounds come from all around, as on the Xbox with Dolby Digital. Takes effect at the next start. Experimental.", true, false);
    Head(kDisplay, "Cutscenes");
    Check(kDisplay, "graphics", "movie_subtitles", "Movie subtitles (from .srt files)", "Subtitles for the film clips from .srt files in the subtitles folder.", true);
    Num(kDisplay, "graphics", "movie_sharpening", "Sharper cutscenes", 0, 100, 5, "75", "Sharpens the 640x480 movies before they are stretched. 0 is off.");
    Check(kLink, "network", "us_compatible", "Play with the US version (Japanese disc)", "System link with players on the US disc. Everyone on the Japanese disc must turn it on. Chicken Pox and Gun Heist are played as Dogfight / Team Dogfight; don't pick the Badlands, Caverns or Lost Plateau maps (the US disc doesn't have them).");
    Head(kDisplay, "Window");
    Check(kGraphics, "graphics", "live_upscale", "Sharper HUD, menus and text (AI)", "Redraws the HUD, menus and text 4x sharper with Real-ESRGAN on your graphics card while you play. Each picture is done once, a moment after it first appears, and kept for next time.");
    Check(kDisplay, "display", "skip_intro", "Skip intro films", "Starts at the title screen, without the Microsoft Game Studios and FASA logo films.");
    Check(kDisplay, "window", "pause_unfocused", "Pause when in the background", "The game stops while another window is in front, and carries on when you come back.");
    Check(kDisplay, "window", "mute_unfocused", "Mute when in the background", "No sound while another window is in front.");
    Head(kMore, "Gameplay");
    Check(kMore, "gameplay", "invincible", "Invincible", "Your plane takes no damage (the game's own cheat). Single player only.");
    Check(kMore, "gameplay", "super_guns", "Super guns", "Your guns do far more damage (the game's own cheat). Single player only.");
    Check(kMore, "gameplay", "all_planes", "All planes", "Every plane can be chosen (the game's own cheat). Single player only.");
    Check(kMore, "gameplay", "ultra_hard", "Ultra Hard difficulty", "Ultra Hard can be chosen for a new pilot (the game's own cheat).");
    Num(kMore, "gameplay", "damage_taken", "Damage taken (%)", 10, 400, 10, "100", "How much damage your plane takes: 100 is the game's own, lower is easier. Single player only.");
    Num(kMore, "gameplay", "damage_dealt", "Damage to others (%)", 10, 400, 10, "100", "How much damage the other planes take: 100 is the game's own, higher is easier. Single player only.");
    Combo(kMore, "gameplay", "slow_motion", "Slow motion", C({"Off", "100", "75%", "75", "50%", "50", "25%", "25"}), "100",
          "Single player missions run slower (the game's own slow motion). Experimental.", true, false);
    Num(kMore, "system", "fast_forward_speed", "Fast forward speed (hold F9)", 2, 8, 1, "3", "How many times faster the game runs while F9 is held.");
    Check(kMore, "textures", "dump", "Save game textures", "For making texture packs: every picture the game uses is saved as a PNG in textures\\dump as you play.");
    // Online (was its own panel): host with your code, or join a friend's, on the System link page
    Head(kLink, "Online play");
    { Row r; r.page = kLink; r.kind = Kind::Online; r.label = Ts("Online play"); Add(r); }
    // the More page's tools (Shagg 2026-11-29: the rest found homes on the other pages)
    Head(kMore, "Mods");
    { Row r; r.page = kMore; r.kind = Kind::Mods; r.label = Ts("Mods");
      r.tip = Ts("Ticked mods are used, in this order: one lower in the list wins over one above it. A mod is laid out like the game's files; the game's own files are never changed."); Add(r); }
    Head(kMore, "Saves and help");
    Buttons(kMore, {{"Back up saves", "Zips your saves into the Backups folder.", BackUpSavesClick},
                    {"Restore saves...", "Puts back saves from a backup. The saves you have now are zipped and kept first, so nothing is lost.", RestoreSavesClick}});
    Buttons(kMore, {{"Report a problem", "Makes one zip with the newest logs, your settings and a description of this PC (your Windows user name taken out). Nothing is sent.", ReportProblem},
                    {"Open logs", "The game's log files, for when something went wrong.", OpenLogs}});
    Buttons(kMore, {{"What's new", "Every release's notes, from this project's GitHub page.", WhatsNew},
                    {"Check for updates", "Looks for a newer release on this project's GitHub page now.", [] { CheckForUpdate(true); }}});
    Buttons(kMore, {{"Check this PC", "Checks that the game and your game files are in place.", [] { ShowPcCheck(false); }},
                    {"Desktop shortcut", "Puts a Crimson Skies shortcut to this launcher on your desktop.", MakeShortcut}});
    Buttons(kMore, {{"Add to Steam", "Adds Crimson Skies to your Steam library, so it starts from Steam (and a Steam Deck's Game Mode). Close Steam first.", AddToSteam},
                    {"Clear shaders", "If the picture looks wrong after a driver update: sets the saved shaders aside (in _old-files) so the game makes them again.", ClearShaders}});
    Check(kMore, "launcher", "check_updates", "Check for updates at start", "Looks for a newer release each time the launcher opens, and offers it. Your settings and saves stay as they are.", true);
    { Row r; r.page = kMore; r.kind = Kind::Note;
      r.label = Ts("This product uses NVIDIA DLSS and AMD FSR. NVIDIA, NVIDIA RTX and DLSS are trademarks of NVIDIA Corporation. Button pictures by Kenney."); Add(r); }
}


// ---------------------------------------------------------------------------------------------------------------
// the window's state
struct App {
    SDL_Window* win = nullptr;
    // drawn with Direct3D 11 (the SDK builds SDL without its renderer, for the game)
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    IDXGISwapChain* chain = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    int bw = 0, bh = 0;
    look::Fonts fonts;
    int page = 0;
    int hover = -1;
    std::string hoverTip, hoverHead;   // a part of a row (a mod, a button) with words of its own
    bool quit = false, restart = false, noWrite = false;
    double savedAt = -10;
    std::string endNote;
    // the game running: the window hidden, the game followed by name
    bool playing = false;
    ULONGLONG playStarted = 0;
    int gone = 0;
    fs::file_time_type started;
    fs::path playDir;
    bool pad = false;   // a controller in use: its buttons in the hints
};
static App* g_app = nullptr;
static std::string g_note;      // a line under the help (a key given twice, a save that failed)
static std::string g_langStart, g_texWas;
static int g_waitKey = -1;      // the keyboard row waiting for a key
// the row the controller's (or arrow keys') cursor is on, last frame and this (Shagg 2026-11-29 "DPad doesn't work")
static int g_navRow = -1, g_navRowNow = -1;
// the launcher's own cursor (Shagg 2026-11-29 "DPad and left joystick should be able to do the same thing in the
// launcher menus. Same goes for other controllers and the arrow keys and WASD keys"; "Jumping from the right menu (play
// save exit) to the left menu (settings choices) is a pain"): every setting and button is listed as it is drawn, in
// two columns (the settings; Play / Save / Exit) and in lines; up / down go line by line in a column, left / right
// along a line's own buttons, else to the other column, back where the cursor was there
struct NavIt { ImGuiID id; ImGuiWindow* win; int col, line; ImRect rel; };
static std::vector<NavIt> g_nav, g_navNow;   // last frame's list, this frame's
static int g_navLine = 0;
static ImGuiID g_lastCol[2] = {0, 0};
enum NavReq { kNavNone, kNavUp, kNavDown, kNavLeft, kNavRight };
static int g_navReq = kNavNone;
static bool g_navShow = true;
// the item just drawn, in a column; on the line before it, or a new line
static void NavReg(int col, bool sameLine = false) {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    const ImGuiID id = ImGui::GetItemID();
    if (!id || !w) return;
    if (!sameLine || g_navNow.empty()) g_navLine++;
    ImRect rr(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    rr.Translate(ImVec2(w->Scroll.x - w->Pos.x, w->Scroll.y - w->Pos.y));
    g_navNow.push_back({id, w, col, g_navLine, rr});
}
// a button, listed on the line before it (the mods' and Online's rows of buttons)
static bool NavB(const char* label, ImVec2 size) {
    const bool p = ImGui::Button(label, size);
    NavReg(0, true);
    return p;
}


// ---- messages, questions, work in the background
struct Modal {
    std::string title, text;
    std::vector<std::string> buttons;
    std::function<void(int)> then;
    std::string check;   // a tick box under the text ("Don't show this again")
    bool ticked = false;
    std::function<void(int, bool)> thenChecked;
};
static std::deque<Modal> g_modals;
// (review) never destroyed: a thread still finding an address at exit may post after the rest has closed
static std::mutex& g_postM = *new std::mutex;
static std::vector<std::function<void()>>& g_posted = *new std::vector<std::function<void()>>;
static std::atomic<bool> g_closing{false};
struct JobRun {
    std::string title;
    bool cancellable = false;
    Job job;
    std::function<void(Job&)> work;
    std::function<void()> then;
    std::thread t;
    std::atomic<bool> done{false};
};
static std::unique_ptr<JobRun> g_job;                    // the one running
static std::deque<std::unique_ptr<JobRun>> g_jobsWaiting;  // one at a time

void Post(std::function<void()> f) {
    if (g_closing) return;
    std::lock_guard<std::mutex> l(g_postM);
    g_posted.push_back(std::move(f));
}
void Message(const std::string& title, const std::string& text) {
    if (g_shotMode) return;
    Modal m;
    m.title = title; m.text = text; m.buttons = {T("OK")};
    g_modals.push_back(std::move(m));
}
void Ask(const std::string& title, const std::string& text, const std::string& yes, const std::string& no, std::function<void(bool)> then) {
    if (g_shotMode) return;
    Modal m;
    m.title = title; m.text = text; m.buttons = {yes, no};
    m.then = [then](int i) { if (then) then(i == 0); };
    g_modals.push_back(std::move(m));
}
static void StartJob(std::unique_ptr<JobRun> j) {
    JobRun* p = j.get();
    p->t = std::thread([p] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);   // for what makes shortcuts or reads Windows' settings
        try { p->work(p->job); } catch (...) {}
        CoUninitialize();
        p->done = true;
    });
    g_job = std::move(j);
}
void RunJob(const std::string& title, bool cancellable, std::function<void(Job&)> work, std::function<void()> then) {
    if (g_shotMode) return;
    auto j = std::make_unique<JobRun>();
    j->title = title;
    j->cancellable = cancellable;
    j->work = std::move(work);
    j->then = std::move(then);
    if (g_job) g_jobsWaiting.push_back(std::move(j));
    else StartJob(std::move(j));
}
// each frame: a finished job's then() run, the next one started
static void UpdateJobs() {
    if (g_job && g_job->done) {
        g_job->t.join();
        auto then = std::move(g_job->then);
        g_job.reset();
        if (then) then();
    }
    if (!g_job && !g_jobsWaiting.empty()) {
        auto j = std::move(g_jobsWaiting.front());
        g_jobsWaiting.pop_front();
        StartJob(std::move(j));
    }
    std::vector<std::function<void()>> now;
    {
        std::lock_guard<std::mutex> l(g_postM);
        now.swap(g_posted);
    }
    for (auto& f : now) f();
}
void PickFile(const std::string& title, const char* filterName, const char* pattern, const fs::path& start, std::function<void(fs::path)> then) {
    if (g_shotMode) return;
    (void)title;
    static SDL_DialogFileFilter filter;
    static std::string name, pat, startText;
    name = filterName;
    pat = pattern;
    filter = {name.c_str(), pat.c_str()};
    std::error_code ec;
    startText = !start.empty() && fs::is_directory(start, ec) ? PathText(start) : "";
    auto* keep = new std::function<void(fs::path)>(std::move(then));
    SDL_ShowOpenFileDialog([](void* ud, const char* const* list, int) {
        auto* f = static_cast<std::function<void(fs::path)>*>(ud);
        const fs::path chosen = list && list[0] ? fs::path(W(list[0])) : fs::path();
        Post([f, chosen] { (*f)(chosen); delete f; });
    }, keep, g_app ? g_app->win : nullptr, &filter, 1, startText.empty() ? nullptr : startText.c_str(), false);
}
void ReopenLauncher() {
    if (!g_app) return;
    g_app->quit = true;
    g_app->restart = true;
}

// ---- mods: the list as shown (ticked, in order), written as [system] mods
static std::vector<Mod> g_mods;
static int g_modSel = -1;
std::string CurrentMods() {
    std::string s;
    for (const auto& m : g_mods) if (m.on) s += (s.empty() ? "" : ",") + m.name;
    return s;
}
static void WriteMods() {
    std::vector<std::string> used;
    for (const auto& m : g_mods) if (m.on) used.push_back(m.name);
    // a ticked mod whose folder is away for now (a moved drive) keeps its place at the end
    std::stringstream ss(Get("system", "mods", ""));
    for (std::string m; std::getline(ss, m, ',');) {
        m = Trim(m);
        if (m.empty()) continue;
        bool listed = false;
        for (const auto& x : g_mods) if (Lower(x.name) == Lower(m)) listed = true;
        if (!listed) used.push_back(m);
    }
    std::string mods;
    for (size_t i = 0; i < used.size(); i++) mods += (i ? "," : "") + used[i];
    if (mods != Get("system", "mods", "")) Set("system", "mods", mods, true);
}


static int Find(const std::vector<Opt>& o, const std::string& v) {
    for (size_t i = 0; i < o.size(); i++) if (o[i].value == v) return int(i);
    return -1;
}
static void Pick(Row& r, const std::string& v) {
    int i = Find(r.opts, v);
    if (i >= 0) r.sel = i;
}
static Row* RowAt(const char* sec, const char* key) {
    for (auto& r : g_rows) if (r.sec == sec && r.key == key) return &r;
    return nullptr;
}
static Row* RowSpecial(int s) {
    for (auto& r : g_rows) if (r.special == s) return &r;
    return nullptr;
}

// no choice saved yet: the disc the player gave (Shagg 2026-11-29 "The launcher needs to default to whatever disc the
// end user provides"): the US / European disc when only that one's files are here, else the Japanese
static std::string DefaultDisc() {
    std::error_code ec;
    auto has = [&](const fs::path& d) {
        if (!fs::is_directory(d, ec)) return false;
        if (fs::exists(d / "default.xbe", ec)) return true;
        for (const auto& f : fs::directory_iterator(d, ec)) if (Lower(f.path().extension().string()) == ".iso") return true;
        return false;
    };
    const bool us = has(Root() / "game-us") || has(Root() / "games" / "xbox-us" / "crimson-skies");
    const bool jp = has(Root() / "game-jp") || has(Root() / "assets");
    return us && !jp ? "us" : "jp";
}
static void ReadRows() {
    for (auto& r : g_rows) {
        switch (r.kind) {
        case Kind::Combo: {
            std::string cur;
            switch (r.special) {
            case kVersion: cur = ReadSmall(Root() / "launcher_version.txt", DefaultDisc()); break;
            case kLang: cur = ReadSmall((Root() / "launcher_language.txt"), "auto"); break;
            case kAspect: cur = ReadSmall(Root() / "launcher.ini", "16:9"); if (cur == "21:9") cur = "16:9"; break;
            case kRes: cur = Get("display", "width", "0") + "x" + Get("display", "height", "0"); break;
            case kTex:
                cur = Get("graphics", "console_textures", "false") == "true" ? "original" : Dec(Get("graphics", "lod_bias", "0"), 0) <= -0.25 ? "sharp" : "high";
                break;
            case kFrameGen: {
                std::string on = Get("graphics", "frame_generation", "off");
                cur = on == "on" || on == "true" || on == "1" ? Get("graphics", "frame_generation_frames", "2") : "off";
                break;
            }
            case kUpscaler: {
                cur = Get("graphics", "upscaler", "0");
                if (cur == "3") cur = "0";   // XeSS isn't offered: Off, as the game reads it
                const bool kept = cur == "2" && !g_dlss;
                if (g_dlss) r.opts.push_back({Ts("NVIDIA DLSS (RTX cards)"), "2"});
                else if (kept) r.opts.push_back({OnWine() ? Ts("NVIDIA DLSS (not under Proton: FSR is used)") : Ts("NVIDIA DLSS (no RTX card found)"), "2"});
                const bool mac = OnWine() && GetFileAttributesW(L"Z:\\System\\Library\\CoreServices") != INVALID_FILE_ATTRIBUTES;
                r.tip = Ts("Draws the game smaller and rebuilds a sharp picture: faster, and smooths edges. Replaces Render scale and MSAA while on.") +
                        (g_dlss ? "" : mac ? Ts(" DLSS doesn't run on a Mac.") : OnWine() ? Ts(" DLSS isn't available under Proton or Wine: choose FSR.") : Ts(" DLSS needs an NVIDIA RTX card."));
                if (Row* dm = RowAt("graphics", "dlss_model")) dm->mn = (g_dlss || kept) ? 0 : -1;
                break;
            }
            default:
                cur = Get(r.sec, r.key, r.def);
                if (r.sec == "network" && r.key == "host_upload") {
                    cur = Trim(cur);
                    if (cur.empty()) cur = "0";
                    if (Find(r.opts, cur) < 0) r.opts.push_back({cur + Ts(" kbit/s (set by hand)"), cur});
                }
            }
            int i = Find(r.opts, cur);
            if (i < 0 && !cur.empty()) {   // a value set by hand (or by a newer launcher): kept as it is, as the C# launcher's Combo
                r.opts.push_back({cur, cur});
                i = int(r.opts.size()) - 1;
            }
            r.sel = r.sel0 = std::max(0, i);
            break;
        }
        case Kind::Check:
            r.on = r.on0 = Get(r.sec, r.key, r.def) == "true";
            break;
        case Kind::Num:
            if (r.special == kBright) r.num = int(std::lround(Dec(Get(r.sec, r.key, r.def), 1) * 100));
            else r.num = int(std::lround(Dec(Get(r.sec, r.key, r.def), Dec(r.def, 0))));
            r.num = std::clamp(r.num, r.mn, r.mx);
            r.num0 = r.num;
            break;
        case Kind::Text:
        case Kind::Key:
            r.text = r.text0 = Get(r.sec, r.key, r.kind == Kind::Key ? r.def : "");
            snprintf(r.buf, sizeof r.buf, "%s", r.text.c_str());
            break;
        default: break;
        }
    }
    if (Row* t = RowSpecial(kTex)) g_texWas = t->Val();
    if (Row* l = RowSpecial(kLang)) g_langStart = l->Val();
}

static std::string Int(int v) { return std::to_string(v); }

// every row written as the C# launcher's write() and its More page's writer do; false when the file couldn't be saved
static bool WriteRows() {
    std::string ver = "jp", lang = "auto", aspect = "16:9";
    std::vector<Row*> order;   // the More page's (and those moved from it) first, as the C# write() calls moreWrite() first
    for (auto& r : g_rows) if (!r.always && r.special == kNone) order.push_back(&r);
    for (auto& r : g_rows) if (r.always || r.special != kNone) order.push_back(&r);
    for (Row* rp : order) {
        Row& r = *rp;
        switch (r.kind) {
        case Kind::Combo: {
            const std::string v = r.Val();
            switch (r.special) {
            case kVersion: ver = v; break;
            case kLang: lang = v; break;
            case kAspect: aspect = v; Set("graphics", "widescreen", v == "4:3" ? "false" : "true", false); break;
            case kRes: {
                size_t x = v.find('x');
                Set("display", "width", v.substr(0, x), false);
                Set("display", "height", v.substr(x + 1), false);
                break;
            }
            case kTex:
                Set("graphics", "console_textures", v == "original" ? "true" : "false", false);
                if (v != g_texWas) Set("graphics", "lod_bias", v == "sharp" ? "-0.5" : "0", false);
                break;
            case kFrameGen:
                Set("graphics", "frame_generation", v == "off" ? "off" : "on", true);
                if (v != "off") Set("graphics", "frame_generation_frames", v, true);
                break;
            case kUpscaler: Set("graphics", "upscaler", v, true); break;
            default:
                if (r.mn < 0) break;   // the DLSS model, where DLSS isn't offered
                if (r.always || r.sel != r.sel0) Set(r.sec, r.key, v, r.quote);
            }
            r.sel0 = r.sel;
            break;
        }
        case Kind::Check:
            if (r.on != r.on0) Set(r.sec, r.key, r.on ? "true" : "false", false);
            r.on0 = r.on;
            break;
        case Kind::Num:
            if (r.num != r.num0) {
                if (r.special == kBright) {
                    char b[32];
                    snprintf(b, sizeof b, "%.2f", r.num / 100.0);
                    Set(r.sec, r.key, b, false);
                } else {
                    Set(r.sec, r.key, Int(r.num), false);
                }
            }
            r.num0 = r.num;
            break;
        case Kind::Text:
            r.text = Trim(r.buf);
            Set(r.sec, r.key, r.text, true);
            break;
        case Kind::Key:
            Set(r.sec, r.key, r.text, true);
            break;
        default: break;
        }
    }
    if (Row* t = RowSpecial(kTex)) g_texWas = t->Val();
    WriteSmall(Root() / "launcher_version.txt", ver);
    WriteSmall((Root() / "launcher_language.txt"), lang);
    // the game's own text and voices in the launcher's language where its disc has them; else English, with this
    // project's translations over it (as the C# launcher)
    const std::string gl = lang == "auto" ? WindowsLanguage() : lang;
    Set("system", "language", ver == "jp" && gl == "ja" ? "japanese" : gl == "de" ? "german" : gl == "fr" ? "french" :
                              gl == "ko" ? "korean" : gl == "zh" || gl == "zh-TW" ? "chinese" : "english", true);
    Set("system", "game_text", gl == "es" || gl == "it" || gl == "pt" || gl == "pl" || gl == "ru" || gl == "tr" ? gl :
                               gl == "es-419" ? "es419" : "none", true);
    WriteMods();
    const bool ok = SaveToml();
    WriteSmall(Root() / "launcher.ini", aspect);
    return ok;
}

// the presets (as the C# launcher's): the screen, window and renderer stay as they are
static void Preset(int n) {
    auto p = [](const char* sec, const char* key, const char* v) { if (Row* r = RowAt(sec, key)) Pick(*r, v); };
    auto s = [](int special, const char* v) { if (Row* r = RowSpecial(special)) Pick(*r, v); };
    struct P { const char *aspect, *movie, *scale, *aa, *smaa, *aniso, *tex, *fps, *dd; };
    static const P k[] = {{"4:3", "4:3", "100", "0", "false", "0", "original", "30", "100"},
                          {"16:9", "zoom", "100", "0", "true", "16", "high", "60", "100"},
                          {"16:9", "zoom", "100", "4", "true", "16", "sharp", "120", "150"},
                          {"16:9", "zoom", "200", "4", "true", "16", "sharp", "0", "200"}};
    const P& q = k[n];
    s(kAspect, q.aspect);
    p("display", "vsync", "true");
    p("graphics", "movie_display", q.movie);
    p("display", "render_percent", q.scale);
    p("graphics", "anti_aliasing", q.aa);
    p("graphics", "smaa", q.smaa);
    p("graphics", "anisotropic_filtering", q.aniso);
    s(kTex, q.tex);
    p("graphics", "fps", q.fps);
    p("graphics", "fov", "0");
    p("graphics", "draw_distance", q.dd);
    s(kUpscaler, "0");
    if (n == 1) p("graphics", "upscaler_quality", "1");
}
void SetGameVersion(const std::string& v) { if (Row* r = RowSpecial(kVersion)) Pick(*r, v); }
std::string GameVersionNow() { const Row* r = RowSpecial(kVersion); return r ? r->Val() : "jp"; }



// ---------------------------------------------------------------------------------------------------------------
// pictures: the game's (its backdrop and logo) and the controllers' buttons, as Direct3D textures
struct Tex { ImTextureID id = 0; int w = 0, h = 0; };
static Tex MakeTexture(App& a, const uint8_t* rgba, int w, int h) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = UINT(w); td.Height = UINT(h); td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd{rgba, UINT(w * 4), 0};
    ID3D11Texture2D* tex = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    if (SUCCEEDED(a.dev->CreateTexture2D(&td, &sd, &tex)) && tex) {
        a.dev->CreateShaderResourceView(tex, nullptr, &srv);
        tex->Release();
    }
    return srv ? Tex{ImTextureID(intptr_t(srv)), w, h} : Tex{};   // kept for the run
}
static Tex LoadPng(App& a, const fs::path& f) {
    std::error_code ec;
    if (!fs::exists(f, ec)) return {};
    SDL_Surface* s = SDL_LoadPNG(PathText(f).c_str());
    if (!s) return {};
    SDL_Surface* rgba = SDL_ConvertSurface(s, SDL_PIXELFORMAT_ABGR8888);   // bytes R, G, B, A
    SDL_DestroySurface(s);
    if (!rgba) return {};
    std::vector<uint8_t> px(size_t(rgba->w) * rgba->h * 4);
    for (int y = 0; y < rgba->h; y++) memcpy(&px[size_t(y) * rgba->w * 4], static_cast<uint8_t*>(rgba->pixels) + size_t(y) * rgba->pitch, size_t(rgba->w) * 4);
    Tex t = MakeTexture(a, px.data(), rgba->w, rgba->h);
    SDL_DestroySurface(rgba);
    return t;
}
static Tex g_logo;
// the game's pictures: those the game wrote (textures\menu_art, made from the version chosen), else read from its menu.bin
static void LoadArt(App& a) {
    const std::string release = GameVersionNow() == "us" ? "us" : "jp";
    std::error_code ec;
    // first the pictures made from the disc chosen, then (job 413: none for it yet) from the other disc's, then its menu.bin
    for (int pass = 0; pass < 2; pass++)
    for (const fs::path& d : {Root(), Root() / "out" / "build" / "release"}) {
        const fs::path art = d / "textures" / "menu_art";
        // made from the other disc: its pictures are left for that one (as the C# launcher); none said: used (job 412)
        const std::string made = ReadSmall(art / "version.txt", "");
        if (pass == 0 && made.size() >= 3 && (made.substr(made.size() - 3) == " jp" || made.substr(made.size() - 3) == " us") &&
            made.substr(made.size() - 3) != " " + release)
            continue;
        Tex back = LoadPng(a, art / "backdrop.png"), logo = LoadPng(a, art / "logo.png");
        if (!back.id || !logo.id) continue;
        look::SetPicture(look::Pic::Backdrop, ImTextureRef(back.id), back.w, back.h);
        g_logo = logo;
        for (int i = int(look::Pic::ButtonA); i <= int(look::Pic::ButtonY); i++) {
            Tex b = LoadPng(a, art / look::PictureFile(look::Pic(i)));
            if (b.id) look::SetPicture(look::Pic(i), ImTextureRef(b.id), b.w, b.h);
        }
        return;
    }
    // the game hasn't run yet: its own files (shown a third wider, as the game shows them on a 4:3 screen)
    const fs::path game = W(GameFolder(release == "us"));
    std::vector<uint8_t> px;
    int w = 0, h = 0;
    if (MenuBinPicture(game, "UI_mp_summary_splash.tga", 480, false, px, w, h)) {
        Tex t = MakeTexture(a, px.data(), w, h);
        if (t.id) look::SetPicture(look::Pic::Backdrop, ImTextureRef(t.id), w * 4 / 3, h);
    }
    if (MenuBinPicture(game, "ui_mainmenu_logo.tga", 0, true, px, w, h)) {
        g_logo = MakeTexture(a, px.data(), w, h);
        g_logo.w = g_logo.w * 4 / 3;
    }
}
// the controllers' button pictures (glyphs\playstation, switch, xbox: Kenney's Input Prompts, CC0)
static std::map<std::string, Tex> g_glyphs;   // "xbox/a"
static void LoadGlyphs(App& a) {
    static const struct { const char* dir; int style; } kKinds[] = {{"playstation", 1}, {"switch", 2}, {"xbox", 3}};
    static const char* kButtons[] = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Start", "Back", "LS", "RS"};
    for (const auto& k : kKinds)
        for (const char* b : kButtons) {
            const std::string file = Lower(b);
            Tex t = LoadPng(a, Root() / "glyphs" / k.dir / W(file + ".png"));
            if (!t.id) t = LoadPng(a, Root() / "out" / "build" / "release" / "glyphs" / k.dir / W(file + ".png"));
            if (!t.id) continue;
            g_glyphs[std::string(k.dir) + "/" + file] = t;
            look::SetGlyph(k.style, b, ImTextureRef(t.id), t.w, t.h);
        }
}
// the family of the button pictures: as chosen, or as the controller plugged in (Sony's PlayStation's, Nintendo's)
static std::string PadFamily() {
    std::string choice = "auto";
    for (const auto& r : g_rows) if (r.sec == "input" && r.key == "button_prompts") choice = r.Val();
    if (choice == "playstation") return "playstation";
    if (choice == "nintendo") return "switch";
    if (choice != "auto") return "xbox";
    std::string found = "xbox";
    int n = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
        for (int i = 0; i < n; i++) {
            switch (SDL_GetGamepadTypeForID(ids[i])) {
            case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: found = "playstation"; break;
            case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
            case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
                if (found != "playstation") found = "switch";
                break;
            default: break;
            }
        }
        SDL_free(ids);
    }
    return found;
}
// a button's name on that family's controllers (the setting stays the Xbox one: "A", "RB"...)
static std::string PadButtonName(const std::string& family, const std::string& v) {
    std::string choice = "auto";
    for (const auto& r : g_rows) if (r.sec == "input" && r.key == "button_prompts") choice = r.Val();
    if (choice == "original" && v == "RB") return T("Black");   // the original controller's names
    if (choice == "original" && v == "LB") return T("White");
    static const char* xb[] = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS"};
    static const char* ps[] = {"Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2", "L3", "R3"};
    static const char* sw[] = {"B", "A", "Y", "X", "L", "R", "ZL", "ZR", "L stick click", "R stick click"};
    for (int i = 0; i < 10; i++)
        if (v == xb[i]) {
            if (family == "playstation") return T(ps[i]);
            if (family == "switch") return i >= 8 ? T(sw[i]) : sw[i];
            return i >= 8 ? (i == 8 ? T("Left stick click") : T("Right stick click")) : v;
        }
    return "";
}
static int PadStyle(const std::string& family) { return family == "playstation" ? 1 : family == "switch" ? 2 : 3; }

// ---------------------------------------------------------------------------------------------------------------
// drawing
static bool g_hasUpdate = false;
static Release g_release;
static std::string g_updateNote;

// the band at the top: the game's logo in the middle (Shagg 2026-11-29 "Center the Crimson Skies logo"), the maker
// and version at the right, an Update button at the left when a newer release is out; returns the y under it
static float Header(App& a, ImDrawList* dl, const look::Look& L) {
    const float u = L.u, band = 124 * u;
    const ImVec2 d = L.display;
    dl->AddRectFilled(V(0, 0), V(d.x, band), IM_COL32(10, 8, 6, 210));
    if (g_logo.id) {
        const float lh = band * 1.06f, lw = lh * float(g_logo.w) / float(g_logo.h), top = 8 * u;
        const float x = std::floor((d.x - lw) * 0.5f);
        dl->AddImage(ImTextureRef(g_logo.id), V(x, top), V(x + lw, top + lh));
    } else {   // no game files yet: the name, in the game's slanted gold
        ImFont* f = L.fonts.title;
        const float s = 64 * u;
        const char* name = "CRIMSON SKIES";
        const ImVec2 ts = f->CalcTextSizeA(s, FLT_MAX, 0, name);
        dl->AddText(f, s, V((d.x - ts.x) * 0.5f + 2 * u, (band - ts.y) * 0.5f + 3 * u), IM_COL32(0, 0, 0, 200), name);
        dl->AddText(f, s, V((d.x - ts.x) * 0.5f, (band - ts.y) * 0.5f), look::GoldLight(), name);
    }
    // the gold line under the band, with its shadow
    dl->AddRectFilled(V(0, band), V(d.x, band + 3 * u), look::Gold(0.85f));
    dl->AddRectFilled(V(0, band + 3 * u), V(d.x, band + 6 * u), IM_COL32(0, 0, 0, 120));
    // the maker, the version, the time played
    ImFont* f = L.fonts.hint;
    const float s1 = 40 * u, s2 = 26 * u;   // (Shagg 2026-11-29 "make Made by Shagg bigger")
    const std::string ver = AppVersion() == "dev" ? Ts("dev build") : "v" + AppVersion();
    const std::string played = PlayTimeText();
    float y = 24 * u;
    for (const auto& [text, size, col] : {std::tuple{std::string("MADE BY SHAGG"), s1, look::GoldLight()}, std::tuple{ver, s2, look::Dim()},
                                          std::tuple{played, s2, look::Dim()}}) {
        if (text.empty()) continue;
        const ImVec2 t = f->CalcTextSizeA(size, FLT_MAX, 0, text.c_str());
        dl->AddText(f, size, V(d.x - 48 * u - t.x, y), col, text.c_str());
        y += size * 1.1f;
    }
    // a newer release: Update, at the left
    if (g_hasUpdate && !g_shotMode) {
        ImGui::SetCursorScreenPos(V(40 * u, 30 * u));
        if (look::Button(L, (Ts("Update to ") + g_release.tag).c_str(), V(360 * u, 60 * u), true)) RunUpdate(g_release);
        NavReg(1);
        if (ImGui::IsItemHovered()) {
            a.hoverHead = Ts("Update");
            a.hoverTip = Ts("Version ") + g_release.tag + Ts(" is out (you have ") + AppVersion() + Ts("). Your settings and saves stay as they are.");
        }
    }
    return band + 6 * u;
}

// a list's choice drawn with its button picture (the Controls page)
static void PadChoice(const look::Look& L, ImDrawList* dl, ImVec2 p, float h, const std::string& value, const std::string& fallback) {
    const std::string fam = PadFamily();
    const std::string name = PadButtonName(fam, value);
    float x = p.x;
    auto it = g_glyphs.find(fam + "/" + Lower(value));
    if (value != "none" && it != g_glyphs.end()) {
        dl->AddImage(ImTextureRef(it->second.id), V(x, p.y + h * 0.08f), V(x + h * 0.84f, p.y + h * 0.92f));
        x += h * 0.84f + 8 * L.u;
    }
    const std::string t = name.empty() ? fallback : name;
    const float fs = ImGui::GetFontSize();
    dl->AddText(V(x, p.y + (h - fs) * 0.5f), look::Text(), t.c_str());
}

// a modern button: rounded, the main one filled gold with dark letters, the others dark glass edged in gold; it
// brightens under the pointer or the cursor and sinks a pixel when pressed
static bool BigButton(const look::Look& L, const char* label, ImVec2 size, bool primary) {
    const float u = L.u, rnd = 12 * u;
    ImGui::PushID(label);
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + size.x, a.y + size.y);
    const bool pressed = ImGui::InvisibleButton("##big", size, ImGuiButtonFlags_EnableNav);
    const bool lit = ImGui::IsItemHovered() || (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible);
    const bool held = ImGui::IsItemActive();
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float dy = held ? 1.5f * u : 0;
    // its soft shadow
    for (int i = 3; i >= 1; i--)
        dl->AddRectFilled(V(a.x - i * u, a.y + (2 + i) * u), V(b.x + i * u, b.y + (2 + i) * u), IM_COL32(0, 0, 0, 30), rnd + i * u);
    const ImVec2 p0(a.x, a.y + dy), p1(b.x, b.y + dy);
    if (primary) {
        const ImU32 top = lit ? IM_COL32(255, 222, 110, 255) : IM_COL32(250, 204, 72, 255);
        const ImU32 bot = lit ? IM_COL32(226, 150, 30, 255) : IM_COL32(204, 128, 18, 255);
        dl->AddRectFilled(p0, p1, bot, rnd);
        dl->AddRectFilledMultiColor(V(p0.x + rnd * 0.3f, p0.y + 1), V(p1.x - rnd * 0.3f, p1.y - rnd * 0.5f), top, top, bot, bot);
        dl->AddRectFilled(V(p0.x + 2 * u, p0.y + 2 * u), V(p1.x - 2 * u, p0.y + (p1.y - p0.y) * 0.45f), IM_COL32(255, 255, 255, lit ? 46 : 30), rnd * 0.8f);
        dl->AddRect(p0, p1, IM_COL32(255, 236, 160, lit ? 230 : 150), rnd, 0, std::max(1.f, 1.5f * u));
    } else {
        dl->AddRectFilled(p0, p1, lit ? IM_COL32(58, 44, 26, 235) : IM_COL32(24, 19, 14, 220), rnd);
        dl->AddRectFilled(V(p0.x + 2 * u, p0.y + 2 * u), V(p1.x - 2 * u, p0.y + (p1.y - p0.y) * 0.45f), IM_COL32(255, 255, 255, lit ? 18 : 10), rnd * 0.8f);
        dl->AddRect(p0, p1, lit ? look::GoldLight(0.95f) : look::Gold(0.65f), rnd, 0, std::max(1.f, 1.5f * u));
    }
    if (lit) dl->AddRect(V(p0.x - 3 * u, p0.y - 3 * u), V(p1.x + 3 * u, p1.y + 3 * u), look::GoldLight(0.35f), rnd + 3 * u, 0, std::max(1.f, 2 * u));
    std::string text = label;
    for (auto& c : text) c = char(std::toupper((unsigned char)c));   // ASCII capitals: other scripts as they are
    const float fs = std::min(size.y * (primary ? 0.50f : 0.44f), 40 * u);
    const ImVec2 ts = L.fonts.head->CalcTextSizeA(fs, FLT_MAX, 0, text.c_str());
    const ImVec2 tp(std::round(p0.x + (size.x - ts.x) * 0.5f), std::round(p0.y + (size.y - ts.y) * 0.5f));
    if (primary) {
        dl->AddText(L.fonts.head, fs, V(tp.x, tp.y + 1.5f * u), IM_COL32(255, 240, 190, 120), text.c_str());
        dl->AddText(L.fonts.head, fs, tp, IM_COL32(40, 24, 6, 255), text.c_str());
    } else {
        dl->AddText(L.fonts.head, fs, V(tp.x + u, tp.y + 1.5f * u), IM_COL32(0, 0, 0, 200), text.c_str());
        dl->AddText(L.fonts.head, fs, tp, lit ? look::GoldLight() : look::Text(), text.c_str());
    }
    return pressed;
}

// ---- Online (on the System link page): host with your code, or join a friend's
struct OnlineState {
    bool asked = false, finding = false;
    std::atomic<int> generation{0};
    std::string code, hostNote, joinNote, testNote;
    char manual[64] = {}, back[64] = {}, join[64] = {};
    bool testing = false;
};
static OnlineState g_on;
static void Play(App& a, bool online, const std::string& joinAddress);
static void FindAddress() {
    const bool stun = Get("network", "stun", "true") == "true";
    g_on.code.clear();
    if (!stun) { g_on.hostNote = Ts("Automatic address finding is off. Type your internet address below to make a code:"); return; }
    g_on.hostNote = Ts("Finding your internet address...");
    g_on.finding = true;
    const int gen = ++g_on.generation;
    std::thread([gen] {
        uint32_t ip = 0;
        const bool ok = PublicAddress(ip);
        Post([gen, ok, ip] {
            if (gen != g_on.generation) return;
            g_on.finding = false;
            if (ok) { g_on.code = MakeCode(ip); g_on.hostNote = Ts("Your friends need the game's ports reachable: 'Open ports on my router automatically' does that on most routers."); }
            else g_on.hostNote = Ts("Couldn't find your internet address (offline, or a VPN?). Type it below to make a code:");
        });
    }).detach();
}
static void DrawOnline(App& a, const look::Look& L, float w) {
    const float u = L.u, fh = ImGui::GetFrameHeight(), wrap = w - 28 * u;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!g_on.asked && !g_shotMode) { g_on.asked = true; FindAddress(); }
    auto text = [&](const std::string& t, ImU32 col) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float fs = 22 * u;
        const ImVec2 s = L.fonts.body->CalcTextSizeA(fs, FLT_MAX, wrap, t.c_str());
        dl->AddText(L.fonts.body, fs, V(p.x + 14 * u, p.y), col, t.c_str(), nullptr, wrap);
        ImGui::Dummy(V(w, s.y + 6 * u));
    };
    auto hover = [&](const char* head, const char* tip) {
        if (ImGui::IsItemHovered()) { a.hoverHead = T(head); a.hoverTip = T(tip); }
    };
    ImGui::Dummy(V(w, 2 * u));
    text(Ts("Host a game"), look::GoldLight());
    text(Ts("Your code: give it to your friend. Then press Host and pick System Link in the game's menu."), look::Text());
    const float x0 = ImGui::GetCursorScreenPos().x + 14 * u;
    ImGui::SetCursorScreenPos(V(x0, ImGui::GetCursorScreenPos().y));
    std::string shown = g_on.code;
    if (shown.empty() && g_on.manual[0]) {
        unsigned b[4];
        char extra;
        if (sscanf(Trim(g_on.manual).c_str(), "%u.%u.%u.%u%c", &b[0], &b[1], &b[2], &b[3], &extra) == 4 && b[0] < 256 && b[1] < 256 && b[2] < 256 && b[3] < 256)
            shown = MakeCode(b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]);
    }
    char codeBuf[64];
    snprintf(codeBuf, sizeof codeBuf, "%s", shown.c_str());
    ImGui::SetNextItemWidth(240 * u);
    ImGui::InputText("##code", codeBuf, sizeof codeBuf, ImGuiInputTextFlags_ReadOnly);
    NavReg(0);
    ImGui::SameLine();
    if (NavB(T("Copy"), V(110 * u, fh)) && !shown.empty()) SDL_SetClipboardText(shown.c_str());
    ImGui::SameLine();
    if (NavB(T("Host"), V(140 * u, fh))) {
        const std::string b = Trim(g_on.back);
        if (b.empty()) Play(a, true, "");
        else {
            std::string addr, tag;
            bool wasCode;
            if (!ReadCode(b, addr, wasCode, tag)) g_on.hostNote = Ts("Your friend's code doesn't look right: check each letter.");
            else Play(a, true, addr);   // listed like a join: the game punches through to it
        }
    }
    hover("Host", "Starts the game for your friends to join. Pick System Link in the game's menu.");
    text(g_on.hostNote, look::Dim());
    if (g_on.code.empty() && !g_on.finding) {
        ImGui::SetCursorScreenPos(V(x0, ImGui::GetCursorScreenPos().y));
        ImGui::SetNextItemWidth(240 * u);
        ImGui::InputText("##manual", g_on.manual, sizeof g_on.manual, ImGuiInputTextFlags_CharsNoBlank);
        NavReg(0);
        hover("Your internet address", "Your internet address (search 'what is my IP' in a browser), to turn into a code.");
    }
    ImGui::SetCursorScreenPos(V(x0, ImGui::GetCursorScreenPos().y + 4 * u));
    ImGui::SetNextItemWidth(240 * u);
    ImGui::InputText("##back", g_on.back, sizeof g_on.back, ImGuiInputTextFlags_CharsUppercase);
    NavReg(0);
    hover("Friend's code", "When a router doesn't open ports by itself, both players type in each other's code: the game then opens the way from both ends.");
    ImGui::SameLine();
    ImGui::TextUnformatted(T("Friend's code, if they can't find your game"));
    ImGui::Dummy(V(w, 10 * u));
    text(Ts("Join a friend"), look::GoldLight());
    text(Ts("Type the code your friend gave you, press Join, then pick System Link in the game's menu and choose their game. Not there? Give them your code (above) to type in too."), look::Text());
    ImGui::SetCursorScreenPos(V(x0, ImGui::GetCursorScreenPos().y));
    ImGui::SetNextItemWidth(240 * u);
    ImGui::InputText("##join", g_on.join, sizeof g_on.join, ImGuiInputTextFlags_CharsUppercase);
    NavReg(0);
    ImGui::SameLine();
    if (NavB(T("Join"), V(140 * u, fh))) {
        std::string addr, tag;
        bool wasCode;
        if (!ReadCode(g_on.join, addr, wasCode, tag)) g_on.joinNote = Ts("That code doesn't look right: check each letter with your friend.");
        else if (wasCode && tag != ModsTag())
            Ask(T("Different mods"), T("Your friend's game uses different mods from yours (the mods ticked on the More page). Playing together may go wrong: both of you need the same mods.\n\nJoin anyway?"),
                T("Yes"), T("No"), [addr](bool y) { if (y) Play(*g_app, true, addr); });
        else Play(a, true, addr);
    }
    hover("Join", "Starts the game with your friend's address added, so their game shows in System Link.");
    if (!g_on.joinNote.empty()) text(g_on.joinNote, look::GoldLight());
    ImGui::Dummy(V(w, 6 * u));
    // the two switches and the test
    for (auto [key, def, label, tip] : {std::tuple{"stun", "true", "Find my internet address automatically (free public STUN, no account)",
                                                   "Asks a free public server (Google or Cloudflare) what address it sees this PC at. Nothing is signed up for or stored. Off: type your address in yourself."},
                                        std::tuple{"upnp", "true", "Open ports on my router automatically",
                                                   "For a game started here (Host or Join) only: asks your router (UPnP) to let your friends' games reach yours, and closes it again when the game ends. Single player opens nothing."}}) {
        bool on = Get("network", key, def) == "true";
        ImGui::SetCursorScreenPos(V(x0, ImGui::GetCursorScreenPos().y));
        const bool changed = ImGui::Checkbox(T(label), &on);
        NavReg(0);
        if (changed) {
            Set("network", key, on ? "true" : "false", false);   // saved with the rest at Play or Save
            if (std::string(key) == "stun") FindAddress();
        }
        hover(label, tip);
    }
    ImGui::SetCursorScreenPos(V(x0, ImGui::GetCursorScreenPos().y + 4 * u));
    ImGui::BeginDisabled(g_on.testing);
    const bool test = ImGui::Button(T("Test connection"), V(260 * u, fh));
    NavReg(0);
    if (test) {
        g_on.testing = true;
        g_on.testNote = Ts("Testing...");
        std::thread([] {
            std::string r = TestConnection();
            const std::string w2 = WindowsNetworkCheck();
            if (!w2.empty()) r += "\n" + w2;
            Post([r] { g_on.testNote = r; g_on.testing = false; });
        }).detach();
    }
    ImGui::EndDisabled();
    hover("Test connection", "Asks two free public servers how your router passes the game's traffic, and checks Windows' network and firewall settings for the game (a few seconds; the game must be closed). Nothing is changed.");
    if (!g_on.testNote.empty()) text(g_on.testNote, look::Text());
}

// ---- the mods list (More): ticked ones used, lower wins
static void DrawMods(App& a, const look::Look& L, float w) {
    const float u = L.u, fh = ImGui::GetFrameHeight();
    const float x0 = ImGui::GetCursorScreenPos().x + 14 * u;
    if (g_mods.empty()) {
        ImGui::SetCursorScreenPos(V(x0, ImGui::GetCursorScreenPos().y));
        ImGui::TextDisabled("%s", T("No mods yet: add one from a .zip, or put its folder in the mods folder."));
    }
    for (int i = 0; i < int(g_mods.size()); i++) {
        ImGui::PushID(i);
        ImGui::SetCursorScreenPos(V(x0, ImGui::GetCursorScreenPos().y));
        ImGui::Checkbox("##on", &g_mods[size_t(i)].on);
        NavReg(0);
        ImGui::SameLine();
        if (ImGui::Selectable(g_mods[size_t(i)].name.c_str(), g_modSel == i, 0, V(w - 120 * u, 0))) g_modSel = i;
        NavReg(0, true);
        if (ImGui::IsItemHovered()) {   // the mod's own mod.ini: its name, version, author and description
            auto mi = ModInfo(ModsDir() / W(g_mods[size_t(i)].name));
            std::string t = mi.count("name") && !mi["name"].empty() ? mi["name"] : g_mods[size_t(i)].name;
            if (mi.count("version") && !mi["version"].empty()) t += " " + mi["version"];
            if (mi.count("author") && !mi["author"].empty()) t += Ts(", by ") + mi["author"];
            if (mi.count("description") && !mi["description"].empty()) t += "\n" + mi["description"];
            if (mi.count("requires") && !mi["requires"].empty()) t += "\n" + Ts("Needs: ") + mi["requires"];
            a.hoverHead = T("Mods");
            a.hoverTip = t;
        }
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(V(x0, ImGui::GetCursorScreenPos().y + 6 * u));
    const float bw = (w - 28 * u - 3 * 8 * u) / 4;
    const bool addMod = ImGui::Button(T("Add a mod (.zip)..."), V(bw, fh));
    NavReg(0);
    if (addMod)
        AddModZip([](std::string added) {
            const auto was = g_mods;
            g_mods = ReadMods();
            for (auto& m : g_mods) for (const auto& o : was) if (o.name == m.name) m.on = o.on;   // as ticked here, not yet saved
            for (auto& m : g_mods) if (!added.empty() && m.name == added) m.on = true;
        });
    if (ImGui::IsItemHovered()) { a.hoverHead = T("Mods"); a.hoverTip = T("Unpacks a mod's .zip into the mods folder and ticks it. Programs in it are never used."); }
    ImGui::SameLine(0, 8 * u);
    if (NavB(T("Up"), V(bw, fh)) && g_modSel > 0) { std::swap(g_mods[size_t(g_modSel)], g_mods[size_t(g_modSel - 1)]); g_modSel--; }
    ImGui::SameLine(0, 8 * u);
    if (NavB(T("Down"), V(bw, fh)) && g_modSel >= 0 && g_modSel + 1 < int(g_mods.size())) { std::swap(g_mods[size_t(g_modSel)], g_mods[size_t(g_modSel + 1)]); g_modSel++; }
    ImGui::SameLine(0, 8 * u);
    if (NavB(T("Open mods folder"), V(bw, fh))) {
        std::error_code ec;
        fs::create_directories(ModsDir(), ec);
        OpenFolder(ModsDir());
    }
    ImGui::Dummy(V(w, 4 * u));
}

// ---- keys: the game's names for them (as the C# launcher's KeyName); null for a key the game can't use

static const char* KeyName(SDL_Scancode s) {
    static char one[8];
    // (issue #2, AZERTY) the letter this key types in the keyboard layout in use, as the game reads it (Windows
    // virtual keys follow the layout): Z on a French keyboard is Z, not W. A letter key that types no A-Z isn't taken
    // (review) asked as a key event: a non-Latin layout (Russian, Greek) answers with the Latin letter Windows gives
    // that key, as the game sees it; a letter key that still types no A-Z can't be bound (it says nothing)
    const SDL_Keycode k = SDL_GetKeyFromScancode(s, SDL_KMOD_NONE, true);
    if (k >= 'a' && k <= 'z') { one[0] = char('A' + (k - 'a')); one[1] = 0; return one; }
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) { one[0] = char('1' + (s - SDL_SCANCODE_1)); one[1] = 0; return one; }
    if (s == SDL_SCANCODE_0) return "0";
    if (s >= SDL_SCANCODE_KP_1 && s <= SDL_SCANCODE_KP_9) { snprintf(one, sizeof one, "Numpad%d", 1 + (s - SDL_SCANCODE_KP_1)); return one; }
    switch (s) {
    case SDL_SCANCODE_KP_0: return "Numpad0";
    case SDL_SCANCODE_F1: return "F1"; case SDL_SCANCODE_F2: return "F2"; case SDL_SCANCODE_F4: return "F4"; case SDL_SCANCODE_F5: return "F5";
    case SDL_SCANCODE_F6: return "F6"; case SDL_SCANCODE_F11: return "F11"; case SDL_SCANCODE_F12: return "F12";
    case SDL_SCANCODE_SPACE: return "Space"; case SDL_SCANCODE_RETURN: return "Enter"; case SDL_SCANCODE_ESCAPE: return "Esc";
    case SDL_SCANCODE_TAB: return "Tab"; case SDL_SCANCODE_BACKSPACE: return "Backspace"; case SDL_SCANCODE_CAPSLOCK: return "CapsLock";
    case SDL_SCANCODE_LSHIFT: return "LShift"; case SDL_SCANCODE_RSHIFT: return "RShift";
    case SDL_SCANCODE_LCTRL: return "LCtrl"; case SDL_SCANCODE_RCTRL: return "RCtrl";
    case SDL_SCANCODE_LALT: return "LAlt"; case SDL_SCANCODE_RALT: return "RAlt";
    case SDL_SCANCODE_UP: return "Up"; case SDL_SCANCODE_DOWN: return "Down"; case SDL_SCANCODE_LEFT: return "Left"; case SDL_SCANCODE_RIGHT: return "Right";
    case SDL_SCANCODE_INSERT: return "Insert"; case SDL_SCANCODE_DELETE: return "Delete"; case SDL_SCANCODE_HOME: return "Home"; case SDL_SCANCODE_END: return "End";
    case SDL_SCANCODE_PAGEUP: return "PageUp"; case SDL_SCANCODE_PAGEDOWN: return "PageDown";
    case SDL_SCANCODE_KP_MULTIPLY: return "NumpadStar"; case SDL_SCANCODE_KP_PLUS: return "NumpadPlus"; case SDL_SCANCODE_KP_MINUS: return "NumpadMinus";
    case SDL_SCANCODE_KP_PERIOD: return "NumpadDot"; case SDL_SCANCODE_KP_DIVIDE: return "NumpadSlash";
    case SDL_SCANCODE_MINUS: return "Minus"; case SDL_SCANCODE_EQUALS: return "Equals"; case SDL_SCANCODE_COMMA: return "Comma";
    case SDL_SCANCODE_PERIOD: return "Period"; case SDL_SCANCODE_SLASH: return "Slash"; case SDL_SCANCODE_SEMICOLON: return "Semicolon";
    case SDL_SCANCODE_APOSTROPHE: return "Apostrophe"; case SDL_SCANCODE_GRAVE: return "Grave";
    default: return nullptr;
    }
}

static void SetKey(int idx, const char* name) {
    Row& r = g_rows[size_t(idx)];
    g_waitKey = -1;
    if (!name) return;
    r.text = name;
    for (size_t j = 0; j < g_rows.size(); j++) {
        if (int(j) == idx || g_rows[j].kind != Kind::Key) continue;
        std::stringstream ss(g_rows[j].text);
        for (std::string k; std::getline(ss, k, ',');) {
            if (_stricmp(Trim(k).c_str(), name) == 0) {
                g_note = std::string(name) + Ts(" is also set for ") + g_rows[j].label + Ts(". Both actions now use it; change one of them if that isn't wanted.");
                return;
            }
        }
    }
}


static std::string GameEndNote(const fs::path& exeDir, fs::file_time_type started) {
    std::error_code ec;
    const fs::path dumps = exeDir / "CrashDumps";
    if (fs::is_directory(dumps, ec))
        for (const auto& f : fs::directory_iterator(dumps, ec))
            if (f.path().extension() == ".dmp" && f.last_write_time(ec) >= started - std::chrono::seconds(2))
                return Ts("The game closed unexpectedly (it crashed). A crash report was saved: \"Report a problem\" on the More page puts it with the logs in one zip to send.");
    const fs::path log = exeDir / "logs" / "crimsonskies.log";
    if (!fs::exists(log, ec) || fs::last_write_time(log, ec) < started) return "";
    std::ifstream in(log, std::ios::binary);
    std::string l, last;
    while (std::getline(in, l)) if (l.find("Exit (") != std::string::npos) last = l;
    if (last.empty()) return Ts("The game closed without saying why (it may have been stopped from outside, or crashed without a report).");
    size_t a = last.find("Exit (") + 6, b = last.find(')', a);
    if (b != std::string::npos) {
        try {
            int code = std::stoi(last.substr(a, b - a));
            if (code != 0) return Ts("The game stopped with an error (code ") + std::to_string(code) + Ts("). The log says more.");
        } catch (...) {}
    }
    return "";
}

// Windows' own fonts behind the menu's, for the letters they lack (Japanese, Chinese, Korean, the language names)
static void AddFallbacks(ImFontAtlas* atlas, const std::vector<ImFont*>& to) {
    wchar_t win[MAX_PATH];
    GetWindowsDirectoryW(win, MAX_PATH);
    const fs::path dir = fs::path(win) / "Fonts";
    const std::string lang = Language();
    std::vector<const wchar_t*> files;
    if (lang == "ja") files = {L"YuGothM.ttc", L"meiryo.ttc", L"msgothic.ttc"};
    else if (lang == "zh-TW") files = {L"msjh.ttc"};
    else if (lang == "ko") files = {L"malgun.ttf"};
    else files = {L"msyh.ttc"};
    for (const wchar_t* extra : {L"msyh.ttc", L"YuGothM.ttc", L"malgun.ttf", L"segoeui.ttf"}) files.push_back(extra);
    std::set<std::wstring> done;
    for (const wchar_t* f : files) {
        if (!done.insert(f).second) continue;
        const fs::path p = dir / f;
        std::error_code ec;
        if (!fs::exists(p, ec)) continue;
        for (ImFont* font : to) {
            ImFontConfig c;
            c.MergeMode = true;
            c.DstFont = font;
            c.OversampleH = 1;
            atlas->AddFontFromFileTTF(U(p.wstring()).c_str(), 0.f, &c);
        }
    }
}



// ---------------------------------------------------------------------------------------------------------------
// one row of a page: its name at the left, its control at the right
static void DrawRow(App& a, const look::Look& L, int idx, float w) {
    Row& r = g_rows[size_t(idx)];
    const float u = L.u, ctlX = w * 0.50f, ctlW = w - ctlX - 14 * u;
    float rowH = 46 * u;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushID(idx);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImFont* body = L.fonts.body;
    const float fs = 25 * u;
    switch (r.kind) {
    case Kind::Head: {
        ImGui::Dummy(V(w, 10 * u));
        const ImVec2 hp = ImGui::GetCursorScreenPos();
        const float h = look::Heading(dl, L, V(hp.x + 8 * u, hp.y), r.label.c_str(), 19, w - 16 * u);
        ImGui::Dummy(V(w, h + 2 * u));
        ImGui::PopID();
        return;
    }
    case Kind::Note: {
        const float nfs = 19 * u, wrap = w - 28 * u;
        const ImVec2 s = body->CalcTextSizeA(nfs, FLT_MAX, wrap, r.label.c_str());
        dl->AddText(body, nfs, V(p0.x + 14 * u, p0.y + 8 * u), look::Dim(), r.label.c_str(), nullptr, wrap);
        ImGui::Dummy(V(w, s.y + 16 * u));
        ImGui::PopID();
        return;
    }
    case Kind::Online: DrawOnline(a, L, w); ImGui::PopID(); return;
    case Kind::Mods: DrawMods(a, L, w); ImGui::PopID(); return;
    case Kind::Buttons: {
        const float fh = ImGui::GetFrameHeight(), gap = 10 * u, n = float(r.acts.size());
        const float bw = (w - 28 * u - gap * (n - 1)) / n;
        ImGui::SetCursorScreenPos(V(p0.x + 14 * u, p0.y + 4 * u));
        for (size_t i = 0; i < r.acts.size(); i++) {
            if (i) ImGui::SameLine(0, gap);
            if (ImGui::Button(r.acts[i].label.c_str(), V(bw, fh)) && r.acts[i].run && !g_shotMode) r.acts[i].run();
            NavReg(0, i > 0);
            if (ImGui::IsItemHovered() || (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)) { a.hoverHead = r.acts[i].label; a.hoverTip = r.acts[i].tip; }
        }
        ImGui::SetCursorScreenPos(V(p0.x, p0.y + fh + 12 * u));
        ImGui::Dummy(V(w, 0));
        ImGui::PopID();
        return;
    }
    default: break;
    }
    const bool hovered = ImGui::IsMouseHoveringRect(p0, V(p0.x + w, p0.y + rowH)) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    if (hovered || (g_navRow == idx && ImGui::GetIO().NavVisible)) a.hover = idx;
    if (hovered || a.hover == idx) dl->AddRectFilled(p0, V(p0.x + w, p0.y + rowH), IM_COL32(232, 168, 32, 28), 6 * u);
    const ImVec2 ts = body->CalcTextSizeA(fs, FLT_MAX, 0, r.label.c_str());
    if (r.kind != Kind::KeyReset) {
        dl->AddText(body, fs, V(p0.x + 14 * u + 1, p0.y + (rowH - ts.y) * 0.5f + 1), IM_COL32(0, 0, 0, 200), r.label.c_str());
        dl->AddText(body, fs, V(p0.x + 14 * u, p0.y + (rowH - ts.y) * 0.5f), hovered ? look::GoldLight() : look::Text(), r.label.c_str());
    }
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetCursorScreenPos(V(p0.x + ctlX, p0.y + (rowH - fh) * 0.5f));
    ImGui::SetNextItemWidth(ctlW);
    switch (r.kind) {
    case Kind::Combo: {
        const char* now = r.opts.empty() ? "" : r.opts[size_t(r.sel)].label.c_str();
        if (r.pad) {   // the button's picture and its name on the controller in use
            const ImVec2 c0 = ImGui::GetCursorScreenPos();
            if (ImGui::BeginCombo("##c", "", ImGuiComboFlags_HeightLarge)) {
                for (size_t i = 0; i < r.opts.size(); i++) {
                    const bool sel = int(i) == r.sel;
                    const ImVec2 ip = ImGui::GetCursorScreenPos();
                    if (ImGui::Selectable(("##o" + std::to_string(i)).c_str(), sel, 0, V(0, fh))) r.sel = int(i);
                    PadChoice(L, ImGui::GetWindowDrawList(), ip, fh, r.opts[i].value, r.opts[i].label);
                    if (sel) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            PadChoice(L, dl, V(c0.x + ImGui::GetStyle().FramePadding.x, c0.y), fh, r.Val(), now);
        } else if (ImGui::BeginCombo("##c", now, ImGuiComboFlags_HeightLarge)) {
            for (size_t i = 0; i < r.opts.size(); i++) {
                const bool sel = int(i) == r.sel;
                if (ImGui::Selectable(r.opts[i].label.c_str(), sel)) {
                    r.sel = int(i);
                    if (r.special == kLang && r.Val() != g_langStart) ReopenLauncher();   // as the C# launcher: saved, opened again
                    if (r.special == kVersion) LoadArt(a);   // that disc's pictures
                }
                if (sel) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        break;
    }
    case Kind::Check:
        ImGui::SetCursorScreenPos(V(p0.x + ctlX, p0.y));
        look::Toggle(L, "##t", &r.on, V(ctlW, rowH));
        break;
    case Kind::Num:
        ImGui::SliderInt("##n", &r.num, r.mn, r.mx, "%d", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemDeactivatedAfterEdit() && r.step > 1) r.num = std::clamp((r.num + r.step / 2) / r.step * r.step, r.mn, r.mx);
        break;
    case Kind::Text:
        ImGui::InputText("##x", r.buf, sizeof r.buf);
        break;
    case Kind::Key: {
        const bool waiting = g_waitKey == idx;
        const std::string shown = waiting ? Ts("Press a key or mouse button...") : r.text.empty() ? Ts("(none)") : r.text;
        if (waiting) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(look::GoldLight()));
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, V(0.f, 0.5f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        if (ImGui::Button((shown + "##k").c_str(), V(ctlW, fh))) {
            if (waiting) SetKey(idx, "Mouse1");   // clicked again: the left mouse button
            else g_waitKey = idx;
        }
        ImGui::PopStyleColor(waiting ? 2 : 1);
        ImGui::PopStyleVar();
        if (waiting) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) SetKey(idx, "Mouse2");
            else if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) SetKey(idx, "Mouse3");
            else if (ImGui::IsMouseClicked(3)) SetKey(idx, "Mouse4");
            else if (ImGui::IsMouseClicked(4)) SetKey(idx, "Mouse5");
            else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsItemHovered()) g_waitKey = -1;   // elsewhere: as it was
        }
        break;
    }
    case Kind::Presets: {
        static const char* names[] = {"Original", "Balanced", "High", "Ultra", "For this PC"};
        static const char* tips[] = {"As on the Xbox: 4:3, 30 frames a second, the console's textures.", "Settings that suit most PCs, at 60 frames a second.",
                                     "Sharper and smoother: 120 frames a second, 4x MSAA, sharp textures, more draw distance.",
                                     "For a strong graphics card: drawn at twice the size, no frame limit (V-Sync caps it), the most draw distance.",
                                     "Picks one of the others from your graphics card's memory and your screen."};
        // the five under the name, across the row (review: they stuck out past the lists above)
        rowH = 46 * u + fh + 8 * u;
        const float gap = 6 * u, bw = (w - 28 * u - 4 * gap) / 5;
        ImGui::SetCursorScreenPos(V(p0.x + 14 * u, p0.y + 46 * u));
        for (int i = 0; i < 5; i++) {
            if (i) ImGui::SameLine(0, gap);
            const bool pressed = ImGui::Button(T(names[i]), V(bw, fh));
            NavReg(0, i > 0);
            if (pressed) {
                if (i == 4) {
                    const int rec = RecommendedPreset();
                    Preset(rec);
                    g_note = Ts("Chosen for this PC: ") + T(names[rec]) + "\n" + PcSummary();
                } else {
                    Preset(i);
                }
            }
            if (ImGui::IsItemHovered() || (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)) { a.hoverHead = T(names[i]); a.hoverTip = T(tips[i]); }
        }
        break;
    }
    case Kind::KeyReset:
        if (ImGui::Button(r.label.c_str(), V(std::min(ctlW, 260 * u), fh))) {
            for (auto& k : g_rows) if (k.kind == Kind::Key) k.text = k.def;
            g_waitKey = -1;
        }
        break;
    default: break;
    }
    if (r.kind != Kind::Presets) NavReg(0);
    if (ImGui::IsItemFocused()) g_navRowNow = idx;   // the row's own control has the cursor: its help shows
    ImGui::SetCursorScreenPos(V(p0.x, p0.y + rowH));
    ImGui::Dummy(V(w, 0));
    ImGui::PopID();
}

// a message, question or work in progress, over the window
static void DrawModal(const look::Look& L) {
    const float u = L.u;
    const ImVec2 d = L.display;
    const bool job = g_job != nullptr, modal = !g_modals.empty();
    if (!job && !modal) return;
    // (Shagg 2026-11-30 "still dark"): no dim over the window. It was drawn on the foreground list, over the prompt
    // itself too
    const float w = std::min(d.x - 80 * u, 980 * u);
    ImGui::SetNextWindowPos(V(d.x * 0.5f, d.y * 0.5f), ImGuiCond_Always, V(0.5f, 0.5f));
    ImGui::SetNextWindowSize(V(w, 0));
    ImGui::SetNextWindowFocus();
    ImGui::Begin("##modal", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                         ImGuiWindowFlags_AlwaysAutoResize);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetWindowPos(), sz = ImGui::GetWindowSize();
    dl->AddRectFilled(p, V(p.x + sz.x, p.y + sz.y), IM_COL32(16, 12, 8, 245), 10 * u);
    dl->AddRect(p, V(p.x + sz.x, p.y + sz.y), look::Gold(0.95f), 10 * u, 0, std::max(1.f, 2 * u));
    const float pad = 28 * u, inner = w - 2 * pad;
    ImGui::SetCursorPos(V(pad, pad));
    const std::string title = job ? g_job->title : g_modals.front().title;
    const float hh = look::Heading(dl, L, ImGui::GetCursorScreenPos(), title.c_str(), 19, inner);
    ImGui::Dummy(V(inner, hh + 6 * u));
    ImGui::SetCursorPosX(pad);
    if (job) {
        std::string status;
        int pct;
        {
            std::lock_guard<std::mutex> l(g_job->job.m);
            status = g_job->job.status;
            pct = g_job->job.percent;
        }
        ImGui::PushTextWrapPos(pad + inner);
        ImGui::TextUnformatted(status.empty() ? T("Working...") : status.c_str());
        ImGui::PopTextWrapPos();
        // (Shagg 2026-11-30 "you couldn't have added a fucking installation progress bar?"): a gold bar with the
        // percentage, big enough to see; a moving band while the total isn't known yet
        ImGui::SetCursorPosX(pad);
        {
            const ImVec2 b0 = ImGui::GetCursorScreenPos(), b1(b0.x + inner, b0.y + 34 * u);
            dl->AddRectFilled(b0, b1, IM_COL32(0, 0, 0, 160), 6 * u);
            if (pct >= 0) {
                dl->AddRectFilled(b0, V(b0.x + inner * std::min(100, pct) / 100.f, b1.y), look::Gold(0.95f), 6 * u);
            } else {
                const float t = float(std::fmod(ImGui::GetTime() * 0.6, 1.0)), bw = inner * 0.25f, x = b0.x + (inner + bw) * t - bw;
                dl->AddRectFilled(V(std::max(b0.x, x), b0.y), V(std::min(b1.x, x + bw), b1.y), look::Gold(0.95f), 6 * u);
            }
            dl->AddRect(b0, b1, look::Gold(0.95f), 6 * u, 0, std::max(1.f, 1.5f * u));
            if (pct >= 0) {
                const std::string ptext = std::to_string(std::min(100, pct)) + "%";
                const ImVec2 ts = ImGui::CalcTextSize(ptext.c_str());
                const ImVec2 tp((b0.x + b1.x - ts.x) / 2, (b0.y + b1.y - ts.y) / 2);
                dl->AddText(V(tp.x + 1, tp.y + 1), IM_COL32(0, 0, 0, 220), ptext.c_str());
                dl->AddText(tp, look::Text(), ptext.c_str());
            }
            ImGui::Dummy(V(inner, 34 * u + 8 * u));
        }
        if (g_job->cancellable) {
            ImGui::SetCursorPosX(pad + inner - 200 * u);
            ImGui::BeginDisabled(g_job->job.cancel.load());
            if (ImGui::Button(T("Cancel"), V(200 * u, 0))) g_job->job.cancel = true;
            ImGui::EndDisabled();
        }
    } else {
        Modal& m = g_modals.front();
        // a long text (What's new) scrolls
        const float tall = std::min(ImGui::CalcTextSize(m.text.c_str(), nullptr, false, inner).y + 8 * u, d.y * 0.55f);
        ImGui::BeginChild("##text", V(inner, tall), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        ImGui::PushTextWrapPos(inner - 16 * u);
        ImGui::TextUnformatted(m.text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
        if (!m.check.empty()) {
            ImGui::SetCursorPosX(pad);
            ImGui::Checkbox(m.check.c_str(), &m.ticked);
        }
        const float bw = 220 * u, gap = 12 * u;
        ImGui::SetCursorPosX(pad + inner - bw * float(m.buttons.size()) - gap * float(m.buttons.size() - 1));
        int hit = -1;
        for (size_t i = 0; i < m.buttons.size(); i++) {
            if (i) ImGui::SameLine(0, gap);
            if (ImGui::Button(m.buttons[i].c_str(), V(bw, 0))) hit = int(i);
            if (i == 0 && ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(-1);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight)) hit = int(m.buttons.size()) - 1;
        if (hit >= 0) {
            Modal done = std::move(m);
            g_modals.pop_front();
            if (done.thenChecked) done.thenChecked(hit, done.ticked);
            else if (done.then) done.then(hit);
        }
    }
    ImGui::Dummy(V(inner, pad * 0.6f));
    ImGui::End();
}

// (Shagg 2026-11-30 "on first launch ... there needs to be a 'drag and drop your game files here to install'"): no
// disc in any of the game folders yet, so the settings point at nothing: this screen first, until one is installed
static bool GameHere() {
    static double checked = -10;
    static bool here = false;
    const double now = ImGui::GetTime();
    if (now - checked < 1.0) return here;
    checked = now;
    std::error_code ec;
    auto has = [&](const fs::path& d) {
        if (!fs::is_directory(d, ec)) return false;
        if (fs::exists(d / "default.xbe", ec)) return true;
        for (const auto& f : fs::directory_iterator(d, ec)) if (Lower(f.path().extension().string()) == ".iso") return true;
        return false;
    };
    here = has(Root() / "game-us") || has(Root() / "game-jp") || has(Root() / "games" / "xbox-us" / "crimson-skies") || has(Root() / "assets");
    return here;
}

static void InstallScreen(App& a, const look::Look& L) {
    const float u = L.u;
    const ImVec2 d = L.display;
    ImGui::SetNextWindowPos(V(0, 0));
    ImGui::SetNextWindowSize(d);
    ImGui::Begin("##install", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float top = Header(a, dl, L);
    const float margin = 48 * u, bottom = d.y - 60 * u - 30 * u - 22 * u;
    const ImVec2 pa(margin, top + 30 * u), pb(d.x - margin, bottom);
    look::Panel(dl, pa, pb, L);
    // the drop area: a dashed gold frame inside the panel
    const ImVec2 fa(pa.x + 40 * u, pa.y + 40 * u), fb(pb.x - 40 * u, pb.y - 40 * u);
    const ImU32 gold = look::GoldLight();
    const float dash = 18 * u, gap = 10 * u, th = 3 * u;
    for (float x = fa.x; x < fb.x; x += dash + gap) {
        const float e = std::min(x + dash, fb.x);
        dl->AddLine(V(x, fa.y), V(e, fa.y), gold, th);
        dl->AddLine(V(x, fb.y), V(e, fb.y), gold, th);
    }
    for (float y = fa.y; y < fb.y; y += dash + gap) {
        const float e = std::min(y + dash, fb.y);
        dl->AddLine(V(fa.x, y), V(fa.x, e), gold, th);
        dl->AddLine(V(fb.x, y), V(fb.x, e), gold, th);
    }
    const float wrap = fb.x - fa.x - 120 * u, cx = (fa.x + fb.x) / 2;
    float y = fa.y + (fb.y - fa.y) * 0.18f;
    auto centred = [&](ImFont* f, float size, ImU32 col, const std::string& text) {
        const ImVec2 sz = f->CalcTextSizeA(size, FLT_MAX, wrap, text.c_str());
        dl->AddText(f, size, V(cx - sz.x / 2, y), col, text.c_str(), nullptr, wrap);
        y += sz.y + 18 * u;
    };
    centred(L.fonts.body, 46 * u, gold, Ts("Drop your game here to install it"));
    centred(L.fonts.body, 25 * u, look::Text(0.92f),
            Ts("Drag your Crimson Skies: High Road to Revenge disc onto this window: its folder (the one with default.xbe) or "
               "an .iso image. Japanese, US or European discs all work. Your settings come next."));
    if (!g_note.empty()) centred(L.fonts.body, 23 * u, gold, g_note);
    // or pick it
    const float bw = 300 * u, bh = 64 * u, gapx = 20 * u;
    const float bx = cx - (3 * bw + 2 * gapx) / 2, by = fb.y - 60 * u - bh;
    ImGui::SetCursorScreenPos(V(bx, by));
    if (BigButton(L, T("Choose a folder"), V(bw, bh), true) && !g_job && !g_shotMode) {
        SDL_ShowOpenFolderDialog([](void*, const char* const* list, int) {
            if (!list || !list[0]) return;
            const fs::path chosen = fs::path(W(list[0]));
            Post([chosen] { InstallDropped(chosen); });
        }, nullptr, a.win, nullptr, false);
    }
    NavReg(1);
    ImGui::SetCursorScreenPos(V(bx + bw + gapx, by));
    if (BigButton(L, T("Choose an .iso"), V(bw, bh), false) && !g_job)
        PickFile(Ts("Choose an .iso"), "Xbox disc image", "iso", fs::path(), [](fs::path p) { if (!p.empty()) InstallDropped(p); });
    NavReg(1, true);
    ImGui::SetCursorScreenPos(V(bx + 2 * (bw + gapx), by));
    if (BigButton(L, T("Exit"), V(bw, bh), false)) a.quit = true;
    NavReg(1, true);
    ImGui::End();
}

static void Frame(App& a, const look::Look& L, int scrollTo) {
    if (!GameHere()) {
        look::Backdrop(ImGui::GetBackgroundDrawList(), L);
        g_navRow = g_navRowNow;
        g_navRowNow = -1;
        InstallScreen(a, L);
        return;
    }
    const float u = L.u;
    const ImVec2 d = L.display;
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    look::Backdrop(bg, L);
    ImGui::SetNextWindowPos(V(0, 0));
    ImGui::SetNextWindowSize(d);
    g_navRow = g_navRowNow;
    g_navRowNow = -1;
    ImGui::Begin("##main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    a.hoverHead.clear();
    a.hoverTip.clear();
    const float top = Header(a, ImGui::GetWindowDrawList(), L);
    const float margin = 48 * u;
    // the pages
    static const char* pageNames[] = {"Display", "Graphics", "Controls", "System link", "More"};
    std::vector<std::string> names;
    for (const char* n : pageNames) names.push_back(T(n));
    const float tabY = top + 14 * u, tabH = 58 * u;
    const int t = look::Tabs(L, V(margin, tabY), V(d.x - margin, tabY + tabH), names, a.page, a.pad ? "LB" : nullptr, a.pad ? "RB" : nullptr);
    if (t >= 0 && t != a.page) { a.page = t; g_waitKey = -1; }
    // the two boxes: the settings at the left, the help and buttons at the right
    const float boxTop = tabY + tabH + 16 * u, boxBottom = d.y - 60 * u - 30 * u - 22 * u;
    const float split = std::floor(d.x * 0.64f);
    const ImVec2 la(margin, boxTop), lb(split - 12 * u, boxBottom), ra(split + 12 * u, boxTop), rb(d.x - margin, boxBottom);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    look::Panel(dl, la, lb, L);
    look::Panel(dl, ra, rb, L);
    const float pad = 14 * u;
    ImGui::SetCursorScreenPos(V(la.x + pad, la.y + pad));
    ImGui::BeginChild("##rows", V(lb.x - la.x - 2 * pad, lb.y - la.y - 2 * pad), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    if (scrollTo > 0) ImGui::SetScrollY(float(scrollTo));
    const float w = ImGui::GetContentRegionAvail().x;
    const int hoverWas = a.hover;
    a.hover = -1;
    for (int i = 0; i < int(g_rows.size()); i++) {
        const Row& r = g_rows[size_t(i)];
        if (r.page != a.page) continue;
        if (r.mn < 0 && r.kind == Kind::Combo) continue;   // the DLSS model without DLSS
        DrawRow(a, L, i, w);
    }
    ImGui::Dummy(V(w, 8 * u));
    ImGui::EndChild();
    if (a.hover < 0 && hoverWas >= 0 && g_rows[size_t(hoverWas)].page == a.page && ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) a.hover = hoverWas;
    // the help: what's under the pointer
    {
        const float x = ra.x + 26 * u, wrap = rb.x - ra.x - 52 * u;
        float y = ra.y + 22 * u;
        const bool own = !a.hoverTip.empty();
        const std::string head = own ? a.hoverHead : a.hover >= 0 ? g_rows[size_t(a.hover)].label : Ts("Settings");
        y += look::Heading(dl, L, V(x, y), head.c_str(), 19, wrap);
        y += 6 * u;
        const std::string help = own ? a.hoverTip : a.hover >= 0 ? g_rows[size_t(a.hover)].tip
                                                  : Ts("Point at a setting to see what it does. Play saves your settings and starts the game.") +
                                                        Ts(" To install the game, drop its disc's folder or .iso on this window.");
        ImFont* body = L.fonts.body;
        const float fs = 23 * u;
        dl->AddText(body, fs, V(x, y), look::Text(0.92f), help.c_str(), nullptr, wrap);
        y += body->CalcTextSizeA(fs, FLT_MAX, wrap, help.c_str()).y + 16 * u;
        const std::string note = !a.endNote.empty() ? a.endNote : !g_updateNote.empty() ? g_updateNote : g_note;
        if (!note.empty()) dl->AddText(body, fs, V(x, y), look::GoldLight(), note.c_str(), nullptr, wrap);
    }
    // the buttons
    {
        // (Shagg 2026-11-29 "make the PLAY SAVE EXIT buttons better looking? and more modern?"): Play a big gold
        // button, Save and Exit side by side under it
        const float gap = 12 * u, bx = ra.x + 26 * u, bw = rb.x - ra.x - 52 * u;
        const float ph = 76 * u, sh = 56 * u, by = rb.y - 26 * u - sh - gap - ph;
        ImGui::SetCursorScreenPos(V(bx, by));
        if (BigButton(L, T("Play"), V(bw, ph), true)) Play(a, false, "");
        NavReg(1);
        const float hw = (bw - gap) / 2;
        ImGui::SetCursorScreenPos(V(bx, by + ph + gap));
        const bool justSaved = ImGui::GetTime() - a.savedAt < 1.5;
        if (BigButton(L, justSaved ? T("Saved") : T("Save"), V(hw, sh), false)) {
            if (WriteRows()) { a.savedAt = ImGui::GetTime(); g_note.clear(); }
            else g_note = HeldNote();
        }
        NavReg(1);
        ImGui::SetCursorScreenPos(V(bx + hw + gap, by + ph + gap));
        if (BigButton(L, T("Exit"), V(hw, sh), false)) a.quit = true;
        NavReg(1, true);
    }
    ImGui::End();
    // the hints along the bottom: the controller's buttons when one is in use, else the keys
    std::vector<look::Hint> hints;
    if (a.pad) hints = {{"A", T("Select")}, {"B", T("Back")}, {"LB+RB", T("Page")}, {"Start", T("Play")}, {"Back", T("Save")}};
    else hints = {{"Tab", T("Next page")}, {"Enter", T("Play")}, {"Esc", T("Exit")}};
    look::Hints(ImGui::GetForegroundDrawList(), L, hints);
    DrawModal(L);
    ImGuiContext& G = *GImGui;
    for (const NavIt& n : g_navNow) if (n.id == G.NavId && n.win == G.NavWindow) g_lastCol[n.col] = n.id;
    g_nav.swap(g_navNow);
    g_navNow.clear();
    g_navLine = 0;
    // nothing has the cursor (at start, after a message, on a new page): the first setting, not shown until used
    static int lastPage = -1;
    const bool newPage = lastPage != a.page;
    lastPage = a.page;
    if (newPage) g_lastCol[0] = 0;
    bool known = false;
    for (const NavIt& n : g_nav) if (n.id == G.NavId && n.win == G.NavWindow) known = true;
    if (!known && !g_navReq && g_modals.empty() && !g_job && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        g_navReq = kNavDown;
        g_navShow = newPage && G.NavCursorVisible;
    }
}

// the move asked for, after NewFrame, by last frame's list
static void NavApply() {
    if (!g_navReq) return;
    const int req = g_navReq;
    g_navReq = kNavNone;
    const bool show = g_navShow;
    g_navShow = true;
    if (g_nav.empty() || !g_modals.empty() || g_job) return;
    ImGuiContext& G = *GImGui;
    int cur = -1;
    for (int i = 0; i < int(g_nav.size()); i++) if (g_nav[size_t(i)].id == G.NavId && g_nav[size_t(i)].win == G.NavWindow) cur = i;
    auto firstOf = [&](int col) { for (int i = 0; i < int(g_nav.size()); i++) if (g_nav[size_t(i)].col == col) return i; return -1; };
    auto find = [&](ImGuiID id, int col) { for (int i = 0; i < int(g_nav.size()); i++) if (g_nav[size_t(i)].id == id && g_nav[size_t(i)].col == col) return i; return -1; };
    int to = -1;
    if (cur < 0) {
        to = firstOf(req == kNavRight ? 1 : 0);
        if (to < 0) to = firstOf(0);
    } else {
        const NavIt& c = g_nav[size_t(cur)];
        if (req == kNavUp || req == kNavDown) {
            const int dir = req == kNavUp ? -1 : 1;
            int line = -1;   // the nearest line that way in this column
            for (const NavIt& n : g_nav)
                if (n.col == c.col && (n.line - c.line) * dir > 0 && (line < 0 || (n.line - line) * dir < 0)) line = n.line;
            const float cx = c.rel.GetCenter().x;
            for (int i = 0; i < int(g_nav.size()); i++) {
                const NavIt& n = g_nav[size_t(i)];
                if (n.col != c.col || n.line != line) continue;
                if (to < 0 || std::fabs(n.rel.GetCenter().x - cx) < std::fabs(g_nav[size_t(to)].rel.GetCenter().x - cx)) to = i;
            }
        } else {
            const int dir = req == kNavLeft ? -1 : 1;
            const int j = cur + dir;
            if (j >= 0 && j < int(g_nav.size()) && g_nav[size_t(j)].line == c.line && g_nav[size_t(j)].col == c.col) to = j;
            else if ((dir > 0 && c.col == 0) || (dir < 0 && c.col == 1)) {
                const int other = 1 - c.col;
                to = g_lastCol[other] ? find(g_lastCol[other], other) : -1;
                if (to < 0) to = firstOf(other);
                if (other == 1 && (!g_lastCol[1] || find(g_lastCol[1], 1) < 0)) {   // Play (of Update, Play, Save, Exit)
                    std::vector<int> col1;
                    for (int i = 0; i < int(g_nav.size()); i++) if (g_nav[size_t(i)].col == 1) col1.push_back(i);
                    if (col1.size() >= 3) to = col1[col1.size() - 3];
                }
            }
        }
    }
    if (to < 0) return;
    const NavIt& t = g_nav[size_t(to)];
    ImGui::FocusWindow(t.win);
    ImGui::SetFocusID(t.id, t.win);
    G.NavCursorVisible = show;
    G.NavHighlightItemUnderNav = show;
    if (show) ImGui::ScrollToRect(t.win, ImRect(t.rel.Min.x + t.win->Pos.x - t.win->Scroll.x, t.rel.Min.y + t.win->Pos.y - t.win->Scroll.y,
                                                t.rel.Max.x + t.win->Pos.x - t.win->Scroll.x, t.rel.Max.y + t.win->Pos.y - t.win->Scroll.y));
}
// a direction from the D-pad, the left stick, the arrow keys or WASD: the launcher's own, or (a list open, a slider being
// moved) Dear ImGui's
static bool ImGuiOwnsDirections() {
    return ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) || GImGui->ActiveId != 0;
}

// ---------------------------------------------------------------------------------------------------------------
// Play: saved, then the game started as the C# launcher starts it; the window hidden while it runs
static void StartGame(App& a, bool online) {
    const bool us = GameVersionNow() == "us";
    const std::wstring name = us ? L"CrimsonSkiesUS.exe" : L"CrimsonSkies.exe";
    fs::path exe = Root() / name;
    std::error_code ec;
    if (!fs::exists(exe, ec)) exe = Root() / "out" / "build" / "release" / name;
    if (!fs::exists(exe, ec)) { Message("Crimson Skies", U(name) + Ts(" was not found next to the launcher.")); return; }
    const fs::path exeDir = exe.parent_path();
    std::wstring cmd = L"\"" + exe.wstring() + L"\" --game \"" + W(GameFolder(us)) + L"\" --config \"" + SettingsPath().wstring() + L"\"";
    // Proton / Wine: Microsoft's own shader compiler beside the game over Wine's stand-in
    if (OnWine() && fs::exists(exeDir / "d3dcompiler_47.dll", ec)) {
        const std::string ov = Env("WINEDLLOVERRIDES");
        if (Lower(ov).find("d3dcompiler_47") == std::string::npos)
            SetEnvironmentVariableW(L"WINEDLLOVERRIDES", W((ov.empty() ? "" : ov + ";") + "d3dcompiler_47=n,b").c_str());
    }
    SetEnvironmentVariableW(L"XBE_LAUNCHED", L"1");   // the game starts only through the launcher (Shagg 2026-11-27)
    SetEnvironmentVariableW(L"XBE_ONLINE", online ? L"1" : nullptr);   // Host or Join: an online game (upnp.cpp)
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    a.started = fs::file_time_type::clock::now();
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, exeDir.c_str(), &si, &pi)) {
        Message("Crimson Skies", Ts("The game could not be started: ") + std::to_string(GetLastError()));
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    // hidden while it runs; back only if it ended badly. The game starts itself again as it loads, so it is followed
    // by name, not by this process
    SDL_HideWindow(a.win);
    a.playing = true;
    a.playStarted = GetTickCount64();
    a.gone = 0;
    a.playDir = exeDir;
}
static void Play(App& a, bool online, const std::string& joinAddress) {
    if (g_shotMode || a.playing || g_job) return;
    if (online && !joinAddress.empty()) {
        // the friend's address first in the system link players; only the last one added here is replaced
        for (auto& r : g_rows)
            if (r.sec == "network" && r.key == "join_ip") {
                const std::string last = Get("network", "online_join", "");
                std::vector<std::string> list{joinAddress};
                std::string cur = r.buf;
                for (char& c : cur) if (c == ';' || c == ' ') c = ',';
                std::stringstream ss(cur);
                for (std::string p; std::getline(ss, p, ',');) {
                    p = Trim(p);
                    if (!p.empty() && p != last && std::find(list.begin(), list.end(), p) == list.end()) list.push_back(p);
                }
                std::string joined;
                for (size_t i = 0; i < list.size(); i++) joined += (i ? ", " : "") + list[i];
                snprintf(r.buf, sizeof r.buf, "%s", joined.c_str());
            }
        Set("network", "online_join", joinAddress, true);
    }
    if (!WriteRows()) { Message(T("Settings not saved"), HeldNote()); return; }
    const bool us = GameVersionNow() == "us";
    fs::path exeDir = GameExeDir();
    (void)us;
    if (Get("graphics", "live_upscale", "false") == "true") {
        // the AI upscaler's parts fetched first (once), and Microsoft's runtime it needs
        auto err = std::make_shared<std::string>();
        auto ok = std::make_shared<bool>(true);
        RunJob(T("Sharper HUD, menus and text (AI)"), true, [exeDir, err, ok](Job& job) { *ok = EnsureUpscaler(exeDir, job, *err); },
               [&a, online, exeDir, err, ok] {
                   if (!*ok) Message(T("Sharper HUD, menus and text (AI)"), Ts("The AI upscaler could not be downloaded (") + *err + Ts("). The game will start without it."));
                   if (VcRuntimeMissing(exeDir)) {
                       Ask(T("Sharper HUD, menus and text (AI)"),
                           T("The AI upscaler needs Microsoft's Visual C++ runtime, which isn't on this PC. Open Microsoft's download? The game starts without the AI upscaler until it is installed."),
                           T("Yes"), T("No"), [&a, online](bool y) {
                               if (y) OpenUrl("https://aka.ms/vs/17/release/vc_redist.x64.exe");
                               StartGame(a, online);
                           });
                       return;
                   }
                   StartGame(a, online);
               });
        return;
    }
    StartGame(a, online);
}
// while the game runs: looked at each second; when it has been gone three seconds, how it ended
static void WatchGame(App& a) {
    if (GetTickCount64() - a.playStarted < 5000) return;
    a.gone = GameRunning() ? 0 : a.gone + 1;
    if (a.gone < 3) return;
    a.playing = false;
    a.noWrite = true;   // the game may have changed settings in its own menu: nothing written from this copy
    const std::string why = GameEndNote(a.playDir, a.started);
    if (why.empty()) { a.quit = true; return; }
    SDL_ShowWindow(a.win);
    SDL_RaiseWindow(a.win);
    a.endNote = why;
    const fs::path logs = a.playDir / "logs";
    Ask(T("The game closed"), why + Ts("\n\nOpen the log folder?"), T("Yes"), T("No"), [&a, logs](bool y) {
        std::error_code ec;
        if (y && fs::is_directory(logs, ec)) OpenFolder(logs);
        ReopenLauncher();   // opened again, reading the settings as the game left them
    });
}

// the launcher started again (a new language, an update, after the game closed badly); under RecompLauncher this one
// waits for it, so RecompLauncher sees the session as running
static void RestartSelf() {
    wchar_t self[MAX_PATH * 4];
    GetModuleFileNameW(nullptr, self, DWORD(std::size(self)));
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + std::wstring(self) + L"\"";
    if (CreateProcessW(self, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, Root().c_str(), &si, &pi)) {
        if (UnderRecompLauncher()) WaitForSingleObject(pi.hProcess, INFINITE);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

// a newer release: looked for at start (unless switched off, or RecompLauncher keeps this folder up to date) and offered
static void CheckForUpdate(bool asked) {
    if (g_shotMode) return;
    if (!asked && (UnderRecompLauncher() || Get("launcher", "check_updates", "true") != "true")) return;
    if (asked && UnderRecompLauncher()) { Message(T("Update"), T("RecompLauncher keeps this game up to date.")); return; }
    if (asked && AppVersion() == "dev") { Message(T("Update"), T("This is a development build: it isn't updated from releases.")); return; }
    std::thread([asked] {
        Release r;
        const bool newer = NewerRelease(r);
        Post([asked, newer, r] {
            if (!newer) { if (asked) Message(T("Update"), Ts("This is the newest version (") + AppVersion() + ")."); return; }
            g_release = r;
            g_hasUpdate = true;
            Ask(T("Update"), Ts("Version ") + r.tag + Ts(" is out (you have ") + AppVersion() + Ts("). Update now? Your settings and saves stay as they are."),
                T("Update"), T("Later"), [r](bool y) { if (y) RunUpdate(r); });
        });
    }).detach();
}

// the notice at the start: a fan project, no game files (Accept goes on; Decline closes the launcher)
static void ShowNotice(App& a) {
    if (ReadSmall(Root() / "launcher_notice.txt", "") == "1" || g_shotMode) { ShowPcCheck(true); return; }
    Modal m;
    m.title = T("Before you start");
    m.text = Ts("This is a fan-made recompilation of Crimson Skies: High Road to Revenge. It is not made, endorsed or supported by Microsoft, FASA or anyone who owns the game.") + "\n\n" +
             Ts("It comes with no game files: you play it with files from a copy of the game you own.") + "\n\n" + Ts("Accept to use the launcher. Decline closes it.");
    m.buttons = {T("Accept"), T("Decline")};
    m.check = T("Don't show this again");
    m.thenChecked = [&a](int hit, bool ticked) {
        if (hit != 0) { a.quit = true; a.noWrite = true; return; }
        if (ticked) WriteSmall(Root() / "launcher_notice.txt", "1");
        ShowPcCheck(true);
    };
    g_modals.push_front(std::move(m));
}

static void Shot(App& a, const std::string& file) {
    ID3D11Texture2D* back = nullptr;
    if (FAILED(a.chain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back))) || !back) return;
    D3D11_TEXTURE2D_DESC td{};
    back->GetDesc(&td);
    td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
    ID3D11Texture2D* st = nullptr;
    if (SUCCEEDED(a.dev->CreateTexture2D(&td, nullptr, &st)) && st) {
        a.ctx->CopyResource(st, back);
        D3D11_MAPPED_SUBRESOURCE m{};
        if (SUCCEEDED(a.ctx->Map(st, 0, D3D11_MAP_READ, 0, &m))) {
            if (SDL_Surface* s = SDL_CreateSurfaceFrom(int(td.Width), int(td.Height), SDL_PIXELFORMAT_ABGR8888, m.pData, int(m.RowPitch))) {
                SDL_SaveBMP(s, file.c_str());
                SDL_DestroySurface(s);
            }
            a.ctx->Unmap(st, 0);
        }
        st->Release();
    }
    back->Release();
}

// --game <path>: the copy RecompLauncher's Easy Setup was given (recomplauncher.json); without it nothing changes
static std::string g_givenGame;

int main(int argc, char** argv) {
    bool prepare = false;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--game" && i + 1 < argc) g_givenGame = argv[++i];
        else if (a.rfind("--game=", 0) == 0) g_givenGame = a.substr(7);
        else if (a == "--prepare") prepare = true;
    }
    // RecompLauncher's setup step (recomplauncher.json "prepare"): installs the copy with no window, then exits
    if (prepare) return g_givenGame.empty() ? (std::printf("wrong-input game No copy was given.\n"), 2) : PrepareGame(fs::path(W(g_givenGame)));
    const std::string shot = Env("XBE_LAUNCHER_SHOT");
    g_shotMode = !shot.empty();
    Trace("start");
    // an update stopped part way: undone first (RecompLauncher owns this folder's updates under it)
    if (!UnderRecompLauncher() && !g_shotMode) {
        std::string note;
        const bool put = UndoUnfinishedUpdate(note);
        if (!note.empty()) MessageBoxW(nullptr, W(note).c_str(), L"Crimson Skies", MB_OK | MB_ICONINFORMATION);
        if (put) { RestartSelf(); return 0; }
    }
    LoadTranslations();
    LoadToml();
    MakeRows();
    ReadRows();
    g_mods = ReadMods();
    Trace("rows read");

    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        Trace((std::string("SDL_Init failed: ") + SDL_GetError()).c_str());
        if (!g_shotMode) MessageBoxA(nullptr, SDL_GetError(), "SkyRoad", MB_ICONERROR);
        return 1;
    }
    // COGBox's size: 1640 x 1025 UI units at 0.78 of the display's scale (1280 x 800 at 100%), smaller on a small screen
    float ui = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (ui <= 0) ui = 1;
    ui *= 0.78f;
    int ww = int(1640 * ui), wh = int(1025 * ui);
    if (const SDL_DisplayMode* dm = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay())) {
        if (ww > dm->w * 0.92f || wh > dm->h * 0.88f) {
            ww = std::min(ww, int(dm->w * 0.92f));
            wh = std::min(wh, int(dm->h * 0.88f));
        }
    }
    App a;
    g_app = &a;
    a.win = SDL_CreateWindow("Crimson Skies: High Road to Revenge", ww, wh, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
    HWND hwnd = a.win ? HWND(SDL_GetPointerProperty(SDL_GetWindowProperties(a.win), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)) : nullptr;
    if (hwnd) {
        DXGI_SWAP_CHAIN_DESC sc{};
        sc.BufferCount = 2;
        sc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc.OutputWindow = hwnd;
        sc.SampleDesc.Count = 1;
        sc.Windowed = TRUE;
        sc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        const D3D_FEATURE_LEVEL want[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
        HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, want, 2, D3D11_SDK_VERSION, &sc,
                                                   &a.chain, &a.dev, nullptr, &a.ctx);
        if (FAILED(hr))   // no graphics driver: Windows' own (WARP)
            hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, want, 2, D3D11_SDK_VERSION, &sc,
                                               &a.chain, &a.dev, nullptr, &a.ctx);
        if (FAILED(hr)) Trace("no Direct3D 11 device");
    }
    if (!a.dev) {
        if (!g_shotMode) MessageBoxA(nullptr, "Direct3D 11 could not be started.", "SkyRoad", MB_ICONERROR);
        return 1;
    }
    SDL_SetWindowMinimumSize(a.win, int(1100 * ui), int(700 * ui));
    SDL_SetWindowPosition(a.win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    Trace("Direct3D 11 ready");

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    // the base font (Windows' Segoe UI, else ImGui's own) under the menu's four
    ImFont* base = nullptr;
    {
        wchar_t win[MAX_PATH];
        GetWindowsDirectoryW(win, MAX_PATH);
        const fs::path seg = fs::path(win) / "Fonts" / "segoeui.ttf";
        std::error_code ec;
        if (fs::exists(seg, ec)) base = io.Fonts->AddFontFromFileTTF(PathText(seg).c_str(), 32.f);
        if (!base) base = io.Fonts->AddFontDefault();
    }
    a.fonts = look::AddFonts(io.Fonts, base);
    std::vector<ImFont*> all{base};
    for (ImFont* f : {a.fonts.title, a.fonts.head, a.fonts.body, a.fonts.hint})
        if (f && std::find(all.begin(), all.end(), f) == all.end()) all.push_back(f);
    AddFallbacks(io.Fonts, all);
    io.FontDefault = a.fonts.body;

    ImGui_ImplSDL3_InitForD3D(a.win);
    // the controller read here, not by the backend: its left and right are the launcher's own (the cursor)
    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0);
    ImGui_ImplDX11_Init(a.dev, a.ctx);
    LoadArt(a);
    LoadGlyphs(a);
    Trace("pictures in");

    if (!Env("XBE_LAUNCHER_PAGE").empty()) a.page = std::clamp(atoi(Env("XBE_LAUNCHER_PAGE").c_str()), 0, kPages - 1);
    const int scroll = Env("XBE_LAUNCHER_SCROLL").empty() ? 0 : atoi(Env("XBE_LAUNCHER_SCROLL").c_str());
    if (!Env("XBE_LAUNCHER_ICONS").empty())
        for (auto& r : g_rows) if (r.sec == "input" && r.key == "button_prompts") Pick(r, Env("XBE_LAUNCHER_ICONS"));
    a.pad = Env("XBE_LAUNCHER_PAD") == "1";
    g_padDowns = atoi(Env("XBE_LAUNCHER_PADDOWN").c_str());
    if (g_shotMode && Env("XBE_LAUNCHER_ONLINE") == "1") g_on.code = "7KQ3-M9XB";   // a made-up code for the picture
    SDL_ShowWindow(a.win);
    {
        int n = 0;
        if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) { if (n > 0) g_pad = SDL_OpenGamepad(ids[0]); SDL_free(ids); }
    }
    ShowNotice(a);
    CheckForUpdate(false);

    if (!g_givenGame.empty() && !g_shotMode) UseGivenCopy(fs::path(W(g_givenGame)));
    for (int frame = 0; !a.quit; frame++) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_GAMEPAD_ADDED && !g_pad) g_pad = SDL_OpenGamepad(e.gdevice.which);
            if (e.type == SDL_EVENT_GAMEPAD_REMOVED && g_pad && SDL_GetGamepadID(g_pad) == e.gdevice.which) {
                SDL_CloseGamepad(g_pad);
                g_pad = nullptr;
                int n = 0;
                if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) { if (n > 0) g_pad = SDL_OpenGamepad(ids[0]); SDL_free(ids); }
            }
            // the arrow keys and WASD: the launcher's cursor (Tab: the next page, below); in a list or a box being typed
            // in, Dear ImGui's
            if (e.type == SDL_EVENT_KEY_DOWN && g_waitKey < 0 && !io.WantTextInput && g_modals.empty() && !g_job) {
                const SDL_Keycode k = e.key.key;
                const int req = k == SDLK_UP || k == SDLK_W ? kNavUp : k == SDLK_DOWN || k == SDLK_S ? kNavDown
                              : k == SDLK_LEFT || k == SDLK_A ? kNavLeft : k == SDLK_RIGHT || k == SDLK_D ? kNavRight : kNavNone;
                const bool wasd = k == SDLK_W || k == SDLK_A || k == SDLK_S || k == SDLK_D;
                if (req && !ImGuiOwnsDirections()) { g_navReq = req; a.pad = false; continue; }
                if (req && wasd && ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {   // WASD in an open list: as the arrows
                    const ImGuiKey ik = req == kNavUp ? ImGuiKey_UpArrow : req == kNavDown ? ImGuiKey_DownArrow : req == kNavLeft ? ImGuiKey_LeftArrow : ImGuiKey_RightArrow;
                    io.AddKeyEvent(ik, true);
                    io.AddKeyEvent(ik, false);
                    continue;
                }
            }
            if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && e.key.key == SDLK_TAB && !io.WantTextInput && g_waitKey < 0) {
                if (e.type == SDL_EVENT_KEY_DOWN && g_modals.empty() && !g_job && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
                    a.page = (a.page + ((e.key.mod & SDL_KMOD_SHIFT) ? kPages - 1 : 1)) % kPages;
                    g_waitKey = -1;
                }
                continue;   // not Dear ImGui's own Tab
            }
            if (g_waitKey >= 0 && e.type == SDL_EVENT_KEY_DOWN) {
                if (!e.key.repeat)   // (issue #2) a held key's repeats aren't new presses
                    if (const char* n = KeyName(e.key.scancode)) SetKey(g_waitKey, n);
                continue;   // the key is the setting's, not the window's
            }
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(a.win)))
                if (!g_job) a.quit = true;
            if (e.type == SDL_EVENT_DROP_FILE && e.drop.data && !g_job) InstallDropped(W(e.drop.data));
            // which hints: the last thing used
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
                if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || std::abs(e.gaxis.value) > 16000) a.pad = true;
            }
            if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) a.pad = false;
            const bool free = g_modals.empty() && !g_job && !io.WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
            if (e.type == SDL_EVENT_KEY_DOWN && free) {
                if (e.key.key == SDLK_ESCAPE) a.quit = true;
                if (e.key.key == SDLK_RETURN && !ImGui::IsAnyItemActive() && !ImGui::IsAnyItemFocused()) Play(a, false, "");
            }
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && free) {   // LB / RB change page, Start plays, Back saves
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) a.page = (a.page + kPages - 1) % kPages;
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) a.page = (a.page + 1) % kPages;
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_START) Play(a, false, "");
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) { if (WriteRows()) a.savedAt = ImGui::GetTime(); else g_note = HeldNote(); }
            }
        }
        UpdateJobs();
        if (a.playing) {   // hidden while the game runs
            SDL_Delay(1000);
            WatchGame(a);
            continue;
        }
        if (!g_shotMode && (SDL_GetWindowFlags(a.win) & SDL_WINDOW_MINIMIZED)) { SDL_Delay(30); continue; }
        if (frame < 10) Trace("frame");
        // the back buffers at the window's size
        int ww2 = 0, wh2 = 0;
        SDL_GetWindowSizeInPixels(a.win, &ww2, &wh2);
        if (!a.rtv || ww2 != a.bw || wh2 != a.bh) {
            if (a.rtv) { a.rtv->Release(); a.rtv = nullptr; }
            if (ww2 > 0 && wh2 > 0) a.chain->ResizeBuffers(0, UINT(ww2), UINT(wh2), DXGI_FORMAT_UNKNOWN, 0);
            ID3D11Texture2D* back = nullptr;
            if (SUCCEEDED(a.chain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back))) && back) {
                a.dev->CreateRenderTargetView(back, nullptr, &a.rtv);
                back->Release();
            }
            a.bw = ww2; a.bh = wh2;
        }
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        if (g_pad) {
            // the controller's buttons and stick to Dear ImGui, all but left and right (the cursor)
            io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
            auto btn = [&](ImGuiKey k, SDL_GamepadButton b) { io.AddKeyEvent(k, SDL_GetGamepadButton(g_pad, b)); };
            btn(ImGuiKey_GamepadFaceDown, SDL_GAMEPAD_BUTTON_SOUTH);
            btn(ImGuiKey_GamepadFaceRight, SDL_GAMEPAD_BUTTON_EAST);
            btn(ImGuiKey_GamepadFaceLeft, SDL_GAMEPAD_BUTTON_WEST);
            btn(ImGuiKey_GamepadFaceUp, SDL_GAMEPAD_BUTTON_NORTH);
            btn(ImGuiKey_GamepadL1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
            btn(ImGuiKey_GamepadR1, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
            btn(ImGuiKey_GamepadStart, SDL_GAMEPAD_BUTTON_START);
            btn(ImGuiKey_GamepadBack, SDL_GAMEPAD_BUTTON_BACK);
            // the D-pad and the left stick, alike: a press, then repeats while held (0.4 s, then every 0.12 s)
            const float lx = SDL_GetGamepadAxis(g_pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.f, ly = SDL_GetGamepadAxis(g_pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.f;
            const bool up = SDL_GetGamepadButton(g_pad, SDL_GAMEPAD_BUTTON_DPAD_UP) || ly < -0.5f;
            const bool down = SDL_GetGamepadButton(g_pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN) || ly > 0.5f;
            const bool left = SDL_GetGamepadButton(g_pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT) || lx < -0.5f;
            const bool right = SDL_GetGamepadButton(g_pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || lx > 0.5f;
            if (ImGuiOwnsDirections() || !g_modals.empty() || g_job) {   // a list open, a slider moving, a message: Dear ImGui's
                io.AddKeyEvent(ImGuiKey_GamepadDpadUp, up);
                io.AddKeyEvent(ImGuiKey_GamepadDpadDown, down);
                io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, left);
                io.AddKeyEvent(ImGuiKey_GamepadDpadRight, right);
            } else {
                io.AddKeyEvent(ImGuiKey_GamepadDpadUp, false);
                io.AddKeyEvent(ImGuiKey_GamepadDpadDown, false);
                io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, false);
                io.AddKeyEvent(ImGuiKey_GamepadDpadRight, false);
                const int req = up ? kNavUp : down ? kNavDown : left ? kNavLeft : right ? kNavRight : kNavNone;
                static int held = kNavNone;
                static ULONGLONG nextAt = 0;
                const ULONGLONG now = GetTickCount64();
                if (req && req != held) { g_navReq = req; a.pad = true; nextAt = now + 400; }
                else if (req && now >= nextAt) { g_navReq = req; nextAt = now + 120; }
                held = req;
            }
        }
        if (g_shotMode && frame >= 2 && frame < 2 + 2 * g_padDowns) {   // XBE_LAUNCHER_PADDOWN: the D-pad pressed, then let go
            io.BackendFlags |= ImGuiBackendFlags_HasGamepad;   // as with a controller plugged in
            io.AddKeyEvent(ImGuiKey_GamepadDpadDown, frame % 2 == 0);
        }
        ImGui::NewFrame();
        NavApply();
        look::SetPadStyle(PadStyle(PadFamily()));
        const look::Look L = look::MakeLook(V(io.DisplaySize.x, io.DisplaySize.y), a.fonts, a.pad);
        look::PushStyle(L);
        // (Shagg 2026-11-30 "when the prompts pop up, the whole launcher screen goes dark"): a prompt doesn't dim the window
        ImGui::GetStyle().Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0);
        ImGui::PushFont(a.fonts.body, 22 * L.u);
        Frame(a, L, frame < 3 ? scroll : 0);
        ImGui::PopFont();
        look::PopStyle();
        ImGui::Render();
        const float black[4] = {0, 0, 0, 1};
        a.ctx->OMSetRenderTargets(1, &a.rtv, nullptr);
        a.ctx->ClearRenderTargetView(a.rtv, black);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        if (g_shotMode && frame == 8 + 2 * g_padDowns) { Shot(a, shot); Trace("shot"); a.quit = true; }
        a.chain->Present(g_shotMode ? 0 : 1, 0);
    }
    g_closing = true;
    // a job still running (an update swapping files) is waited for, never cut off
    if (g_job && g_job->t.joinable()) g_job->t.join();
    // Exit, or the window's X: settings saved first (as the C# launcher), unless the game ran (its file as it left it),
    // the notice was declined, or this was a screenshot
    if (!g_shotMode && !a.noWrite && !(a.restart && UpdatePending())) WriteRows();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    if (a.rtv) a.rtv->Release();
    a.chain->Release();
    a.ctx->Release();
    a.dev->Release();
    SDL_DestroyWindow(a.win);
    SDL_Quit();
    if (a.restart) RestartSelf();
    return 0;
}


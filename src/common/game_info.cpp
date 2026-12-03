#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"

// one source for both executables: CrimsonSkies.exe (Japanese disc, version 4) and CrimsonSkiesUS.exe (US, version 1)
#ifdef CS_US
#define CS_EXE "CrimsonSkiesUS"
#else
#define CS_EXE "CrimsonSkies"
#endif

namespace cs {
#ifdef CS_US
// The US disc (version 1) allows only DVD-X2 media in its certificate (0x2; the Japanese one has 0x202), so its XAPI
// start-up checks the DVD's security with SCSI pass-through (IOCTL 0x4D014, 0x1C84C1), fails here, asks for the
// dashboard and never mounts the cache drive Z: (jobs 093, 095). Give it the Japanese disc's values.
void UsMedia() {
    uint32_t cert = kernel::R32(0x10118);
    kernel::W32(cert + 0x9C, kernel::R32(cert + 0x9C) | 0x200);
    // and the certificate's flag at 0x1D8 (US 3, Japanese 2): its bit 0 forces the DVD check whatever the media types
    kernel::W32(cert + 0x1D8, kernel::R32(cert + 0x1D8) & ~1u);
    LOGR("us: certificate media types %08X, flags %08X (as the Japanese disc's)", kernel::R32(cert + 0x9C),
         kernel::R32(cert + 0x1D8));
}
#endif

void WidescreenInit();  // widescreen.cpp
bool HiddenFile(const char* name);  // skip_intro.cpp
void MenuText(const char* name, uint64_t offset, uint8_t* data, uint32_t length);  // game_demos.cpp
void ButtonData(const char* name, uint64_t offset, uint8_t* data, uint32_t length);  // button_prompts.cpp
// the game's files as they are read: the menu's renamed item, and the button pictures as the controller's
void FileData(const char* name, uint64_t offset, uint8_t* data, uint32_t length) {
    MenuText(name, offset, data, length);
    ButtonData(name, offset, data, length);
}
bool g_live_upscale = false;  // [graphics] live_upscale (common/live_upscale.cpp)
bool g_skip_intro = false;  // [display] skip_intro (common/skip_intro.cpp)
bool g_us_compatible = false;  // [network] us_compatible (game/crossplay.cpp, Japanese exe only)
uint32_t g_fov_extra = 0;  // [graphics] fov (common/fov.cpp), degrees added to the original 60
uint32_t g_draw_distance = 100;  // [graphics] draw_distance (common/draw_distance.cpp), percent
uint32_t g_fps = 30;  // [graphics] fps (game/framerate.cpp): 30 the console's, 0 no limit
uint32_t g_camera_sway = 100;  // [graphics] camera_sway (game/camera_sway.cpp, game_us/camera_sway.cpp), percent (TODO #61)
uint32_t g_host_upload = 0;  // [network] host_upload (common/host_upload.cpp), kbit/s: 0 the game's own 256
extern bool g_god, g_supergun, g_all_planes, g_ultra_hard;  // [gameplay] (common/cheats.cpp)
extern uint32_t g_damage_taken, g_damage_dealt;
extern bool g_add_money, g_add_tokens;  // [gameplay] (common/cheats.cpp, 2026-11-29)
extern uint32_t g_slow_motion;
void SettingChanged(const cfg::Desc& d);  // common/cheats.cpp: the money and tokens ticks
extern bool g_hud_at_edges;   // [graphics] hud_at_edges (common/widescreen.cpp)
extern std::string g_mods;     // [system] mods (common/game_text.cpp): the mods\ folders in use, in order
extern uint32_t g_game_text;  // [system] game_text (common/game_text.cpp): the game's text in a language it lacks
void GameTextInit();          // common/game_text.cpp
void MenuTextInit();          // common/menu_text.cpp: the settings menu in the launcher's language
#ifdef CS_UPNP
extern bool g_upnp;  // [network] upnp (common/upnp.cpp)
extern bool g_stun;  // [network] stun (common/upnp.cpp)
void UpnpStart();     // common/upnp.cpp
void UpnpStop();      // common/upnp.cpp: the router's openings closed at exit
#else
bool g_upnp = false;  // built with CS_NO_UPNP: no router port opener
void UpnpStart() {}
void UpnpStop() {}
#endif
void Init() {
    WidescreenInit();
    UpnpStart();
    GameTextInit();
    MenuTextInit();
}
}

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"Crimson Skies: High Road to Revenge",  // window and splash
    .short_title = L"Crimson Skies",                  // message boxes
    .name = L"CrimsonSkies",                          // window classes, crash dumps, handover event
    .log = "crimsonskies",                            // log file prefix
    .settings = "settings.toml",                      // settings file beside the exe
    .splash = L"splash",                              // optional splash.png or splash.bmp beside the exe
    .missing = L"Put your copy of Crimson Skies in the game-jp folder (the Japanese disc) or game-us (the US disc): the disc image (.iso), or default.xbe with its folders beside it.",
    .launcher = L"CrimsonSkiesLauncher.exe",  // the game starts only through it (Shagg 2026-11-27)
    .images = {{"default.xbe", CS_EXE}},      // each recompiled xbe and its exe, for title launches
    .options = {{"graphics", "fps", cfg::Type::Choice, "Frame rate",
                 "30 is the original. Higher rates run the game at the same speed, smoother; V-Sync caps it at the screen's refresh rate.",
                 nullptr, &cs::g_fps, nullptr, 0, 0, {"30", "40", "45", "60", "90", "120", "144", "180", "0"}, nullptr, nullptr,
                 {"30 (original)", "40 (Steam Deck)", "45", "60", "90", "120", "144", "180", "No limit"}},
                {"graphics", "fov", cfg::Type::Choice, "Field of view",
                 "How wide the camera sees. Original is the console's view; more shows more around you.",
                 nullptr, &cs::g_fov_extra, nullptr, 0, 0, {"0", "5", "10", "15", "20", "30"}, nullptr, nullptr,
                 {"Original", "+5", "+10", "+15", "+20", "+30"}},
                {"graphics", "camera_sway", cfg::Type::Choice, "Camera sway",
                 "How much the chase camera sways behind your plane. 100% is the original at any frame rate; less is steadier.",
                 nullptr, &cs::g_camera_sway, nullptr, 0, 0, {"100", "75", "50", "25", "0"}, nullptr, nullptr,
                 {"100% (original)", "75%", "50%", "25%", "Off"}},
                {"graphics", "draw_distance", cfg::Type::Choice, "Draw distance",
                 "How far ahead the world is drawn. 100% is the original; more shows distant things sooner "
                 "(less pop-in), at some cost in speed.",
                 nullptr, &cs::g_draw_distance, nullptr, 0, 0, {"100", "150", "200", "300"}, nullptr, nullptr,
                 {"100% (original)", "150%", "200%", "300%"}},
                {"graphics", "live_upscale", cfg::Type::Bool, "Sharper HUD, menus and text (AI)",
                 "Redraws the HUD, menus and text 4x sharper with Real-ESRGAN on the graphics card while playing; each "
                 "picture once, a moment after it first appears, kept for next time.",
                 &cs::g_live_upscale},
                {"display", "skip_intro", cfg::Type::Bool, "Skip intro films",
                 "Starts at the title screen, without the Microsoft Game Studios and FASA logo films.", &cs::g_skip_intro},
#ifdef CS_UPNP
                {"network", "upnp", cfg::Type::Bool, "Open ports on my router automatically",
                 "Lets players on the internet join your game: asks your router (UPnP) to pass the game's ports to "
                 "this PC for 2 hours, renewed while the game runs and closed again when it quits. Nothing to sign up "
                 "for. Turn off if you open the ports by hand or use a VPN.",
                 &cs::g_upnp},
                {"network", "stun", cfg::Type::Bool, "Find my internet address automatically",
                 "Asks a free public STUN server (Google or Cloudflare) what address it sees this PC at, so the other "
                 "players in a match can reach you. Nothing to sign up for. The launcher's Online page uses it too.",
                 &cs::g_stun},
#endif
                {"system", "game_text", cfg::Type::Choice, "Game text",
                 "The game's menus, help, mission goals and subtitles in a language the game itself lacks, "
                 "translated for this project (please report mistakes). The game's own: its text in the game "
                 "language above. Read at start.",
                 nullptr, &cs::g_game_text, nullptr, 0, 0, {"none", "es", "it", "pt", "pl", "ru", "es419", "tr"}, nullptr, nullptr,
                 {"The game's own", "Spanish", "Italian", "Portuguese (Brazil)", "Polish", "Russian",
                  "Spanish (Latin America)", "Turkish"}},
                {"system", "mods", cfg::Type::String, "Mods",
                 "The folders in mods\\ beside the game to use, comma separated, in order (a later one wins). A mod is "
                 "laid out like the game's files; a folder named as one of its zips (data.zip) holds entries for that "
                 "zip. The game's own files are never changed. Read at start; the launcher's More page sets it.",
                 nullptr, nullptr, &cs::g_mods},
                {"network", "host_upload", cfg::Type::Choice, "Host upload",
                 "The game plans a match's traffic for 2003 home internet (256 kbit/s): with 15 or 16 players it "
                 "sends to only 13 of them in full. 512 or more sends to them all. Only the host's setting counts; "
                 "smaller matches don't change.",
                 nullptr, &cs::g_host_upload, nullptr, 0, 0, {"0", "512", "1000", "2000"}, nullptr, nullptr,
                 {"Game's own (256 kbit/s)", "512 kbit/s", "1 Mbit/s", "2 Mbit/s"}},
                {"graphics", "hud_at_edges", cfg::Type::Bool, "HUD at the screen edges",
                 "With widescreen on: the gauge and the radar at the screen's edges. Off keeps them where they are in the "
                 "original 4:3 picture.",
                 &cs::g_hud_at_edges},
                {"gameplay", "invincible", cfg::Type::Bool, "Invincible",
                 "Your plane takes no damage (the game's own cheat). Single player only.", &cs::g_god},
                {"gameplay", "super_guns", cfg::Type::Bool, "Super guns",
                 "Your guns do far more damage (the game's own cheat). Single player only.", &cs::g_supergun},
                {"gameplay", "all_planes", cfg::Type::Bool, "All planes",
                 "Every plane can be chosen (the game's own cheat). Single player only.",
                 &cs::g_all_planes},
                {"gameplay", "ultra_hard", cfg::Type::Bool, "Ultra Hard difficulty",
                 "Ultra Hard can be chosen for a new pilot (the game's own cheat).",
                 &cs::g_ultra_hard},
                {"gameplay", "damage_taken", cfg::Type::Int, "Damage taken (%)",
                 "How much damage your plane takes: 100 is the game's own, lower is easier. Single player only.",
                 nullptr, &cs::g_damage_taken, nullptr, 10, 400},
                {"gameplay", "damage_dealt", cfg::Type::Int, "Damage to others (%)",
                 "How much damage the other planes take: 100 is the game's own, higher is easier. Single player only.",
                 nullptr, &cs::g_damage_dealt, nullptr, 10, 400},
                {"gameplay", "slow_motion", cfg::Type::Choice, "Slow motion",
                 "Single player missions run slower (the game's own slow motion). Experimental.",
                 nullptr, &cs::g_slow_motion, nullptr, 0, 0, {"100", "75", "50", "25"}, nullptr, nullptr,
                 {"Off", "75%", "50%", "25%"}},
                // the in-game menu's ticks: each adds once and switches itself off (SettingChanged)
                {"gameplay", "add_money", cfg::Type::Bool, "Add $5,000",
                 "Adds $5,000 in single player (the game's own cheat): at once in a mission, or when the next one starts. Then switches itself off.",
                 &cs::g_add_money},
                {"gameplay", "add_tokens", cfg::Type::Bool, "Add 10 upgrade tokens",
                 "Adds 10 upgrade tokens in single player (the game's own cheat): at once in a mission, or when the next one starts. Then switches itself off.",
                 &cs::g_add_tokens},
#ifndef CS_US
                {"network", "us_compatible", cfg::Type::Bool, "Play with the US version",
                 "System link with players on the US disc. Leaves out the update content they do not have (Chicken Pox, "
                 "Gun Heist, the Badlands / Caverns / Lost Plateau maps): don't pick those in such a match.",
                 &cs::g_us_compatible},
#endif
                },  // game settings kept in the settings file
    .load = nullptr,                                  // reads more from the settings file's toml::table
    .save = nullptr,                                  // writes more into it
    .init = cs::Init,                                  // widescreen, UPnP: after the settings load, before the window and boot
    #ifdef CS_US
    .loaded = cs::UsMedia,
#else
    .loaded = nullptr,
#endif                                // image in memory, before its entry point runs
    .window = nullptr,                                // the game window is up
    .message = nullptr,                               // window messages first; true takes one
    .ui = nullptr,                                    // ImGui drawing each frame
    .pad = nullptr,                                   // changes a polled pad
    .rumble = nullptr,                                // changes a rumble before it is set
    .live_settings = {"graphics.hud_at_edges", "graphics.camera_sway", "gameplay.invincible", "gameplay.super_guns", "gameplay.all_planes", "gameplay.ultra_hard",
                      "gameplay.damage_taken", "gameplay.damage_dealt",
                      "gameplay.slow_motion", "gameplay.add_money", "gameplay.add_tokens"},   // read as they are used (cheats.cpp)
    .setting_changed = cs::SettingChanged,            // the money and tokens ticks (cheats.cpp)
    .file_data = cs::FileData,                        // bytes read: "Game Demos" becomes "Exit Game", the buttons (patch 0023)
    .file_hidden = cs::HiddenFile,                    // the intro films, with skip_intro on (patch 0024)
    .exiting = cs::UpnpStop,                          // the router's openings closed (review 2026-11-28)
};

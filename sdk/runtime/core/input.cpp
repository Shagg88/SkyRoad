// controllers through SDL: Xbox, PlayStation and Switch pads read into the console controller's report
#include "core/input.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>

#include <SDL3/SDL.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "app/app.h"
#include "core/keys.h"
#include "core/log.h"

namespace input {

namespace {

// [input] stick_deadzone: a stick inside the circle reads centred, the rest is stretched to the full range again so
// a small push still moves; out of range or 0 leaves the stick as it is
void Deadzone(int& x, int& y, uint32_t pct) {
    if (!pct || pct >= 100) return;
    float dz = pct / 100.0f;
    float fx = x / 32767.0f, fy = y / 32767.0f;
    float mag = std::sqrt(fx * fx + fy * fy);
    if (mag <= dz) {
        x = y = 0;
        return;
    }
    float k = (mag - dz) / (1 - dz) / mag;  // corners past the circle stay at the corners
    x = std::clamp(int(std::lround(fx * k * 32767)), -32768, 32767);
    y = std::clamp(int(std::lround(fy * k * 32767)), -32768, 32767);
}

// [input] trigger_threshold: below it released, above it stretched to the full 0 to 255 again
uint8_t Trigger(int raw, uint32_t pct) {
    int v = std::max(raw, 0) >> 7;
    if (!pct) return uint8_t(v);
    int t = int(std::min(pct, 90u) * 255 / 100);
    return v <= t ? 0 : uint8_t(std::min(255, (v - t) * 255 / (255 - t)));
}

// a controller takes the lowest free port when it is plugged in and keeps it until it is unplugged
std::mutex g_lock;
bool g_sdl = false;
bool g_wine = false;   // Init: running under Wine / Proton
bool g_steam_launched = false;   // Init: Steam started the game with Steam Input (Wine/Proton)
// what each port's controller was last told (review 2026-11-26): the DualSense trigger effect, the Xbox trigger motor;
// after Release nothing more is sent (the game's threads still read the pads until the process ends)
bool g_ds_on[4] = {};
bool g_buzzing[4] = {};
// tilt steering ([input] tilt_steering, Shagg 2026-11-29): each pad's accelerometer on, the gravity it reads (smoothed)
// and the way it was held when steering began (the centre), in the pad's own axes
bool g_tilt_on[4] = {}, g_tilt_have[4] = {};
float g_grav[4][3] = {}, g_centre[4][3] = {};
uint64_t g_renewed[4] = {};
// (issue #4) the game's own rumble, as last set, for the trigger motors: its strength and when
std::atomic<uint32_t> g_game_rumble[4] = {};
std::atomic<uint64_t> g_game_rumble_at[4] = {};
bool g_left_buzzing[4] = {};
bool g_released = false;
SDL_Gamepad* g_pads[4] = {};
// [flight_stick] (patch 0034): joysticks SDL doesn't know as gamepads (flight sticks, throttles, pedals). Each keeps
// its place (slot) while unplugged, so the axis and button numbers of the others don't shift, and takes it again when
// it comes back; at start they are placed in a fixed order (vendor, product, name), not the order Windows lists them.
struct Stick {
    SDL_Joystick* js = nullptr;   // null while unplugged
    SDL_GUID guid{};
    bool known = false;           // the slot is taken (by a device present or one that was)
    int axes = 0, buttons = 0;
    uint64_t opened = 0;          // SDL_GetTicks when opened: its resting state is read once SDL has reported it
    bool ready = false, used = false;
    int rest[64] = {};
    bool centred[64] = {};
    bool held[128] = {};          // buttons down when first read: they count only after being let go
};
Stick g_sticks[4];

bool SameGuid(const SDL_GUID& a, const SDL_GUID& b) { return std::memcmp(a.data, b.data, sizeof(a.data)) == 0; }

void AddStick(SDL_JoystickID id) {
    if (SDL_IsGamepad(id)) return;
    // pads SDL has no mapping for, and pads' parts listed on their own (motion sensors; a Steam Deck or Steam
    // Controller's other listings), are not flight sticks (review)
    const char* name0 = SDL_GetJoystickNameForID(id);
    if (SDL_GetJoystickTypeForID(id) == SDL_JOYSTICK_TYPE_GAMEPAD || SDL_GetJoystickVendorForID(id) == 0x28DE ||
        (name0 && std::strstr(name0, "Motion Sensors")))
        return;
    for (const Stick& k : g_sticks)
        if (k.js && SDL_GetJoystickID(k.js) == id) return;
    SDL_GUID guid = SDL_GetJoystickGUIDForID(id);
    Stick* slot = nullptr;
    for (Stick& k : g_sticks)
        if (k.known && !k.js && SameGuid(k.guid, guid)) { slot = &k; break; }   // back in its own place
    if (!slot)
        for (Stick& k : g_sticks)
            if (!k.known) { slot = &k; break; }
    if (!slot) {
        LOGR("input: %s left out: four flight sticks already", name0 ? name0 : "a joystick");
        return;
    }
    SDL_Joystick* js = SDL_OpenJoystick(id);
    if (!js) return;
    int axes = SDL_GetNumJoystickAxes(js), buttons = SDL_GetNumJoystickButtons(js), hats = SDL_GetNumJoystickHats(js);
    if (axes < 1 && buttons < 1) {
        SDL_CloseJoystick(js);
        return;
    }
    if (slot->known && (slot->axes != axes || slot->buttons != buttons)) *slot = Stick{};
    slot->js = js;
    slot->guid = guid;
    slot->known = true;
    slot->axes = std::min(axes, 64);
    slot->buttons = std::min(buttons, 128);
    slot->opened = SDL_GetTicks();
    slot->ready = slot->used = false;
    int first = 1;
    for (Stick* o = g_sticks; o != slot; o++) first += o->axes;
    LOGR("input: flight stick %d plugged in: %s (vendor %04X product %04X, type %d): axes %d to %d, %d buttons, %d hats",
         int(slot - g_sticks) + 1, name0 ? name0 : "?", SDL_GetJoystickVendor(js), SDL_GetJoystickProduct(js),
         int(SDL_GetJoystickType(js)), first, first + slot->axes - 1, buttons, hats);
}

void RemoveStick(SDL_JoystickID id) {
    for (int i = 0; i < 4; i++)
        if (g_sticks[i].js && SDL_GetJoystickID(g_sticks[i].js) == id) {
            SDL_CloseJoystick(g_sticks[i].js);
            g_sticks[i].js = nullptr;   // the place is kept for it
            LOGR("input: flight stick %d unplugged", i + 1);
        }
}

// at start: in a fixed order (vendor, product, name), so the numbers don't change with Windows' listing order
void AddSticks(SDL_JoystickID* ids, int n) {
    std::vector<SDL_JoystickID> v(ids, ids + n);
    std::sort(v.begin(), v.end(), [](SDL_JoystickID a, SDL_JoystickID b) {
        uint32_t ka = (uint32_t(SDL_GetJoystickVendorForID(a)) << 16) | SDL_GetJoystickProductForID(a);
        uint32_t kb = (uint32_t(SDL_GetJoystickVendorForID(b)) << 16) | SDL_GetJoystickProductForID(b);
        if (ka != kb) return ka < kb;
        const char* na = SDL_GetJoystickNameForID(a);
        const char* nb = SDL_GetJoystickNameForID(b);
        return std::strcmp(na ? na : "", nb ? nb : "") < 0;
    });
    for (SDL_JoystickID id : v) AddStick(id);
}

// a pad that can stand in for Steam's virtual one (above)
bool IsSubstitute(SDL_Gamepad* p) {
    const char* path = SDL_GetGamepadPath(p);
    uint16_t v = SDL_GetGamepadVendor(p), pr = SDL_GetGamepadProduct(p);
    bool xin = path && std::strncmp(path, "XInput", 6) == 0;
    // XBE_KEEP_STEAM_PAD=1: Steam Input off for the game with another pad plugged in (Steam Deck): under Wine an
    // ordinary XInput pad can't be told from Steam's virtual one, so the Deck's own controls are kept with this
    static const bool keep = SDL_getenv("XBE_KEEP_STEAM_PAD") != nullptr;
    return (v == 0x28DE && pr == 0x11FF) || (!keep && g_steam_launched && xin && v != 0x28DE);
}
bool AnySubstitute() {
    for (SDL_Gamepad* p : g_pads)
        if (p && IsSubstitute(p)) return true;
    return false;
}

void SetTriggers(SDL_Gamepad* pad, bool on);

void AddPad(SDL_JoystickID id) {
    for (SDL_Gamepad* pad : g_pads)
        if (pad && SDL_GetGamepadID(pad) == id) return;
    // under Wine DirectInput is on (Init) and Wine's DirectInput also lists Xbox pads: the same pad seen twice (as
    // XInput and as DirectInput) would play two players at once. The XInput one is kept (review, 5 Nov).
    // Steam (Steam Deck, SteamOS, Linux): when Steam starts the game with Steam Input, it gives it a virtual Xbox pad
    // and expects the real controls (the Deck's own, a Steam Controller: vendor 28DE) left alone; SDL under Wine can't
    // tell the virtual pad apart, so one Deck could be two players. A real Steam controller is left out only while a
    // pad that stands in for it is open (Steam's virtual one: 28DE:11FF, or under Steam an XInput pad of another
    // vendor), and comes back when that one goes (review: never on Steam's settings alone - no controller at all).
    SDL_Gamepad** reuse = nullptr;   // the port of a DirectInput duplicate the XInput listing replaces
    if (g_wine) {
        uint16_t v0 = SDL_GetGamepadVendorForID(id), p0 = SDL_GetGamepadProductForID(id);
        if (v0 == 0x28DE && p0 != 0x11FF && AnySubstitute()) {
            const char* n0 = SDL_GetGamepadNameForID(id);
            LOGR("input: %s left out: Steam Input gives it as its virtual pad (Wine/Proton; if Steam Input is off for the "
                 "game, set XBE_KEEP_STEAM_PAD=1 to keep it)", n0 ? n0 : "a Steam controller");
            return;
        }
        const char* p = SDL_GetGamepadPathForID(id);
        bool xin = p && std::strncmp(p, "XInput", 6) == 0;
        uint16_t v = SDL_GetGamepadVendorForID(id), pr = SDL_GetGamepadProductForID(id);
        // pads are paired by count, not by model alone: two identical controllers are two XInput pads and two
        // DirectInput ones, and only the duplicates go (review: one XInput listing closed every pad of its model)
        int nx = 0, nd = 0;
        SDL_Gamepad** first_d = nullptr;
        for (SDL_Gamepad*& pad : g_pads) {
            if (!pad || SDL_GetGamepadVendor(pad) != v || SDL_GetGamepadProduct(pad) != pr) continue;
            const char* op = SDL_GetGamepadPath(pad);
            bool oxin = op && std::strncmp(op, "XInput", 6) == 0;
            if (oxin) nx++;
            else if (nd++ == 0) first_d = &pad;
        }
        if (!xin && nd < nx) { LOGR("input: %s left out: the same pad as an XInput controller already in (Wine)", p ? p : "a pad"); return; }
        if (xin && nd > 0 && first_d) {   // (any DirectInput twin still in: two identical pads can list D, D, X, X)   // its DirectInput listing came first: the XInput one takes that player's port
            LOGR("input: controller %d is the same pad as the XInput one now listed: replaced (Wine)", int(first_d - g_pads) + 1);
            SDL_CloseGamepad(*first_d);
            *first_d = nullptr;
            reuse = first_d;
        }
    }
    SDL_Gamepad** slot = reuse ? reuse : std::find(std::begin(g_pads), std::end(g_pads), nullptr);
    if (slot == std::end(g_pads)) return;
    *slot = SDL_OpenGamepad(id);
    if (g_wine && *slot && IsSubstitute(*slot))   // the stand-in arrives: a real Steam controller read before gives way
        for (SDL_Gamepad*& pad : g_pads)
            if (pad && pad != *slot && SDL_GetGamepadVendor(pad) == 0x28DE && SDL_GetGamepadProduct(pad) != 0x11FF) {
                LOGR("input: controller %d (%s) gives way to Steam's virtual pad", int(&pad - g_pads) + 1, SDL_GetGamepadName(pad));
                SDL_CloseGamepad(pad);
                pad = nullptr;
            }
    const char* name = *slot ? SDL_GetGamepadName(*slot) : SDL_GetError();
    // in the release log: which driver took the pad decides how its triggers read
    const char* path = *slot ? SDL_GetGamepadPath(*slot) : nullptr;
    SDL_Joystick* js = *slot ? SDL_GetGamepadJoystick(*slot) : nullptr;
    if (*slot) { g_ds_on[slot - g_pads] = false; g_buzzing[slot - g_pads] = false; g_tilt_on[slot - g_pads] = g_tilt_have[slot - g_pads] = false; }   // (set by the pad read, below)
    if (*slot && app::Get().adaptive_triggers && SDL_GetGamepadType(*slot) == SDL_GAMEPAD_TYPE_PS5)
        LOGR("input: controller %d: DualSense adaptive triggers on", int(slot - g_pads) + 1);
    if (*slot && app::Get().impulse_triggers && SDL_GetGamepadType(*slot) != SDL_GAMEPAD_TYPE_PS5)
        LOGR("input: controller %d: Xbox impulse triggers %s", int(slot - g_pads) + 1,
             SDL_GetBooleanProperty(SDL_GetGamepadProperties(*slot), SDL_PROP_GAMEPAD_CAP_TRIGGER_RUMBLE_BOOLEAN, false)
                 ? "on" : "asked for, but this connection has no trigger motors");
    LOGR("input: controller %d %s: %s (vendor %04X product %04X, %s, %s)", int(slot - g_pads) + 1,
         *slot ? "plugged in" : "failed to open", name ? name : "", *slot ? SDL_GetGamepadVendor(*slot) : 0,
         *slot ? SDL_GetGamepadProduct(*slot) : 0, path ? path : "no path",
         js && SDL_IsJoystickVirtual(id) ? "virtual" : *slot && SDL_GamepadHasAxis(*slot, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) ? "has triggers" : "no trigger axes");
}

// DualSense adaptive triggers (Shagg 2026-11-26, [input] adaptive_triggers): SDL's DualSense output report, as
// SDL's own test program lays it out (47 bytes: enable bits, rumble, audio, then the right and left triggers' 11 bytes
// each). Mode 0x01 is a steady push back from a start point; 0x06 a vibration as the trigger is pulled; 0x05 off.
void SetTriggers(SDL_Gamepad* pad, bool on) {
    if (!pad || SDL_GetGamepadType(pad) != SDL_GAMEPAD_TYPE_PS5) return;
    uint8_t r[47] = {};
    r[0] = 0x04 | 0x08;   // the right and left trigger effects are given
    uint8_t* right = r + 10;
    uint8_t* left = r + 21;
    if (on) {
        const uint8_t kick[11] = {0x06, 15, 63, 128};   // R2, the guns: a vibration as it is pulled
        const uint8_t steady[11] = {0x01, 0x00, 110};   // L2: a steady push back
        std::memcpy(right, kick, 11);
        std::memcpy(left, steady, 11);
    } else {
        right[0] = 0x05;
        left[0] = 0x05;
    }
    if (!SDL_SendGamepadEffect(pad, r, sizeof r)) LOGR("input: the DualSense's triggers could not be set: %s", SDL_GetError());
}

void RemovePad(SDL_JoystickID id) {
    bool was_substitute = false;
    for (int i = 0; i < 4; i++) {
        if (!g_pads[i] || SDL_GetGamepadID(g_pads[i]) != id) continue;
        if (g_wine && IsSubstitute(g_pads[i])) was_substitute = true;
        SDL_CloseGamepad(g_pads[i]);
        g_pads[i] = nullptr;
        g_ds_on[i] = false;
        g_buzzing[i] = false;
        g_tilt_on[i] = g_tilt_have[i] = false;
        LOGI("input: controller %d unplugged", i + 1);
    }
    // Steam's virtual pad gone (Steam Input turned off mid-game): the real Steam controller back
    if (was_substitute && !AnySubstitute()) {
        int n = 0;
        if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
            for (int i = 0; i < n; i++)
                if (ids[i] != id && SDL_GetGamepadVendorForID(ids[i]) == 0x28DE) AddPad(ids[i]);
            SDL_free(ids);
        }
    }
}

// once a millisecond at most, however many ports and threads read
void UpdatePads() {
    static uint64_t last = 0;
    uint64_t now = SDL_GetTicks();
    if (!g_sdl || now == last) return;
    last = now;
    SDL_PumpEvents();
    SDL_Event e;
    while (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST) == 1) {
        if (e.type == SDL_EVENT_GAMEPAD_ADDED) AddPad(e.gdevice.which);
        else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) RemovePad(e.gdevice.which);
        else if (e.type == SDL_EVENT_JOYSTICK_ADDED) AddStick(e.jdevice.which);    // a gamepad is left to AddPad
        else if (e.type == SDL_EVENT_JOYSTICK_REMOVED) RemoveStick(e.jdevice.which);
    }
}

}  // namespace

void Init() {
    // XInput takes the Xbox pads (with it on, SDL's WGI leaves them to it, so none is listed twice): WGI alone missed
    // an Xbox 360 wireless controller (#18). WGI takes the other pads, reading the triggers apart, and HIDAPI
    // PlayStation and Switch pads. Reads come from the guest's threads, so SDL's own thread takes the device notices.
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    bool wine = false;
#ifdef _WIN32
    if (HMODULE nt = GetModuleHandleA("ntdll.dll")) wine = GetProcAddress(nt, "wine_get_version") != nullptr;
#endif
    g_wine = wine;
    // started by Steam with Steam Input (it sets these for the game it starts; children such as a port started by
    // the launcher inherit them)
    g_steam_launched = SDL_getenv("SteamVirtualGamepadInfo") || SDL_getenv("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD");
    // Under Wine / Proton (Steam Deck, Linux): SDL's own defaults, as the launcher has them, which sees the pads there
    // (GitHub #65: the launcher had the Steam Controller, the games no controller at all). With Steam Input on, Steam
    // gives the game a virtual Xbox pad that Wine shows through XInput only; with WGI on, SDL leaves XInput pads to
    // WGI, and Wine's WGI doesn't list Steam's virtual pad, so it was lost. WGI is off there (SDL's default),
    // DirectInput on (a pad Steam doesn't turn into an Xbox one), RAWINPUT off. SDL's HIDAPI Deck and Steam Controller
    // drivers (on by default) read them without Steam Input; AddPad keeps one pad per controller when Steam gives its
    // virtual one.
    SDL_SetHint(SDL_HINT_JOYSTICK_WGI, wine ? "0" : "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
    // (issue #4) impulse triggers on: Xbox pads through WGI, the only way Windows gives a game the trigger motors
    // (XInput has none). An Xbox 360 wireless pad WGI misses (#18) has no trigger motors anyway; turn the setting off
    // for it. Takes effect at the next start.
    const bool impulse = !wine && app::Get().impulse_triggers;
    SDL_SetHint(SDL_HINT_XINPUT_ENABLED, impulse ? "0" : "1");
    LOGR("input: Xbox controllers through %s", impulse ? "Windows.Gaming.Input (impulse triggers on)" : "XInput");
    // Windows: DirectInput off (XInput and WGI have every pad)
    SDL_SetHint(SDL_HINT_JOYSTICK_DIRECTINPUT, wine ? "1" : "0");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        LOGE("input: SDL failed to start, no controllers: %s", SDL_GetError());
        return;
    }
    int v = SDL_GetVersion();
    LOGR("input: SDL %d.%d.%d%s", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v),
         !wine ? "" : g_steam_launched ? " (Wine/Proton, started by Steam; WGI off, DirectInput on)" : " (Wine/Proton; WGI off, DirectInput on)");
    std::lock_guard lock(g_lock);
    g_sdl = true;
    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; i++) AddPad(ids[i]);
        SDL_free(ids);
    }
    if (SDL_JoystickID* ids = SDL_GetJoysticks(&count)) {
        AddSticks(ids, count);
        SDL_free(ids);
    }
    // the sticks', pads' and joysticks' state is read directly; their motion events would only fill the queue
    // between reads and could push out the device notices (review)
    for (Uint32 e : {SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_JOYSTICK_BALL_MOTION, SDL_EVENT_JOYSTICK_HAT_MOTION,
                     SDL_EVENT_JOYSTICK_BUTTON_DOWN, SDL_EVENT_JOYSTICK_BUTTON_UP, SDL_EVENT_GAMEPAD_AXIS_MOTION,
                     SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_EVENT_GAMEPAD_BUTTON_UP, SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN,
                     SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION, SDL_EVENT_GAMEPAD_TOUCHPAD_UP, SDL_EVENT_GAMEPAD_SENSOR_UPDATE})
        SDL_SetEventEnabled(e, false);
}

namespace {
// the controller on that port; remap: the Xbox buttons as [controls] sets them, else as on the Xbox
// Other things Windows lists as joysticks (some keyboards, headsets, lighting controllers, a wheel's pedals at rest)
// could hold an axis off centre or a button down for good: a device counts only once it has been used (an axis moved
// well away from where it rested, or a button let go and pressed), and a steering axis only once it has been seen
// near its centre. Its resting state is read once SDL has had a report from it (review: a device opened that moment
// read all zero).
void Settle(Stick& k) {
    if (k.ready || !k.js) return;
    bool all = true;
    for (int a = 0; a < k.axes; a++) {
        Sint16 v = 0;
        if (SDL_GetJoystickAxisInitialState(k.js, a, &v)) k.rest[a] = v;
        else all = false;
    }
    uint64_t age = SDL_GetTicks() - k.opened;
    if ((all && age >= 300) || age >= 1500) {
        k.ready = true;
        for (int a = 0; a < k.axes; a++)
            { Sint16 dummy = 0; if (!SDL_GetJoystickAxisInitialState(k.js, a, &dummy)) k.rest[a] = SDL_GetJoystickAxis(k.js, a); }
        for (int b = 0; b < k.buttons; b++) k.held[b] = SDL_GetJoystickButton(k.js, b);
    }
}

// axis n (from 1, across the sticks' places), -32768 to 32767; 0 when there is none, the device isn't in use (or is
// unplugged), or (centre) a steering axis not yet seen near its centre
int StickAxis(uint32_t n, bool centre = true) {
    if (!n) return 0;
    for (Stick& k : g_sticks) {
        if (!k.known) continue;
        if (n <= uint32_t(k.axes)) {
            if (!k.js || !k.used) return 0;
            int a = int(n - 1);
            int v = SDL_GetJoystickAxis(k.js, a);
            if (std::abs(v) < 6000) k.centred[a] = true;
            return centre && !k.centred[a] ? 0 : v;
        }
        n -= uint32_t(k.axes);
    }
    return 0;
}

int Flip(int v) { return v == -32768 ? 32767 : -v; }

int AxisDeadzone(int v, uint32_t pct) {
    if (!pct || pct >= 100) return v;
    int dz = int(pct * 32767 / 100);
    if (std::abs(v) <= dz) return 0;
    int out = (std::abs(v) - dz) * 32767 / (32767 - dz);
    return v < 0 ? -std::min(out, 32768) : std::min(out, 32767);
}

// one of [flight_stick] buttons' names: an analog button (0 A ... 7 RT), or 8 + a digital bit (Up ... RS); -1 none,
// -2 not a name
int Control(const std::string& w) {
    static const char* kNames[] = {"a", "b", "x", "y", "black", "white", "lt", "rt",
                                   "up", "down", "left", "right", "start", "back", "ls", "rs"};
    std::string l;
    for (char c : w)
        if (c != ' ' && c != '\t') l += char(std::tolower(static_cast<unsigned char>(c)));
    if (l.empty() || l == "none") return -1;
    if (l == "rb") l = "black";
    if (l == "lb") l = "white";
    for (int i = 0; i < 16; i++)
        if (l == kNames[i]) return i;
    return -2;
}

std::string Trim(const std::string& t) {
    size_t a = t.find_first_not_of(" \t"), b = t.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : t.substr(a, b - a + 1);
}

// a flight stick on this port (with the lock): its steering over the left stick and its roll over the right stick
// where it moves further, its throttle's ends as boost (Y) and brake (B), its buttons and first hat on top
void MergeSticks(int port, Pad& p) {
    const app::Settings& set = app::Get();
    if (!set.flight_stick || port != int(std::clamp(set.stick_player, 1u, 4u)) - 1) return;
    // which devices are in use; the first real move of each axis in the release log (how a player finds an axis's
    // number)
    static bool moved[256] = {};
    bool any_used = false;
    uint32_t n = 1;
    for (int i = 0; i < 4; i++) {
        Stick& k = g_sticks[i];
        if (!k.known) continue;
        if (!k.js) {
            n += uint32_t(k.axes);
            continue;
        }
        Settle(k);
        if (!k.ready) {
            n += uint32_t(k.axes);
            continue;
        }
        for (int a = 0; a < k.axes; a++, n++)
            if (std::abs(SDL_GetJoystickAxis(k.js, a) - k.rest[a]) > 12000) {
                if (!k.used) LOGR("input: flight stick %d in use", i + 1);
                k.used = true;
                if (n < 256 && !moved[n]) {
                    moved[n] = true;
                    LOGR("input: flight stick axis %u moved (Flight stick settings: steer, roll, throttle)", n);
                }
            }
        for (int b = 0; b < k.buttons; b++) {
            bool down = SDL_GetJoystickButton(k.js, b);
            if (!down) k.held[b] = false;
            else if (!k.held[b] && !k.used) {
                k.used = true;
                LOGR("input: flight stick %d in use", i + 1);
            }
        }
        any_used = any_used || k.used;
    }
    if (!any_used) return;   // a device never used doesn't make the port look plugged in (review)
    p.connected = true;
    const uint32_t dz = set.stick_axis_deadzone;
    int x = AxisDeadzone(StickAxis(set.stick_x), dz), y = AxisDeadzone(StickAxis(set.stick_y), dz);
    if (set.stick_invert_y) y = Flip(y);
    int ly = -1 - y;  // SDL's axes have y down, the Xbox's up
    if (std::abs(x) > std::abs(p.lx)) p.lx = int16_t(std::clamp(x, -32768, 32767));
    if (std::abs(ly) > std::abs(p.ly)) p.ly = int16_t(std::clamp(ly, -32768, 32767));
    if (set.stick_roll) {
        int r = AxisDeadzone(StickAxis(set.stick_roll), dz);
        if (set.stick_invert_roll) r = Flip(r);
        if (std::abs(r) > std::abs(p.rx)) p.rx = int16_t(r);
    }
    if (set.stick_throttle) {
        // most throttles read -32768 pushed fully forward. Its ends press only once the lever has been in its middle
        // since the last press there (review: a lever left at idle held the brake, and B in menus, for good)
        static bool armed = false;
        int t = Flip(StickAxis(set.stick_throttle, false));
        if (set.stick_invert_throttle) t = Flip(t);
        if (std::abs(t) < 16000) armed = true;
        static int pressing = 0;   // 1 boost, -1 brake: held while the lever stays at that end
        if (armed && t > 22000) pressing = 1, armed = false;
        if (armed && t < -22000) pressing = -1, armed = false;
        if ((pressing == 1 && t <= 22000) || (pressing == -1 && t >= -22000)) pressing = 0;
        if (pressing == 1) p.analog[3] = 0xFF;   // Y: boost
        if (pressing == -1) p.analog[1] = 0xFF;  // B: brake
    }
    // the buttons, from 1, across the sticks' places; empty: the default list
    static std::string list_was = "\x01";
    static int map[256];
    const std::string list = Trim(set.stick_buttons);
    if (list != list_was) {
        list_was = list;
        static const int kDefault[] = {7, 6, 0, 2, 3, 1, 4, 5, 13, 12, 15, 14};  // RT LT A X Y B Black White Back Start RS LS
        std::fill(std::begin(map), std::end(map), -1);
        if (list.empty()) std::copy(std::begin(kDefault), std::end(kDefault), map);
        else {
            size_t at = 0;
            for (int i = 0; i < 256; i++) {
                size_t comma = list.find(',', at);
                std::string w = list.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
                int c = Control(w);
                if (c == -2) LOGR("input: flight stick button %d: \"%s\" isn't a control name; it does nothing", i + 1, Trim(w).c_str());
                map[i] = std::max(c, -1);
                if (comma == std::string::npos) break;
                at = comma + 1;
            }
        }
    }
    int b = 0;
    bool hat_done = false;
    for (Stick& k : g_sticks) {
        if (!k.known) continue;
        if (!k.js || !k.used) {
            b += k.buttons;
            continue;
        }
        for (int i = 0; i < k.buttons && b < 256; i++, b++) {
            if (!SDL_GetJoystickButton(k.js, i) || map[b] < 0 || k.held[i]) continue;
            if (map[b] < 8) p.analog[map[b]] = 0xFF;
            else p.buttons |= uint16_t(1u << (map[b] - 8));
        }
        if (!hat_done && SDL_GetNumJoystickHats(k.js) > 0) {
            hat_done = true;
            Uint8 h = SDL_GetJoystickHat(k.js, 0);
            if (h & SDL_HAT_UP) p.buttons |= 1u << 0;
            if (h & SDL_HAT_DOWN) p.buttons |= 1u << 1;
            if (h & SDL_HAT_LEFT) p.buttons |= 1u << 2;
            if (h & SDL_HAT_RIGHT) p.buttons |= 1u << 3;
        }
    }
}

Pad Read(int port, bool remap) {
    Pad p;
    {
        std::lock_guard lock(g_lock);
        UpdatePads();
        if (SDL_Gamepad* pad = port >= 0 && port < 4 ? g_pads[port] : nullptr) {
            p.connected = true;
            constexpr SDL_GamepadButton kButtons[] = {
                SDL_GAMEPAD_BUTTON_DPAD_UP,   SDL_GAMEPAD_BUTTON_DPAD_DOWN,  SDL_GAMEPAD_BUTTON_DPAD_LEFT,
                SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_START,     SDL_GAMEPAD_BUTTON_BACK,
                SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK};
            for (int i = 0; i < 8; i++) p.buttons |= uint16_t(SDL_GetGamepadButton(pad, kButtons[i]) << i);
            const app::Settings& st = app::Get();
            auto axis = [&](SDL_GamepadAxis a) { return int(SDL_GetGamepadAxis(pad, a)); };
            // the controller's buttons as input::kSources, then each Xbox button from the one [controls] sets it to
            constexpr SDL_GamepadButton kFace[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST,
                                                   SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
                                                   SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER};
            uint8_t src[kSourceCount] = {};
            for (int i = 0; i < 6; i++) src[i] = SDL_GetGamepadButton(pad, kFace[i]) ? 0xFF : 0;
            src[6] = Trigger(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER), st.trigger_threshold);
            src[7] = Trigger(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER), st.trigger_threshold);
            src[8] = (p.buttons >> 6) & 1 ? 0xFF : 0;
            src[9] = (p.buttons >> 7) & 1 ? 0xFF : 0;
            bool moved[2] = {};
            for (int i = 0; i < 8; i++) {
                static constexpr uint32_t kXbox[8] = {0, 1, 2, 3, 5, 4, 6, 7};
                uint32_t from = remap ? std::min(st.buttons[i], kSourceCount - 1) : kXbox[i];
                p.analog[i] = src[from];
                if (from == 8 || from == 9) moved[from - 8] = true;
            }
            // a stick click set to an Xbox button no longer clicks the stick too
            if (moved[0]) p.buttons &= uint16_t(~(1u << 6));
            if (moved[1]) p.buttons &= uint16_t(~(1u << 7));
            // the first press of each trigger, and of each shoulder button, in the release log
            static bool seen[4][4] = {};
            const int lt = axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER), rt = axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
            const bool lb = src[4], rb = src[5];
            const bool now[4] = {lt > 4000, rt > 4000, lb, rb};
            static const char* kWhat[4] = {"left trigger", "right trigger", "left shoulder (White)", "right shoulder (Black)"};
            for (int k = 0; k < 4; k++)
                if (now[k] && !seen[port][k]) {
                    seen[port][k] = true;
                    LOGR("input: controller %d first %s press (triggers read %d and %d of 32767)", port + 1, kWhat[k], lt, rt);
                }
            // Xbox impulse triggers (Shagg 2026-11-26, [input] impulse_triggers): the right trigger's own motor buzzes
            // while it is pulled, as the DualSense's R2 does; scaled by [input] vibration. Each call runs 250 ms and is
            // renewed every 150 ms while held, so a dropped call never leaves it buzzing
            // (turned off in the in-game menu mid-buzz: stopped at once - review)
            if (SDL_GetGamepadType(pad) != SDL_GAMEPAD_TYPE_PS5) {
                const uint32_t pct = std::min(st.vibration, 100u);
                const uint64_t t = SDL_GetTicks();
                // (issue #4) each trigger as it is pulled: the right (guns) buzzes while held; the left (rockets) kicks
                // with the game's own rumble while it is held (a rocket's launch; a hit taken meanwhile too)
                const bool on = st.impulse_triggers && !g_released && pct;
                const bool rocket = lt > 4000 && t - g_game_rumble_at[port].load() < 200;
                const uint16_t r = on && rt > 4000 ? uint16_t(0x6000u * pct / 100) : 0;
                const uint16_t l = on && rocket ? uint16_t(std::min<uint32_t>(g_game_rumble[port].load(), 0xFFFF) * pct / 100) : 0;
                if (r || l) {
                    if (!g_buzzing[port] || t - g_renewed[port] >= 150 || (l != 0) != g_left_buzzing[port]) {
                        SDL_RumbleGamepadTriggers(pad, l, r, 250);
                        g_buzzing[port] = true;
                        g_left_buzzing[port] = l != 0;
                        g_renewed[port] = t;
                    }
                } else if (g_buzzing[port]) {
                    SDL_RumbleGamepadTriggers(pad, 0, 0, 0);
                    g_buzzing[port] = false;
                    g_left_buzzing[port] = false;
                }
            } else {
                // the DualSense's trigger effect follows the setting, also when it is changed in the in-game menu
                const bool want = st.adaptive_triggers && !g_released;
                if (want != g_ds_on[port]) {
                    SetTriggers(pad, want);
                    g_ds_on[port] = want;
                }
            }
            // SDL's sticks have y down
            // not plain negation: -32768 has no positive
            int lx = axis(SDL_GAMEPAD_AXIS_LEFTX), ly = axis(SDL_GAMEPAD_AXIS_LEFTY);
            int rx = axis(SDL_GAMEPAD_AXIS_RIGHTX), ry = axis(SDL_GAMEPAD_AXIS_RIGHTY);
            Deadzone(lx, ly, st.stick_deadzone);
            Deadzone(rx, ry, st.stick_deadzone);
            // tilt steering ([input] tilt_steering): a pad with an accelerometer (DualSense, DualShock 4, Switch Pro,
            // Joy-Con) tilted from where it was held when steering began moves the left stick as far, [input] tilt_range
            // degrees being a full push; left and right by its roll, forward and back by its pitch. Back + left stick
            // click takes the way it is held now as the centre.
            const bool tilt = st.tilt_steering && !g_released && SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL);
            if (tilt != g_tilt_on[port]) {
                SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, tilt);
                g_tilt_on[port] = tilt;
                g_tilt_have[port] = false;
                if (tilt) LOGR("input: controller %d steers by its tilt", port + 1);
            }
            float acc[3];
            // (review) a reading only once the sensor reports gravity: just switched on it can read zeros, which would
            // become the centre; and nothing while the in-game menu is open
            if (tilt && SDL_GetGamepadSensorData(pad, SDL_SENSOR_ACCEL, acc, 3) &&
                acc[0] * acc[0] + acc[1] * acc[1] + acc[2] * acc[2] > 0.25f * SDL_STANDARD_GRAVITY * SDL_STANDARD_GRAVITY &&
                !app::OverlayOpen()) {
                float* g = g_grav[port];
                for (int k = 0; k < 3; k++) g[k] = g_tilt_have[port] ? g[k] + 0.3f * (acc[k] - g[k]) : acc[k];
                const bool recentre = (p.buttons & (1u << 5)) && (p.buttons & (1u << 6));   // Back + left stick click
                if (!g_tilt_have[port] || recentre) std::memcpy(g_centre[port], g, sizeof(g_grav[port]));
                g_tilt_have[port] = true;
                // SDL's axes: x to the pad's right, y up out of it at rest, z towards the player; it reads gravity's
                // push, up. Roll and pitch as each axis's lean out of the level (review: the same for any way the pad
                // is held), minus the centre's, in degrees
                const float* c = g_centre[port];
                auto lean = [](float a, float b, float d) { return std::atan2(a, std::hypot(b, d)); };
                float roll = (lean(g[0], g[1], g[2]) - lean(c[0], c[1], c[2])) * 57.29578f;
                float pitch = (lean(g[2], g[0], g[1]) - lean(c[2], c[0], c[1])) * 57.29578f;
                auto wrap = [](float a) { return a > 180 ? a - 360 : a < -180 ? a + 360 : a; };
                roll = wrap(roll);
                pitch = wrap(pitch);
                const float range = float(std::clamp(st.tilt_range, 10u, 60u));
                auto push = [&](float a) {   // 1.5 degrees of rest, then on to a full push at the range
                    float m = std::max(0.0f, std::fabs(a) - 1.5f) / (range - 1.5f);
                    return std::copysign(std::min(m, 1.0f) * 32767.0f, a);
                };
                // right side down reads as a negative roll: the stick to the right; the top tipped away a positive
                // pitch: the stick pushed forward (SDL's y is down, so forward is negative)
                lx = std::clamp(lx + int(push(-roll)), -32768, 32767);
                ly = std::clamp(ly - int(push(pitch)), -32768, 32767);
            }
            p.lx = int16_t(lx);
            p.ly = int16_t(-1 - ly);
            p.rx = int16_t(rx);
            p.ry = int16_t(-1 - ry);
            // the first real push of each stick, and the first right stick click, in the release log (a stick the game
            // seems to ignore: did it get here?)
            static bool stick_seen[4][3] = {};
            const bool stick_now[3] = {std::abs(lx) > 12000 || std::abs(ly) > 12000, std::abs(rx) > 12000 || std::abs(ry) > 12000,
                                       ((p.buttons >> 7) & 1) != 0};
            static const char* kStick[3] = {"left stick push", "right stick push", "right stick click"};
            for (int k = 0; k < 3; k++)
                if (stick_now[k] && !stick_seen[port][k]) {
                    stick_seen[port][k] = true;
                    LOGR("input: controller %d first %s (right stick %d, %d)", port + 1, kStick[k], rx, ry);
                }
        }
        if (port >= 0 && port < 4) MergeSticks(port, p);
    }
    return p;
}
}  // namespace

Pad Raw(int port) { return Read(port, false); }

bool Connected(int port) { return Read(port, false).connected || keys::Claims(port); }

Pad Poll(int port) {
    Pad p = Read(port, true);
    // [window] background_input off: the controller stays plugged in but presses nothing without the focus
    if (!app::Get().background_input && !app::Focused()) {
        bool connected = p.connected;
        p = Pad{};
        p.connected = connected;
    }
    app::OverlayPad(port, p);  // Back + Start opens the in-game menu; nothing reaches the game while it is open
    if (app::kGame.pad) app::kGame.pad(port, p);
    keys::Merge(port, p);
    return p;
}

// the motors run until set again
void Rumble(int port, uint16_t left, uint16_t right) {
    if (app::kGame.rumble) app::kGame.rumble(port, left, right);
    // [input] vibration scales both motors, 0 keeps them still
    uint32_t pct = std::min(app::Get().vibration, 100u);
    if (port >= 0 && port < 4) {   // (issue #4) for the trigger motors, unscaled (scaled there); 0 stops them at once
        g_game_rumble[port] = std::max(left, right);
        if (left || right) g_game_rumble_at[port] = SDL_GetTicks();
    }
    left = uint16_t(left * pct / 100);
    right = uint16_t(right * pct / 100);
    static bool logged = false;
    if (!logged && (left || right)) {
        logged = true;
        LOGR("input: rumble on controller %d (vibration %u%%)", port + 1, pct);
    }
    std::lock_guard lock(g_lock);
    if (!g_released && port >= 0 && port < 4 && g_pads[port]) SDL_RumbleGamepad(g_pads[port], left, right, 0);
}

std::atomic<int> g_prompt_style{0};
std::atomic<uint32_t> g_prompt_epoch{0};

int PromptStyle() {
    int s = 0;
    switch (app::Get().button_prompts) {
        case 1: s = 0; break;   // the game's own
        case 2: s = 3; break;   // today's Xbox
        case 3: s = 1; break;   // PlayStation
        case 4: s = 2; break;   // Nintendo
        default: s = Style(0);  // auto: player 1's controller (none, Xbox-like: the game's own)
    }
    if (g_prompt_style.exchange(s) != s) {
        g_prompt_epoch++;
        static const char* kNames[] = {"the game's own (Xbox)", "PlayStation", "Nintendo", "Xbox"};
        LOGR("input: button pictures: %s", kNames[s]);
    }
    return s;
}

uint32_t PromptEpoch() { return g_prompt_epoch.load(); }

int Style(int port) {
    std::lock_guard lock(g_lock);
    if (port < 0 || port >= 4 || !g_pads[port]) return 0;
    switch (SDL_GetGamepadType(g_pads[port])) {
        case SDL_GAMEPAD_TYPE_PS3:
        case SDL_GAMEPAD_TYPE_PS4:
        case SDL_GAMEPAD_TYPE_PS5: return 1;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return 2;
        default: return 0;
    }
}

// the DualSense's triggers back to normal as the game ends (they keep an effect until told otherwise); an Xbox pad's
// trigger motors stopped
// (review 2026-11-26: every pad's motors stopped whatever the settings - the game's own rumble runs until told
// otherwise, and the process may end without closing the pads; what was sent decides, not today's setting)
namespace {
// lock held
void StopAll() {
    if (g_released) return;
    g_released = true;
    for (int i = 0; i < 4; i++) {
        SDL_Gamepad* p = g_pads[i];
        if (!p) continue;
        SDL_RumbleGamepad(p, 0, 0, 0);
        if (g_ds_on[i]) { SetTriggers(p, false); g_ds_on[i] = false; }
        if (SDL_GetGamepadType(p) != SDL_GAMEPAD_TYPE_PS5) SDL_RumbleGamepadTriggers(p, 0, 0, 0);
        g_buzzing[i] = false;
    }
}
}  // namespace

void Release() {
    if (!g_sdl) return;
    std::lock_guard lock(g_lock);
    StopAll();
}

// (review 2026-11-27: a crash left the pads rumbling, and DualSense effects on)
void ReleaseAtCrash() {
    if (!g_sdl) return;
    std::unique_lock lock(g_lock, std::try_to_lock);
    if (lock.owns_lock()) StopAll();
}

}  // namespace input

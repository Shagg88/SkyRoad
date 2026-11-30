// Crimson Skies (Japanese disc, version 4): system link with the US disc (version 1), [network] us_compatible.
//
// Found in both default.xbe (2026-11-05, no emulator involved):
//  - Every game class (297 in JP, 294 in US) has a static descriptor; a static constructor registers it with
//    0x133000 (JP; US 0x12FC10), which appends it to the class registry at 0x326C20 (count at +0x4B4, 0x132E50) and
//    returns its place: that place is the class's number on the network.
//  - The two lists are the same, in the same order, except three classes the US disc does not have: ChickenPox,
//    ChickenPoxSpawner and ProxyChickenPox (the Chicken Pox mode). After the first of them every JP number is off by
//    one or more from the US one, so a JP and a US copy cannot agree on what a message is about (jobs 098, 106, 107:
//    the match load hangs, or "NetString 784 not found").
//
//  - Network events work the same way (found 2026-11-05 from job 118's datagrams: the host's first game message
//    names event 0x19 on a US copy and 0x1B on a JP one, both "CreatedNetEvent"): each event descriptor registers with
//    0x19FB40 (US 0x19B7F0), which appends it to the list at 0x329F30 (count 0x32A0C0) and leaves its place in eax;
//    the caller keeps the low byte as the event's number. JP has 36, US 34: BouncedNetEvent (JP place 4) and
//    SetGunHeistTeamEvent (place 14) are JP only.
//
// With us_compatible on, those three are registered last instead: every other class gets the US number, and the
// three get numbers past the US list (294..296) that a US copy never sends. The two JP-only events likewise
// go last (34, 35). A match must then keep to the content
// both discs have (no Chicken Pox / Gun Heist, no update maps).
#include <cstdint>
#include <cstring>

#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

namespace cs {
extern bool g_us_compatible;  // game_info.cpp: [network] us_compatible
}

using kernel::R32;

namespace {
constexpr uint32_t kRegistry = 0x326C20, kCount = kRegistry + 0x4B4;
constexpr uint32_t kUsClasses = 294;  // the US registry's size: the held-back classes are added after it
// the JP-only classes' descriptors, found by their GetName strings
uint32_t g_held[3];
int g_n_held = 0;
bool g_appended = false;

bool JpOnly(uint32_t desc) {
    // the descriptor's vtable; the class name comes from the vtable's GetName (mov eax, offset name; ret)
    uint32_t vt = R32(desc);
    for (int k = 0; k < 6; k++) {
        uint32_t f = R32(vt + 4 * k);
        if (f < 0x11000 || f >= 0x300000) continue;
        const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(f));
        if (p[0] != 0xB8 || p[5] != 0xC3) continue;
        uint32_t s = R32(f + 1);
        if (s < 0x11000 || s >= 0x340000) continue;
        const char* name = static_cast<const char*>(kernel::HostPtr(s));
        return !std::strcmp(name, "ChickenPox") || !std::strcmp(name, "ChickenPoxSpawner") ||
               !std::strcmp(name, "ProxyChickenPox");
    }
    return false;
}

bool NameIs(uint32_t desc, const char* a, const char* b, const char* c) {
    uint32_t vt = R32(desc);
    for (int k = 0; k < 8; k++) {
        uint32_t f = R32(vt + 4 * k);
        if (f < 0x11000 || f >= 0x300000) continue;
        const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(f));
        if (p[0] != 0xB8 || p[5] != 0xC3) continue;
        uint32_t s = R32(f + 1);
        if (s < 0x11000 || s >= 0x340000) continue;
        const char* name = static_cast<const char*>(kernel::HostPtr(s));
        return !std::strcmp(name, a) || (b && !std::strcmp(name, b)) || (c && !std::strcmp(name, c));
    }
    return false;
}

// network events (0x19FB40): list and count, the US list's size, the held-back JP-only events
constexpr uint32_t kEvents = 0x329F30, kEventCount = 0x32A0C0, kUsEvents = 34;
uint32_t g_ev_held[2];
int g_ev_n_held = 0;
bool g_ev_appended = false;

uint32_t AppendEvent(uint32_t desc) {
    uint32_t n = R32(kEventCount);
    kernel::W32(kEvents + 4 * n, desc);
    kernel::W32(kEventCount, n + 1);
    return n;
}

// the registry's own append (0x132E50, thiscall on the registry): returns the new place
uint32_t Append(uint32_t desc) {
    uint32_t n = R32(kCount);
    kernel::W32(kRegistry + 4 + 4 * n, desc);
    kernel::W32(kCount, n + 1);
    return n;
}
}  // namespace

X86_EXTERN_FUNC(__imp__sub_00133000);
X86_FUNC(sub_00133000) {
    if (!cs::g_us_compatible) {
        __imp__sub_00133000(ctx, base);
        return;
    }
    uint32_t desc = R32(ctx.esp + 4);
    uint32_t id;
    if (!g_appended && g_n_held < 3 && JpOnly(desc)) {
        // its number is fixed now (the caller stores it at once): the place it will take after the US list
        id = kUsClasses + uint32_t(g_n_held);
        g_held[g_n_held++] = desc;
    } else {
        id = Append(desc);
    }
    if (!g_appended && R32(kCount) == kUsClasses) {
        g_appended = true;
        for (int i = 0; i < g_n_held; i++) Append(g_held[i]);
        LOGR("crossplay: US-compatible class numbers (%d update-only classes moved after the %u shared ones)", g_n_held,
             kUsClasses);
    }
    ::kernel::Return(ctx, id, 0);  // cdecl: the caller pops its argument
    (void)base;
}

X86_EXTERN_FUNC(__imp__sub_0019FB40);
X86_FUNC(sub_0019FB40) {
    if (!cs::g_us_compatible) {
        __imp__sub_0019FB40(ctx, base);
        return;
    }
    uint32_t desc = R32(ctx.esp + 4);
    uint32_t id;
    if (!g_ev_appended && g_ev_n_held < 2 && NameIs(desc, "BouncedNetEvent", "SetGunHeistTeamEvent", nullptr)) {
        id = kUsEvents + uint32_t(g_ev_n_held);
        g_ev_held[g_ev_n_held++] = desc;
    } else {
        id = AppendEvent(desc);
    }
    if (!g_ev_appended && R32(kEventCount) == kUsEvents) {
        g_ev_appended = true;
        for (int i = 0; i < g_ev_n_held; i++) AppendEvent(g_ev_held[i]);
        LOGR("crossplay: US-compatible event numbers (%d update-only events moved after the %u shared ones)",
             g_ev_n_held, kUsEvents);
    }
    ::kernel::Return(ctx, id, 0);  // the caller keeps al as the event's number
    (void)base;
}

// Update-only game modes (2026-11-05): a US copy has no Chicken Pox ("CP") or Gun Heist ("TGH"). The menus set the mode
// with 0x43E50 / 0x44010 (thiscall SetVar(name, value), both char*), e.g. "var g_MpGameType CP". With us_compatible on, those two
// are turned into Dogfight ("DM", 0x2994F8) and Team Dogfight ("TDM", 0x2994F0; Gun Heist is a team mode). The menu
// still lists them; picking one starts the replacement. The disc has no update-only maps (the five mp_*.bin match).
namespace {
bool Is(uint32_t va, const char* s) {
    if (va < 0x10000) return false;  // guest heap strings can sit high (contiguous memory)
    return !std::strcmp(static_cast<const char*>(kernel::HostPtr(va)), s);
}
}  // namespace

// both setters: 0x43E50 is the main one (337 callers, the menus' "var" lines among them; job 126 saw none through
// 0x44010), 0x44010 a second one; same arguments
template <class Ctx>
void GuardMode(Ctx& ctx) {
    if (!cs::g_us_compatible) return;
    uint32_t name = R32(ctx.esp + 4), value = R32(ctx.esp + 8);
    static int seen = 0;  // diagnostic (job 129): which multiplayer settings pass here, and at what addresses
    if (seen < 60 && name >= 0x10000) {
        const char* n = static_cast<const char*>(kernel::HostPtr(name));
        if (std::strstr(n, "Mp") || std::strstr(n, "MP")) {
            seen++;
            LOGR("crossplay: set %s (%08X) = %s (%08X)", n, name,
                 value >= 0x10000 ? static_cast<const char*>(kernel::HostPtr(value)) : "?", value);
        }
    }
    if (!Is(name, "g_MpGameType")) return;
    const char* v = value ? static_cast<const char*>(kernel::HostPtr(value)) : "";
    if (Is(value, "CP") || Is(value, "TGH")) {
        bool team = Is(value, "TGH");
        LOGR("crossplay: game mode %s is not on the US disc: %s instead", v, team ? "Team Dogfight" : "Dogfight");
        kernel::W32(ctx.esp + 8, team ? 0x2994F0 : 0x2994F8);
    } else {
        LOGR("crossplay: game mode %s", v);
    }
}

X86_EXTERN_FUNC(__imp__sub_00043E50);
X86_FUNC(sub_00043E50) {
    GuardMode(ctx);
    __imp__sub_00043E50(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_00044010);
X86_FUNC(sub_00044010) {
    GuardMode(ctx);
    __imp__sub_00044010(ctx, base);
}

// [gameplay] (Shagg 2026-11-15, "Everything except 6", as Athelas): the game's own cheat codes as switches, and damage
// sliders; all off by default, and only in single player, as the game's own cheats are. Found 2026-11-15 in both
// default.xbe (the US functions are the same code at other addresses):
//  - ca/res/cheats.db (data.zip) holds the six button codes and what each runs as a console command: "god" and
//    "supergun" set bits 0x01 and 0x20 of the flags at [[game]+0x100]+0x158 (game: 0x326B68, US 0x3219C8); the planes'
//    code runs "var g_PF_<plane> 1" for the ten unlockable planes, Ultra Hard's "var g_UnlockDifficulty 1".
//  - 0x175A70 (US 0x171DB0), thiscall (target, damage*): a hit. Its first dword is the amount (an int); with bit 0x20
//    set and a player's shot it is multiplied by 10,000; with bit 0x01 set a player's plane (target+0x14C not -1)
//    takes none. Single player only: [[game]+0x100]+4 is the number of players, the bits counted at 1 or less.
//  - 0x43DF0 (US 0x43830), thiscall (game, name): a named variable's value (a string; the menus' scripts and the
//    game read them through it). "g_pf_*" and "g_unlockdifficulty" read as "1" while the switches are on, so the
//    planes and Ultra Hard show in the menus. Nothing is written by this; whether the game's own scripts copy such a
//    value into a saved one hasn't been traced (review), so the help texts don't promise the saves stay unchanged.
// The switches don't change the game's own codes: entered in play, those still work as before.
//
// More of the game's own switches (Shagg 2026-11-29), found 2026-11-29 in both default.xbe:
//  - "scaletime <f>" (0x23A10) calls 0x3DDA0 (US 0x3D7E0): the game's time scale's target at [game]+0xAF0 (a float),
//    eased towards over [game]+0xAF4 seconds with [game]+0xAF8 left (0x3DDF0, once a frame from 0x46E50). slow_motion
//    writes the target while it is 1.0 and no easing of the game's own is under way, and puts 1.0 back after.
//  - "addvar g_Player0Score 5000" and "addvar g_Player0UpgradeTokens 10" are cheats.db's money and tokens codes;
//    add_money and add_tokens run them through the console's command runner, 0x24000 (US 0x24310: thiscall
//    (console [game]+0x130, line, 0, 0, -1, 0), as 0x467E0 runs startup.cmd at boot), each tick once.
//  - all of it happens in 0x46E50 (US 0x467B0), the game's frame (its vtable's fifth), on the game's own thread,
//    before the frame runs, and only in a single player mission: 0x3D6F0 (US 0x3D130, thiscall game) is the game's
//    own "the mission now": [game]+0x104 when it is a Mission object (set by 0x45210, Pandora's hub counts; whether
//    it is cleared back at the main menu is still to be seen in play - the log says when it changes), and 0xFA730
//    (US 0xF7D90, thiscall [game]+0x108, name) finds a loaded module: "Multiplayer" (JP 0x297380, US 0x292B00) is
//    loaded in a match, which 0x44300 checks too; the session [[game]+0x100] (never null: the menus have one too)
//    counts its players at +4.
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <string>

#include "core/log.h"
#include "core/settings_file.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace cs {
bool g_god = false;            // [gameplay] invincible
bool g_supergun = false;       // [gameplay] super_guns
bool g_all_planes = false;     // [gameplay] all_planes
bool g_ultra_hard = false;     // [gameplay] ultra_hard
uint32_t g_damage_taken = 100; // [gameplay] damage_taken, percent
uint32_t g_damage_dealt = 100; // [gameplay] damage_dealt, percent: the damage the other planes take
uint32_t g_slow_motion = 100;  // [gameplay] slow_motion, percent of the game's speed
bool g_add_money = false;      // [gameplay] add_money: the in-game menu's tick, switched off again at once
bool g_add_tokens = false;     // [gameplay] add_tokens
std::atomic<int> g_money_due{0}, g_tokens_due{0};  // ticks not yet run (the menu's thread to the game's)

// the in-game menu changed a setting (app::GameInfo::setting_changed)
void SettingChanged(const cfg::Desc& d) {
    if (d.flag == &g_add_money && g_add_money) { g_add_money = false; g_money_due++; }
    if (d.flag == &g_add_tokens && g_add_tokens) { g_add_tokens = false; g_tokens_due++; }
}
}

using kernel::R32;
using kernel::W32;

namespace {
#ifdef CS_US
constexpr uint32_t kGame = 0x3219C8;
constexpr uint32_t kRunCommand = 0x24310, kMissionNow = 0x3D130, kFindModule = 0xF7D90, kMultiplayer = 0x292B00;
#else
constexpr uint32_t kGame = 0x326B68;
constexpr uint32_t kRunCommand = 0x24000, kMissionNow = 0x3D6F0, kFindModule = 0xFA730, kMultiplayer = 0x297380;
#endif

// the session's flags word, in single player only; 0 otherwise
uint32_t Flags() {
    uint32_t game = R32(kGame);
    if (!game) return 0;
    uint32_t s = R32(game + 0x100);
    if (!s || int32_t(R32(s + 4)) > 1) return 0;
    return s + 0x158;
}

template <auto Orig, class Ctx, class Base>
void Hit(Ctx& ctx, Base base) {
    const uint32_t target = ctx.ecx, dmg = R32(ctx.esp + 4);
    const uint32_t flags = Flags();
    const bool any = cs::g_god || cs::g_supergun || cs::g_damage_taken != 100 || cs::g_damage_dealt != 100;
    if (!flags || !target || !dmg || !any) { Orig(ctx, base); return; }
    const uint32_t before = R32(flags), amount = R32(dmg);
    W32(flags, before | (cs::g_god ? 0x01u : 0u) | (cs::g_supergun ? 0x20u : 0u));
    const bool player = R32(target + 0x14C) != 0xFFFFFFFFu;
    const uint32_t pct = player ? cs::g_damage_taken : cs::g_damage_dealt;
    if (pct != 100 && int32_t(amount) > 0) {
        uint64_t n = uint64_t(uint32_t(amount)) * pct / 100;
        if (n == 0) n = 1;                       // a hit still counts
        if (n > 0x3FFFFFFF) n = 0x3FFFFFFF;
        W32(dmg, uint32_t(n));
    }
    Orig(ctx, base);
    W32(dmg, amount);                            // the caller's own as it was (one hit can reach several planes)
    const uint32_t now = R32(flags);
    // the cheat bits back as the game had them; anything else the game changed meanwhile kept
    W32(flags, (now & ~0x21u) | (before & 0x21u));
    static bool told = false;
    if (!told) {
        told = true;
        LOGR("gameplay: invincible %d, super guns %d, damage taken %u%%, damage to others %u%%", int(cs::g_god),
             int(cs::g_supergun), cs::g_damage_taken, cs::g_damage_dealt);
    }
}

uint32_t One() {
    static uint32_t at = 0;
    if (!at) {
        at = mem::AllocSystem(16);
        if (at) { kernel::G<uint8_t>(at) = '1'; kernel::G<uint8_t>(at + 1) = 0; }
    }
    return at;
}

template <auto Orig, class Ctx, class Base>
void GetVar(Ctx& ctx, Base base) {
    const uint32_t name = R32(ctx.esp + 4);
    Orig(ctx, base);
    if ((!cs::g_all_planes && !cs::g_ultra_hard) || !name) return;
    // single player, as the game's cheats: in a match of more than one player nothing changes (the menus have a
    // session of one player: a new pilot's difficulty is chosen there - review)
    if (uint32_t game = R32(kGame)) {
        uint32_t ses = R32(game + 0x100);
        if (ses && int32_t(R32(ses + 4)) > 1) return;
    }
    char n[40];
    size_t i = 0;
    for (; i + 1 < sizeof n; i++) {
        char c = char(kernel::G<uint8_t>(name + uint32_t(i)));
        if (!c) break;
        n[i] = char(std::tolower(uint8_t(c)));
    }
    n[i] = 0;
    bool unlock = (cs::g_all_planes && std::strncmp(n, "g_pf_", 5) == 0) ||
                  (cs::g_ultra_hard && std::strcmp(n, "g_unlockdifficulty") == 0);
    if (!unlock) return;
    if (uint32_t one = One()) ctx.eax = one;
}

float F(uint32_t va) { return kernel::G<float>(va); }

// a guest thiscall from the frame (CallGuest keeps the other registers; ecx is put back here)
template <class Ctx>
uint32_t This(Ctx& ctx, uint32_t self, uint32_t fn, std::initializer_list<uint32_t> args) {
    const uint32_t ecx = ctx.ecx;
    ctx.ecx = self;
    const uint32_t r = kernel::CallGuest(ctx, fn, args);
    ctx.ecx = ecx;
    return r;
}

// one console command, as the game runs its own: false without a console
template <class Ctx>
bool Run(Ctx& ctx, uint32_t game, const char* line) {
    static uint32_t buf = 0;
    if (!buf) buf = mem::AllocSystem(64);
    const uint32_t console = R32(game + 0x130);
    const size_t n = std::strlen(line);
    if (!buf || !console || n >= 64) return false;
    for (size_t i = 0; i <= n; i++) kernel::G<uint8_t>(buf + uint32_t(i)) = uint8_t(line[i]);
    This(ctx, console, kRunCommand, {buf, 0, 0, 0xFFFFFFFFu, 0});
    LOGR("gameplay: %s", line);
    return true;
}

// in a single player mission now: the game's own mission test, no "Multiplayer" module loaded, one player
template <class Ctx>
bool SingleMission(Ctx& ctx, uint32_t game) {
    const uint32_t ses = R32(game + 0x100), modules = R32(game + 0x108);
    if (!ses || !modules || int32_t(R32(ses + 4)) > 1) return false;
    if (This(ctx, modules, kFindModule, {kMultiplayer}) != 0) return false;
    return This(ctx, game, kMissionNow, {}) != 0;
}

template <auto Orig, class Ctx, class Base>
void Frame(Ctx& ctx, Base base) {
    const uint32_t game = ctx.ecx;
    static float slowed = 0;  // the time scale slow_motion wrote, 0 none
    const bool wanted = cs::g_slow_motion < 100 || slowed != 0 || cs::g_money_due.load() || cs::g_tokens_due.load();
    if (wanted && game && game == R32(kGame)) {   // (nothing asked of the game while every switch is off)
        const bool single = SingleMission(ctx, game);
        static int was = -1;
        if (int(single) != was) { was = int(single); LOGR("gameplay: in a single player mission %d", was); }
        // slow motion: the time scale's target, while the game eases none of its own (+0xAF8 the easing left)
        const float want = float(cs::g_slow_motion) / 100.0f;
        const bool easing = F(game + 0xAF8) > 0;
        const float now = F(game + 0xAF0);
        if (single && cs::g_slow_motion < 100) {
            if (!easing && (now == 1.0f || (slowed != 0 && now == slowed && now != want))) {
                kernel::G<float>(game + 0xAF0) = want;
                if (slowed != want) LOGR("gameplay: slow motion %u%%", cs::g_slow_motion);
                slowed = want;
            }
        } else if (slowed != 0) {
            if (!easing && now == slowed) kernel::G<float>(game + 0xAF0) = 1.0f;
            slowed = 0;
            LOGR("gameplay: slow motion off");
        }
        // money and tokens, once a tick, in a single player mission (kept for the next one until then)
        if (single) {
            for (int n = cs::g_money_due.exchange(0); n > 0; n--) Run(ctx, game, "addvar g_Player0Score 5000");
            for (int n = cs::g_tokens_due.exchange(0); n > 0; n--) Run(ctx, game, "addvar g_Player0UpgradeTokens 10");
        }
    }
    Orig(ctx, base);
}
}  // namespace

#ifdef CS_US
X86_EXTERN_FUNC(__imp__sub_00171DB0);
X86_FUNC(sub_00171DB0) { Hit<__imp__sub_00171DB0>(ctx, base); }
X86_EXTERN_FUNC(__imp__sub_00043830);
X86_FUNC(sub_00043830) { GetVar<__imp__sub_00043830>(ctx, base); }
X86_EXTERN_FUNC(__imp__sub_000467B0);
X86_FUNC(sub_000467B0) { Frame<__imp__sub_000467B0>(ctx, base); }
#else
X86_EXTERN_FUNC(__imp__sub_00175A70);
X86_FUNC(sub_00175A70) { Hit<__imp__sub_00175A70>(ctx, base); }
X86_EXTERN_FUNC(__imp__sub_00043DF0);
X86_FUNC(sub_00043DF0) { GetVar<__imp__sub_00043DF0>(ctx, base); }
X86_EXTERN_FUNC(__imp__sub_00046E50);
X86_FUNC(sub_00046E50) { Frame<__imp__sub_00046E50>(ctx, base); }
#endif

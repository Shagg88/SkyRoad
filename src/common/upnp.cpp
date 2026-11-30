// Crimson Skies: open the game's ports on the player's router by itself (online plan step 2, Shagg 2026-11-12:
// "as seamless and easy as possible", no server, no sign-up). [network] upnp, on by default.
// UPnP asks the router (most home routers allow it) to send the system link ports to this PC: UDP 1000-1003 and
// 1016-1019 (jobs 088, 133). miniupnpc (BSD-3, fetched by the build from its official GitHub) does the talking.
// The ports are lent for 2 hours and renewed every 30 minutes while the game runs, and closed when it quits for good
// (review 2026-11-28: GameInfo.exiting); not when it relaunches itself into a match, as the new copy needs them.
// Skipped for --instance tests on one PC and when [network] interface_ip picks an adapter (often a VPN).
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>

#include <miniupnpc.h>
#include <upnpcommands.h>
#include <upnperrors.h>

#include "app/app.h"
#include "core/log.h"

namespace xnet {
void SetPublicAddress(uint32_t ina);  // sdk/runtime/xdk/xnet.cpp (SDK patch 0031)
}

namespace cs {
bool g_stun = true;              // [network] stun: ask a free public STUN server for this PC's internet address
bool g_upnp = true;              // [network] upnp (game_info.cpp)
std::mutex g_public_lock;        // guards g_public_ip
std::string g_public_ip;         // the router's internet address, once UPnP has asked (for the join code, step 3)
std::atomic<bool> g_upnp_ok{false};

namespace {
constexpr int kPorts[] = {1000, 1001, 1002, 1003, 1016, 1017, 1018, 1019};
constexpr const char* kLease = "7200";  // seconds
// (review 2026-11-28) the openings made, so they are closed again when the game ends
std::mutex g_map_lock;
std::string g_map_url, g_map_service;
bool g_mapped_any = false;

void UnmapAll() {
    std::string url, service;
    {
        std::lock_guard<std::mutex> lk(g_map_lock);
        if (!g_mapped_any) return;
        g_mapped_any = false;
        url = g_map_url;
        service = g_map_service;
    }
    for (int port : kPorts) {
        char p[8];
        std::snprintf(p, sizeof(p), "%d", port);
        UPNP_DeletePortMapping(url.c_str(), service.c_str(), p, "UDP", nullptr);
    }
    LOGR("upnp: the router's openings for this PC closed");
}

bool MapAll() {
    LOGR("upnp: asking the routers on this network (2 s)");
    int err = 0;
    UPNPDev* devs = upnpDiscover(2000, nullptr, nullptr, 0, 0, 2, &err);
    if (!devs) {
        LOGR("upnp: discovery error %d", err);
        LOGR("upnp: no router answered (UPnP may be off on it); others can still join with the ports opened by hand");
        return false;
    }
    UPNPUrls urls{};
    IGDdatas data{};
    char lan[64] = {}, wan[64] = {};
    int igd = UPNP_GetValidIGD(devs, &urls, &data, lan, sizeof(lan), wan, sizeof(wan));
    freeUPNPDevlist(devs);
    if (igd != 1 && igd != 2) {
        LOGR("upnp: no router here offers a connected internet gateway (%d)", igd);
        if (igd) FreeUPNPUrls(&urls);
        return false;
    }
    if (igd == 2)  // the router's own internet address is a private one: a second router or the provider's (CGNAT)
        LOGR("upnp: this router is behind another one (its own internet address is a private one); ports opened here "
             "may not reach the internet: swap codes both ways (two-way code)");
    char ext[40] = {};
    if (UPNP_GetExternalIPAddress(urls.controlURL, data.first.servicetype, ext) == UPNPCOMMAND_SUCCESS && ext[0])
    {
        std::lock_guard<std::mutex> lk(g_public_lock);
        g_public_ip = ext;
    }
    int mapped = 0;
    for (int port : kPorts) {
        char p[8];
        std::snprintf(p, sizeof(p), "%d", port);
        int r = UPNP_AddPortMapping(urls.controlURL, data.first.servicetype, p, p, lan, "Crimson Skies", "UDP", nullptr, kLease);
        // (review 2026-11-28) a router that offers only openings that never end (error 725, older routers) is not
        // asked for one: the ports would stay open after the game. Open them by hand there.
        if (r == 725) {
            LOGR("upnp: this router only opens ports for good; not asked (open ports 1000-1003 and 1016-1019 UDP by hand to host)");
            break;
        }
        if (r == UPNPCOMMAND_SUCCESS) mapped++;
        else LOGR("upnp: port %d not opened: %s", port, strupnperror(r));
    }
    if (mapped) {
        std::lock_guard<std::mutex> lk(g_map_lock);
        g_map_url = urls.controlURL;
        g_map_service = data.first.servicetype;
        g_mapped_any = true;
    }
    FreeUPNPUrls(&urls);
    // the internet address is kept for the join code but not written to the log (logs get shared)
    LOGR("upnp: %d of %d ports opened on the router for this PC; internet address %s", mapped, int(std::size(kPorts)),
         ext[0] ? "found" : "unknown");
    return mapped == int(std::size(kPorts));
}
}  // namespace

// the game is ending (app::kGame.exiting): the router's openings closed; after a crash they end with their 2 hour lease.
// On a thread of its own, waited for 1.5 s at most: a router that no longer answers (the network gone) doesn't hold
// up the exit; its openings then end with their lease (review 2026-11-28)
void UpnpStop() {
    auto done = std::make_shared<std::atomic<bool>>(false);
    std::thread([done] {
        UnmapAll();
        *done = true;
    }).detach();
    for (int i = 0; i < 30 && !*done; i++) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    if (!*done) LOGR("upnp: the router didn't answer in time; its openings end with their 2 hour lease");
}

namespace {
// this PC's internet address as a free public STUN server sees it (no account, no key; Google, then Cloudflare);
// 0 when none answers. The same question the launcher's Online page asks.
uint32_t StunAsk() {
    const char* servers[][2] = {{"stun.l.google.com", "19302"}, {"stun.cloudflare.com", "3478"}};
    for (auto& sv : servers) {
        addrinfo hints{}, *res = nullptr;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        if (getaddrinfo(sv[0], sv[1], &hints, &res) != 0 || !res) continue;
        SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        uint32_t found = 0;
        if (s != INVALID_SOCKET) {
            DWORD tmo = 1500;
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tmo), sizeof(tmo));
            uint8_t req[20] = {0, 1, 0, 0, 0x21, 0x12, 0xA4, 0x42};
            std::random_device rd;   // the transaction id unguessable, so no one else can answer for the server (review)
            for (int i = 8; i < 20; i++) req[i] = uint8_t(rd());
            sendto(s, reinterpret_cast<const char*>(req), 20, 0, res->ai_addr, int(res->ai_addrlen));
            uint8_t r[512];
            int n = recv(s, reinterpret_cast<char*>(r), sizeof(r), 0);
            if (n >= 20 && r[0] == 1 && r[1] == 1 && std::memcmp(r + 8, req + 8, 12) == 0) {
                for (int p = 20; p + 4 <= n;) {
                    int type = (r[p] << 8) | r[p + 1], len = (r[p + 2] << 8) | r[p + 3];
                    if (p + 4 + len > n) break;
                    if ((type == 0x0020 || type == 0x0001) && len >= 8 && r[p + 5] == 1) {
                        uint8_t b[4];
                        for (int i = 0; i < 4; i++) b[i] = uint8_t(r[p + 8 + i] ^ (type == 0x0020 ? req[4 + i] : 0));
                        std::memcpy(&found, b, 4);
                        break;
                    }
                    p += 4 + ((len + 3) & ~3);
                }
            }
            closesocket(s);
        }
        freeaddrinfo(res);
        if (found) return found;
    }
    return 0;
}

// a real internet address: not private, not a provider's shared (CGNAT) 100.64.0.0/10 (review: a router behind the
// provider's NAT reports one of those, which nobody can reach)
bool Reachable(uint32_t ina) {
    const uint8_t* b = reinterpret_cast<const uint8_t*>(&ina);
    if (!ina || b[0] == 10 || b[0] == 127 || (b[0] == 172 && (b[1] & 0xF0) == 16) || (b[0] == 192 && b[1] == 168) ||
        (b[0] == 169 && b[1] == 254) || (b[0] == 100 && (b[1] & 0xC0) == 64))
        return false;
    return true;
}

// STUN's answer first (what the internet really sees, ~0.1 s), else the router's (UPnP); handed to system link so the
// other players learn it (patch 0031). True when one was found.
bool SharePublicAddress() {
    uint32_t ina = g_stun ? StunAsk() : 0;
    if (!Reachable(ina)) {
        ina = 0;
        std::lock_guard<std::mutex> lk(g_public_lock);
        if (!g_public_ip.empty()) inet_pton(AF_INET, g_public_ip.c_str(), &ina);
        if (!Reachable(ina)) ina = 0;
    }
    if (ina) xnet::SetPublicAddress(ina);
    else LOGR("upnp: this PC's internet address isn't known (no UPnP answer%s)", g_stun ? ", no STUN answer" : ", STUN off");
    return ina != 0;
}
}  // namespace

// (review 2026-11-28) only for a game started from the launcher's Online page (Host or Join, which sets
// XBE_ONLINE=1). Single player and a plain Play open nothing on the router and ask no STUN server, even with system
// link players listed (Join keeps the friend's address there for good). Players listed still get punches (xnet.cpp).
bool PlayingOnline() {
    const char* on = std::getenv("XBE_ONLINE");
    return on && on[0] == '1';
}

void UpnpStart() {
    static std::once_flag once;
    bool first = false;
    std::call_once(once, [&] { first = true; });
    if (!first) return;
    // job 189: init can run before the settings are in (its line came before theirs), so the checks wait 2 s
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        if (app::Instance() != 0) {  // two copies on one PC: nothing to open
            LOGR("upnp: not used for --instance tests");
            return;
        }
        if (!PlayingOnline()) {
            LOGR("upnp: not used: not an online game (start it from the launcher's Online page to host or join)");
            return;
        }
        {
            std::lock_guard<std::recursive_mutex> ui(app::UiLock());
            const std::string& want = app::Get().interface_ip;
            if (want.find_first_not_of(" \t") != std::string::npos) {  // a chosen adapter (often a VPN)
                LOGR("upnp: not used: [network] interface_ip picks the adapter");
                return;
            }
        }
#ifdef _WIN32
        WSADATA wsa{};  // miniupnpc does not start Winsock itself, and the game has not yet (never cleaned up)
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            LOGR("upnp: Winsock did not start");
            return;
        }
#endif
        if (!g_upnp) LOGR("upnp: off ([network] upnp = false)");
        SharePublicAddress();  // straight away, before the slower router talk (review: the game reads it early)
        for (int fails = 0;;) {
            g_upnp_ok = g_upnp && MapAll();
            const bool known = SharePublicAddress();  // patch 0031: for the other players' games (one code for everyone)
            const bool done = (g_upnp_ok || !g_upnp) && known;
            fails = done ? 0 : fails + 1;
            // done: renew in 30 minutes; not yet: try again in 1, 2, 4 ... up to 30 minutes
            int wait = done ? 30 : std::min(30, 1 << std::min(fails - 1, 5));
            std::this_thread::sleep_for(std::chrono::minutes(wait));
        }
    }).detach();
}

}  // namespace cs

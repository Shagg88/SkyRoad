// System link on host Winsock. The game reaches the network only through the XNet winsock thunks, replaced
// here. The title's XNet object stays null, so the XNet calls not replaced (Live QoS and the like) fail with
// WSANOTINITIALISED on their own, and the XOnline calls with XONLINE_E_NOT_INITIALIZED.
// Addresses: an XNADDR's ina is the peer's real IPv4, so secure addresses map to IPs one to one.
// With --instance N the game binds 127.0.0.N and a broadcast goes to the other loopback instances.
// Join IP (a host past the LAN): the system link search's broadcasts also go to that address, and the host's
// broadcasts (a LAN discovery may answer every search with one, to 255.255.255.255) go to the public addresses
// that have reached it. With one peer (co-op) a LAN address in an XNADDR, which only means something on its
// owner's LAN, stands for the peer's public one: the join address on the client, the address its packets come
// from on the host. Ports a NAT rewrote are answered on the port the peer's packets came from.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <random>
#include <thread>
#include <unordered_set>

#include "app/app.h"
#include "xdk/hle.h"

using kernel::HostPtr;
using kernel::R32;
using kernel::W32;

namespace {

// XNADDR: ina, inaOnline, wPortOnline, abEnet[6], abOnline[20]
constexpr uint32_t kXnAddrSize = 0x24;
constexpr uint32_t kXnAddrEnet = 0x0A;
// WSAOVERLAPPED: Internal, InternalHigh, Offset, OffsetHigh, hEvent
constexpr uint32_t kOvlStatus = 0x00;
constexpr uint32_t kOvlBytes = 0x04;
constexpr uint32_t kOvlEvent = 0x10;
constexpr uint32_t kOvlPending = 0x103;
// XNDNS: iStatus, cina, aina[8]
constexpr uint32_t kXnDnsSize = 0x28;
// fd_set: fd_count, fd_array[64]
constexpr uint32_t kFdSetMax = 64;

constexpr uint32_t kSocketError = 0xFFFFFFFF;
constexpr uint32_t kLinkUp = 0x01 | 0x02 | 0x08;          // active, 100 Mbps, full duplex
constexpr uint32_t kXnAddrEthernet = 0x02 | 0x04;         // ethernet, static address
constexpr DWORD kUdpConnReset = 0x9800000C;  // SIO_UDP_CONNRESET: off, or a send to a closed port fails the next recv
constexpr int kLoopbackInstances = 8;

struct Socket {
    SOCKET s = INVALID_SOCKET;
    bool udp = false;
    bool nonblocking = false;  // the guest's FIONBIO; the host socket is always nonblocking
    uint16_t port = 0;         // bound, network order
};

struct Span {
    uint32_t ptr, len;
};

// the byte count and flags pointers are only written when the call completes at once, as in Winsock:
// a title may pass its flags on the stack
struct PendingRecv {
    uint32_t sock, ovl, from, fromlen;
    std::vector<Span> spans;  // copied: the title's WSABUF array may live on its stack
};

std::mutex g_lock;
std::unordered_map<uint32_t, Socket> g_sockets;
uint32_t g_next_socket = 0x100;
std::vector<PendingRecv> g_pending;

std::once_flag g_init;
int g_instance = 0;
uint32_t g_local = 0;  // network order
std::array<uint8_t, 8> g_kid{};
std::unordered_map<uint32_t, std::array<uint8_t, kXnAddrSize>> g_peers;

thread_local uint32_t t_error = 0;

std::atomic<uint32_t> g_remote{0};  // the last public address a packet came from
std::atomic<uint64_t> g_remote_heard{0};  // when g_remote last sent (ms): a stranger doesn't take its place meanwhile
// patch 0031 (one code for everyone): this PC's internet address, from the game (UPnP or STUN; xnet::SetPublicAddress).
// It rides in our XNADDR's inaOnline, which system link titles copy around with the rest of the XNADDR (the host's
// player list), so every player learns every other player's internet address from the host alone.
std::atomic<uint32_t> g_public_ina{0};
std::mutex g_mesh_lock;
std::vector<uint32_t> g_mesh;  // other players' internet addresses learned that way: punched like join addresses
constexpr uint32_t kXnAddrOnline = 0x04;  // inaOnline
std::mutex g_nat_lock;
std::unordered_map<uint64_t, uint16_t> g_nat;  // (peer address, our port) -> the port its packets come from
std::vector<uint32_t> g_public;                // public addresses packets came from, the latest last
constexpr size_t kMaxPublic = 8;

std::string Ip(uint32_t a) {
    char s[32];
    std::snprintf(s, sizeof(s), "%u.%u.%u.%u", a & 0xFF, (a >> 8) & 0xFF, (a >> 16) & 0xFF, a >> 24);
    return s;
}
std::string Addr(const sockaddr_in& a) { return Ip(a.sin_addr.s_addr) + ":" + std::to_string(ntohs(a.sin_port)); }

bool Private(uint32_t a) {
    uint8_t b0 = a & 0xFF, b1 = (a >> 8) & 0xFF;
    return b0 == 10 || b0 == 127 || (b0 == 172 && (b1 & 0xF0) == 16) || (b0 == 192 && b1 == 168) ||
           (b0 == 169 && b1 == 254);
}

uint64_t NatKey(uint32_t address, uint16_t port) { return uint64_t(address) << 16 | port; }

uint32_t Resolve(const std::string& name) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* res = nullptr;
    uint32_t address = 0;
    if (!name.empty() && getaddrinfo(name.c_str(), nullptr, &hints, &res) == 0) {
        address = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr.s_addr;
        freeaddrinfo(res);
    }
    return address;
}

// the join addresses (patch 0020: a list, comma or space separated), resolved when the text changes; each once
std::vector<uint32_t> JoinAddresses() {
    static std::mutex m;
    static std::string last;
    static std::vector<uint32_t> list;
    std::string text;
    {
        std::lock_guard<std::recursive_mutex> ui(app::UiLock());
        text = app::Get().join_ip;
    }
    std::lock_guard<std::mutex> lock(m);
    if (text == last) return list;
    last = text;
    list.clear();
    std::string name;
    for (size_t i = 0; i <= text.size(); i++) {
        char c = i < text.size() ? text[i] : ',';
        if (c != ',' && c != ';' && c != ' ' && c != '\t') { name += c; continue; }
        if (name.empty()) continue;
        uint32_t a = Resolve(name);
        LOGI("xnet: join %s -> %s", name.c_str(), a ? Ip(a).c_str() : "not found");
        if (a && std::find(list.begin(), list.end(), a) == list.end()) list.push_back(a);
        name.clear();
    }
    return list;
}
// the co-op host: the first join address; 0 for none
uint32_t JoinAddress() {
    std::vector<uint32_t> l = JoinAddresses();
    return l.empty() ? 0 : l.front();
}

bool g_chosen = false;  // an adapter other than the default route's (patch 0020): binds go to it

// patch 0020: the adapter set in [network] interface_ip, else a Radmin VPN (26.x) or Hamachi (25.x) one; 0 for none
uint32_t ChosenAddress() {
    std::string want;
    {
        std::lock_guard<std::recursive_mutex> ui(app::UiLock());
        want = app::Get().interface_ip;
    }
    want.erase(0, want.find_first_not_of(" \t"));
    want.erase(want.find_last_not_of(" \t") + 1);
    if (!want.empty()) {
        in_addr a{};
        if (inet_pton(AF_INET, want.c_str(), &a) == 1) return a.s_addr;
        LOGW("xnet: interface_ip %s is not an IPv4 address, ignored", want.c_str());
    }
    char host[256] = {};
    if (gethostname(host, sizeof(host)) != 0) return 0;
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* res = nullptr;
    if (getaddrinfo(host, nullptr, &hints, &res) != 0) return 0;
    uint32_t found = 0;
    for (addrinfo* r = res; r && !found; r = r->ai_next) {
        uint32_t a = reinterpret_cast<sockaddr_in*>(r->ai_addr)->sin_addr.s_addr;
        if ((a & 0xFF) == 26 || (a & 0xFF) == 25) found = a;
    }
    freeaddrinfo(res);
    return found;
}

uint32_t PrimaryAddress() {
    if (uint32_t chosen = ChosenAddress()) {
        g_chosen = true;
        return chosen;
    }
    uint32_t addr = htonl(INADDR_LOOPBACK);
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(53);
    to.sin_addr.s_addr = htonl(0x08080808);  // no packet is sent: connect only picks the route
    sockaddr_in me{};
    int len = sizeof(me);
    if (s != INVALID_SOCKET && ::connect(s, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0 &&
        ::getsockname(s, reinterpret_cast<sockaddr*>(&me), &len) == 0 && me.sin_addr.s_addr)
        addr = me.sin_addr.s_addr;
    if (s != INVALID_SOCKET) ::closesocket(s);
    return addr;
}

void Pump();
void Punch();  // patch 0028, below

void Init() {
    std::call_once(g_init, [] {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        g_instance = app::Instance();
        g_local = g_instance ? htonl(0x7F000000u | uint32_t(g_instance)) : PrimaryAddress();
        LOGI("xnet: %s address %s", g_instance ? "loopback instance" : g_chosen ? "chosen adapter" : "LAN",
             Ip(g_local).c_str());
        if (const char* p = std::getenv("XBE_PUBLIC_INA")) g_public_ina = uint32_t(std::strtoul(p, nullptr, 10));  // patch 0031
        std::thread(Pump).detach();
        if (!g_instance) std::thread(Punch).detach();
    });
}

uint32_t Fail(int err) {
    t_error = uint32_t(err);
    return kSocketError;
}
int HostError() {
    int e = WSAGetLastError();
    return e == WSAECONNRESET ? WSAEWOULDBLOCK : e;  // a port unreachable reply from an earlier send
}

Socket Find(uint32_t sock) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto it = g_sockets.find(sock);
    return it == g_sockets.end() ? Socket{} : it->second;
}

sockaddr_in GuestAddr(uint32_t va) {
    sockaddr_in a{};
    std::memcpy(&a, HostPtr(va), sizeof(a));
    return a;
}

void Signal(uint32_t event) {
    if (!event) return;
    if (auto o = kernel::FromHandle(event)) kernel::SetEvent(*o);
}

bool Wait(SOCKET s, bool write, int ms) {
    fd_set f;
    FD_ZERO(&f);
    FD_SET(s, &f);
    timeval tv{ms / 1000, (ms % 1000) * 1000};
    return ::select(0, write ? nullptr : &f, write ? &f : nullptr, nullptr, &tv) > 0;
}

std::vector<Span> Spans(uint32_t bufs, uint32_t count) {
    std::vector<Span> v;
    for (uint32_t i = 0; i < count; i++) v.push_back({R32(bufs + 8 * i + 4), R32(bufs + 8 * i)});
    return v;
}

// patch 0021: XBE_NET_LOG=1 writes every datagram (direction, socket port, peer, size, first 48 bytes)
void NetLog(const char* dir, uint32_t sock, const sockaddr_in& peer, const uint8_t* data, int len) {
    static const bool on = std::getenv("XBE_NET_LOG") != nullptr;
    static std::atomic<int> lines{0};
    if (!on || len < 0 || lines.fetch_add(1) >= 6000) return;
    char hex[3 * 48 + 1] = {};
    int n = std::min(len, 48);
    for (int i = 0; i < n; i++) std::snprintf(hex + 3 * i, 4, "%02X ", data[i]);
    LOGR("net: %s %X %s %d: %s", dir, sock, Addr(peer).c_str(), len, hex);
}

// (TODO #62) a match's traffic, always in the log (not each datagram, as XBE_NET_LOG): each other player's address
// the first time it is heard, a line when one goes quiet for 10 s and when it comes back, and every 60 s while there
// is traffic a summary per player (datagrams and bytes each way, the last time heard). The game's own state (map,
// mode, scores) is not read here: this is what the network saw, for "dropped", "lagged" and "couldn't join" reports.
struct PeerTraffic {
    uint64_t in_n = 0, in_b = 0, out_n = 0, out_b = 0;
    uint64_t first = 0, heard = 0;
    bool quiet = false;
};
std::mutex g_traffic_lock;
std::map<std::string, PeerTraffic> g_traffic;
uint64_t g_traffic_summary = 0, g_traffic_lines = 0;
void Traffic(bool in, const sockaddr_in& peer, int len) {
    if (len < 0 || peer.sin_addr.s_addr == 0) return;
    const uint64_t now = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::steady_clock::now().time_since_epoch()).count());
    const bool broadcast = peer.sin_addr.s_addr == INADDR_BROADCAST;   // (review 465) a .255 can be a real player on a wide LAN
    const std::string key = broadcast ? "broadcast:" + std::to_string(ntohs(peer.sin_port)) : Addr(peer);
    std::lock_guard lk(g_traffic_lock);
#define TRAFFIC_SAY(...) do { if (g_traffic_lines < 2000) { g_traffic_lines++; LOGR(__VA_ARGS__); } } while (0)
    if (g_traffic.size() >= 256 && !g_traffic.count(key)) return;   // strangers on the internet don't fill it
    PeerTraffic& t = g_traffic[key];
    if (!t.first) {
        t.first = now;
        if (!broadcast) TRAFFIC_SAY("session: %s %s for the first time", in ? "heard from" : "sending to", key.c_str());
    }
    if (in) {
        t.in_n++; t.in_b += uint64_t(len);
        if (t.quiet) TRAFFIC_SAY("session: %s heard again after %.1f s", key.c_str(), double(now - t.heard) / 1000.0);
        t.quiet = false;
        t.heard = now;
    } else {
        t.out_n++; t.out_b += uint64_t(len);
    }
    for (auto& [k, o] : g_traffic)   // a player heard before and silent 10 s while the match goes on
        if (o.heard && !o.quiet && now - o.heard >= 10000) {
            o.quiet = true;
            TRAFFIC_SAY("session: %s quiet for 10 s (%llu datagrams from it so far)", k.c_str(), (unsigned long long)o.in_n);
        }
    if (!g_traffic_summary) g_traffic_summary = now;
    if (now - g_traffic_summary >= 60000) {
        g_traffic_summary = now;
        size_t live = 0;
        for (const auto& [k, o] : g_traffic) live += o.heard && !o.quiet && k.rfind("broadcast", 0) != 0;
        TRAFFIC_SAY("session: %zu player(s) heard in the last 10 s", live);
        for (const auto& [k, o] : g_traffic)
            TRAFFIC_SAY("session:   %s in %llu (%llu KB) out %llu (%llu KB), last heard %s", k.c_str(), (unsigned long long)o.in_n,
                (unsigned long long)(o.in_b >> 10), (unsigned long long)o.out_n, (unsigned long long)(o.out_b >> 10),
                o.heard ? (std::to_string((now - o.heard) / 1000) + " s ago").c_str() : "never");
    }
#undef TRAFFIC_SAY
}

// patch 0028: two players behind routers that don't open ports (no UPnP) each list the other ([network] join_ip, the
// launcher's two-way code). Every 2 s each bound UDP socket sends this 8-byte datagram to every public join address at
// each port bound here: the outgoing packets open each router for the other's packets ("hole punching"), and keep it open.
// A punch carries the port its socket is bound to (network order, after the 8 magic bytes); one that arrives is dropped
// before the title sees it, after "that port of theirs is reached at the port it came from" is learned (a NAT may
// rewrite it). XBE_NET_PUNCH=0 turns it off.
constexpr uint8_t kPunch[8] = {'X', 'N', 'E', 'T', 'P', 'N', 'C', 'H'};
constexpr int kPunchSize = int(sizeof(kPunch)) + 2;
std::unordered_set<uint64_t> g_punched;  // g_nat keys a punch taught (the peer's own port): ordinary traffic keeps off them
// (review 2026-11-28) with g_nat_lock held: the join addresses and the host-list players as Punch last read them, so
// Learn can tell a known player from a stranger without taking the settings lock
std::vector<uint32_t> g_known;

// with g_lock held: a public peer's address, and the port its packets come from (a NAT may rewrite it)
// (review 2026-11-27) the peer a player's private address maps to (XNetXnAddrToInAddr) changes only when the one known
// has been quiet for 10 s: one stray packet from the internet (a port scan) no longer takes the game's traffic
void Heard(uint32_t peer, const sockaddr_in& src, const char* how) {
    uint64_t now = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now().time_since_epoch()).count());
    uint32_t cur = g_remote;
    if (cur == peer) {
        g_remote_heard = now;
        return;
    }
    if (cur && now - g_remote_heard < 10000) return;
    g_remote = peer;
    g_remote_heard = now;
    LOGI("xnet: peer %s%s", Addr(src).c_str(), how);
}

// (review 2026-11-27) with g_nat_lock held: the NAT tables kept small, for the peers still in g_public
void TrimNat() {
    if (g_nat.size() <= 1024 && g_punched.size() <= 1024) return;
    auto gone = [](uint64_t key) { return std::find(g_public.begin(), g_public.end(), uint32_t(key >> 16)) == g_public.end(); };
    std::erase_if(g_nat, [&](const auto& e) { return gone(e.first); });
    std::erase_if(g_punched, [&](uint64_t k) { return gone(k); });
}

// (review 2026-11-28) only a player already known goes on the broadcast list: one listed (join addresses, the host's
// player list), or one that has sent a punch (every joining game punches its host every 2 s). A stranger's packet
// (a port scan) is still passed to the game, which drops what isn't its own, but it never gets the broadcasts.
void Learn(uint32_t sock, const sockaddr_in& src) {
    uint32_t peer = src.sin_addr.s_addr;
    if (peer == g_local || Private(peer)) return;
    auto it = g_sockets.find(sock);
    std::lock_guard<std::mutex> lock(g_nat_lock);
    if (std::find(g_public.begin(), g_public.end(), peer) == g_public.end() &&
        std::find(g_known.begin(), g_known.end(), peer) == g_known.end())
        return;
    Heard(peer, src, "");
    // assumes the peer sends from the port we receive on; a punch knows better, so its entries stay
    if (it != g_sockets.end() && it->second.port && !g_punched.count(NatKey(peer, it->second.port)))
        g_nat[NatKey(peer, it->second.port)] = src.sin_port;
    std::erase(g_public, peer);
    g_public.push_back(peer);
    if (g_public.size() > kMaxPublic) g_public.erase(g_public.begin());
    TrimNat();
}

// with g_lock held: a punch from a public peer
void LearnPunch(const sockaddr_in& src, uint16_t their_port) {
    uint32_t peer = src.sin_addr.s_addr;
    if (peer == g_local || Private(peer)) return;
    Heard(peer, src, " (punch)");
    std::lock_guard<std::mutex> lock(g_nat_lock);
    if (their_port) {
        g_nat[NatKey(peer, their_port)] = src.sin_port;
        g_punched.insert(NatKey(peer, their_port));
    }
    std::erase(g_public, peer);
    g_public.push_back(peer);
    if (g_public.size() > kMaxPublic) g_public.erase(g_public.begin());
    TrimNat();
}

void Punch() {
    const char* off = std::getenv("XBE_NET_PUNCH");
    // no punches, but the known players are still read for Learn. A test switch only: with it, a host learns only the
    // players in its own list (a joiner's punches are how a host learns it otherwise)
    const bool punch_off = off && off[0] == '0';
    bool told = false;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        std::vector<uint32_t> peers;
        for (uint32_t a : JoinAddresses())  // before g_lock: it takes the settings lock
            if (a != g_local && !Private(a)) peers.push_back(a);
        {   // patch 0031: and every player the host's list told us about
            std::lock_guard<std::mutex> m(g_mesh_lock);
            for (uint32_t a : g_mesh)
                if (std::find(peers.begin(), peers.end(), a) == peers.end()) peers.push_back(a);
        }
        {
            std::lock_guard<std::mutex> k(g_nat_lock);
            g_known = peers;
        }
        if (peers.empty() || punch_off) continue;
        if (!told) {
            LOGR("xnet: punching through to %zu join address(es) every 2 s", peers.size());
            told = true;
        }
        std::lock_guard<std::mutex> lock(g_lock);
        // the peer's ports: the range bound here (titles use one block, but each side binds part of it: Crimson Skies'
        // host 1001, its client 1002), at most 32 ports
        int lo = 65536, hi = -1;
        for (auto& [id, k] : g_sockets)
            if (k.udp && k.port) {
                int p = ntohs(k.port);
                lo = std::min(lo, p);
                hi = std::max(hi, p);
            }
        std::vector<uint16_t> ports;
        for (int p = lo; p <= hi && p < lo + 32; p++) ports.push_back(htons(uint16_t(p)));
        for (auto& [id, k] : g_sockets) {
            if (!k.udp || !k.port || k.s == INVALID_SOCKET) continue;
            uint8_t msg[kPunchSize];
            std::memcpy(msg, kPunch, sizeof(kPunch));
            std::memcpy(msg + sizeof(kPunch), &k.port, 2);
            for (uint32_t a : peers) {
                for (uint16_t port : ports) {  // every port the peer may use: a router may only let in the pair it saw
                    sockaddr_in d{};
                    d.sin_family = AF_INET;
                    d.sin_addr.s_addr = a;
                    d.sin_port = port;
                    {
                        std::lock_guard<std::mutex> nl(g_nat_lock);
                        if (auto it = g_nat.find(NatKey(a, port)); it != g_nat.end()) d.sin_port = it->second;
                    }
                    ::sendto(k.s, reinterpret_cast<const char*>(msg), kPunchSize, 0,
                             reinterpret_cast<const sockaddr*>(&d), sizeof(d));
                }
            }
        }
    }
}

// one datagram into guest buffers: bytes, or -1 with err
int Recv(uint32_t sock, SOCKET s, const std::vector<Span>& spans, uint32_t from, uint32_t fromlen, int& err) {
    thread_local std::vector<uint8_t> buf(65536);
    sockaddr_in src{};
    int n;
    for (;;) {  // punches are taken out here, so a datagram behind one is read at once
        int sl = sizeof(src);
        n = ::recvfrom(s, reinterpret_cast<char*>(buf.data()), int(buf.size()), 0, reinterpret_cast<sockaddr*>(&src), &sl);
        if (n != kPunchSize || std::memcmp(buf.data(), kPunch, sizeof(kPunch)) != 0) break;
        uint16_t their = 0;
        std::memcpy(&their, buf.data() + sizeof(kPunch), 2);
        LearnPunch(src, their);
    }
    if (n < 0) {
        err = HostError();
        if (err != WSAEWOULDBLOCK) LOG_FIRST(20, "xnet: recv %X failed (%d)", sock, err);
        return -1;
    }
    int done = 0;
    for (const Span& sp : spans) {
        int c = std::min<int>(n - done, int(sp.len));
        if (c <= 0) break;
        std::memcpy(HostPtr(sp.ptr), buf.data() + done, size_t(c));
        done += c;
    }
    if (done < n) LOG_FIRST(10, "xnet: %d byte datagram cut to %d", n, done);
    NetLog("in ", sock, src, buf.data(), n);
    Traffic(true, src, n);   // (TODO #62)
    Learn(sock, src);
    if (from) std::memcpy(HostPtr(from), &src, sizeof(src));
    if (fromlen) W32(fromlen, sizeof(src));
    return done;
}

int SendOnce(SOCKET s, const uint8_t* data, int len, const sockaddr_in* to) {
    if (!to) return ::send(s, reinterpret_cast<const char*>(data), len, 0);
    sockaddr_in d = *to;
    if (d.sin_addr.s_addr == INADDR_BROADCAST) {
        std::vector<sockaddr_in> also;
        for (uint32_t join : JoinAddresses()) {
            if (join == g_local) continue;
            also.push_back(d);
            also.back().sin_addr.s_addr = join;
        }
        {
            std::lock_guard<std::mutex> lock(g_nat_lock);
            for (uint32_t peer : g_public) {
                bool listed = false;
                for (const sockaddr_in& a : also) listed |= a.sin_addr.s_addr == peer;
                if (listed || peer == g_local) continue;
                also.push_back(d);
                also.back().sin_addr.s_addr = peer;
                if (auto it = g_nat.find(NatKey(peer, d.sin_port)); it != g_nat.end()) also.back().sin_port = it->second;
            }
        }
        for (const sockaddr_in& a : also)
            ::sendto(s, reinterpret_cast<const char*>(data), len, 0, reinterpret_cast<const sockaddr*>(&a), sizeof(a));
    } else {
        std::lock_guard<std::mutex> lock(g_nat_lock);
        auto it = g_nat.find(NatKey(d.sin_addr.s_addr, d.sin_port));
        if (it != g_nat.end()) d.sin_port = it->second;
    }
    if (g_instance && d.sin_addr.s_addr == INADDR_BROADCAST) {
        for (int i = 1; i <= kLoopbackInstances; i++) {
            if (i == g_instance) continue;
            d.sin_addr.s_addr = htonl(0x7F000000u | uint32_t(i));
            ::sendto(s, reinterpret_cast<const char*>(data), len, 0, reinterpret_cast<sockaddr*>(&d), sizeof(d));
        }
        return len;
    }
    return ::sendto(s, reinterpret_cast<const char*>(data), len, 0, reinterpret_cast<const sockaddr*>(&d), sizeof(d));
}

// patch 0027 (a test tool, off unless set): XBE_NET_DELAY=<ms> holds every outgoing datagram that long and
// XBE_NET_LOSS=<percent> drops that share of them, so two windows on one PC show how much lag and loss the game's
// system link tolerates before any internet play (online plan, step 1). The game is told each send succeeded.
struct Delayed {
    std::chrono::steady_clock::time_point due;
    SOCKET s;
    std::vector<uint8_t> data;
    bool has_to;
    sockaddr_in to;
};
struct NetSim {
    int delay_ms = 0, loss = 0;
    std::mutex lock;
    std::condition_variable cv;
    std::deque<Delayed> queue;  // in due order: one fixed delay
    std::mt19937 rng{std::random_device{}()};
};
NetSim& Sim() {
    static NetSim* sim = [] {
        auto* n = new NetSim;
        if (const char* d = std::getenv("XBE_NET_DELAY")) n->delay_ms = std::clamp(std::atoi(d), 0, 5000);
        if (const char* l = std::getenv("XBE_NET_LOSS")) n->loss = std::clamp(std::atoi(l), 0, 100);
        if (n->delay_ms || n->loss) {
            LOGW("xnet: TEST network simulation: %d ms delay, %d%% loss on every datagram sent", n->delay_ms, n->loss);
            if (n->delay_ms)
                std::thread([n] {
                    for (;;) {
                        Delayed d;
                        {
                            std::unique_lock lk(n->lock);
                            n->cv.wait(lk, [n] { return !n->queue.empty(); });
                            auto due = n->queue.front().due;
                            n->cv.wait_until(lk, due);
                            if (std::chrono::steady_clock::now() < due) continue;  // woken early: look again
                            d = std::move(n->queue.front());
                            n->queue.pop_front();
                        }
                        {
                            // the socket may have been closed while the datagram waited (review 183): skip it
                            std::lock_guard g(g_lock);
                            bool open = false;
                            for (const auto& [id, k] : g_sockets) open |= k.s == d.s;
                            if (!open) continue;
                        }
                        SendOnce(d.s, d.data.data(), int(d.data.size()), &d.to);
                    }
                }).detach();
        }
        return n;
    }();
    return *sim;
}

int Send(uint32_t sock, SOCKET s, const uint8_t* data, int len, const sockaddr_in* to) {
    NetSim& sim = Sim();
    if ((sim.delay_ms || sim.loss) && to) {  // datagrams only: a stream (WSASend, no address) is never touched
        NetLog("out", sock, *to, data, len);
        Traffic(false, *to, len);   // (TODO #62)
        bool lost = false;
        if (sim.loss) {
            std::lock_guard lk(sim.lock);
            lost = int(sim.rng() % 100) < sim.loss;
        }
        if (lost) return len;  // lost on the way
        if (!sim.delay_ms) {
            int n = SendOnce(s, data, len, to);
            return n < 0 ? n : len;
        }
        Delayed d{std::chrono::steady_clock::now() + std::chrono::milliseconds(sim.delay_ms), s,
                  std::vector<uint8_t>(data, data + len), true, *to};
        std::lock_guard lk(sim.lock);
        sim.queue.push_back(std::move(d));
        sim.cv.notify_one();
        return len;
    }
    int n = SendOnce(s, data, len, to);
    if (to) { NetLog("out", sock, *to, data, len); if (n >= 0) Traffic(false, *to, n); }   // (TODO #62)
    else { sockaddr_in none{}; NetLog("out", sock, none, data, len); }
    if (n < 0) LOG_FIRST(20, "xnet: send %X failed (%d)", sock, WSAGetLastError());
    return n;
}

std::vector<uint8_t> Gather(uint32_t bufs, uint32_t count) {
    std::vector<uint8_t> v;
    for (const Span& sp : Spans(bufs, count)) {
        auto p = static_cast<const uint8_t*>(HostPtr(sp.ptr));
        v.insert(v.end(), p, p + sp.len);
    }
    return v;
}

void Complete(uint32_t ovl, uint32_t status, uint32_t bytes) {
    W32(ovl + kOvlBytes, bytes);
    W32(ovl + kOvlStatus, status);
    Signal(R32(ovl + kOvlEvent));
}

// with g_lock held: false while no datagram is waiting
bool TryComplete(PendingRecv& p) {
    auto it = g_sockets.find(p.sock);
    if (it == g_sockets.end()) {
        Complete(p.ovl, WSAENOTSOCK, 0);
        return true;
    }
    int err = 0;
    int n = Recv(p.sock, it->second.s, p.spans, p.from, p.fromlen, err);
    if (n < 0 && err == WSAEWOULDBLOCK) return false;
    Complete(p.ovl, n < 0 ? uint32_t(err) : 0, n < 0 ? 0 : uint32_t(n));
    return true;
}

void Pump() {
    for (;;) {
        fd_set set;
        FD_ZERO(&set);
        {
            std::lock_guard<std::mutex> lock(g_lock);
            for (auto& p : g_pending) {
                auto it = g_sockets.find(p.sock);
                if (it != g_sockets.end() && set.fd_count < FD_SETSIZE) FD_SET(it->second.s, &set);
            }
        }
        if (!set.fd_count) {
            Sleep(1);
            continue;
        }
        timeval tv{0, 2000};
        if (::select(0, &set, nullptr, nullptr, &tv) <= 0) {
            Sleep(1);
            continue;
        }
        std::lock_guard<std::mutex> lock(g_lock);
        for (size_t i = 0; i < g_pending.size();) {
            auto it = g_sockets.find(g_pending[i].sock);
            bool ready = it == g_sockets.end() || FD_ISSET(it->second.s, &set);
            if (ready && TryComplete(g_pending[i]))
                g_pending.erase(g_pending.begin() + ptrdiff_t(i));
            else
                i++;
        }
    }
}

void OwnXnAddr(uint8_t* x) {
    std::memset(x, 0, kXnAddrSize);
    std::memcpy(x, &g_local, 4);
    uint32_t pub = g_public_ina;
    if (pub && !g_instance) std::memcpy(x + kXnAddrOnline, &pub, 4);  // patch 0031
    // Microsoft's OUI, then the address's last three bytes
    const uint8_t mac[6] = {0x00, 0x50, 0xF2, uint8_t(g_local >> 8), uint8_t(g_local >> 16), uint8_t(g_local >> 24)};
    std::memcpy(x + kXnAddrEnet, mac, 6);
}

void Random(uint32_t va, uint32_t n) {
    static std::mutex m;
    static std::mt19937 rng{std::random_device{}()};
    std::lock_guard<std::mutex> lock(m);
    auto p = static_cast<uint8_t*>(HostPtr(va));
    for (uint32_t i = 0; i < n; i++) p[i] = uint8_t(rng());
}

}  // namespace

namespace xnet {

// patch 0031: this PC's internet address (network order), found by the game (UPnP's answer, or a STUN server)
void SetPublicAddress(uint32_t ina) {
    if (g_public_ina.exchange(ina) != ina && ina) LOGR("xnet: this PC's internet address is known (shared with the other players)");
    // the copy the game relaunches into a match starts with it (it inherits this process's environment)
    char v[16];
    std::snprintf(v, sizeof(v), "%u", ina);
    SetEnvironmentVariableA("XBE_PUBLIC_INA", ina ? v : nullptr);
}

void CloseSockets() {
    std::lock_guard<std::mutex> lock(g_lock);
    for (auto& p : g_pending) Complete(p.ovl, WSA_OPERATION_ABORTED, 0);  // (review 2026-11-27) as Winsock: waiters wake
    for (auto& [id, socket] : g_sockets) ::closesocket(socket.s);
    g_sockets.clear();
    g_pending.clear();
}

}  // namespace xnet

HLE_STDCALL(XNetStartup, 1) {
    Init();
    return 0;
}
HLE_STDCALL(WSAStartup, 2) {
    Init();
    if (a[1]) {
        std::memset(HostPtr(a[1]), 0, 400);
        W32(a[1], 0x02020202);  // wVersion, wHighVersion
    }
    return 0;
}
HLE_STDCALL(XNetGetEthernetLinkStatus, 0) { return kLinkUp; }
HLE_STDCALL(XOnlineStartup, 1) { return 0; }
HLE_STDCALL(XOnlineCleanup, 0) { return 0; }
HLE_STDCALL(WSAGetLastError, 0) { return t_error; }

HLE_STDCALL(XNetRandom, 2) {
    Random(a[0], a[1]);
    return 0;
}
HLE_STDCALL(XNetCreateKey, 2) {
    Random(a[0], 8);
    Random(a[1], 16);
    kernel::G<uint8_t>(a[0]) &= 0x0F;
    return 0;
}
HLE_STDCALL(XNetRegisterKey, 2) {
    std::lock_guard<std::mutex> lock(g_lock);
    std::memcpy(g_kid.data(), HostPtr(a[0]), 8);
    return 0;
}
HLE_STDCALL(XNetUnregisterKey, 1) { return 0; }

HLE_STDCALL(XNetGetTitleXnAddr, 1) {
    Init();
    OwnXnAddr(static_cast<uint8_t*>(HostPtr(a[0])));
    return kXnAddrEthernet;
}
HLE_STDCALL(XNetXnAddrToInAddr, 3) {
    uint32_t ina = R32(a[0]);
    if (!ina) return WSAEINVAL;
    // patch 0031: the player's own internet address when its XNADDR carries one and ours is known (the same as ours: the
    // same home network, where its LAN address is right; ours not known yet: as before, so LAN play never depends on
    // it). Checked before the "that's us" test: two homes can both use 192.168.1.100.
    uint32_t online = R32(a[0] + kXnAddrOnline), pub = g_public_ina;
    bool elsewhere = !g_instance && pub && online && !Private(online) && online != pub && Private(ina);
    if (elsewhere) {
        ina = online;
        std::lock_guard<std::mutex> m(g_mesh_lock);
        if (std::find(g_mesh.begin(), g_mesh.end(), online) == g_mesh.end()) {
            g_mesh.push_back(online);
            LOGR("xnet: another player found through the host's player list (%zu so far)", g_mesh.size());
        }
    } else if (ina != g_local && Private(ina) && !g_instance) {
        if (!(online && online == pub)) {
            uint32_t join = JoinAddress(), remote = g_remote;
            if (join && !Private(join)) ina = join;
            else if (remote) ina = remote;
        }
    }
    {
        std::lock_guard<std::mutex> lock(g_lock);
        std::memcpy(g_peers[ina].data(), HostPtr(a[0]), kXnAddrSize);
    }
    W32(a[2], ina);
    return 0;
}
HLE_STDCALL(XNetInAddrToXnAddr, 3) {
    uint32_t ina = a[0];
    uint8_t x[kXnAddrSize];
    std::lock_guard<std::mutex> lock(g_lock);
    auto it = g_peers.find(ina);
    if (!ina || ina == g_local) {
        OwnXnAddr(x);
    } else if (it != g_peers.end()) {
        std::memcpy(x, it->second.data(), kXnAddrSize);
    } else {
        std::memset(x, 0, kXnAddrSize);
        std::memcpy(x, &ina, 4);
    }
    if (a[1]) std::memcpy(HostPtr(a[1]), x, kXnAddrSize);
    if (a[2]) std::memcpy(HostPtr(a[2]), g_kid.data(), 8);
    return 0;
}

HLE_STDCALL(XNetDnsLookup, 3) {
    std::string name = kernel::ReadCString(a[0], 256);
    uint32_t dns = mem::AllocSystem(kXnDnsSize);
    std::memset(HostPtr(dns), 0, kXnDnsSize);
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* res = nullptr;
    uint32_t count = 0;
    if (getaddrinfo(name.c_str(), nullptr, &hints, &res) == 0) {
        for (addrinfo* r = res; r && count < 8; r = r->ai_next)
            W32(dns + 8 + 4 * count++, reinterpret_cast<sockaddr_in*>(r->ai_addr)->sin_addr.s_addr);
        freeaddrinfo(res);
    }
    W32(dns, count ? 0 : WSAHOST_NOT_FOUND);
    W32(dns + 4, count);
    W32(a[2], dns);
    LOGI("xnet: dns %s -> %u addresses", name.c_str(), count);
    Signal(a[1]);
    return 0;
}
HLE_STDCALL(XNetDnsRelease, 1) {
    if (a[0]) mem::FreeSystem(a[0]);
    return 0;
}

static uint32_t AddSocket(SOCKET s, bool udp) {
    u_long on = 1;
    ::ioctlsocket(s, FIONBIO, &on);
    if (udp) {
        BOOL off = FALSE;
        DWORD ret = 0;
        WSAIoctl(s, kUdpConnReset, &off, sizeof(off), nullptr, 0, &ret, nullptr, nullptr);
        BOOL bcast = TRUE;  // patch 0020: a system link search is a broadcast
        ::setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bcast), sizeof(bcast));
    }
    std::lock_guard<std::mutex> lock(g_lock);
    uint32_t id = g_next_socket;
    g_next_socket += 4;
    g_sockets[id] = {s, udp, false, 0};
    return id;
}

HLE_STDCALL(socket, 3) {
    Init();
    uint32_t af = a[0], type = a[1];  // the protocol: UDP, or VDP, which is UDP between two copies of this
    if (af != AF_INET) return Fail(WSAEAFNOSUPPORT);
    bool udp = type == SOCK_DGRAM;
    if (!udp && type != SOCK_STREAM) return Fail(WSAESOCKTNOSUPPORT);
    SOCKET s = ::socket(AF_INET, int(type), udp ? IPPROTO_UDP : IPPROTO_TCP);
    if (s == INVALID_SOCKET) return Fail(HostError());
    return AddSocket(s, udp);
}
HLE_STDCALL(closesocket, 1) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto it = g_sockets.find(a[0]);
    if (it == g_sockets.end()) return Fail(WSAENOTSOCK);
    for (size_t i = 0; i < g_pending.size();) {
        if (g_pending[i].sock == a[0]) {
            // (review 2026-11-27) finished as aborted, as Winsock does: a thread waiting on its event wakes
            Complete(g_pending[i].ovl, WSA_OPERATION_ABORTED, 0);
            g_pending.erase(g_pending.begin() + ptrdiff_t(i));
        } else {
            i++;
        }
    }
    ::closesocket(it->second.s);
    g_sockets.erase(it);
    return 0;
}
HLE_STDCALL(shutdown, 2) {
    Socket k = Find(a[0]);
    if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
    return ::shutdown(k.s, int(a[1])) == 0 ? 0 : Fail(HostError());
}
HLE_STDCALL(ioctlsocket, 3) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto it = g_sockets.find(a[0]);
    if (it == g_sockets.end()) return Fail(WSAENOTSOCK);
    if (a[1] == uint32_t(FIONBIO)) {
        it->second.nonblocking = R32(a[2]) != 0;
        return 0;
    }
    u_long v = R32(a[2]);
    if (::ioctlsocket(it->second.s, long(a[1]), &v) != 0) return Fail(HostError());
    W32(a[2], uint32_t(v));
    return 0;
}
HLE_STDCALL(setsockopt, 5) {
    Socket k = Find(a[0]);
    if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
    if (::setsockopt(k.s, int(a[1]), int(a[2]), static_cast<const char*>(HostPtr(a[3])), int(a[4])) == 0) return 0;
    LOG_FIRST(10, "xnet: setsockopt %X level %X option %X ignored (%d)", a[0], a[1], a[2], WSAGetLastError());
    return 0;
}
HLE_STDCALL(getsockopt, 5) {
    Socket k = Find(a[0]);
    if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
    int len = int(R32(a[4]));
    if (::getsockopt(k.s, int(a[1]), int(a[2]), static_cast<char*>(HostPtr(a[3])), &len) != 0) return Fail(WSAGetLastError());
    W32(a[4], uint32_t(len));
    return 0;
}
HLE_STDCALL(getsockname, 3) {
    Socket k = Find(a[0]);
    if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
    sockaddr_in me{};
    int len = sizeof(me);
    if (::getsockname(k.s, reinterpret_cast<sockaddr*>(&me), &len) != 0) return Fail(HostError());
    std::memcpy(HostPtr(a[1]), &me, sizeof(me));
    W32(a[2], sizeof(me));
    return 0;
}
HLE_STDCALL(bind, 3) {
    Socket k = Find(a[0]);
    if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
    sockaddr_in at = GuestAddr(a[1]);
    Init();
    if ((g_instance || g_chosen) && at.sin_addr.s_addr == INADDR_ANY) at.sin_addr.s_addr = g_local;
    if (::bind(k.s, reinterpret_cast<sockaddr*>(&at), sizeof(at)) != 0) {
        int e = HostError();
        LOGW("xnet: bind %X to %s failed (%d)", a[0], Addr(at).c_str(), e);
        return Fail(e);
    }
    LOGI("xnet: bind %X to %s", a[0], Addr(at).c_str());
    sockaddr_in me{};
    int len = sizeof(me);
    ::getsockname(k.s, reinterpret_cast<sockaddr*>(&me), &len);
    std::lock_guard<std::mutex> lock(g_lock);
    if (auto it = g_sockets.find(a[0]); it != g_sockets.end()) it->second.port = me.sin_port;
    return 0;
}
HLE_STDCALL(connect, 3) {
    Socket k = Find(a[0]);
    if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
    sockaddr_in to = GuestAddr(a[1]);
    if (::connect(k.s, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0) return 0;
    int e = HostError();
    if (e != WSAEWOULDBLOCK || k.nonblocking) return Fail(e);
    if (!Wait(k.s, true, 10000)) return Fail(WSAETIMEDOUT);
    int err = 0, len = sizeof(err);
    ::getsockopt(k.s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len);
    return err ? Fail(err) : 0;
}
HLE_STDCALL(listen, 2) {
    Socket k = Find(a[0]);
    if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
    return ::listen(k.s, int(a[1])) == 0 ? 0 : Fail(WSAGetLastError());
}
HLE_STDCALL(accept, 3) {
    for (;;) {
        Socket k = Find(a[0]);
        if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
        sockaddr_in from{};
        int len = sizeof(from);
        SOCKET s = ::accept(k.s, reinterpret_cast<sockaddr*>(&from), &len);
        if (s != INVALID_SOCKET) {
            if (a[1]) std::memcpy(HostPtr(a[1]), &from, sizeof(from));
            if (a[2]) W32(a[2], sizeof(from));
            LOGI("xnet: accept %X from %s", a[0], Addr(from).c_str());
            return AddSocket(s, false);
        }
        int e = WSAGetLastError();
        if (e != WSAEWOULDBLOCK || k.nonblocking) return Fail(e);
        Wait(k.s, false, 50);
    }
}
HLE_STDCALL(select, 5) {
    uint32_t guest[3] = {a[1], a[2], a[3]};
    fd_set host[3];
    std::vector<std::pair<uint32_t, SOCKET>> used[3];
    int total = 0;
    for (int i = 0; i < 3; i++) {
        FD_ZERO(&host[i]);
        if (!guest[i]) continue;
        uint32_t n = std::min(R32(guest[i]), kFdSetMax);
        for (uint32_t j = 0; j < n; j++) {
            uint32_t id = R32(guest[i] + 4 + 4 * j);
            Socket k = Find(id);
            if (k.s == INVALID_SOCKET) continue;
            FD_SET(k.s, &host[i]);
            used[i].push_back({id, k.s});
            total++;
        }
    }
    timeval tv{};
    timeval* ptv = nullptr;
    if (a[4]) {
        tv.tv_sec = long(R32(a[4]));
        tv.tv_usec = long(R32(a[4] + 4));
        ptv = &tv;
    }
    int r = 0;
    if (!total) {
        if (ptv) Sleep(DWORD(tv.tv_sec * 1000 + tv.tv_usec / 1000));
    } else {
        r = ::select(0, guest[0] ? &host[0] : nullptr, guest[1] ? &host[1] : nullptr, guest[2] ? &host[2] : nullptr, ptv);
        if (r < 0) return Fail(HostError());
    }
    for (int i = 0; i < 3; i++) {
        if (!guest[i]) continue;
        uint32_t k = 0;
        for (auto& [id, s] : used[i])
            if (FD_ISSET(s, &host[i])) W32(guest[i] + 4 + 4 * k++, id);
        W32(guest[i], k);
    }
    return uint32_t(r);
}

HLE_STDCALL(recvfrom, 6) {
    std::vector<Span> spans{{a[1], a[2]}};
    for (;;) {
        Socket k = Find(a[0]);
        if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
        int err = 0;
        int n;
        {
            std::lock_guard<std::mutex> lock(g_lock);
            n = Recv(a[0], k.s, spans, a[4], a[5], err);
        }
        if (n >= 0) return uint32_t(n);
        if (err != WSAEWOULDBLOCK || k.nonblocking) return Fail(err);
        Wait(k.s, false, 50);
    }
}
// stream sockets; a reset connection is an error here, not a stale port unreachable reply
HLE_STDCALL(recv, 4) {
    for (;;) {
        Socket k = Find(a[0]);
        if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
        int n = ::recv(k.s, static_cast<char*>(HostPtr(a[1])), int(a[2]), int(a[3]));
        if (n >= 0) return uint32_t(n);
        int e = WSAGetLastError();
        if (e != WSAEWOULDBLOCK || k.nonblocking) return Fail(e);
        Wait(k.s, false, 50);
    }
}
HLE_STDCALL(send, 4) {
    for (;;) {
        Socket k = Find(a[0]);
        if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
        int n = ::send(k.s, static_cast<const char*>(HostPtr(a[1])), int(a[2]), int(a[3]));
        if (n >= 0) return uint32_t(n);
        int e = WSAGetLastError();
        if (e != WSAEWOULDBLOCK || k.nonblocking) return Fail(e);
        Wait(k.s, true, 50);
    }
}
HLE_STDCALL(sendto, 6) {
    Socket k = Find(a[0]);
    if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
    sockaddr_in to{};
    if (a[4]) to = GuestAddr(a[4]);
    int n = Send(a[0], k.s, static_cast<const uint8_t*>(HostPtr(a[1])), int(a[2]), a[4] ? &to : nullptr);
    return n < 0 ? Fail(HostError()) : uint32_t(n);
}

namespace {

uint32_t SendOverlapped(uint32_t sock, uint32_t bufs, uint32_t count, uint32_t sent, uint32_t to_va, uint32_t ovl) {
    Socket k = Find(sock);
    if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
    auto data = Gather(bufs, count);
    sockaddr_in to{};
    if (to_va) to = GuestAddr(to_va);
    int n = Send(sock, k.s, data.data(), int(data.size()), to_va ? &to : nullptr);
    if (n < 0) return Fail(HostError());
    if (sent) W32(sent, uint32_t(n));
    if (ovl) Complete(ovl, 0, uint32_t(n));
    return 0;
}

uint32_t RecvOverlapped(uint32_t sock, uint32_t bufs, uint32_t count, uint32_t received, uint32_t flags, uint32_t from,
                        uint32_t fromlen, uint32_t ovl) {
    PendingRecv p{sock, ovl, from, fromlen, Spans(bufs, count)};
    for (;;) {
        Socket k = Find(sock);
        if (k.s == INVALID_SOCKET) return Fail(WSAENOTSOCK);
        std::unique_lock<std::mutex> lock(g_lock);
        int err = 0;
        int n = Recv(sock, k.s, p.spans, from, fromlen, err);
        if (n >= 0) {
            if (received) W32(received, uint32_t(n));
            if (flags) W32(flags, 0);
            if (ovl) Complete(ovl, 0, uint32_t(n));
            return 0;
        }
        if (err != WSAEWOULDBLOCK) return Fail(err);
        if (ovl) {
            W32(ovl + kOvlStatus, kOvlPending);
            if (auto o = kernel::FromHandle(R32(ovl + kOvlEvent))) kernel::ResetEvent(*o);
            g_pending.push_back(std::move(p));
            return Fail(WSA_IO_PENDING);
        }
        if (k.nonblocking) return Fail(err);
        lock.unlock();
        Wait(k.s, false, 50);
    }
}

}  // namespace

HLE_STDCALL(WSARecvFrom, 9) { return RecvOverlapped(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]); }
HLE_STDCALL(WSARecv, 7) { return RecvOverlapped(a[0], a[1], a[2], a[3], a[4], 0, 0, a[5]); }
HLE_STDCALL(WSASendTo, 9) { return SendOverlapped(a[0], a[1], a[2], a[3], a[5], a[7]); }
HLE_STDCALL(WSASend, 7) { return SendOverlapped(a[0], a[1], a[2], a[3], 0, a[5]); }

HLE_STDCALL(WSAGetOverlappedResult, 5) {
    uint32_t ovl = a[1];
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(g_lock);
            auto it = std::find_if(g_pending.begin(), g_pending.end(), [&](const PendingRecv& p) { return p.ovl == ovl; });
            if (it == g_pending.end() || TryComplete(*it)) {
                if (it != g_pending.end()) g_pending.erase(it);
                uint32_t status = R32(ovl + kOvlStatus);
                if (status == kOvlPending) {
                    t_error = WSA_IO_INCOMPLETE;
                    return 0;
                }
                if (a[2]) W32(a[2], R32(ovl + kOvlBytes));
                if (a[4]) W32(a[4], 0);
                if (status) {
                    t_error = status;
                    return 0;
                }
                return 1;
            }
        }
        if (!a[3]) {
            t_error = WSA_IO_INCOMPLETE;
            return 0;
        }
        Sleep(1);
    }
}
HLE_STDCALL(WSACancelOverlappedIO, 1) {
    std::lock_guard<std::mutex> lock(g_lock);
    for (size_t i = 0; i < g_pending.size();) {
        if (g_pending[i].sock == a[0]) {
            Complete(g_pending[i].ovl, WSA_OPERATION_ABORTED, 0);
            g_pending.erase(g_pending.begin() + ptrdiff_t(i));
        } else {
            i++;
        }
    }
    return 0;
}

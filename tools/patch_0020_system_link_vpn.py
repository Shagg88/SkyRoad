"""SDK patch 0020: system link over a VPN or the internet (lessons from COGBox issue 72, HubertFer's Gears 2 work).

- [network] interface_ip: the adapter system link uses. Empty: a Radmin VPN (26.x) or Hamachi (25.x) address if the
  PC has one, else the adapter of the default route, as before. ZeroTier and others: set it.
- With an adapter other than the default route, sockets the game binds to "any" are bound to that adapter, so its
  broadcasts (the system link search) go out on it.
- Every UDP socket may broadcast (SO_BROADCAST); without it a send to 255.255.255.255 fails.
- [network] join_ip takes a list (comma or space separated) of the other players' addresses: a broadcast also goes
  to each, once, never to this PC's own address (everyone can use the same full list). VPNs that drop broadcasts
  (Radmin) need this. The first address is the co-op host as before.
Usage: python patch_0020_system_link_vpn.py <sdk/runtime> [--check]
"""
import sys, pathlib

EDITS = {
    'app/app.h': [
        ('''    std::string join_ip;                   // co-op: a host past the LAN the system link search also asks
''', '''    std::string join_ip;                   // co-op: a host past the LAN the system link search also asks
    std::string interface_ip;              // system link: the adapter's address (patch 0020), empty picks one
'''),
    ],
    'app/settings_list.cpp': [
        ('''         nullptr, nullptr, &s.join_ip, 0, 0, {}, "join_ip"},
''', '''         nullptr, nullptr, &s.join_ip, 0, 0, {}, "join_ip"},
        {"network", "interface_ip", Type::String, "Network adapter address",
         "The address of the network adapter system link uses. Empty picks a Radmin VPN or Hamachi adapter if there "
         "is one, else your normal network. For ZeroTier or another VPN, enter this PC's address on it.",
         nullptr, nullptr, &s.interface_ip, 0, 0, {}, "interface_ip"},
'''),
    ],
    'xdk/xnet.cpp': [
        # the join list
        ('''// the F10 join address, resolved when it changes; 0 for none
uint32_t JoinAddress() {
    static std::mutex m;
    static std::string last;
    static uint32_t address = 0;
    std::string text;
    {
        std::lock_guard<std::recursive_mutex> ui(app::UiLock());
        text = app::Get().join_ip;
    }
    text.erase(0, text.find_first_not_of(" \\t"));
    text.erase(text.find_last_not_of(" \\t") + 1);
    std::lock_guard<std::mutex> lock(m);
    if (text == last) return address;
    last = text;
    address = 0;
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* res = nullptr;
    if (!text.empty() && getaddrinfo(text.c_str(), nullptr, &hints, &res) == 0) {
        address = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr.s_addr;
        freeaddrinfo(res);
    }
    if (!text.empty()) LOGI("xnet: join %s -> %s", text.c_str(), address ? Ip(address).c_str() : "not found");
    return address;
}''', '''uint32_t Resolve(const std::string& name) {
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
        if (c != ',' && c != ';' && c != ' ' && c != '\\t') { name += c; continue; }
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
}'''),
        # the adapter
        ('''uint32_t PrimaryAddress() {
    uint32_t addr = htonl(INADDR_LOOPBACK);''', '''bool g_chosen = false;  // an adapter other than the default route's (patch 0020): binds go to it

// patch 0020: the adapter set in [network] interface_ip, else a Radmin VPN (26.x) or Hamachi (25.x) one; 0 for none
uint32_t ChosenAddress() {
    std::string want;
    {
        std::lock_guard<std::recursive_mutex> ui(app::UiLock());
        want = app::Get().interface_ip;
    }
    want.erase(0, want.find_first_not_of(" \\t"));
    want.erase(want.find_last_not_of(" \\t") + 1);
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
    uint32_t addr = htonl(INADDR_LOOPBACK);'''),
        ('''        LOGI("xnet: %s address %s", g_instance ? "loopback instance" : "LAN", Ip(g_local).c_str());''',
         '''        LOGI("xnet: %s address %s", g_instance ? "loopback instance" : g_chosen ? "chosen adapter" : "LAN",
             Ip(g_local).c_str());'''),
        # broadcasts to every join address, never our own
        ('''        if (uint32_t join = JoinAddress()) {
            also.push_back(d);
            also.back().sin_addr.s_addr = join;
        }''', '''        for (uint32_t join : JoinAddresses()) {
            if (join == g_local) continue;
            also.push_back(d);
            also.back().sin_addr.s_addr = join;
        }'''),
        ('''            for (uint32_t peer : g_public) {
                also.push_back(d);''', '''            for (uint32_t peer : g_public) {
                bool listed = false;
                for (const sockaddr_in& a : also) listed |= a.sin_addr.s_addr == peer;
                if (listed || peer == g_local) continue;
                also.push_back(d);'''),
        # SO_BROADCAST
        ('''        WSAIoctl(s, kUdpConnReset, &off, sizeof(off), nullptr, 0, &ret, nullptr, nullptr);
    }''', '''        WSAIoctl(s, kUdpConnReset, &off, sizeof(off), nullptr, 0, &ret, nullptr, nullptr);
        BOOL bcast = TRUE;  // patch 0020: a system link search is a broadcast
        ::setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bcast), sizeof(bcast));
    }'''),
        # bind to the chosen adapter
        ('''    if (g_instance && at.sin_addr.s_addr == INADDR_ANY) at.sin_addr.s_addr = g_local;''',
         '''    Init();
    if ((g_instance || g_chosen) && at.sin_addr.s_addr == INADDR_ANY) at.sin_addr.s_addr = g_local;'''),
    ],
}


def main():
    root = pathlib.Path(sys.argv[1])
    check = '--check' in sys.argv
    ok = True
    out = {}
    for name, edits in EDITS.items():
        f = root / name
        raw = f.read_bytes().decode('utf-8')
        crlf = '\r\n' in raw
        text = raw.replace('\r\n', '\n')
        for old, new in edits:
            n = text.count(old)
            print(f'{name}: {n} match: {old.strip().splitlines()[0][:70]}')
            ok &= n == 1
            text = text.replace(old, new)
        out[f] = (text.replace('\n', '\r\n') if crlf else text).encode('utf-8')
    if not ok:
        sys.exit(1)
    if not check:
        for f, b in out.items():
            f.write_bytes(b)
    print('check only, nothing written' if check else 'written')


if __name__ == '__main__':
    main()

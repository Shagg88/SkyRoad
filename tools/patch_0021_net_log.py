"""SDK patch 0021: XBE_NET_LOG=1 logs every system link datagram (port, size, first 48 bytes), up to 6000 lines.
For job 104: where a Japanese and a US copy stop understanding each other at match load.
Usage: python patch_0021_net_log.py <sdk/runtime> [--check]
"""
import sys, pathlib

EDITS = [
    ('''// one datagram into guest buffers: bytes, or -1 with err
int Recv(''', '''// patch 0021: XBE_NET_LOG=1 writes every datagram (direction, socket port, peer, size, first 48 bytes)
void NetLog(const char* dir, uint32_t sock, const sockaddr_in& peer, const uint8_t* data, int len) {
    static const bool on = std::getenv("XBE_NET_LOG") != nullptr;
    static std::atomic<int> lines{0};
    if (!on || len < 0 || lines.fetch_add(1) >= 6000) return;
    char hex[3 * 48 + 1] = {};
    int n = std::min(len, 48);
    for (int i = 0; i < n; i++) std::snprintf(hex + 3 * i, 4, "%02X ", data[i]);
    LOGR("net: %s %X %s %d: %s", dir, sock, Addr(peer).c_str(), len, hex);
}

// one datagram into guest buffers: bytes, or -1 with err
int Recv('''),
    ('''    if (done < n) LOG_FIRST(10, "xnet: %d byte datagram cut to %d", n, done);''',
     '''    if (done < n) LOG_FIRST(10, "xnet: %d byte datagram cut to %d", n, done);
    NetLog("in ", sock, src, buf.data(), n);'''),
    ('''    int n = SendOnce(s, data, len, to);
    if (n < 0) LOG_FIRST''', '''    int n = SendOnce(s, data, len, to);
    if (to) NetLog("out", sock, *to, data, len);
    else { sockaddr_in none{}; NetLog("out", sock, none, data, len); }
    if (n < 0) LOG_FIRST'''),
]


def main():
    f = pathlib.Path(sys.argv[1]) / 'xdk/xnet.cpp'
    check = '--check' in sys.argv
    raw = f.read_bytes().decode('utf-8')
    crlf = '\r\n' in raw
    text = raw.replace('\r\n', '\n')
    ok = True
    for old, new in EDITS:
        n = text.count(old)
        print(f'xnet.cpp: {n} match: {old.strip().splitlines()[0][:70]}')
        ok &= n == 1
        text = text.replace(old, new)
    if '#include <atomic>' not in text:
        text = text.replace('#include <array>\n', '#include <array>\n#include <atomic>\n', 1)
    if not ok:
        sys.exit(1)
    if not check:
        f.write_bytes((text.replace('\n', '\r\n') if crlf else text).encode('utf-8'))
    print('check only, nothing written' if check else 'written')


if __name__ == '__main__':
    main()

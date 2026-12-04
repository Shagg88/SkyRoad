// SkyRoad's launcher: what its buttons do. Each is the C# launcher's (the old Launcher.cs, before 2026-11-29) carried over with
// its reviews' fixes: updates (journalled, undone if stopped part way), the AI upscaler's download, save backups,
// problem reports (names and addresses taken out), What's new, Add to Steam, mods, Online's join codes and STUN, the
// game's disc dropped on the window, and the game's own pictures read from its menu.bin. Nothing is ever deleted: what
// is replaced goes to _old-files.
#include <winsock2.h>
#include <ws2tcpip.h>

#include "launcher.h"

#include <bcrypt.h>
#include <objbase.h>
#include <tlhelp32.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <SDL3/SDL_clipboard.h>   // the report's issue text

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <thread>
#include <tuple>

namespace {
const char* kUpdateRepo = "Shagg88/SkyRoad";
const char* kSevenZrUrl = "https://github.com/ip7z/7zip/releases/download/26.06/7zr.exe";
const char* kSevenZrSha = "e80db2dad715a6c5adabe292d31ed54e11f4e9b99ca349827b50573b175891bc";   // 7-Zip 26.06's 7zr.exe
// what an update never touches: the player's own files and folders
const char* kKeep[] = {"settings.toml", "launcher.ini", "launcher_version.txt", "logs", "textures", "out", "games", "assets",
                       "game-jp", "game-us", "Reports", "Backups", "CrashDumps", "Screenshots", "shadercache", "realesrgan",
                       "vcomp140.dll", "launcher_language.txt", "launcher_notice.txt", "play_time.txt", "mods", "subtitles",
                       "_old-files", "_update", "work", "jobs"};
const char* kRealEsrganZip = "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip";
const char* kRealEsrganSha = "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d";
const char* kNcnnZip = "https://github.com/Tencent/ncnn/releases/download/20261020/ncnn-20261020-windows-vs2022-shared.zip";
const char* kNcnnSha = "7f39107af5ee4c1e657b8fd01e8b3cad6c0ab7fdbb0713532f01937134285b3d";
const char* kSavesMarker = "crimson-skies-save-backup.txt";

bool IEq(const std::string& a, const std::string& b) { return Lower(a) == Lower(b); }
bool StartsWithI(const std::string& s, const std::string& p) { return s.size() >= p.size() && IEq(s.substr(0, p.size()), p); }
std::vector<std::string> Split(const std::string& s, char c) {
    std::vector<std::string> r;
    std::string cur;
    for (char ch : s) {
        if (ch == c) { r.push_back(cur); cur.clear(); }
        else cur += ch;
    }
    r.push_back(cur);
    return r;
}

// ---- JSON, only as much as GitHub's release list needs
std::string JsonText(const std::string& json, const std::string& key, size_t from, size_t* end = nullptr) {
    size_t k = json.find("\"" + key + "\"", from);
    if (k == std::string::npos) return "";
    size_t i = json.find(':', k);
    if (i == std::string::npos) return "";
    for (i++; i < json.size() && std::isspace((unsigned char)json[i]); i++) {}
    if (i >= json.size() || json[i] != '"') return "";
    std::string o;
    for (i++; i < json.size(); i++) {
        char ch = json[i];
        if (ch == '"') { if (end) *end = i; return o; }
        if (ch != '\\' || i + 1 >= json.size()) { o += ch; continue; }
        char e = json[++i];
        if (e == 'n') o += '\n';
        else if (e == 'r') {}
        else if (e == 't') o += '\t';
        else if (e == 'u' && i + 4 < json.size()) {
            unsigned cp = unsigned(std::stoul(json.substr(i + 1, 4), nullptr, 16));
            i += 4;
            if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < json.size() && json[i + 1] == '\\' && json[i + 2] == 'u') {
                unsigned lo = unsigned(std::stoul(json.substr(i + 3, 4), nullptr, 16));
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                i += 6;
            }
            std::wstring w;
            if (cp >= 0x10000) { w += wchar_t(0xD800 + ((cp - 0x10000) >> 10)); w += wchar_t(0xDC00 + ((cp - 0x10000) & 0x3FF)); }
            else w += wchar_t(cp);
            o += U(w);
        } else o += e;
    }
    return "";
}

// "v1.2.10" against "1.2.9": the numbers first; with the same numbers one without a suffix ("-beta") is newer
int CompareVersions(std::string a, std::string b) {
    while (!a.empty() && (a[0] == 'v' || a[0] == 'V')) a.erase(a.begin());
    while (!b.empty() && (b[0] == 'v' || b[0] == 'V')) b.erase(b.begin());
    const size_t da = a.find('-'), db = b.find('-');
    auto x = Split(a.substr(0, da), '.'), y = Split(b.substr(0, db), '.');
    for (size_t i = 0; i < std::max(x.size(), y.size()); i++) {
        const int p = i < x.size() ? atoi(x[i].c_str()) : 0, q = i < y.size() ? atoi(y[i].c_str()) : 0;
        if (p != q) return p < q ? -1 : 1;
    }
    if (da == std::string::npos && db == std::string::npos) return 0;
    if (da == std::string::npos) return 1;
    if (db == std::string::npos) return -1;
    return a.substr(da).compare(b.substr(db));
}

fs::path Journal() { return Root() / "_update" / "journal.txt"; }
bool Kept(const std::string& rel) {
    if (IEq(rel, "realesrgan\\live_list.txt")) return false;   // shipped, so updated
    const std::string first = rel.substr(0, rel.find('\\'));
    if (StartsWithI(first, "hdd")) return true;   // hdd, hdd2, hdd-before-restore-..., hdd.restoring-...
    for (const char* k : kKeep) if (IEq(first, k)) return true;
    return false;
}
bool BadName(const std::string& part) {
    if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ') return true;
    if (part.find_first_of("<>:\"|?*") != std::string::npos) return true;
    for (char c : part) if ((unsigned char)c < 32) return true;
    std::string stem = Lower(part.substr(0, part.find('.')));
    static const char* dev[] = {"con", "prn", "aux", "nul"};
    for (const char* d : dev) if (stem == d) return true;
    if ((stem.rfind("com", 0) == 0 || stem.rfind("lpt", 0) == 0) && stem.size() == 4 && std::isdigit((unsigned char)stem[3])) return true;
    return false;
}
// (to-do 2026-12-03) checked: a step whose line didn't reach the disk isn't taken, the update stops and is put back
void JournalLine(HANDLE j, const std::string& line) {
    const std::string l = line + "\n";
    DWORD put = 0;
    if (!WriteFile(j, l.data(), DWORD(l.size()), &put, nullptr) || put != l.size() || !FlushFileBuffers(j))
        throw std::runtime_error(Ts("the update's record couldn't be written to the disk"));
}
bool MoveAside(const fs::path& target, const fs::path& aside) {
    std::error_code ec;
    fs::create_directories(aside.parent_path(), ec);
    return MoveFileExW(target.c_str(), aside.c_str(), MOVEFILE_WRITE_THROUGH) != 0;
}
// an update the journal says isn't done, undone; each step only where it shows on disk. True when something was put back
bool UndoUpdate() {
    const fs::path journal = Journal();
    HANDLE held = CreateFileW(journal.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (held == INVALID_HANDLE_VALUE) return false;   // none, or another launcher is installing
    std::string text;
    char buf[65536];
    DWORD got = 0;
    // (to-do 2026-12-03) a read that fails is not the end of the file: nothing is moved, the record stays for the
    // next start (an update finished up to "done" must not be undone because one read failed)
    for (;;) {
        if (!::ReadFile(held, buf, sizeof buf, &got, nullptr)) {
            const DWORD why = GetLastError();
            CloseHandle(held);
            throw std::runtime_error(Ts("its record couldn't be read, error ") + std::to_string(why) + Ts("; nothing was moved"));
        }
        if (!got) break;
        text.append(buf, got);
    }
    auto parts = Split(text, '\n');
    std::vector<std::string> steps(parts.begin(), parts.end() - 1);   // a line cut off by a power cut: left out
    for (auto& s : steps) if (!s.empty() && s.back() == '\r') s.pop_back();
    const bool done = !steps.empty() && steps.back() == "done";
    bool changed = false;
    int failed = 0;
    const std::string stamp = Stamp();
    if (!done) {
        const fs::path aside = Root() / "_old-files" / W("update-undone-" + stamp);
        std::error_code ec;
        for (size_t i = steps.size(); i-- > 0;) {
            auto p = Split(steps[i], '|');
            if (p.size() < 2 || p[1].empty() || p[1].find("..") != std::string::npos) continue;
            const fs::path target = Root() / W(p[1]);
            if (p[0] == "replaced" && p.size() >= 3) {
                const fs::path backup = Root() / W(p[2]);
                if (!fs::exists(backup, ec)) continue;
                if (fs::exists(target, ec) && !MoveAside(target, aside / W(p[1]))) { failed++; continue; }
                if (!MoveFileExW(backup.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH)) { failed++; continue; }
                changed = true;
            } else if (p[0] == "added" && fs::exists(target, ec)) {
                if (!MoveAside(target, aside / W(p[1]))) { failed++; continue; }
                changed = true;
            }
        }
    }
    CloseHandle(held);
    // (review) a step that couldn't be undone (a file held open): the journal stays, so the next start tries again
    if (failed) throw std::runtime_error(std::to_string(failed) + Ts(" files are in use"));
    const fs::path to = Unused(journal.parent_path(), "journal.txt." + stamp, done ? ".done" : ".undone");
    MoveFileExW(journal.c_str(), to.c_str(), 0);
    return changed;
}
// the release's files under one top folder (SkyRoad\...) or as they are; where each goes. Throws a reason
struct Item { fs::path from; std::string rel; };
std::vector<Item> ReleaseFiles(const fs::path& raw) {
    std::vector<std::string> names;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(raw, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) throw std::runtime_error(Ts("the download couldn't be read"));
        const DWORD a = GetFileAttributesW(it->path().c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT)) throw std::runtime_error(Ts("the download has a link in it"));
        if (it->is_regular_file(ec)) names.push_back(PathText(fs::relative(it->path(), raw, ec)));
    }
    if (names.empty()) throw std::runtime_error(Ts("the download is empty"));
    std::string top;
    const size_t s0 = names[0].find('\\');
    if (s0 != std::string::npos) {
        top = names[0].substr(0, s0 + 1);
        for (const auto& n : names) if (n.rfind(top, 0) != 0) { top.clear(); break; }
    }
    std::set<std::string> seen;
    std::vector<Item> r;
    for (const auto& n : names) {
        const std::string rel = n.substr(top.size());
        for (const auto& part : Split(rel, '\\'))
            if (BadName(part)) throw std::runtime_error(Ts("the download has a file name Windows can't hold: ") + rel);
        if (!seen.insert(Lower(rel)).second) throw std::runtime_error(Ts("the download has the same file twice: ") + rel);
        if (Kept(rel)) continue;
        r.push_back({raw / W(n), rel});
    }
    return r;
}
fs::path SevenZr(Job& job) {
    const fs::path dir = Root() / "_update";
    std::error_code ec;
    fs::create_directories(dir, ec);
    const fs::path exe = dir / "7zr-26.06.exe";
    if (fs::exists(exe, ec)) {
        if (Sha256File(exe) == kSevenZrSha) return exe;
        MoveFileExW(exe.c_str(), Unused(dir, "7zr-26.06.exe.unmatched", "").c_str(), 0);   // not 7-Zip's: aside, never run
    }
    const fs::path part = Unused(dir, "7zr-26.06", ".exe.part");
    std::string err;
    job.Say(Ts("Getting 7-Zip's unpacker..."));
    if (!HttpDownload(kSevenZrUrl, part, [&](uint64_t, uint64_t) { return !job.cancel; }, err)) throw std::runtime_error(err);
    if (Sha256File(part) != kSevenZrSha) throw std::runtime_error(Ts("7-Zip's unpacker didn't download as published (its checksum differs)"));
    MoveFileExW(part.c_str(), exe.c_str(), 0);
    return exe;
}
// a zip unpacked whole into dir (each name checked first); throws a reason
void UnpackZip(const fs::path& zip, const fs::path& dir) {
    std::vector<std::pair<std::string, uint64_t>> entries;
    std::string err;
    if (!ZipList(zip, entries, err)) throw std::runtime_error(err);
    for (const auto& [name, size] : entries) {
        if (name.empty() || name.back() == '/') continue;
        for (const auto& part : Split(name, '/')) if (BadName(part)) throw std::runtime_error(Ts("the download has a file name Windows can't hold: ") + name);
        std::string rel = name;
        std::replace(rel.begin(), rel.end(), '/', '\\');
        if (!ZipExtract(zip, name, dir / W(rel), err)) throw std::runtime_error(err);
    }
}
void InstallUpdate(const Release& rel, const fs::path& archive, Job& job) {
    const std::string when = Stamp("%Y%m%d%H%M%S");
    const fs::path raw = Root() / "_update" / W("unpacked-" + rel.tag + "-" + when);
    const fs::path stage = Root() / "_update" / W("staging-" + rel.tag + "-" + when);
    std::error_code ec;
    fs::create_directories(raw, ec);
    job.Say(Ts("Unpacking..."));
    if (Lower(archive.extension().string()) == ".7z") {
        const fs::path sz = SevenZr(job);
        std::string out;
        const int c = RunHidden(sz.wstring(), L"x -y -bso0 -bsp0 \"-o" + raw.wstring() + L"\" \"" + archive.wstring() + L"\"", raw, &out, 600000);
        if (c != 0) throw std::runtime_error(Ts("7-Zip couldn't unpack it (") + std::to_string(c) + ")");
    } else {
        UnpackZip(archive, raw);
    }
    std::vector<std::string> moves;
    for (const Item& it : ReleaseFiles(raw)) {
        const fs::path to = stage / W(it.rel);
        fs::create_directories(to.parent_path(), ec);
        if (!MoveFileExW(it.from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) throw std::runtime_error(Ts("the download couldn't be set out: ") + it.rel);
        FlushFile(to);
        moves.push_back(it.rel);
    }
    job.Say(Ts("Installing..."));
    const std::string oldDir = "_old-files\\update-" + rel.tag;
    HANDLE j = CreateFileW(Journal().c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_FLAG_WRITE_THROUGH, nullptr);
    if (j == INVALID_HANDLE_VALUE) throw std::runtime_error(Ts("An earlier update isn't finished: start the launcher again and it will be undone first."));
    bool finished = false;
    bool allIn = false;   // (review) every file in place: a "done" line that failed may still be on the disk
    try {
        for (const std::string& r : moves) {
            const fs::path target = Root() / W(r);
            if (fs::exists(target, ec)) {
                const std::string backupRel = oldDir + "\\" + r;
                const fs::path backup = Root() / W(backupRel);
                fs::create_directories(backup.parent_path(), ec);
                if (fs::exists(backup, ec)) MoveFileExW(backup.c_str(), (backup.wstring() + L"." + std::to_wstring(GetTickCount64())).c_str(), 0);
                JournalLine(j, "replaced|" + r + "|" + backupRel);   // written before the step
                if (!MoveFileExW(target.c_str(), backup.c_str(), MOVEFILE_WRITE_THROUGH))   // the running launcher can be moved too
                    throw std::runtime_error(Ts("a file is in use: ") + r);
            } else {
                JournalLine(j, "added|" + r);
                fs::create_directories(target.parent_path(), ec);
            }
            if (!MoveFileExW((stage / W(r)).c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH)) throw std::runtime_error(Ts("a file couldn't be put in place: ") + r);
        }
        allIn = true;
        JournalLine(j, "done");
        finished = true;   // (review) all in: nothing after this undoes it
        CloseHandle(j);
        MoveFileExW(Journal().c_str(), Unused(Journal().parent_path(), "journal.txt." + Stamp(), ".done").c_str(), 0);
    } catch (const std::exception& e) {
        if (!finished) {
            CloseHandle(j);
            // (review) the "done" line's write failed after every file was in: if it is there all the same, recovery
            // undoes nothing and the new version stands; that is a finished update, not a failed one
            if (allIn) {
                bool undone = true;
                try { undone = UndoUpdate(); } catch (...) {}
                if (!undone && !UpdatePending()) return;
            }
            try { UndoUpdate(); }   // what was swapped in, put back now
            catch (const std::exception& u) {
                throw std::runtime_error(std::string(e.what()) + Ts("; it couldn't all be put back yet (") + u.what() + Ts("): the launcher finishes putting it back the next time it starts"));
            }
            throw;
        }
    }
}

// ---- the game's pictures from menu.bin: DXT1 / DXT5 to RGBA
bool DecodeDxt(const uint8_t* d, size_t len, int w, int h, bool dxt5, std::vector<uint8_t>& px) {
    const int bw = (w + 3) / 4, bh = (h + 3) / 4, bs = dxt5 ? 16 : 8;
    if (size_t(bw) * bh * bs > len) return false;
    px.assign(size_t(w) * h * 4, 0);
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++) {
            const uint8_t* b = d + (size_t(by) * bw + bx) * bs;
            const uint8_t* cb = dxt5 ? b + 8 : b;
            const int c0 = cb[0] | cb[1] << 8, c1 = cb[2] | cb[3] << 8;
            int col[4][3];
            for (int k = 0; k < 2; k++) {
                const int c = k ? c1 : c0;
                col[k][0] = (c >> 11 & 31) * 255 / 31; col[k][1] = (c >> 5 & 63) * 255 / 63; col[k][2] = (c & 31) * 255 / 31;
            }
            const bool four = dxt5 || c0 > c1;
            for (int k = 0; k < 3; k++) {
                col[2][k] = four ? (2 * col[0][k] + col[1][k]) / 3 : (col[0][k] + col[1][k]) / 2;
                col[3][k] = four ? (col[0][k] + 2 * col[1][k]) / 3 : 0;
            }
            int alpha[8] = {};
            uint64_t abits = 0;
            if (dxt5) {
                alpha[0] = b[0]; alpha[1] = b[1];
                if (alpha[0] > alpha[1]) for (int i = 1; i < 7; i++) alpha[i + 1] = ((7 - i) * alpha[0] + i * alpha[1]) / 7;
                else { for (int i = 1; i < 5; i++) alpha[i + 1] = ((5 - i) * alpha[0] + i * alpha[1]) / 5; alpha[6] = 0; alpha[7] = 255; }
                for (int i = 0; i < 6; i++) abits |= uint64_t(b[2 + i]) << (8 * i);
            }
            const uint32_t bits = uint32_t(cb[4] | cb[5] << 8 | cb[6] << 16 | uint32_t(cb[7]) << 24);
            for (int i = 0; i < 16; i++) {
                const int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                if (x >= w || y >= h) continue;
                const int ix = int(bits >> (2 * i) & 3);
                const int a = dxt5 ? alpha[abits >> (3 * i) & 7] : (!four && ix == 3 ? 0 : 255);
                uint8_t* o = &px[(size_t(y) * w + x) * 4];
                o[0] = uint8_t(col[ix][0]); o[1] = uint8_t(col[ix][1]); o[2] = uint8_t(col[ix][2]); o[3] = uint8_t(a);
            }
        }
    return true;
}

uint32_t RdU32(const std::string& d, size_t o) { uint32_t v; memcpy(&v, d.data() + o, 4); return v; }
uint16_t RdU16(const std::string& d, size_t o) { uint16_t v; memcpy(&v, d.data() + o, 2); return v; }

// ---- reports: user and PC names and internet addresses taken out (as Scrub)
bool WordChar(unsigned char c) { return std::isalnum(c) || c == '_' || c >= 0x80; }
std::string ReplaceWord(const std::string& text, const std::string& word, const std::string& with) {
    if (word.size() < 4) return text;
    std::string o;
    const std::string lt = Lower(text), lw = Lower(word);
    size_t i = 0;
    for (size_t k; (k = lt.find(lw, i)) != std::string::npos;) {
        const bool before = k > 0 && WordChar((unsigned char)text[k - 1]);
        const bool after = k + word.size() < text.size() && WordChar((unsigned char)text[k + word.size()]);
        o += text.substr(i, k - i);
        o += before || after ? text.substr(k, word.size()) : with;
        i = k + word.size();
    }
    return o + text.substr(i);
}
std::string ReplaceAllI(const std::string& text, const std::string& what, const std::string& with) {
    if (what.empty()) return text;
    std::string o;
    const std::string lt = Lower(text), lw = Lower(what);
    size_t i = 0;
    for (size_t k; (k = lt.find(lw, i)) != std::string::npos; i = k + what.size()) o += text.substr(i, k - i) + with;
    return o + text.substr(i);
}
// the folder name after Users\ or /home/ (any user), as <user>
std::string ScrubHomes(const std::string& t) {
    std::string o;
    const std::string lt = Lower(t);
    size_t i = 0;
    while (i < t.size()) {
        size_t best = std::string::npos, mlen = 0;
        for (const char* m : {"\\users\\", "/users/", "\\documents and settings\\", "/home/"}) {
            size_t k = lt.find(m, i);
            if (k < best) { best = k; mlen = strlen(m); }
        }
        if (best == std::string::npos) break;
        const size_t s = best + mlen;
        size_t e = s;
        while (e < t.size() && !strchr("\\/:*?\"<>|\r\n\t[](),;'", t[e])) e++;
        o += t.substr(i, s - i);
        o += e > s ? "<user>" : "";
        i = e;
    }
    return o + t.substr(i);
}
bool LocalV4(int a, int b) {
    return a == 10 || a == 127 || (a == 192 && b == 168) || (a == 172 && b >= 16 && b <= 31) || a == 0 || (a == 169 && b == 254) ||
           a == 255 || (a >= 224 && a <= 239);
}
std::string ScrubAddresses(const std::string& t) {
    std::string o;
    size_t i = 0;
    while (i < t.size()) {
        if (std::isdigit((unsigned char)t[i]) && (i == 0 || (!std::isdigit((unsigned char)t[i - 1]) && t[i - 1] != '.'))) {
            int parts[4], n = 0;
            size_t j = i;
            bool ok = true;
            while (n < 4) {
                size_t s = j;
                int v = 0;
                while (j < t.size() && std::isdigit((unsigned char)t[j]) && j - s < 3) v = v * 10 + (t[j++] - '0');
                if (j == s || v > 255) { ok = false; break; }
                parts[n++] = v;
                if (n < 4) { if (j < t.size() && t[j] == '.') j++; else { ok = false; break; } }
            }
            if (ok && n == 4 && !(j < t.size() && (std::isdigit((unsigned char)t[j]) || (t[j] == '.' && j + 1 < t.size() && std::isdigit((unsigned char)t[j + 1]))))) {
                o += LocalV4(parts[0], parts[1]) ? t.substr(i, j - i) : "<address>";
                i = j;
                continue;
            }
        }
        // global IPv6 (2xxx: / 3xxx:)
        if ((t[i] == '2' || t[i] == '3') && (i == 0 || (!std::isxdigit((unsigned char)t[i - 1]) && t[i - 1] != ':'))) {
            size_t j = i;
            int colons = 0;
            while (j < t.size() && (std::isxdigit((unsigned char)t[j]) || t[j] == ':')) colons += t[j++] == ':';
            if (colons >= 2 && j - i >= 6 && t[i + 4] == ':') { o += "<address>"; i = j; continue; }
        }
        o += t[i++];
    }
    return o;
}
std::string Scrub(std::string t) {
    wchar_t prof[MAX_PATH] = {};
    DWORD n = MAX_PATH;
    if (GetEnvironmentVariableW(L"USERPROFILE", prof, n)) {
        std::string p = U(prof);
        if (p.size() > 3) {
            t = ReplaceAllI(t, p, "C:\\Users\\<user>");
            std::string slash = p;
            std::replace(slash.begin(), slash.end(), '\\', '/');
            t = ReplaceAllI(t, slash, "C:/Users/<user>");
            wchar_t sh[MAX_PATH] = {};
            if (GetShortPathNameW(prof, sh, MAX_PATH) && U(sh) != p) t = ReplaceAllI(t, U(sh), "C:\\Users\\<user>");
        }
    }
    t = ScrubHomes(t);
    for (const char* v : {"USERNAME", "COMPUTERNAME", "USERDOMAIN"}) t = ReplaceWord(t, Env(v), "<user>");
    // "OneDrive - Company"
    for (size_t k = 0; (k = t.find("OneDrive - ", k)) != std::string::npos;) {
        size_t s = k + 11, e = s;
        while (e < t.size() && !strchr("\\/:*?\"<>|\r\n", t[e])) e++;
        t.replace(s, e - s, "<organisation>");
        k = s;
    }
    return ScrubAddresses(t);
}
std::string ReadTextTail(const fs::path& f) {
    std::string s;
    if (!ReadFile(f, s, size_t(4) << 20)) throw std::runtime_error("unreadable");
    std::error_code ec;
    const bool cut = fs::file_size(f, ec) > (uint64_t(4) << 20);
    size_t from = 0;
    while (cut && from < 3 && from < s.size() && ((unsigned char)s[from] & 0xC0) == 0x80) from++;
    s = s.substr(from);
    if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB) s = s.substr(3);
    return cut ? "[... the start of this file left out: it was over 4 MB]\n" + s : s;
}
std::string PcDescription() {
    std::ostringstream o;
    o << "Crimson Skies problem report, " << Stamp("%Y-%m-%d %H:%M") << "\r\n";
    std::string winName = "Windows";
    HKEY k;
    if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", 0, KEY_READ, &k)) {
        wchar_t b[64] = {};
        DWORD len = sizeof b - sizeof(wchar_t);
        if (!RegQueryValueExW(k, L"CurrentBuildNumber", nullptr, nullptr, reinterpret_cast<BYTE*>(b), &len))
            winName = (_wtoi(b) >= 22000 ? "Windows 11" : "Windows 10") + std::string(" (build ") + U(b) + ")";
        RegCloseKey(k);
    }
    o << "Windows: " << winName << ", 64-bit" << (OnWine() ? ", under Wine / Proton / CrossOver" : "") << "\r\n";
    if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &k)) {
        wchar_t b[256] = {};
        DWORD len = sizeof b - sizeof(wchar_t);
        if (!RegQueryValueExW(k, L"ProcessorNameString", nullptr, nullptr, reinterpret_cast<BYTE*>(b), &len))
            o << "Processor: " << Trim(U(b)) << ", " << std::thread::hardware_concurrency() << " threads\r\n";
        RegCloseKey(k);
    }
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    if (GlobalMemoryStatusEx(&m)) { char b[32]; snprintf(b, sizeof b, "%.1f", double(m.ullTotalPhys >> 20) / 1024.0); o << "Memory: " << b << " GB\r\n"; }
    std::set<std::string> seen;
    for (DWORD i = 0;; i++) {
        DISPLAY_DEVICEW dd{};
        dd.cb = sizeof dd;
        if (!EnumDisplayDevicesW(nullptr, i, &dd, 0)) break;
        if (seen.insert(U(dd.DeviceString)).second) o << "Graphics: " << U(dd.DeviceString) << "\r\n";
    }
    o << "Screen: " << GetSystemMetrics(SM_CXSCREEN) << "x" << GetSystemMetrics(SM_CYSCREEN) << " (main)\r\n";
    o << "Launcher folder: " << PathText(Root()) << "\r\n";
    std::vector<std::string> notes;
    if (Get("graphics", "renderer", "0") == "1") notes.push_back("Vulkan");
    const std::string up = Get("graphics", "upscaler", "0");
    if (up != "0" && up != "3") notes.push_back("upscaler " + up);
    const std::string fg = Get("graphics", "frame_generation", "off");
    if (fg != "off" && fg != "0" && fg != "false") notes.push_back("frame generation");
    if (Get("graphics", "live_upscale", "false") == "true") notes.push_back("live AI upscaling");
    const std::string hu = Trim(Get("network", "host_upload", "0"));
    if (!hu.empty() && hu != "0") notes.push_back("host upload " + hu);
    if (Get("network", "us_compatible", "false") == "true") notes.push_back("play with the US version");
    std::string joined;
    for (const auto& s : notes) joined += (joined.empty() ? "" : ", ") + s;
    o << "Settings worth knowing: " << (joined.empty() ? "none" : joined) << "\r\n";
    return o.str();
}
// the addresses in a settings file, taken out (friends' and this PC's)
std::string ScrubSettings(const std::string& t) {
    std::istringstream in(t);
    std::string l, o;
    while (std::getline(in, l)) {
        const size_t eq = l.find('=');
        if (eq != std::string::npos) {
            const std::string key = Lower(Trim(l.substr(0, eq)));
            if (key == "join_ip" || key == "interface_ip" || key == "online_join" ||
                (key.size() > 3 && key.substr(key.size() - 3) == "_ip") || key.find("address") != std::string::npos)
                l = l.substr(0, eq + 1) + " \"<removed>\"";
        }
        o += l + "\n";
    }
    return o;
}

// ---- Steam's shortcuts.vdf (binary): read whole, changed, written beside, put in place
struct Vdf { std::string key; uint8_t type = 0; std::string str; int32_t i = 0; uint64_t u64 = 0; std::vector<Vdf> kids; };
struct VdfReader {
    const std::string& d;
    size_t p = 0;
    uint8_t Byte() { if (p >= d.size()) throw std::runtime_error("cut short"); return uint8_t(d[p++]); }
    std::string Str() { size_t e = d.find('\0', p); if (e == std::string::npos) throw std::runtime_error("cut short"); std::string s = d.substr(p, e - p); p = e + 1; return s; }
    std::vector<Vdf> List() {
        std::vector<Vdf> l;
        for (;;) {
            const uint8_t t = Byte();
            if (t == 8) return l;
            Vdf n;
            n.type = t;
            n.key = Str();
            if (t == 0) n.kids = List();
            else if (t == 1) n.str = Str();
            else if (t == 2) { if (p + 4 > d.size()) throw std::runtime_error("cut short"); memcpy(&n.i, d.data() + p, 4); p += 4; }
            else if (t == 7) { if (p + 8 > d.size()) throw std::runtime_error("cut short"); memcpy(&n.u64, d.data() + p, 8); p += 8; }
            else throw std::runtime_error("type " + std::to_string(t));
            l.push_back(std::move(n));
        }
    }
};
void VdfWrite(std::string& o, const std::vector<Vdf>& l) {
    for (const Vdf& n : l) {
        o += char(n.type);
        o += n.key;
        o += '\0';
        if (n.type == 0) VdfWrite(o, n.kids);
        else if (n.type == 1) { o += n.str; o += '\0'; }
        else if (n.type == 2) o.append(reinterpret_cast<const char*>(&n.i), 4);
        else o.append(reinterpret_cast<const char*>(&n.u64), 8);
    }
    o += char(8);
}
uint32_t Crc32(const std::string& s) {
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned char b : s) { c ^= b; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); }
    return ~c;
}
fs::path SelfExe() {
    wchar_t b[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, b, DWORD(std::size(b)));
    return fs::path(std::wstring(b, n));
}

// ---- Online: join codes
const char* kCodeAlphabet = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";   // 32 symbols: no 0/O, 1/I
uint8_t CodeCheck(const uint8_t b[4]) {
    int c = 0x5A;
    for (int i = 0; i < 4; i++) c = ((c * 31) + b[i] + i * 7) & 0xFF;
    return uint8_t(c);
}
}  // namespace

// ===============================================================================================================
// updates
bool UpdatePending() { std::error_code ec; return fs::exists(Journal(), ec); }
bool NewerRelease(Release& r) {
    if (AppVersion() == "dev") return false;
    std::string json;
    if (!HttpGet(std::string("https://api.github.com/repos/") + kUpdateRepo + "/releases/latest", json, 10000)) return false;
    const std::string tag = JsonText(json, "tag_name", 0);
    if (tag.empty() || tag.size() > 40) return false;
    for (char c : tag) if (!std::isalnum((unsigned char)c) && c != '.' && c != '_' && c != '-') return false;
    if (CompareVersions(tag, AppVersion()) <= 0) return false;
    std::vector<std::string> urls;
    for (size_t at = 0;;) {
        const size_t k = json.find("\"browser_download_url\"", at);
        if (k == std::string::npos) break;
        const std::string u = JsonText(json, "browser_download_url", k);
        if (!u.empty()) urls.push_back(u);
        at = k + 1;
    }
    for (const char* ext : {".7z", ".zip"})   // the archive with its own .sha256 beside it
        for (const auto& u : urls)
            if (u.size() > strlen(ext) && IEq(u.substr(u.size() - strlen(ext)), ext) && std::find(urls.begin(), urls.end(), u + ".sha256") != urls.end()) {
                r = {tag, u, u + ".sha256"};
                return true;
            }
    return false;
}
void RunUpdate(const Release& rel) {
    if (GameRunning()) { Message(T("Update"), T("Close the game first.")); return; }
    if (UpdatePending()) { Message(T("Update"), T("An earlier update isn't finished: start the launcher again and it will be undone first.")); return; }
    auto failed = std::make_shared<std::string>();
    auto ok = std::make_shared<bool>(false);
    RunJob(T("Update"), true, [rel, failed, ok](Job& job) {
        try {
            const fs::path dir = Root() / "_update";
            std::error_code ec;
            fs::create_directories(dir, ec);
            const bool sz = IEq(rel.archive.substr(rel.archive.size() - 3), ".7z");
            const fs::path file = Unused(dir, "update-" + rel.tag, sz ? ".7z" : ".zip");
            std::string err;
            if (!HttpDownload(rel.archive, file, [&](uint64_t d, uint64_t t) {
                    job.Say(Ts("Downloading..."), t ? int(d * 100 / t) : -1);
                    return !job.cancel.load();
                }, err)) throw std::runtime_error(err);
            std::string want;
            if (!HttpGet(rel.sha, want, 15000)) throw std::runtime_error(Ts("the checksum couldn't be fetched"));
            if (want.size() >= 3 && (unsigned char)want[0] == 0xEF) want = want.substr(3);
            want = Lower(Trim(want).substr(0, Trim(want).find_first_of(" \t\r\n")));
            if (want.size() != 64 || Sha256File(file) != want) throw std::runtime_error(Ts("the download isn't the published file (its checksum differs)"));
            InstallUpdate(rel, file, job);
            *ok = true;
        } catch (const std::exception& e) {
            *failed = e.what();
        }
    }, [failed, ok]() {
        if (*ok) { ReopenLauncher(); return; }
        if (UpdatePending()) {   // files still part swapped: the launcher starts again and puts them back first
            Message(T("Update"), Ts("The update couldn't be installed: ") + *failed);
            ReopenLauncher();
            return;
        }
        Message(T("Update"), Ts("The update couldn't be installed: ") + *failed + Ts("\n\nNothing changed: this is still the version you had."));
    });
}
bool UndoUnfinishedUpdate(std::string& note) {
    if (!UpdatePending()) return false;
    try {
        if (!UndoUpdate()) return false;
        note = Ts("The last update stopped before it finished, so it was undone: this is the version you had.");
        return true;
    } catch (const std::exception& e) {
        note = Ts("The last update stopped before it finished and couldn't all be undone yet (") + e.what() +
               Ts("). It will try again next time; the files it replaced are in _old-files.");
        return false;
    }
}

// ===============================================================================================================
// the AI upscaler's parts (Real-ESRGAN and ncnn, BSD-3), from their official GitHub releases, checked
bool EnsureUpscaler(const fs::path& exeDir, Job& job, std::string& err) {
    std::error_code ec;
    const fs::path r = exeDir / "realesrgan", m = r / "models";
    const bool haveEsrgan = fs::exists(r / "realesrgan-ncnn-vulkan.exe", ec) && fs::exists(m / "realesrgan-x4plus-anime.param", ec) &&
                            fs::exists(m / "realesrgan-x4plus-anime.bin", ec) && fs::exists(exeDir / "vcomp140.dll", ec);
    const bool haveNcnn = fs::exists(exeDir / "ncnn.dll", ec);
    if (haveEsrgan && haveNcnn) return true;
    wchar_t tmpw[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmpw);
    const fs::path tmp = fs::path(tmpw) / W("skyroad-upscaler-" + Stamp("%Y%m%d%H%M%S") + "-" + std::to_string(GetCurrentProcessId()));
    fs::create_directories(tmp, ec);
    auto prog = [&](const std::string& what) {
        return [&job, what](uint64_t d, uint64_t t) { job.Say(what, t ? int(d * 100 / t) : -1); return !job.cancel.load(); };
    };
    try {
        if (!haveEsrgan) {
            const fs::path z = tmp / "realesrgan.zip";
            if (!HttpDownload(kRealEsrganZip, z, prog(Ts("Getting the AI upscaler from GitHub (once, about 60 MB)...")), err)) return false;
            if (Sha256File(z) != kRealEsrganSha) { err = Ts("Real-ESRGAN's download isn't the published file (its checksum differs)"); return false; }
            std::vector<std::pair<std::string, uint64_t>> list;
            if (!ZipList(z, list, err)) return false;
            fs::create_directories(m, ec);
            for (const auto& [n, size] : list) {
                const std::string base = n.substr(n.rfind('/') + 1);
                fs::path to;
                if (base == "realesrgan-ncnn-vulkan.exe" || base == "vcomp140.dll" || base == "README_windows.md") to = r / W(base);
                else if (n.find("models/realesrgan-x4plus-anime.") != std::string::npos) to = m / W(base);
                if (to.empty()) continue;
                if (fs::exists(to, ec)) MoveToOldFiles(to);   // (review) replaced, not overwritten
                if (!ZipExtract(z, n, to, err)) return false;
            }
            if (!fs::exists(exeDir / "vcomp140.dll", ec) && !CopyFileW((r / "vcomp140.dll").c_str(), (exeDir / "vcomp140.dll").c_str(), TRUE)) {
                err = "vcomp140.dll";
                return false;
            }
        }
        if (!haveNcnn) {
            const fs::path z = tmp / "ncnn.zip";
            if (!HttpDownload(kNcnnZip, z, prog(Ts("Getting ncnn (the AI's graphics-card engine) from GitHub...")), err)) return false;
            if (Sha256File(z) != kNcnnSha) { err = Ts("ncnn's download isn't the published file (its checksum differs)"); return false; }
            std::vector<std::pair<std::string, uint64_t>> list;
            if (!ZipList(z, list, err)) return false;
            for (const auto& [n, size] : list)
                if (n.size() >= 16 && n.substr(n.size() - 16) == "x64/bin/ncnn.dll") { if (!ZipExtract(z, n, exeDir / "ncnn.dll", err)) return false; }
            if (!fs::exists(exeDir / "ncnn.dll", ec)) { err = Ts("ncnn's download has no ncnn.dll"); return false; }
        }
    } catch (const std::exception& e) { err = e.what(); return false; }
    return true;   // the downloads stay in Windows' temp folder (nothing deleted; Windows clears it)
}
bool VcRuntimeMissing(const fs::path& exeDir) {
    if (OnWine()) return false;
    wchar_t sys[MAX_PATH] = {};
    GetSystemDirectoryW(sys, MAX_PATH);
    std::error_code ec;
    for (const wchar_t* d : {L"msvcp140.dll", L"vcruntime140.dll", L"vcruntime140_1.dll"})
        if (!fs::exists(fs::path(sys) / d, ec) && !fs::exists(exeDir / d, ec)) return true;
    return false;
}

// ===============================================================================================================
// saves: the hdd folder beside the game, zipped into Backups (a marker inside, so Restore takes only these)
static fs::path BackUpSaves(const std::string& label, std::string& err) {
    const fs::path hdd = GameExeDir() / "hdd";
    std::error_code ec;
    std::vector<fs::path> files;
    if (fs::is_directory(hdd, ec))
        for (auto it = fs::recursive_directory_iterator(hdd, ec); it != fs::recursive_directory_iterator(); it.increment(ec))
            if (it->is_regular_file(ec)) files.push_back(it->path());
    if (files.empty()) { err = Ts("There are no saves yet: they appear once the game has saved."); return {}; }
    const fs::path dir = Root() / "Backups";
    fs::create_directories(dir, ec);
    const fs::path zip = Unused(dir, "CrimsonSkies-saves-" + Stamp() + label, ".zip");
    const fs::path tmp = zip.wstring() + L".tmp";
    auto z = ZipCreate(tmp, err);
    if (!z) return {};
    bool ok = ZipAddText(*z, kSavesMarker, Ts("Crimson Skies saves (the hdd folder), backed up ") + Stamp("%Y-%m-%d %H:%M") + Ts(" by the launcher. Restore them with Restore saves."));
    for (const auto& f : files) {   // one at a time, so a file another program holds stops it with its name
        std::string name = PathText(fs::relative(f, hdd, ec));
        std::replace(name.begin(), name.end(), '\\', '/');
        if (!ZipAddFile(*z, name, f)) { ok = false; err = Ts("a save couldn't be read (another program has it open): ") + name; break; }
    }
    std::string e2;
    ok = ZipFinish(std::move(z), e2) && ok;
    if (!ok) {
        if (err.empty()) err = e2;
        MoveFileExW(tmp.c_str(), (zip.wstring() + L".incomplete").c_str(), 0);   // never left looking whole
        return {};
    }
    if (!ZipPublish(tmp, zip, files.size() + 1, err)) return {};   // (TODO #57) only a backup that reads back counts
    return zip;
}
void BackUpSavesClick() {
    auto go = [] {
        std::string err;
        const fs::path zip = BackUpSaves("", err);
        if (zip.empty()) Message(T("Back up saves"), err.find(Ts("There are no saves")) == 0 ? err : Ts("The backup couldn't be made: ") + err);
        else ShowInFolder(zip);
    };
    if (GameRunning()) Ask(T("Back up saves"), T("The game is running: a save it is writing right now could stop the backup. Back up anyway?"), T("Yes"), T("No"),
                           [go](bool y) { if (y) go(); });
    else go();
}
void RestoreSavesClick() {
    if (GameRunning()) { Message(T("Restore saves"), T("Close the game first.")); return; }
    PickFile(T("Restore saves from a backup"), T("Save backups (*.zip)"), "zip", Root() / "Backups", [](fs::path chosen) {
        if (chosen.empty()) return;
        const fs::path hdd = GameExeDir() / "hdd";
        const std::string stamp = Stamp();
        const fs::path staging = hdd.wstring() + W(".restoring-" + stamp), aside = hdd.wstring() + W("-before-restore-" + stamp);
        bool movedAside = false;
        std::error_code ec;
        try {
            std::vector<std::pair<std::string, uint64_t>> list;
            std::string err;
            if (!ZipList(chosen, list, err)) throw std::runtime_error(err);
            bool marker = false;
            uint64_t total = 0;
            for (const auto& [n, size] : list) {
                if (n == kSavesMarker) marker = true;
                if (n.find("..") != std::string::npos || n.find(':') != std::string::npos || (!n.empty() && (n[0] == '/' || n[0] == '\\')))
                    throw std::runtime_error(Ts("this zip isn't a save backup"));
                total += size;
            }
            if (!marker) throw std::runtime_error(Ts("this zip isn't a save backup made by the launcher"));
            if (total > (uint64_t(4) << 30)) throw std::runtime_error(Ts("this zip is far bigger than a save backup"));
            fs::create_directories(staging, ec);
            for (const auto& [n, size] : list) {
                if (n == kSavesMarker || n.empty() || n.back() == '/') continue;
                for (const auto& part : Split(n, '/')) if (BadName(part)) throw std::runtime_error(Ts("this zip isn't a save backup"));
                std::string rel = n;
                std::replace(rel.begin(), rel.end(), '/', '\\');
                if (!ZipExtract(chosen, n, staging / W(rel), err)) throw std::runtime_error(err);
            }
            if (fs::is_directory(hdd, ec)) {
                std::string e2;
                bool anyFile = false;   // (review 465) only empty folders: nothing to back up, not an error
                for (auto it = fs::recursive_directory_iterator(hdd, ec); !anyFile && it != fs::recursive_directory_iterator(); it.increment(ec))
                    anyFile = it->is_regular_file(ec);
                if (anyFile && BackUpSaves("-before-restore", e2).empty()) throw std::runtime_error(e2);
                if (!MoveFileExW(hdd.c_str(), aside.c_str(), 0)) throw std::runtime_error(Ts("the saves there now couldn't be moved aside (is a file open?)"));
                movedAside = true;
            }
            if (!MoveFileExW(staging.c_str(), hdd.c_str(), 0)) throw std::runtime_error(Ts("the restored saves couldn't be put in place"));
            Message(T("Restore saves"), Ts("Saves restored from ") + PathText(chosen.filename()) + Ts(".\n\nThe saves you had are kept beside them (hdd-before-restore-...) and in Backups."));
        } catch (const std::exception& e) {
            std::string where = Ts("your saves are where they were");
            if (movedAside && !fs::exists(hdd, ec) && !MoveFileExW(aside.c_str(), hdd.c_str(), 0))
                where = Ts("your saves are in ") + PathText(aside.filename()) + Ts(" beside the game");
            if (fs::exists(staging, ec)) {
                fs::create_directories(Root() / "_old-files", ec);
                MoveFileExW(staging.c_str(), (Root() / "_old-files" / W("restore-failed-" + stamp)).c_str(), MOVEFILE_COPY_ALLOWED);
            }
            Message(T("Restore saves"), Ts("The saves couldn't be restored: ") + e.what() + Ts("\n\nNothing was lost: ") + where + ".");
        }
    });
}

// ===============================================================================================================
// help
// (TODO #56) the report goes to GitHub the way COGBox does it (page.cpp report_share): GitHub can't take a file from the
// launcher, so the zip is shown in its folder, the issue's text goes on the clipboard and the new-issue page opens.
static const char* const kIssuesUrl = "https://github.com/Shagg88/SkyRoad/issues";
static const uint64_t kGitHubFileLimit = uint64_t(25) << 20;   // GitHub's limit for an attached file
static std::string IssueText(const std::string& pc, const fs::path& zip, bool dumpLeftOut) {
    std::string gfx;
    std::istringstream in(pc);
    for (std::string l; std::getline(in, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.rfind("Graphics: ", 0) == 0) gfx += (gfx.empty() ? "" : ", ") + l.substr(10);
    }
    return "SkyRoad: describe the problem here\n\n"
           "**What happened:** \n\n**Where in the game (menu / mission / loading):** \n\n**Does it happen every time?** \n\n---\n"
           "SkyRoad: " + (AppVersion() == "dev" ? std::string("dev build") : "v" + AppVersion()) +
           "\nGame version: " + GameVersionNow() +
           "\nGraphics: " + (gfx.empty() ? std::string("unknown") : gfx) +
           (dumpLeftOut ? "\nThe crash file was left out (too big for GitHub, or it couldn't be read)." : "") +
           "\n\nPlease attach the report zip (" + PathText(zip.filename()) + ") before you submit.\n";
}
static void ShareReport(const fs::path& zip, const std::string& pc, bool dumpLeftOut, bool tooBig) {
    std::string text = Ts("Your report is ready:\n") + PathText(zip.filename()) +
                       Ts("\n\nIt has the newest logs, your settings and a description of this PC, with your user name, PC name and internet addresses taken out. Nothing has been sent.");
    if (dumpLeftOut) text += Ts("\n\nThe crash file was left out: with it the zip would be bigger than GitHub takes (25 MB), or it couldn't be read.");
    if (tooBig) text += Ts("\n\nThe zip is bigger than GitHub takes (25 MB) even so: say so in the issue and we'll find another way to get it.");
    text += Ts("\n\nOpen GitHub: the zip's folder opens, the issue's details go on the clipboard and a new issue opens. Paste the details, drag the zip in and submit. If someone has already reported the same problem, add your zip and a comment to their issue instead.");
    const std::string issue = IssueText(pc, zip, dumpLeftOut);
    Ask(T("Report a problem"), text, T("Open GitHub"), T("Just show the zip"), [zip, issue](bool github) {
        ShowInFolder(zip);
        if (!github) return;
        SDL_SetClipboardText(issue.c_str());
        OpenUrl(std::string(kIssuesUrl) + "/new");
        Message(T("Report a problem"), T("A new GitHub issue opened, and its details are on the clipboard: paste them (Ctrl+V), say what happened, drag the zip in and submit.\n\nGitHub asks you to sign in first if you aren't."));
    });
}
static void MakeReport(bool withDump) {
    struct Out { std::string err; fs::path zip; bool dumpLeftOut = false, tooBig = false; };
    auto out = std::make_shared<Out>();
    const std::string pc = PcDescription();   // (review) read here: the settings are the window thread's
    RunJob(T("Report a problem"), false, [withDump, out, pc](Job& job) {
        job.Say(Ts("Making the report..."));
        std::error_code ec;
        std::vector<fs::path> logs, dumps;
        for (const fs::path& d : {Root(), Root() / "out" / "build" / "release"}) {
            for (auto [sub, ext, into] : {std::tuple{"logs", ".log", &logs}, std::tuple{"CrashDumps", ".dmp", &dumps}})
                if (fs::is_directory(d / sub, ec))
                    for (const auto& f : fs::directory_iterator(d / sub, ec)) if (f.path().extension() == ext) into->push_back(f.path());
        }
        auto newest = [&](const fs::path& a, const fs::path& b) { return fs::last_write_time(a, ec) > fs::last_write_time(b, ec); };
        std::sort(logs.begin(), logs.end(), newest);
        std::sort(dumps.begin(), dumps.end(), newest);
        const fs::path dir = Root() / "Reports";
        fs::create_directories(dir, ec);
        // one zip; made again without the crash file when that makes it too big for GitHub
        auto build = [&](bool dump, std::string& err) -> fs::path {
            const fs::path zip = Unused(dir, "CrimsonSkies-report-" + Stamp(), ".zip");
            const fs::path tmp = zip.wstring() + L".tmp";
            auto z = ZipCreate(tmp, err);
            if (!z) return {};
            size_t n = 0;
            bool ok = true;
            auto text = [&](const std::string& name, const std::string& t) { if (ZipAddText(*z, name, t)) n++; else ok = false; };
            std::vector<std::string> skipped;
            text("pc.txt", Scrub(pc));
            for (size_t i = 0; i < logs.size() && i < 3; i++) {
                const bool here = fs::equivalent(logs[i].parent_path().parent_path(), Root(), ec);
                std::string body;
                try { body = Scrub(ReadTextTail(logs[i])); }
                catch (...) { skipped.push_back(PathText(logs[i].filename())); continue; }
                text(Scrub("logs/" + std::string(here ? "" : "build-") + PathText(logs[i].filename())), body);
            }
            for (const fs::path& f : {SettingsPath(), Root() / "launcher_version.txt", Root() / "launcher.ini"})
                if (fs::exists(f, ec)) {
                    std::string body;
                    try { body = Scrub(ScrubSettings(ReadTextTail(f))); }
                    catch (...) { skipped.push_back(PathText(f.filename())); continue; }
                    text(PathText(f.filename()), body);
                }
            // (issue #3) the newest frame capture (made with the screenshot key in the last day): its text only, the
            // draws and shaders, not its pictures
            {
                fs::path newest;
                fs::file_time_type when{};
                for (const auto& d : fs::directory_iterator(Root() / "Screenshots", ec))
                    if (d.is_directory(ec) && PathText(d.path().filename()).rfind("CAPTURE_", 0) == 0 && d.last_write_time(ec) > when) {
                        newest = d.path();
                        when = d.last_write_time(ec);
                    }
                if (!newest.empty() && fs::file_time_type::clock::now() - when < std::chrono::hours(24)) {
                    // (review 487) frame.txt first, then the shaders; each counts as what is read of it (4 MB at most)
                    std::vector<fs::path> parts;
                    for (const auto& f : fs::directory_iterator(newest, ec)) {
                        const std::string ext = Lower(f.path().extension().string());
                        if (f.is_regular_file(ec) && (ext == ".txt" || ext == ".hlsl")) parts.push_back(f.path());
                    }
                    std::stable_partition(parts.begin(), parts.end(), [](const fs::path& p) { return IEq(PathText(p.filename()), "frame.txt"); });
                    uint64_t sum = 0;
                    for (const auto& f : parts) {
                        const uint64_t size = std::min<uint64_t>(fs::file_size(f, ec), uint64_t(4) << 20);
                        if (sum + size > (uint64_t(8) << 20)) continue;
                        std::string body;
                        try { body = ReadTextTail(f); } catch (...) { skipped.push_back(PathText(f.filename())); continue; }
                        sum += size;
                        text("capture/" + PathText(f.filename()), Scrub(body));
                    }
                }
            }
            if (dump && !ZipAddFile(*z, "CrashDumps/crash.dmp", dumps[0])) {   // (review 465) a part-written entry spoils the
                std::string e2;                                                       // zip: this one goes, made again without
                ZipFinish(std::move(z), e2);
                MoveFileExW(tmp.c_str(), (zip.wstring() + L".incomplete").c_str(), 0);
                err = "dump";
                return {};
            }
            if (dump) n++;
            if (!skipped.empty()) {
                std::string l;
                for (const auto& s : skipped) l += (l.empty() ? "" : ", ") + s;
                text("left-out.txt", Ts("These couldn't be read (another program had them open): ") + l);
            }
            std::string e2;
            ok = ZipFinish(std::move(z), e2) && ok;
            if (!ok) {
                err = e2.empty() ? Ts("a part of the report couldn't be written (is the disk full?)") : e2;
                MoveFileExW(tmp.c_str(), (zip.wstring() + L".incomplete").c_str(), 0);
                return {};
            }
            if (!ZipPublish(tmp, zip, n, err)) return {};   // (TODO #57) ready only once it's named and reads back
            return zip;
        };
        const bool dump = withDump && !dumps.empty();
        out->zip = build(dump, out->err);
        if (out->zip.empty() && dump && out->err == "dump") {   // (review 465) the crash file couldn't be added: without it
            out->err.clear();
            out->zip = build(false, out->err);
            out->dumpLeftOut = !out->zip.empty();
        }
        auto size = [&](const fs::path& f) { std::error_code e2; const uint64_t n = fs::file_size(f, e2); return e2 ? 0 : n; };   // (review 465) unknown: not "too big"
        if (!out->zip.empty() && size(out->zip) >= kGitHubFileLimit && dump && !out->dumpLeftOut) {
            job.Say(Ts("Too big for GitHub with the crash file: making it again without..."));
            std::string e2;
            const fs::path smaller = build(false, e2);
            if (!smaller.empty()) {
                fs::create_directories(Root() / "_old-files", ec);   // never deleted: the big one moves aside
                MoveFileExW(out->zip.c_str(), (Root() / "_old-files" / out->zip.filename()).c_str(), MOVEFILE_COPY_ALLOWED);
                out->zip = smaller;
                out->dumpLeftOut = true;
            }
        }
        if (!out->zip.empty()) out->tooBig = size(out->zip) >= kGitHubFileLimit;
    }, [out, pc] {
        if (out->zip.empty()) { Message(T("Report a problem"), Ts("The report couldn't be made: ") + out->err); return; }
        ShareReport(out->zip, pc, out->dumpLeftOut, out->tooBig);
    });
}
void ReportProblem() {
    std::error_code ec;
    fs::path newest;
    for (const fs::path& d : {Root(), Root() / "out" / "build" / "release"})
        if (fs::is_directory(d / "CrashDumps", ec))
            for (const auto& f : fs::directory_iterator(d / "CrashDumps", ec))
                if (f.path().extension() == ".dmp" && (newest.empty() || fs::last_write_time(f.path(), ec) > fs::last_write_time(newest, ec))) newest = f.path();
    if (!newest.empty() && fs::file_size(newest, ec) < (uint64_t(200) << 20)) {
        Ask(T("Report a problem"),
            T("Add the newest crash file?\n\nIt helps find a crash, but it is a snapshot of the game's memory: your Windows user name, PC name, network addresses and anything else the game had in memory are in it, and can't be taken out the way they are from the logs. Only say yes if you're happy to share that."),
            T("Yes"), T("No"), [](bool y) { MakeReport(y); });
    } else {
        MakeReport(false);
    }
}
void WhatsNew() {
    auto text = std::make_shared<std::string>();
    RunJob(T("What's new"), false, [text](Job& job) {
        job.Say(Ts("Fetching the release notes..."));
        std::string json;
        if (!HttpGet(std::string("https://api.github.com/repos/") + kUpdateRepo + "/releases?per_page=20", json, 8000)) return;
        std::string o;
        for (size_t at = 0;;) {
            const size_t k = json.find("\"tag_name\"", at);
            if (k == std::string::npos) break;
            const std::string tag = JsonText(json, "tag_name", k);
            const size_t next = json.find("\"tag_name\"", k + 1), b = json.find("\"body\"", k);
            std::string body = b != std::string::npos && (next == std::string::npos || b < next) ? JsonText(json, "body", b) : "";
            if (!tag.empty()) o += "== " + tag + " ==\n" + body + "\n\n";
            at = k + 1;
        }
        *text = o;
    }, [text] {
        Message(T("What's new"), text->empty() ? Ts("The release notes couldn't be fetched (no internet, or no release yet). They are on the project's GitHub page.") : *text);
    });
}
void ClearShaders() {
    if (GameRunning()) { Message(T("Clear shaders"), T("Close the game first.")); return; }
    const fs::path dir = GameExeDir() / "shadercache";
    std::error_code ec;
    if (!fs::is_directory(dir, ec) || fs::is_empty(dir, ec)) { Message(T("Clear shaders"), T("There are no saved shaders to clear.")); return; }
    const fs::path to = Root() / "_old-files" / W("shadercache-" + Stamp());
    fs::create_directories(to.parent_path(), ec);
    if (MoveFileExW(dir.c_str(), to.c_str(), MOVEFILE_COPY_ALLOWED))
        Message(T("Clear shaders"), T("The saved shaders were moved to _old-files. The game makes them again as you play, so the first minutes may stutter a little."));
    else
        Message(T("Clear shaders"), Ts("The shaders could not be moved: ") + std::to_string(GetLastError()));
}
void OpenLogs() {
    std::error_code ec;
    for (const fs::path& d : {Root() / "out" / "build" / "release" / "logs", Root() / "logs"})
        if (fs::is_directory(d, ec)) { OpenFolder(d); return; }
    Message(T("Open logs"), T("No logs yet: they appear after the game has run once."));
}
void MakeShortcut() {
    wchar_t* desk = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desk))) { Message(T("Desktop shortcut"), T("This PC can't make shortcuts.")); return; }
    const fs::path lnk = fs::path(desk) / L"Crimson Skies.lnk";
    CoTaskMemFree(desk);
    std::error_code ec;
    if (fs::exists(lnk, ec)) { Message(T("Desktop shortcut"), T("There's already a Crimson Skies shortcut on your desktop.")); return; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW* sl = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&sl)))) {
        const fs::path self = SelfExe();
        sl->SetPath(self.c_str());
        sl->SetWorkingDirectory(Root().c_str());
        sl->SetIconLocation(self.c_str(), 0);
        IPersistFile* pf = nullptr;
        if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pf)))) {
            ok = SUCCEEDED(pf->Save(lnk.c_str(), TRUE));
            pf->Release();
        }
        sl->Release();
    }
    Message(T("Desktop shortcut"), ok ? T("Done: Crimson Skies is on your desktop.") : T("The shortcut couldn't be made."));
}
void AddToSteam() {
    const std::string title = T("Add to Steam");
    auto steamRunning = [] {
        if (OnWine()) {   // the Linux Steam, from Wine: its processes in /proc
            std::error_code ec;
            for (const auto& d : fs::directory_iterator(L"Z:\\proc", ec)) {
                const std::string n = Trim(ReadSmall(d.path() / "comm", ""));
                if (n == "steam" || n == "steamwebhelper") return true;
            }
            return false;
        }
        return false;   // Windows: its process is looked for below
    };
    // Steam's own process (Windows)
    bool winSteam = false;
    if (!OnWine()) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        PROCESSENTRY32W e{};
        e.dwSize = sizeof e;
        for (BOOL ok = snap != INVALID_HANDLE_VALUE && Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
            if (_wcsicmp(e.szExeFile, L"steam.exe") == 0) winSteam = true;
        if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
    }
    if (winSteam || steamRunning()) { Message(title, T("Close Steam first: it rewrites its list of games as it closes, which would undo this.")); return; }
    // the Steam folders' userdata, and the launcher as Steam starts it (a Linux path under Wine)
    std::string exe = PathText(SelfExe()), dir = PathText(Root());
    while (dir.size() > 3 && dir.back() == '\\') dir.pop_back();
    std::vector<fs::path> roots;
    std::error_code ec;
    if (OnWine()) {
        const std::string home = Env("HOME");
        if (!StartsWithI(exe, "Z:\\") || home.empty() || home[0] != '/') { Message(title, T("Steam wasn't found on this PC.")); return; }
        exe = exe.substr(2); std::replace(exe.begin(), exe.end(), '\\', '/');
        dir = dir.substr(2); std::replace(dir.begin(), dir.end(), '\\', '/');
        for (const char* s : {"/.steam/steam", "/.local/share/Steam", "/.var/app/com.valvesoftware.Steam/.local/share/Steam"}) {
            std::string u = "Z:" + home + s + "/userdata";
            std::replace(u.begin(), u.end(), '/', '\\');
            if (fs::is_directory(W(u), ec) && std::find(roots.begin(), roots.end(), fs::path(W(u))) == roots.end()) roots.push_back(W(u));
        }
    } else {
        wchar_t sp[MAX_PATH] = {};
        DWORD len = sizeof sp - sizeof(wchar_t);
        if (!RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, sp, &len)) {
            std::wstring s = sp;
            std::replace(s.begin(), s.end(), L'/', L'\\');
            if (fs::is_directory(fs::path(s) / L"userdata", ec)) roots.push_back(fs::path(s) / L"userdata");
        }
    }
    std::vector<fs::path> configs;
    for (const auto& u : roots)
        for (const auto& acct : fs::directory_iterator(u, ec)) {
            const std::string id = PathText(acct.path().filename());
            if (id == "0" || id.empty() || id.find_first_not_of("0123456789") != std::string::npos) continue;
            if (fs::is_directory(acct.path() / "config", ec)) configs.push_back(acct.path() / "config" / "shortcuts.vdf");
        }
    if (configs.empty()) { Message(title, T("Steam wasn't found on this PC.")); return; }
    auto go = [title, configs, exe, dir] {
        const std::string name = "Crimson Skies: High Road to Revenge";
        const std::string qexe = "\"" + exe + "\"", qdir = "\"" + dir + "\"";
        const int32_t appid = int32_t(Crc32(qexe + name) | 0x80000000u);
        std::vector<std::vector<Vdf>> tops;
        std::error_code ec;
        for (const auto& path : configs) {   // every account's list read first: one that can't be read changes none
            std::string d;
            if (fs::exists(path, ec) && fs::file_size(path, ec) > 0) {
                try {
                    if (!ReadFile(path, d)) throw std::runtime_error("unreadable");
                    VdfReader r{d};
                    tops.push_back(r.List());
                } catch (const std::exception& e) { Message(title, Ts("Steam's list of games couldn't be read, so nothing was changed: ") + e.what()); return; }
            } else {
                Vdf l;
                l.type = 0; l.key = "shortcuts";
                tops.push_back({l});
            }
        }
        int added = 0, already = 0;
        std::vector<fs::path> ready;
        for (size_t ci = 0; ci < configs.size(); ci++) {
            auto& top = tops[ci];
            Vdf* list = nullptr;
            for (auto& n : top) if (n.type == 0 && IEq(n.key, "shortcuts")) list = &n;
            if (!list) { Vdf l; l.type = 0; l.key = "shortcuts"; top.push_back(l); list = &top.back(); }
            bool have = false;
            int next = 0;
            for (const auto& e : list->kids) {
                for (const auto& k : e.kids) {
                    std::string v = k.str;
                    if (!v.empty() && v.front() == '"') v.erase(v.begin());
                    if (!v.empty() && v.back() == '"') v.pop_back();
                    if (IEq(k.key, "Exe") && IEq(v, exe)) have = true;
                }
                if (!e.key.empty() && e.key.find_first_not_of("0123456789") == std::string::npos) next = std::max(next, atoi(e.key.c_str()) + 1);
            }
            if (have) { already++; continue; }
            auto S = [](const char* k, const std::string& v) { Vdf n; n.type = 1; n.key = k; n.str = v; return n; };
            auto I = [](const char* k, int32_t v) { Vdf n; n.type = 2; n.key = k; n.i = v; return n; };
            Vdf e;
            e.type = 0;
            e.key = std::to_string(next);
            Vdf tags;
            tags.type = 0; tags.key = "tags";
            e.kids = {I("appid", appid), S("AppName", name), S("Exe", qexe), S("StartDir", qdir), S("icon", OnWine() ? "" : exe),
                      S("ShortcutPath", ""), S("LaunchOptions", ""), I("IsHidden", 0), I("AllowDesktopConfig", 1), I("AllowOverlay", 1),
                      I("OpenVR", 0), I("Devkit", 0), S("DevkitGameID", ""), I("DevkitOverrideAppID", 0), I("LastPlayTime", 0),
                      S("FlatpakAppID", ""), tags};
            list->kids.push_back(e);
            std::string out;
            VdfWrite(out, top);
            const fs::path tmp = configs[ci].wstring() + L".tmp";
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            f.write(out.data(), std::streamsize(out.size()));
            f.close();
            if (!f) { Message(title, T("Couldn't add to Steam: its list couldn't be written.")); return; }
            ready.push_back(configs[ci]);
        }
        std::string failedAt;
        for (const auto& path : ready) {   // put in place only once all are written; the old one kept beside
            bool ok;
            if (fs::exists(path, ec)) {
                ok = CopyFileW(path.c_str(), (path.wstring() + W(".before-crimson-skies-" + Stamp("%Y%m%d-%H%M%S"))).c_str(), FALSE) &&
                     ReplaceFileW(path.c_str(), (path.wstring() + L".tmp").c_str(), nullptr, 0, nullptr, nullptr);
            } else {
                ok = MoveFileExW((path.wstring() + L".tmp").c_str(), path.c_str(), 0) != 0;
            }
            if (ok) added++;
            else failedAt = PathText(path);
        }
        if (!failedAt.empty()) {   // (review) Steam holds its list while it runs
            Message(title, Ts("Couldn't add to Steam: its list of games couldn't be replaced (is Steam still running?). ") + failedAt);
            return;
        }
        Message(title, added == 0 && already > 0 ? Ts("Crimson Skies is in your Steam library already.")
                                                 : Ts("Added to Steam. Start Steam to find it in your library.") + (OnWine() ? Ts(" In its Properties, under Compatibility, choose Proton.") : ""));
    };
    if (OnWine()) Ask(title, T("Is Steam closed? It rewrites its list of games as it closes, which would undo this."), T("Yes"), T("No"), [go](bool y) { if (y) go(); });
    else go();
}
std::vector<std::string> PcProblems() {
    std::vector<std::string> r;
    const bool us = GameVersionNow() == "us";
    const std::string name = us ? "CrimsonSkiesUS.exe" : "CrimsonSkies.exe";
    std::error_code ec;
    if (!fs::exists(Root() / W(name), ec) && !fs::exists(Root() / "out" / "build" / "release" / W(name), ec))
        r.push_back(name + Ts(" is missing. Unzip the whole release into one folder."));
    auto has = [&](bool u) {
        const fs::path g = W(GameFolder(u));
        if (fs::exists(g / "default.xbe", ec)) return true;
        for (const auto& f : fs::directory_iterator(g, ec)) if (Lower(f.path().extension().string()) == ".iso") return true;
        return false;
    };
    if (!has(us)) {
        if (has(!us)) r.push_back(Ts("Your game files are the ") + (us ? Ts("Japanese") : Ts("US")) + Ts(" disc. Set Game version to match."));
        else r.push_back(Ts("No game files. Drag your disc's folder or .iso onto this window."));
    }
    const fs::path probe = Root() / W(".write-check-" + std::to_string(GetTickCount64()));
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) r.push_back(Ts("This folder can't save settings. Move it somewhere like C:\\Games."));
    else CloseHandle(h);
    return r;
}
void ShowPcCheck(bool firstRun) {
    const auto rows = PcProblems();
    if (rows.empty()) { if (!firstRun) Message(T("Check this PC"), T("Everything's ready.")); return; }
    std::string t;
    for (const auto& s : rows) t += (t.empty() ? "" : "\n\n") + s;
    Message(T("Before you play"), t);
}
std::string PlayTimeText() {
    const std::string s = ReadSmall(GameExeDir() / "play_time.txt", "");
    char* end = nullptr;
    const long long sec = strtoll(s.c_str(), &end, 10);
    if (s.empty() || *end || sec < 60) return "";
    const long long h = sec / 3600, m = sec / 60 % 60;
    return Ts("Played") + " " + (h > 0 ? std::to_string(h) + Ts(" h ") : "") + std::to_string(m) + Ts(" min");
}

// ===============================================================================================================
// mods: folders in mods\ beside the game; the ticked ones used in the list's order (lower wins)
fs::path ModsDir() { return GameExeDir() / "mods"; }
std::vector<Mod> ReadMods() {
    std::vector<std::string> on, all;
    for (const auto& m : Split(Get("system", "mods", ""), ',')) if (!Trim(m).empty()) on.push_back(Trim(m));
    std::error_code ec;
    for (const auto& d : fs::directory_iterator(ModsDir(), ec)) if (d.is_directory(ec)) all.push_back(PathText(d.path().filename()));
    std::sort(all.begin(), all.end(), [](const std::string& a, const std::string& b) { return Lower(a) < Lower(b); });
    auto has = [](const std::vector<std::string>& l, const std::string& m) { for (const auto& x : l) if (IEq(x, m)) return true; return false; };
    std::vector<Mod> r;
    for (const auto& m : on) if (has(all, m)) r.push_back({m, true});
    for (const auto& m : all) if (!has(on, m)) r.push_back({m, false});
    return r;
}
std::map<std::string, std::string> ModInfo(const fs::path& dir) {
    std::map<std::string, std::string> d;
    std::ifstream f(dir / "mod.ini");
    std::string l;
    bool inMod = false;
    while (std::getline(f, l)) {
        l = Trim(l);
        if (!l.empty() && l[0] == '[') { inMod = IEq(l, "[Mod]"); continue; }
        const size_t eq = l.find('=');
        if (!inMod || eq == std::string::npos || eq == 0 || l[0] == ';' || l[0] == '#') continue;
        std::string v = l.substr(eq + 1);
        if (const size_t sc = v.find(';'); sc != std::string::npos) v = v.substr(0, sc);
        d[Lower(Trim(l.substr(0, eq)))] = Trim(v);
    }
    return d;
}
void AddModZip(std::function<void(std::string)> added) {
    PickFile(T("Add a mod (.zip)..."), T("Mod (*.zip)"), "zip", fs::path(), [added](fs::path zip) {
        if (zip.empty()) return;
        const fs::path mods = ModsDir();
        std::error_code ec;
        fs::create_directories(mods, ec);
        std::string name = Trim(PathText(zip.stem()));
        std::replace(name.begin(), name.end(), ',', ' ');
        while (!name.empty() && (name.back() == '.' || name.back() == ' ')) name.pop_back();
        while (!name.empty() && (name.front() == '.' || name.front() == ' ')) name.erase(name.begin());
        if (name.empty() || BadName(name)) name = "mod";
        fs::path dest = mods / W(name);
        for (int n = 2; fs::exists(dest, ec); n++) dest = mods / W(name + " (" + std::to_string(n) + ")");
        try {
            std::vector<std::pair<std::string, uint64_t>> list;
            std::string err;
            if (!ZipList(zip, list, err)) throw std::runtime_error(err);
            // a zip holding one folder with the mod in it: that folder's contents are the mod
            std::string top;
            for (const auto& [n, size] : list) {
                const size_t s = n.find('/');
                const std::string first = s == std::string::npos ? "" : n.substr(0, s + 1);
                if (first.empty() || (!top.empty() && first != top)) { top.clear(); break; }
                top = first;
            }
            for (const auto& [n, size] : list) {
                if (n.empty() || n.back() == '/') continue;
                const std::string rel0 = n.substr(top.size());
                for (const auto& part : Split(rel0, '/')) if (BadName(part)) throw std::runtime_error(Ts("the zip has a file name Windows can't hold: ") + n);
                std::string rel = rel0;
                std::replace(rel.begin(), rel.end(), '/', '\\');
                if (!ZipExtract(zip, n, dest / W(rel), err)) throw std::runtime_error(err);
            }
            added(PathText(dest.filename()));
        } catch (const std::exception& e) {
            if (fs::exists(dest, ec)) added("");   // a half-unpacked one shows, to be seen to
            Message(T("Mods"), Ts("The mod could not be added: ") + e.what());
        }
    });
}

// ===============================================================================================================
// Online: join codes (the host's internet address and a check letter), STUN, the connection test
std::string ModsTag() {
    // (review) as the C#: ToLowerInvariant, ordinal order of the UTF-16 text, FNV-1a over its characters
    std::vector<std::wstring> names;
    for (const auto& m : Split(CurrentMods(), ',')) {
        std::wstring w = W(Trim(m));
        if (w.empty()) continue;
        std::wstring low(w.size() + 8, L'\0');
        const int n = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, w.c_str(), int(w.size()), low.data(), int(low.size()), nullptr, nullptr, 0);
        low.resize(size_t(std::max(0, n)));
        names.push_back(n > 0 ? low : w);
    }
    if (names.empty()) return "";
    std::sort(names.begin(), names.end());
    std::wstring joined;
    for (size_t i = 0; i < names.size(); i++) joined += (i ? L"," : L"") + names[i];
    uint32_t h = 2166136261u;
    for (wchar_t c : joined) { h ^= uint32_t(c); h *= 16777619u; }
    char t[5] = {};
    for (int i = 3; i >= 0; i--) { t[i] = kCodeAlphabet[h & 31]; h >>= 5; }
    return t;
}
std::string MakeCode(uint32_t ip) {
    const uint8_t b[4] = {uint8_t(ip >> 24), uint8_t(ip >> 16), uint8_t(ip >> 8), uint8_t(ip)};
    uint64_t v = (uint64_t(ip) << 8) | CodeCheck(b);
    char s[9] = {};
    for (int i = 7; i >= 0; i--) { s[i] = kCodeAlphabet[v & 31]; v >>= 5; }
    const std::string tag = ModsTag();
    return std::string(s, 4) + "-" + std::string(s + 4, 4) + (tag.empty() ? "" : "-" + tag);
}
bool ReadCode(const std::string& text, std::string& address, bool& wasCode, std::string& modsTag) {
    std::string t;
    for (char c : text) if (c != '-' && c != ' ') t += char(std::toupper((unsigned char)c));
    t = Trim(t);
    wasCode = false;
    modsTag.clear();
    const bool allCode = !t.empty() && t.find_first_not_of(kCodeAlphabet) == std::string::npos;
    if (t.size() == 12 && allCode) { modsTag = t.substr(8); t = t.substr(0, 8); }
    if (t.size() == 8 && t.find_first_not_of(kCodeAlphabet) == std::string::npos) {
        uint64_t v = 0;
        for (char c : t) v = (v << 5) | uint64_t(strchr(kCodeAlphabet, c) - kCodeAlphabet);
        const uint8_t b[4] = {uint8_t(v >> 32), uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8)};
        if (uint8_t(v) != CodeCheck(b)) return false;
        wasCode = true;
        address = std::to_string(b[0]) + "." + std::to_string(b[1]) + "." + std::to_string(b[2]) + "." + std::to_string(b[3]);
        return true;
    }
    const std::string raw = Trim(text);
    in6_addr a6;
    in_addr a4;
    if (inet_pton(AF_INET, raw.c_str(), &a4) == 1 || inet_pton(AF_INET6, raw.c_str(), &a6) == 1) { address = raw; return true; }
    if (!raw.empty() && raw.find('.') != std::string::npos && raw.find(' ') == std::string::npos) { address = raw; return true; }
    return false;
}
namespace {
struct Wsa { Wsa() { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); } };
// one STUN question from this socket: the address and port the server saw (host order); false for no answer
bool StunAsk(SOCKET s, const char* server, uint32_t& ip, uint16_t& port) {
    static Wsa wsa;
    std::string host = server;
    const std::string svc = host.substr(host.find(':') + 1);
    host = host.substr(0, host.find(':'));
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host.c_str(), svc.c_str(), &hints, &res) || !res) return false;
    sockaddr_in to = *reinterpret_cast<sockaddr_in*>(res->ai_addr);
    freeaddrinfo(res);
    uint8_t req[20] = {0, 1, 0, 0, 0x21, 0x12, 0xA4, 0x42};
    BCryptGenRandom(nullptr, req + 8, 12, BCRYPT_USE_SYSTEM_PREFERRED_RNG);   // unguessable
    DWORD tmo = 1500;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tmo), sizeof tmo);
    if (sendto(s, reinterpret_cast<const char*>(req), 20, 0, reinterpret_cast<sockaddr*>(&to), sizeof to) != 20) return false;
    for (int tries = 0; tries < 3; tries++) {   // a late answer to an earlier question may come first
        uint8_t r[1024];
        const int n = recv(s, reinterpret_cast<char*>(r), sizeof r, 0);
        if (n < 20) { if (n < 0) return false; continue; }
        if (r[0] != 1 || r[1] != 1 || memcmp(r + 8, req + 8, 12)) continue;
        for (int p = 20; p + 4 <= n;) {
            const int type = (r[p] << 8) | r[p + 1], len = (r[p + 2] << 8) | r[p + 3];
            if (p + 4 + len > n) break;
            if ((type == 0x0020 || type == 0x0001) && len >= 8 && r[p + 5] == 1) {
                const bool x = type == 0x0020;
                port = uint16_t(((r[p + 6] << 8) | r[p + 7]) ^ (x ? 0x2112 : 0));
                ip = 0;
                for (int i = 0; i < 4; i++) ip = (ip << 8) | uint8_t(r[p + 8 + i] ^ (x ? req[4 + i] : 0));
                return true;
            }
            p += 4 + ((len + 3) & ~3);
        }
        return false;
    }
    return false;
}
const char* kStun[] = {"stun.l.google.com:19302", "stun.cloudflare.com:3478", "stun1.l.google.com:19302"};
SOCKET UdpOn(uint16_t port) {
    static Wsa wsa;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return s;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a)) { closesocket(s); return INVALID_SOCKET; }
    return s;
}
}  // namespace
bool PublicAddress(uint32_t& ip) {
    SOCKET s = UdpOn(0);
    if (s == INVALID_SOCKET) return false;
    uint16_t port;
    bool ok = false;
    for (const char* srv : kStun) if ((ok = StunAsk(s, srv, ip, port))) break;
    closesocket(s);
    return ok;
}
std::string TestConnection() {
    uint16_t local = 1000;
    SOCKET s = UdpOn(local);
    if (s == INVALID_SOCKET) { local = 0; s = UdpOn(0); }
    if (s == INVALID_SOCKET) return Ts("Couldn't open a network port on this PC.");
    std::vector<std::pair<uint32_t, uint16_t>> seen;
    for (const char* srv : kStun) {
        uint32_t ip; uint16_t port;
        if (StunAsk(s, srv, ip, port)) seen.push_back({ip, port});
        if (seen.size() == 2) break;
    }
    closesocket(s);
    auto text = [](uint32_t ip) { return std::to_string(ip >> 24) + "." + std::to_string(ip >> 16 & 255) + "." + std::to_string(ip >> 8 & 255) + "." + std::to_string(ip & 255); };
    if (seen.empty()) return Ts("No answer from the free test servers: offline, or a VPN or firewall is in the way.");
    if (seen.size() == 1) return Ts("Only one test server answered (internet address ") + text(seen[0].first) + Ts("). Try again in a moment.");
    if (seen[0] != seen[1])
        return Ts("Your router gives each connection a new port (a strict router). Others can join you only with 'Open ports on my router automatically' working, ports 1000-1003 and 1016-1019 (UDP) opened by hand, or a VPN such as Radmin VPN.");
    if (local == 1000 && seen[0].second == 1000)
        return Ts("Good: your router keeps the game's ports. Friends can join with your code; if they can't see your game, swap codes both ways.");
    return Ts("OK: your router changes port numbers but keeps them steady. Swap codes both ways (Host: 'Friend's code'), and it should connect.");
}
std::string WindowsNetworkCheck() {
    if (OnWine()) return "";
    wchar_t sys[MAX_PATH] = {};
    GetSystemDirectoryW(sys, MAX_PATH);
    const fs::path ps = fs::path(sys) / L"WindowsPowerShell" / L"v1.0" / L"powershell.exe";
    const std::wstring cmd =
        L"-NoProfile -NonInteractive -Command \"Get-NetConnectionProfile | ForEach-Object { 'N|' + $_.InterfaceAlias + '|' + $_.Name + '|' + $_.NetworkCategory }; "
        L"Get-NetFirewallApplicationFilter | Where-Object { @('crimsonskies.exe','crimsonskiesus.exe') -contains ([IO.Path]::GetFileName([string]$_.Program)).ToLower() } | "
        L"Get-NetFirewallRule | Where-Object { $_.Enabled -eq 'True' -and $_.Direction -eq 'Inbound' } | ForEach-Object { 'R|' + [string]$_.Action + '|' + [string]$_.Profile }\"";
    std::string o;
    if (RunHidden(ps.wstring(), cmd, fs::path(), &o, 20000) != 0) return "";   // no advice rather than wrong advice
    std::vector<std::string> notes, categories;
    bool block = false, allow = false;
    std::istringstream in(o);
    for (std::string line; std::getline(in, line);) {
        line = Trim(line);
        if (line.empty()) continue;
        auto p = Split(line, '|');
        if (p[0] == "N" && p.size() >= 4) {
            const std::string cat = Trim(p[3]);
            categories.push_back(cat == "DomainAuthenticated" ? "Domain" : cat);
            if (cat != "Public") continue;
            const std::string both = Lower(p[1] + " " + p[2]);
            const char* vpn = both.find("radmin") != std::string::npos ? "Radmin VPN" : both.find("hamachi") != std::string::npos ? "Hamachi"
                            : both.find("zerotier") != std::string::npos ? "ZeroTier" : both.find("tailscale") != std::string::npos ? "Tailscale"
                            : both.find("meshnet") != std::string::npos || both.find("nordlynx") != std::string::npos ? "NordVPN Meshnet" : nullptr;
            if (vpn) notes.push_back(std::string(vpn) + Ts(" is a Public network in Windows, so its firewall hides your game from players on it. Make it Private: Windows Settings > Network & internet > ") + Trim(p[1]) + Ts(" > Private network."));
        } else if (p[0] == "R" && p.size() >= 3) {
            bool here = p[2].find("Any") != std::string::npos;
            for (const auto& c : categories) if (p[2].find(c) != std::string::npos) here = true;
            if (!here) continue;
            if (p[1].rfind("Block", 0) == 0) block = true;
            if (p[1].rfind("Allow", 0) == 0) allow = true;
        }
    }
    if (block) notes.push_back(Ts("Windows Firewall blocks the game on this network (probably its first question was cancelled). Allow it: Windows Security > Firewall & network protection > Allow an app through firewall > Change settings, tick CrimsonSkies for Private and Public."));
    else if (!allow) notes.push_back(Ts("Windows will ask about the firewall the first time you host: choose Allow, with both Private and Public ticked."));
    std::string r;
    for (const auto& n : notes) r += (r.empty() ? "" : "\n") + n;
    return r;
}

// ===============================================================================================================
// the game dropped on the window: its folder, .iso or default.xbe; copied into game-jp / game-us
namespace {
const uint32_t kTitleId = 0x4D530021;
std::string XbeHead(const fs::path& p) {
    std::error_code ec;
    std::string out;
    if (fs::is_directory(p, ec)) {
        std::ifstream f(p / "default.xbe", std::ios::binary);
        if (!f) return "";
        out.resize(8192);
        f.read(out.data(), 8192);
        out.resize(size_t(f.gcount()));
        return out;
    }
    std::ifstream s(p, std::ios::binary);
    if (!s) return "";
    s.seekg(0, std::ios::end);
    const uint64_t len = uint64_t(s.tellg());
    for (uint64_t off : {uint64_t(0), uint64_t(0x18300000)}) {   // the plain image (xiso) or the whole disc
        if (off + 0x10000 + 0x800 > len) continue;
        std::string h(0x800, '\0');
        s.seekg(std::streamoff(off + 0x10000));
        s.read(h.data(), 0x800);
        if (h.compare(0, 20, "MICROSOFT*XBOX*MEDIA") != 0) continue;
        const uint32_t dirSector = RdU32(h, 20), dirSize = RdU32(h, 24);
        if (dirSize == 0 || dirSize > 4 * 1024 * 1024) return "";
        std::string d(dirSize, '\0');
        s.seekg(std::streamoff(off + uint64_t(dirSector) * 2048));
        s.read(d.data(), dirSize);
        for (size_t p2 = 0; p2 + 14 <= d.size();) {
            if (RdU16(d, p2) == 0xFFFF) { p2 = (p2 / 2048 + 1) * 2048; continue; }
            const uint32_t start = RdU32(d, p2 + 4), size = RdU32(d, p2 + 8);
            const size_t nl = uint8_t(d[p2 + 13]);
            if (p2 + 14 + nl > d.size()) break;
            if (IEq(d.substr(p2 + 14, nl), "default.xbe")) {
                out.resize(std::min<uint32_t>(size, 8192));
                s.seekg(std::streamoff(off + uint64_t(start) * 2048));
                s.read(out.data(), std::streamsize(out.size()));
                return out;
            }
            p2 += (14 + nl + 3) & ~size_t(3);
        }
        return "";
    }
    return "";
}
std::string DiscOf(const std::string& x) {
    if (x.size() < 0x180 || x.compare(0, 4, "XBEH") != 0) return "";
    const int64_t c = int64_t(RdU32(x, 0x118)) - int64_t(RdU32(x, 0x104));
    if (c < 0 || size_t(c) + 0xB0 > x.size()) return "";
    if (RdU32(x, size_t(c) + 8) != kTitleId) return "";
    const uint32_t region = RdU32(x, size_t(c) + 0xA0);
    return region & 2 ? "jp" : region & 1 ? "us" : region & 4 ? "eu" : "";
}
bool HasGameIn(const fs::path& d) {
    std::error_code ec;
    if (fs::exists(d / "default.xbe", ec)) return true;
    for (const auto& f : fs::directory_iterator(d, ec)) if (Lower(f.path().extension().string()) == ".iso") return true;
    return false;
}
std::wstring NoTrail(std::wstring p) {
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    return p;
}
void CopyGame(const fs::path& src, const fs::path& dest, const std::string& disc, bool replace) {
    const bool isFile = fs::is_regular_file(src);
    std::vector<fs::path> files;
    uint64_t total = 0;
    std::error_code ec;
    if (isFile) { files.push_back(src); total = fs::file_size(src, ec); }
    // (review) a drive's own system folders at the top (System Volume Information, $RECYCLE.BIN) aren't gone into;
    // any other folder that can't be read is an error, so the game is never copied part way
    else for (auto it = fs::recursive_directory_iterator(src, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it.depth() == 0 && it->is_directory(ec)) {
            const std::string n = Lower(PathText(it->path().filename()));
            if (n == "system volume information" || n == "$recycle.bin") { it.disable_recursion_pending(); continue; }
        }
        if (it->is_regular_file(ec)) { files.push_back(it->path()); total += it->file_size(ec); }
    }
    // (to-do 2026-12-03) a disc folder that couldn't be listed in full isn't copied part way
    if (ec || files.empty()) {
        Message("Crimson Skies", Ts("The game files could not be read: ") + PathText(src) + ". " + Ts("Nothing was changed."));
        return;
    }
    ULARGE_INTEGER freeBytes{};
    const bool spaceKnown = GetDiskFreeSpaceExW(Root().c_str(), &freeBytes, nullptr, nullptr) != 0;
    if (spaceKnown && total + (uint64_t(200) << 20) > freeBytes.QuadPart) {
        char b[32];
        snprintf(b, sizeof b, "%.1f", double(total) / 1073741824.0);
        Message("Crimson Skies", Ts("Not enough free space here: the game needs ") + b + " GB.");
        return;
    }
    const fs::path temp = dest.wstring() + L".copying";
    if (fs::exists(temp, ec) && !MoveToOldFiles(temp)) {
        Message("Crimson Skies", Ts("An unfinished copy is in the way and couldn't be moved: ") + PathText(temp) + ". " + Ts("Nothing was changed."));
        return;
    }
    fs::create_directories(temp, ec);
    auto failed = std::make_shared<std::string>();
    auto stopped = std::make_shared<bool>(false);
    RunJob("Crimson Skies", true, [=](Job& job) {
        std::vector<char> buf(size_t(4) << 20);
        uint64_t done = 0;
        for (const auto& f : files) {
            std::error_code e2;
            const fs::path to = isFile ? temp / (f.stem().wstring() + L".iso")   // an image is always .iso: the game looks for it
                                       : temp / fs::relative(f, src, e2);
            fs::create_directories(to.parent_path(), e2);
            std::ifstream in(f, std::ios::binary);
            std::ofstream out(to, std::ios::binary | std::ios::trunc);
            if (!in || !out) { *failed = PathText(f.filename()); return; }
            uint64_t fileDone = 0;
            while (in) {
                if (job.cancel) { *stopped = true; return; }
                in.read(buf.data(), std::streamsize(buf.size()));
                const std::streamsize n = in.gcount();
                if (n <= 0) break;
                out.write(buf.data(), n);
                if (!out) { *failed = Ts("the disk is full, or the file can't be written"); return; }
                done += uint64_t(n);
                fileDone += uint64_t(n);
                // as COGBox's install box: how much of how much, and the file being copied
                auto gb = [](uint64_t b) { char t[32]; snprintf(t, sizeof t, "%.2f GB", double(b) / (1024.0 * 1024 * 1024)); return std::string(t); };
                job.Say(Ts("Copying your game files...") + "\n" + gb(done) + Ts(" of ") + gb(total) + "   " + PathText(f.filename()),
                        total ? int(done * 100 / total) : 100);
            }
            // (to-do 2026-12-03) a read error isn't the end of the file, and the copy must be the whole file, on the disk
            std::error_code e3;
            const uint64_t want = fs::file_size(f, e3);
            if (in.bad() || (!e3 && fileDone != want)) { *failed = Ts("couldn't read ") + PathText(f.filename()); return; }
            out.flush();
            out.close();
            if (out.fail()) { *failed = Ts("the disk is full, or the file can't be written"); return; }
        }
    }, [=] {
        std::error_code ec2;
        if (*stopped || !failed->empty()) {
            const std::string kept = MoveToOldFiles(temp) ? " " + Ts("The unfinished copy is in _old-files (delete it there to free the space).") : "";
            Message("Crimson Skies", (*stopped ? Ts("Copying stopped. Nothing was changed.") : Ts("The game files could not be copied: ") + *failed + " " + Ts("Nothing was changed.")) + kept);
            return;
        }
        // complete: the game folder moved aside and the copy into its place, two renames on one drive
        const fs::path aside = Root() / "_old-files" / (dest.filename().wstring() + W("-" + Stamp()));
        fs::create_directories(aside.parent_path(), ec2);
        if (!MoveFileExW(dest.c_str(), aside.c_str(), 0)) {
            MoveToOldFiles(temp);
            Message("Crimson Skies", Ts("The game files could not be copied: ") + Ts("a file in the game folder is open.") + " " + Ts("Nothing was changed."));
            return;
        }
        if (!MoveFileExW(temp.c_str(), dest.c_str(), 0)) {
            if (!MoveFileExW(aside.c_str(), dest.c_str(), 0)) {
                Message("Crimson Skies", Ts("The game files could not be copied: ") + "\n\n" + PathText(aside) + "\n" + PathText(temp));
                return;
            }
            MoveToOldFiles(temp);
            Message("Crimson Skies", Ts("The game files could not be copied: ") + Ts("Nothing was changed."));
            return;
        }
        // the PUT_..._HERE note back in the game folder; an empty old folder needs no keeping
        for (const auto& e : fs::directory_iterator(aside, ec2))
            if (PathText(e.path().filename()).rfind("PUT_", 0) == 0) MoveFileExW(e.path().c_str(), (dest / e.path().filename()).c_str(), 0);
        if (!replace && fs::is_empty(aside, ec2)) RemoveDirectoryW(aside.c_str());   // the empty folder this made
        SetGameVersion(disc == "jp" ? "jp" : "us");
        Message("Crimson Skies", disc == "jp" ? Ts("The Japanese disc is installed.") : disc == "us" ? Ts("The US disc is installed.")
                                                                                 : Ts("The European disc is installed (it plays as the US version)."));
    });
}
}  // namespace
void InstallDropped(const fs::path& p0, const std::string& replaceWhy, std::function<void()> declined) {
    std::error_code ec;
    fs::path path = NoTrail(fs::absolute(p0, ec).wstring());
    if (fs::is_regular_file(path, ec) && IEq(PathText(path.filename()), "default.xbe")) path = NoTrail(path.parent_path().wstring());
    const std::string ext = fs::is_regular_file(path, ec) ? Lower(path.extension().string()) : "";
    if (ext == ".zip" || ext == ".7z" || ext == ".rar") { Message("Crimson Skies", T("Unpack it first, then drop the folder or the .iso.")); return; }
    std::string head;
    try { head = XbeHead(path); } catch (...) {}
    const std::string disc = DiscOf(head);
    if (disc.empty()) { Message("Crimson Skies", T("That isn't Crimson Skies: no default.xbe with its title ID was found.")); return; }
    const bool us = disc != "jp";
    const fs::path dest = NoTrail(fs::absolute(Root() / (us ? "game-us" : "game-jp"), ec).wstring());
    const std::string ls = Lower(PathText(path)), ld = Lower(PathText(dest));
    if (ls == ld || ls.rfind(ld + "\\", 0) == 0) {
        SetGameVersion(us ? "us" : "jp");
        Message("Crimson Skies", T("That game is already in its folder."));
        return;
    }
    if (ld.rfind(ls + "\\", 0) == 0 || (ls.size() == 3 && ld.rfind(ls, 0) == 0)) {
        Message("Crimson Skies", T("Drop the game's own folder or .iso, not a folder that holds the launcher."));
        return;
    }
    if (GameRunning()) { Message("Crimson Skies", T("Close the game first.")); return; }
    fs::create_directories(dest, ec);
    const bool replace = HasGameIn(dest);
    auto go = [path, dest, disc, replace] {
        if (replace) {   // the game folder must be movable before gigabytes are copied
            const fs::path probe = dest.wstring() + L".check";
            if (!MoveFileExW(dest.c_str(), probe.c_str(), 0)) {
                Message("Crimson Skies", Ts("The game files could not be copied: ") + Ts("a file in the game folder is open.") + " " + Ts("Nothing was changed."));
                return;
            }
            bool back = false;
            for (int t = 0; t < 10 && !(back = MoveFileExW(probe.c_str(), dest.c_str(), 0) != 0); t++) Sleep(300);
            if (!back) {
                Message("Crimson Skies", Ts("The game folder is now named ") + PathText(probe.filename()) + Ts(": rename it back to ") + PathText(dest.filename()) + ".");
                return;
            }
        }
        CopyGame(path, dest, disc, replace);
    };
    if (replace) Ask("Crimson Skies", (replaceWhy.empty() ? Ts("There's already a game in ") + PathText(dest.filename()) + "." : replaceWhy) +
                                          Ts(" Replace it? The old files are moved to _old-files."), T("Yes"), T("No"),
                     [go, declined](bool y) { if (y) go(); else if (declined) declined(); });
    else go();
}

// RecompLauncher's Easy Setup (Shagg 2026-11-30): the copy the player picked there, given as --game on every start.
// The game folder already holding that disc: it is only picked, nothing copied again. Not there yet: installed as if
// dropped on the window (that also says so when it isn't Crimson Skies). The launcher's window opens either way.
void UseGivenCopy(const fs::path& p0) {
    std::error_code ec;
    fs::path path = NoTrail(fs::absolute(p0, ec).wstring());
    if (fs::is_regular_file(path, ec) && IEq(PathText(path.filename()), "default.xbe")) path = NoTrail(path.parent_path().wstring());
    std::string head;
    try { head = XbeHead(path); } catch (...) {}
    const std::string disc = DiscOf(head);
    // (TODO #58) the same disc, not just the same folder: a European disc picked while game-us holds the US one (or the
    // other way), or a game folder whose default.xbe is missing or different, is a different copy - it is offered as a
    // replacement, never quietly ignored. Same default.xbe header (title, region, version, signature) = the same disc.
    const fs::path dest = Root() / (disc == "jp" ? "game-jp" : "game-us");
    if (!disc.empty() && HasGameIn(dest)) {
        std::string have;
        try {
            have = XbeHead(dest);
            if (have.empty())
                for (const auto& f : fs::directory_iterator(dest, ec))
                    if (Lower(f.path().extension().string()) == ".iso") { have = XbeHead(f.path()); break; }
        } catch (...) {}
        if (!have.empty() && have == head) {
            SetGameVersion(disc == "jp" ? "jp" : "us");
            return;
        }
        // (review 465) a No is remembered for this pair of copies: not asked at every start
        auto key = [](const std::string& s) { uint64_t h = 1469598103934665603ull; for (unsigned char c : s) h = (h ^ c) * 1099511628211ull; return h; };
        const std::string pair = std::to_string(key(head)) + "-" + std::to_string(key(have));
        const fs::path declinedFile = Root() / "easy-setup-declined.txt";
        const std::string inst = DiscOf(have);
        auto keep = [disc, inst] { if (!inst.empty() && (inst == "jp") == (disc == "jp")) SetGameVersion(disc == "jp" ? "jp" : "us"); };
        if (Trim(ReadSmall(declinedFile, "")) == pair) { keep(); return; }
        InstallDropped(p0, Ts("The copy chosen in RecompLauncher isn't the one in ") + PathText(dest.filename()) + " (" +
                               (inst.empty() ? Ts("that one couldn't be read") : Ts("that one is the ") + (inst == "jp" ? Ts("Japanese") : inst == "eu" ? Ts("European") : Ts("US")) + Ts(" disc")) +
                               Ts(", the chosen one is the ") + (disc == "jp" ? Ts("Japanese") : disc == "eu" ? Ts("European") : Ts("US")) + Ts(" disc") +
                               (inst == disc ? Ts(", a different copy of it") : "") + ").",
                       [declinedFile, pair, keep] { WriteSmall(declinedFile, pair); keep(); });
        return;
    }
    InstallDropped(p0);
}

// ===============================================================================================================
// the game's own pictures from its menu.bin (until the game writes larger ones into textures\menu_art): an 8-byte
// header, then entries of u32 type, u32 name length (with its 0), the name, u32 size, the data; a texture (type 2):
// u16 width, u16 height, u8 levels, two flag bytes, u8 format (1 DXT1, 5 DXT5), three bytes, then u32 size and blocks
bool MenuBinPicture(const fs::path& gameDir, const char* want, int keepH, bool trim, std::vector<uint8_t>& rgba, int& w, int& h) {
    std::string d;
    if (!ReadFile(gameDir / "menu.bin", d, size_t(256) << 20)) return false;
    for (size_t o = 8; o + 8 <= d.size();) {
        const int32_t type = int32_t(RdU32(d, o)), nl = int32_t(RdU32(d, o + 4));
        if (nl <= 0 || nl > 300 || o + 12 + size_t(nl) > d.size()) break;
        const std::string name = d.substr(o + 8, size_t(nl) - 1);
        const int32_t size = int32_t(RdU32(d, o + 8 + size_t(nl)));
        const size_t p = o + 12 + size_t(nl);
        if (size < 0 || p + size_t(size) > d.size()) break;
        if (type == 2 && size >= 15 && IEq(name, want)) {
            const int tw = RdU16(d, p), th = RdU16(d, p + 2), fmt = uint8_t(d[p + 7]);
            const int32_t ls = int32_t(RdU32(d, p + 11));
            if ((fmt != 1 && fmt != 5) || !tw || !th || tw > 2048 || th > 2048 || ls < 0 || ls + 15 > size) return false;
            std::vector<uint8_t> px;
            if (!DecodeDxt(reinterpret_cast<const uint8_t*>(d.data()) + p + 15, size_t(ls), tw, th, fmt == 5, px)) return false;
            int x0 = 0, y0 = 0, x1 = tw, y1 = keepH > 0 && keepH < th ? keepH : th;
            if (trim) {
                x0 = tw; y0 = th; x1 = 0; y1 = 0;
                for (int y = 0; y < th; y++)
                    for (int x = 0; x < tw; x++)
                        if (px[(size_t(y) * tw + x) * 4 + 3] > 8) { x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x + 1); y1 = std::max(y1, y + 1); }
                if (x0 >= x1) return false;
                x0 = std::max(0, x0 - 2); y0 = std::max(0, y0 - 2); x1 = std::min(tw, x1 + 2); y1 = std::min(th, y1 + 2);
            }
            w = x1 - x0;
            h = y1 - y0;
            rgba.resize(size_t(w) * h * 4);
            for (int y = 0; y < h; y++) memcpy(&rgba[size_t(y) * w * 4], &px[(size_t(y + y0) * tw + x0) * 4], size_t(w) * 4);
            return true;
        }
        o = p + size_t(size);
    }
    return false;
}

// RecompLauncher's setup step (recomplauncher.json "prepare"): --prepare --game <copy>. No window, never asks anything:
// the copy is checked, and installed into game-us or game-jp as dropping it on the window would, with "progress <0..1>
// <text>" lines on stdout for the setup screen. The same disc already in its folder: nothing copied ("Already built").
// A copy that isn't Crimson Skies: "wrong-input game <reason>", so Easy Setup asks for it again. The old game folder is
// moved to _old-files, never deleted. Exit 0 when the game is in place.
int PrepareGame(const fs::path& p0) {
    auto say = [](double f, const std::string& t) { std::printf("progress %.3f %s\n", f, t.c_str()); std::fflush(stdout); };
    auto fail = [](const std::string& t, int code) { std::printf("%s\n", t.c_str()); std::fflush(stdout); return code; };
    std::error_code ec;
    fs::path path = NoTrail(fs::absolute(p0, ec).wstring());
    if (fs::is_regular_file(path, ec) && IEq(PathText(path.filename()), "default.xbe")) path = NoTrail(path.parent_path().wstring());
    say(0, "Checking your copy");
    if (!fs::exists(path, ec)) return fail("wrong-input game Your copy isn't at " + PathText(path) + " any more. Choose it again.", 2);
    std::string head;
    try { head = XbeHead(path); } catch (...) {}
    const std::string disc = DiscOf(head);
    if (disc.empty()) return fail("wrong-input game That isn't Crimson Skies: High Road to Revenge (no default.xbe with its title ID). Choose the disc's folder or its .iso.", 2);
    const fs::path dest = NoTrail(fs::absolute(Root() / (disc == "jp" ? "game-jp" : "game-us"), ec).wstring());
    const std::string version = disc == "jp" ? "jp" : "us";
    // already there: the same disc (the same default.xbe header) in its folder, or the copy picked is that folder
    std::string have;
    try {
        have = XbeHead(dest);
        if (have.empty())
            for (const auto& f : fs::directory_iterator(dest, ec))
                if (Lower(f.path().extension().string()) == ".iso") { have = XbeHead(f.path()); break; }
    } catch (...) {}
    const std::string ls = Lower(PathText(path)), ld = Lower(PathText(dest));
    if ((!have.empty() && have == head) || ls == ld || ls.rfind(ld + "\\", 0) == 0) {
        WriteSmall(Root() / "launcher_version.txt", version);
        std::printf("progress 1 Already built\n");
        std::fflush(stdout);
        return 0;
    }
    if (ld.rfind(ls + "\\", 0) == 0 || (ls.size() == 3 && ld.rfind(ls, 0) == 0))
        return fail("wrong-input game That folder holds the game's install folder. Choose the disc's own folder or its .iso.", 2);
    if (GameRunning()) return fail("Crimson Skies is running. Close it, then press Set Up again.", 3);
    const fs::path temp = dest.wstring() + L".copying";
    // (review 479) a run cancelled between its two renames left the finished copy and no game folder: put it in place
    if (!HasGameIn(dest)) {
        std::string done;
        try { done = XbeHead(temp); } catch (...) {}
        if (done.empty())
            for (const auto& f : fs::directory_iterator(temp, ec))
                if (Lower(f.path().extension().string()) == ".iso") { try { done = XbeHead(f.path()); } catch (...) {} break; }
        // only a copy that finished (its marker is written after the last file) is put in place, never a cut-off one
        if (!done.empty() && done == head && fs::exists(temp / ".copy-complete", ec)) {
            if (fs::exists(dest, ec) && fs::is_empty(dest, ec)) RemoveDirectoryW(dest.c_str());
            if (MoveFileExW(temp.c_str(), dest.c_str(), 0)) {
                WriteSmall(Root() / "launcher_version.txt", version);
                say(1, "Your game files are in place");
                return 0;
            }
        }
    }
    // (review 479) as the window does: the game folder must be movable before gigabytes are copied
    if (fs::exists(dest, ec) && HasGameIn(dest)) {
        const fs::path probe = dest.wstring() + L".check";
        if (!MoveFileExW(dest.c_str(), probe.c_str(), 0))
            return fail("A file in the game folder is open (is the game or an Explorer window using it?). Nothing was changed.", 8);
        bool back = false;
        for (int t = 0; t < 10 && !(back = MoveFileExW(probe.c_str(), dest.c_str(), 0) != 0); t++) Sleep(300);
        if (!back) return fail("The game folder is now named " + PathText(probe.filename()) + ": rename it back to " + PathText(dest.filename()) + ".", 8);
    }
    // a copy left by a cancelled run (the launcher ends the whole step) is moved aside first
    if (fs::exists(temp, ec) && !MoveToOldFiles(temp)) return fail("An unfinished copy is in the way: " + PathText(temp) + ". Nothing was changed.", 6);
    // the files, all of them, before anything is touched (a drive's own system folders at the top are passed over)
    const bool isFile = fs::is_regular_file(path, ec);
    std::vector<fs::path> files;
    uint64_t total = 0;
    if (isFile) { files.push_back(path); total = fs::file_size(path, ec); }
    else for (auto it = fs::recursive_directory_iterator(path, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it.depth() == 0 && it->is_directory(ec)) {
            const std::string n = Lower(PathText(it->path().filename()));
            if (n == "system volume information" || n == "$recycle.bin") { it.disable_recursion_pending(); continue; }
        }
        if (it->is_regular_file(ec)) { files.push_back(it->path()); total += it->file_size(ec); }
    }
    if (ec || files.empty()) return fail("Your game files couldn't be read in full: " + PathText(path) + ". Nothing was changed.", 4);
    ULARGE_INTEGER freeBytes{};
    if (GetDiskFreeSpaceExW(Root().c_str(), &freeBytes, nullptr, nullptr) && total + (uint64_t(200) << 20) > freeBytes.QuadPart) {
        char b[32];
        std::snprintf(b, sizeof b, "%.1f", double(total) / 1073741824.0);
        return fail(std::string("Not enough free space: the game needs ") + b + " GB. Free some space, then press Set Up again.", 5);
    }
    fs::create_directories(temp, ec);
    std::vector<char> buf(size_t(4) << 20);
    uint64_t done = 0;
    auto gb = [](uint64_t b) { char t[32]; std::snprintf(t, sizeof t, "%.2f GB", double(b) / 1073741824.0); return std::string(t); };
    auto lastSaid = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    std::string failed;
    for (const auto& f : files) {
        std::error_code e2;
        const fs::path to = isFile ? temp / (f.stem().wstring() + L".iso") : temp / fs::relative(f, path, e2);
        fs::create_directories(to.parent_path(), e2);
        std::ifstream in(f, std::ios::binary);
        std::ofstream out(to, std::ios::binary | std::ios::trunc);
        if (!in || !out) { failed = "couldn't open " + PathText(f.filename()); break; }
        uint64_t fileDone = 0;
        while (in) {
            in.read(buf.data(), std::streamsize(buf.size()));
            const std::streamsize n = in.gcount();
            if (n <= 0) break;
            out.write(buf.data(), n);
            if (!out) { failed = "the disk is full, or the file can't be written"; break; }
            done += uint64_t(n);
            fileDone += uint64_t(n);
            const auto now = std::chrono::steady_clock::now();
            if (now - lastSaid >= std::chrono::milliseconds(250)) {
                lastSaid = now;
                say(total ? 0.02 + 0.96 * double(done) / double(total) : 0.5, "Copying your game files: " + gb(done) + " of " + gb(total));
            }
        }
        if (!failed.empty()) break;
        std::error_code e3;
        const uint64_t want = fs::file_size(f, e3);
        if (in.bad() || (!e3 && fileDone != want)) { failed = "couldn't read " + PathText(f.filename()); break; }
        out.flush();
        out.close();
        if (out.fail()) { failed = "the disk is full, or the file can't be written"; break; }
    }
    if (!failed.empty()) {
        MoveToOldFiles(temp);
        return fail("The game files couldn't be copied: " + failed + ". Nothing was changed.", 7);
    }
    // (review 479) the copy is whole: marked, so a run cancelled before the renames below can put it in place later
    { std::ofstream mark(temp / ".copy-complete", std::ios::trunc); mark << "1"; }
    say(0.99, "Putting the game in place");
    // the old game folder aside, the copy in its place: two renames on one drive
    if (fs::exists(dest, ec)) {
        const fs::path aside = Root() / "_old-files" / (dest.filename().wstring() + W("-" + Stamp()));
        fs::create_directories(aside.parent_path(), ec);
        if (!MoveFileExW(dest.c_str(), aside.c_str(), 0)) {
            MoveToOldFiles(temp);
            return fail("A file in the game folder is open (is the game or an Explorer window using it?). Nothing was changed.", 8);
        }
        if (!MoveFileExW(temp.c_str(), dest.c_str(), 0)) {
            if (!MoveFileExW(aside.c_str(), dest.c_str(), 0))   // (review 479) said as it is, as the window does
                return fail("The game folder is now " + PathText(aside) + " and the copy " + PathText(temp) + ". Move the game folder back to " + PathText(dest) + ".", 9);
            MoveToOldFiles(temp);
            return fail("The copy couldn't be put in place. Nothing was changed.", 9);
        }
        for (const auto& e : fs::directory_iterator(aside, ec))
            if (PathText(e.path().filename()).rfind("PUT_", 0) == 0) MoveFileExW(e.path().c_str(), (dest / e.path().filename()).c_str(), 0);
        if (fs::is_empty(aside, ec)) RemoveDirectoryW(aside.c_str());   // only the empty folder this made
    } else if (!MoveFileExW(temp.c_str(), dest.c_str(), 0)) {
        MoveToOldFiles(temp);
        return fail("The copy couldn't be put in place. Nothing was changed.", 9);
    }
    WriteSmall(Root() / "launcher_version.txt", version);
    say(1, disc == "jp" ? "The Japanese disc is installed" : disc == "us" ? "The US disc is installed" : "The European disc is installed (it plays as the US version)");
    return 0;
}

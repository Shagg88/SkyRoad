// SkyRoad's launcher: text, files, settings.toml, this PC, the internet (WinHTTP), checksums (BCrypt) and zips (miniz).
// The settings file is read and written exactly as the C# launcher (the old Launcher.cs, before 2026-11-29) does.
#include "launcher.h"

#include <bcrypt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>

#include <miniz.h>

#include "app/menu_look.h"
#include "lang_data.h"

std::wstring W(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
std::string U(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
static fs::path g_root;
fs::path Root() {
    if (g_root.empty()) {
        wchar_t b[MAX_PATH * 4];
        DWORD n = GetModuleFileNameW(nullptr, b, DWORD(std::size(b)));
        g_root = fs::path(std::wstring(b, n)).parent_path();
    }
    return g_root;
}
std::string Trim(std::string s) {
    while (!s.empty() && (unsigned char)s.back() <= ' ') s.pop_back();
    size_t i = 0;
    while (i < s.size() && (unsigned char)s[i] <= ' ') i++;
    return s.substr(i);
}
// a small text file of the launcher's own, or def when missing or unreadable (as ReadSmall)
std::string ReadSmall(const fs::path& p, const std::string& def) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return def;
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) s = s.substr(3);
    return Trim(s);
}
void WriteSmall(const fs::path& p, const std::string& v) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (f) f << v;
}
std::string Env(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "";
}

// ---------------------------------------------------------------------------------------------------------------
// languages (as Launcher.cs: LangCodes, LangNames, WindowsLanguage, Language, T)
const char* kLangCodes[14] = {"en", "ja", "fr", "de", "es", "es-419", "it", "pt", "ru", "pl", "zh", "zh-TW", "ko", "tr"};
const char* kLangNames[14] = {"English", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", "Fran\xC3\xA7" "ais", "Deutsch",
                                   "Espa\xC3\xB1ol (Espa\xC3\xB1" "a)", "Espa\xC3\xB1ol (Latinoam\xC3\xA9rica)", "Italiano",
                                   "Portugu\xC3\xAAs (Brasil)", "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9", "Polski",
                                   "\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87", "\xE7\xB9\x81\xE9\xAB\x94\xE4\xB8\xAD\xE6\x96\x87",
                                   "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4", "T\xC3\xBCrk\xC3\xA7" "e"};
static bool IsLang(const std::string& c) {
    for (const char* k : kLangCodes) if (c == k) return true;
    return false;
}
std::string WindowsLanguage() {
    wchar_t n[LOCALE_NAME_MAX_LENGTH] = {};
    ULONG count = 0, len = LOCALE_NAME_MAX_LENGTH;
    std::string name;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, n, &len) && n[0]) name = U(n);
    else if (GetUserDefaultLocaleName(n, LOCALE_NAME_MAX_LENGTH)) name = U(n);
    std::string two = name.substr(0, name.find('-'));
    for (auto& c : two) c = char(std::tolower((unsigned char)c));
    auto starts = [&](const char* p) { return name.rfind(p, 0) == 0; };
    if (two == "es") return name == "es" || starts("es-ES") ? "es" : "es-419";
    if (two == "zh") return starts("zh-TW") || starts("zh-HK") || starts("zh-MO") || starts("zh-Hant") ? "zh-TW" : "zh";
    return IsLang(two) ? two : "en";
}
static fs::path LanguageIni() { return Root() / "launcher_language.txt"; }
static std::string g_lang;
std::string Language() {
    if (!g_lang.empty()) return g_lang;
    std::string pick = ReadSmall(LanguageIni(), "auto");
    std::string test = Env("XBE_LAUNCHER_LANG");
    if (IsLang(test)) pick = test;
    if (!IsLang(pick)) pick = WindowsLanguage();
    return g_lang = pick;
}
static std::map<std::string, std::string> g_tr;
void LoadTranslations() {
    const std::string lang = Language();
    if (lang == "en") return;
    for (const LangFile* f = kLangFiles; f->code; f++) {
        if (lang != f->code) continue;
        std::istringstream in(f->text);
        std::string l;
        auto unescape = [](std::string s) {
            for (size_t p; (p = s.find("\\n")) != std::string::npos;) s.replace(p, 2, "\n");
            return s;
        };
        while (std::getline(in, l)) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (l.size() >= 3 && (unsigned char)l[0] == 0xEF && (unsigned char)l[1] == 0xBB) l = l.substr(3);
            size_t tab = l.find('\t');
            if (tab == std::string::npos || tab == 0 || l[0] == '#') continue;
            std::string v = l.substr(tab + 1);
            if (!v.empty()) g_tr[unescape(l.substr(0, tab))] = unescape(v);
        }
    }
}
const char* T(const char* en) {
    auto it = g_tr.find(en);
    return it != g_tr.end() ? it->second.c_str() : en;
}
std::string Ts(const std::string& en) { return T(en.c_str()); }

// the look code's two needs (sdk/runtime/app/app.h): the fonts beside the exe, and its words in this language
namespace app {
// the fonts beside the launcher (a release), else beside the game (a developer's copy at the project's root: job 418)
std::filesystem::path ExeDir() {
    std::error_code ec;
    return fs::is_directory(Root() / "fonts", ec) ? Root() : GameExeDir();
}
const char* Tr(const char* english) {
    if (std::string(english) == "GAME PAUSED") return T("Settings");   // the header's name: this screen's
    return T(english);
}
}  // namespace app

// ---------------------------------------------------------------------------------------------------------------
// settings.toml, read and written line by line as Launcher.cs does (LoadToml, Get, Set, TomlString, SaveToml)
fs::path SettingsPath() { return Root() / "settings.toml"; }
static std::vector<std::string> g_lines;
static bool g_held = false;
bool SettingsHeld() { return g_held; }   // the file couldn't be read: never written over
void LoadToml() {
    g_lines.clear();
    for (int i = 0;; i++) {
        std::error_code ec;
        if (!fs::exists(SettingsPath(), ec)) return;
        HANDLE h = CreateFileW(SettingsPath().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            DWORD e = GetLastError();
            if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return;
            if (e == ERROR_ACCESS_DENIED || i >= 20) break;
            Sleep(100);
            continue;
        }
        std::string all;
        char buf[65536];
        DWORD got = 0;
        while (ReadFile(h, buf, sizeof buf, &got, nullptr) && got) all.append(buf, got);
        CloseHandle(h);
        if (all.size() >= 3 && (unsigned char)all[0] == 0xEF && (unsigned char)all[1] == 0xBB && (unsigned char)all[2] == 0xBF) all = all.substr(3);
        std::string l;
        for (size_t p = 0; p <= all.size();) {   // lines as .NET's ReadLine splits them: \r\n, \n or \r
            size_t e = all.find_first_of("\r\n", p);
            if (e == std::string::npos) {
                if (p < all.size()) g_lines.push_back(all.substr(p));
                break;
            }
            g_lines.push_back(all.substr(p, e - p));
            p = e + ((all[e] == '\r' && e + 1 < all.size() && all[e + 1] == '\n') ? 2 : 1);
        }
        return;
    }
    g_held = true;
}
static std::string SectionOf(const std::string& l) {   // "[ name ]" -> "name", as Trim('[', ']').Trim()
    size_t a = l.find_first_not_of('['), b = l.find_last_not_of(']');
    return a == std::string::npos || b < a ? "" : Trim(l.substr(a, b - a + 1));
}
std::string Get(const std::string& section, const std::string& key, const std::string& def) {
    std::string cur;
    for (const auto& raw : g_lines) {
        std::string l = Trim(raw);
        if (!l.empty() && l[0] == '[') { cur = SectionOf(l); continue; }
        if (cur != section) continue;
        size_t eq = l.find('=');
        if (eq == std::string::npos || eq == 0 || Trim(l.substr(0, eq)) != key) continue;
        std::string v = Trim(l.substr(eq + 1));
        if (!v.empty() && v[0] == '"') {
            std::string o;
            for (size_t i = 1; i < v.size(); i++) {
                char c = v[i];
                if (c == '"') break;
                if (c == '\\' && i + 1 < v.size()) {
                    char n = v[++i];
                    o += n == 'n' ? '\n' : n == 't' ? '\t' : n;
                    continue;
                }
                o += c;
            }
            return o;
        }
        size_t hash = v.find(" #");
        if (hash != std::string::npos) v = Trim(v.substr(0, hash));
        while (!v.empty() && v.front() == '"') v.erase(v.begin());
        while (!v.empty() && v.back() == '"') v.pop_back();
        return v;
    }
    return def;
}
static std::string TomlString(const std::string& v) {
    std::string o = "\"";
    for (char c : v) {
        if (c == '\\' || c == '"') o += '\\';
        if ((unsigned char)c < ' ' || c == '\x7f') continue;
        o += c;
    }
    return o + "\"";
}
void Set(const std::string& section, const std::string& key, const std::string& value, bool quote) {
    const std::string text = key + " = " + (quote ? TomlString(value) : value);
    std::string cur;
    int secEnd = -1;
    for (int i = 0; i < int(g_lines.size()); i++) {
        std::string l = Trim(g_lines[size_t(i)]);
        if (!l.empty() && l[0] == '[') { cur = SectionOf(l); if (cur == section) secEnd = i + 1; continue; }
        if (cur != section) continue;
        secEnd = i + 1;
        size_t eq = l.find('=');
        if (eq != std::string::npos && eq > 0 && Trim(l.substr(0, eq)) == key) { g_lines[size_t(i)] = text; return; }
    }
    if (secEnd < 0) {
        if (!g_lines.empty() && Trim(g_lines.back()) != "") g_lines.push_back("");
        g_lines.push_back("[" + section + "]");
        g_lines.push_back(text);
    } else {
        g_lines.insert(g_lines.begin() + secEnd, text);
    }
}
// written beside the file and moved over it (never half a file); false when it couldn't be
bool SaveToml() {
    if (g_held) return false;
    const fs::path tmp = SettingsPath().wstring() + L".launcher.new";
    for (int i = 0;; i++) {
        bool ok = false;
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (f) {
                for (const auto& l : g_lines) f << l << "\r\n";
                ok = bool(f);
            }
        }
        if (ok) {
            std::error_code ec;
            if (fs::exists(SettingsPath(), ec)) ok = ReplaceFileW(SettingsPath().c_str(), tmp.c_str(), nullptr, 0, nullptr, nullptr);
            else ok = MoveFileW(tmp.c_str(), SettingsPath().c_str());
            if (ok) return true;
        }
        if (i < 20) { Sleep(100); continue; }
        std::error_code ec;
        if (!fs::exists(SettingsPath(), ec) && fs::exists(tmp, ec)) MoveFileW(tmp.c_str(), SettingsPath().c_str());
        return false;
    }
}
double Dec(const std::string& v, double def) {
    // as .NET's decimal.TryParse: the whole text a plain number, else the default (review: stod took "100abc", hex, inf)
    const std::string t = Trim(v);
    if (t.empty() || t.find_first_not_of("0123456789+-.eE") != std::string::npos) return def;
    char* end = nullptr;
    const double d = std::strtod(t.c_str(), &end);
    return end && *end == 0 && std::isfinite(d) ? d : def;
}

// ---------------------------------------------------------------------------------------------------------------
// this PC
bool OnWine() {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    return nt && GetProcAddress(nt, "wine_get_version");
}
// an NVIDIA RTX card (DLSS); when no card can be told, true, as HasRtx
bool HasRtx() {
    bool any = false;
    for (DWORD i = 0; i < 16; i++) {
        DISPLAY_DEVICEW dd{};
        dd.cb = sizeof dd;
        if (!EnumDisplayDevicesW(nullptr, i, &dd, 0)) break;
        if (!dd.DeviceID[0]) continue;
        any = true;
        std::string id = U(dd.DeviceID), name = U(dd.DeviceString);
        for (auto& c : id) c = char(std::toupper((unsigned char)c));
        for (auto& c : name) c = char(std::toupper((unsigned char)c));
        bool nv = id.find("VEN_10DE") != std::string::npos || name.find("NVIDIA") != std::string::npos;
        if (nv && name.find("RTX") != std::string::npos) return true;
    }
    return !any;
}

// ---------------------------------------------------------------------------------------------------------------
// more text and files
std::string Lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string PathText(const fs::path& p) { return U(p.wstring()); }
bool ReadFile(const fs::path& p, std::string& out, size_t max) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    uint64_t start = uint64_t(size.QuadPart) > max ? uint64_t(size.QuadPart) - max : 0;   // a long one: its end
    LARGE_INTEGER at{};
    at.QuadPart = LONGLONG(start);
    SetFilePointerEx(h, at, nullptr, FILE_BEGIN);
    out.clear();
    char buf[65536];
    DWORD got = 0;
    while (::ReadFile(h, buf, sizeof buf, &got, nullptr) && got) out.append(buf, got);
    CloseHandle(h);
    return true;
}
std::string Stamp(const char* fmt) {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    char b[64];
    std::strftime(b, sizeof b, fmt, &tm);
    return b;
}
fs::path Unused(const fs::path& dir, const std::string& name, const std::string& ext) {
    std::error_code ec;
    auto taken = [&](const fs::path& f) {
        return fs::exists(f, ec) || fs::exists(f.wstring() + L".incomplete", ec) || fs::exists(f.wstring() + L".tmp", ec);
    };
    fs::path f = dir / W(name + ext);
    for (int i = 2; taken(f); i++) f = dir / W(name + "-" + std::to_string(i) + ext);
    return f;
}
bool MoveToOldFiles(const fs::path& p) {
    std::error_code ec;
    const fs::path d = Root() / "_old-files";
    fs::create_directories(d, ec);
    fs::path to = d / (p.filename().wstring() + W("-" + Stamp()));
    for (int i = 2; fs::exists(to, ec); i++) to = d / (p.filename().wstring() + W("-" + Stamp() + "-" + std::to_string(i)));
    return MoveFileExW(p.c_str(), to.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH) != 0;
}
std::string Sha256File(const fs::path& p) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "";
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hh = nullptr;
    std::string r;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 && BCryptCreateHash(alg, &hh, nullptr, 0, nullptr, 0, 0) == 0) {
        std::vector<unsigned char> buf(1 << 20);
        DWORD got = 0;
        bool ok = true;
        while ((ok = ::ReadFile(h, buf.data(), DWORD(buf.size()), &got, nullptr) != 0) && got) BCryptHashData(hh, buf.data(), got, 0);
        unsigned char d[32];
        if (ok && BCryptFinishHash(hh, d, 32, 0) == 0) {
            char x[3];
            for (unsigned char c : d) { snprintf(x, sizeof x, "%02x", c); r += x; }
        }
        BCryptDestroyHash(hh);
    }
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(h);
    return r;
}
bool FlushFile(const fs::path& p) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const bool ok = FlushFileBuffers(h) != 0;
    CloseHandle(h);
    return ok;
}
std::string HeldNote() {
    return Ts("Your settings file is in use by another program (OneDrive or an antivirus?), so it was left as it is. Close that program, or wait a moment, and open the launcher again.");
}

// ---------------------------------------------------------------------------------------------------------------
// this PC and the game
bool GameRunning() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e))
        found = _wcsicmp(e.szExeFile, L"CrimsonSkies.exe") == 0 || _wcsicmp(e.szExeFile, L"CrimsonSkiesUS.exe") == 0;
    CloseHandle(snap);
    return found;
}
fs::path GameExeDir() {
    std::error_code ec;
    for (const fs::path& d : {Root(), Root() / "out" / "build" / "release"})
        if (fs::exists(d / "CrimsonSkies.exe", ec) || fs::exists(d / "CrimsonSkiesUS.exe", ec)) return d;
    return Root();
}
std::string GameFolder(bool us) {
    fs::path g = Root() / (us ? "game-us" : "game-jp");
    std::error_code ec;
    if (!fs::is_directory(g, ec)) g = us ? Root() / "games" / "xbox-us" / "crimson-skies" : Root() / "assets";
    if (!fs::is_directory(g, ec)) g = Root();
    std::string s = PathText(g);
    if (s.size() <= 3) return !s.empty() && s.back() == '\\' ? s + "." : s;
    while (!s.empty() && s.back() == '\\') s.pop_back();
    return s;
}
bool UnderRecompLauncher() { return Env("RECOMPLAUNCHER") == "1"; }
std::string AppVersion() {
    std::error_code ec;
    return fs::exists(Root() / "version.txt", ec) ? ReadSmall(Root() / "version.txt", "dev") : "dev";
}
// the graphics card's name and memory, from Windows' own record of its display drivers (as GpuInfo)
void GpuInfo(std::string& name, uint64_t& bytes) {
    name.clear();
    bytes = 0;
    HKEY cls;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}", 0, KEY_READ, &cls)) return;
    wchar_t sub[256];
    for (DWORD i = 0;; i++) {
        DWORD n = 256;
        if (RegEnumKeyExW(cls, i, sub, &n, nullptr, nullptr, nullptr, nullptr)) break;
        if (n != 4) continue;
        HKEY k;
        if (RegOpenKeyExW(cls, sub, 0, KEY_READ, &k)) continue;
        uint64_t b = 0;
        unsigned char data[16] = {};
        DWORD type = 0, len = sizeof data;
        if (!RegQueryValueExW(k, L"HardwareInformation.qwMemorySize", nullptr, &type, data, &len) ||
            (len = sizeof data, !RegQueryValueExW(k, L"HardwareInformation.MemorySize", nullptr, &type, data, &len))) {
            if (len >= 8) memcpy(&b, data, 8);
            else if (len >= 4) { uint32_t v; memcpy(&v, data, 4); b = v; }
        }
        if (b > bytes) {
            bytes = b;
            wchar_t desc[256] = {};
            DWORD dl = sizeof desc - sizeof(wchar_t);
            if (!RegQueryValueExW(k, L"DriverDesc", nullptr, nullptr, reinterpret_cast<BYTE*>(desc), &dl)) name = U(desc);
        }
        RegCloseKey(k);
    }
    RegCloseKey(cls);
}
// 0 Original, 1 Balanced, 2 High, 3 Ultra: by the graphics card's memory, one step down on a 4K screen (as the C#)
int RecommendedPreset() {
    std::string name;
    uint64_t bytes;
    GpuInfo(name, bytes);
    const uint64_t gb = bytes >> 30;
    int p = gb >= 10 ? 3 : gb >= 6 ? 2 : 1;
    if (GetSystemMetrics(SM_CYSCREEN) >= 2000 && p > 1) p--;
    return p;
}
std::string PcSummary() {
    std::string name;
    uint64_t bytes;
    GpuInfo(name, bytes);
    char gb[32] = "";
    if (bytes) snprintf(gb, sizeof gb, ", %g GB", double(bytes >> 20) / 1024.0);
    return (name.empty() ? Ts("Graphics card not found") : name) + gb + "\n" + std::to_string(GetSystemMetrics(SM_CXSCREEN)) + "x" +
           std::to_string(GetSystemMetrics(SM_CYSCREEN));
}

// ---------------------------------------------------------------------------------------------------------------
// programs, folders, links
void OpenFolder(const fs::path& p) { ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
void ShowInFolder(const fs::path& file) {
    const std::wstring a = L"/select,\"" + file.wstring() + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", a.c_str(), nullptr, SW_SHOWNORMAL);
}
void OpenUrl(const std::string& url) {
    if (url.rfind("https://", 0) != 0) return;   // only web pages
    ShellExecuteW(nullptr, L"open", W(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
int RunHidden(const std::wstring& exe, const std::wstring& args, const fs::path& dir, std::string* out, DWORD timeoutMs) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (out && !CreatePipe(&rd, &wr, &sa, 0)) return -1;
    if (rd) SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW | (out ? STARTF_USESTDHANDLES : 0);
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = nullptr;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    const BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, out != nullptr, CREATE_NO_WINDOW, nullptr,
                                   dir.empty() ? nullptr : dir.c_str(), &si, &pi);
    if (wr) CloseHandle(wr);
    if (!ok) { if (rd) CloseHandle(rd); return -1; }
    const ULONGLONG until = GetTickCount64() + timeoutMs;
    bool late = false;
    if (out) {   // read as it comes, so a full pipe never holds the program up
        out->clear();
        char buf[4096];
        for (;;) {
            DWORD avail = 0;
            if (!PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr)) break;   // the program closed its end
            if (avail) {
                DWORD got = 0;
                if (!::ReadFile(rd, buf, std::min<DWORD>(avail, sizeof buf), &got, nullptr) || !got) break;
                out->append(buf, got);
                continue;
            }
            if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) {
                while (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail) {
                    DWORD got = 0;
                    if (!::ReadFile(rd, buf, std::min<DWORD>(avail, sizeof buf), &got, nullptr) || !got) break;
                    out->append(buf, got);
                }
                break;
            }
            if (GetTickCount64() > until) { late = true; break; }
        }
        CloseHandle(rd);
    }
    if (!late) late = WaitForSingleObject(pi.hProcess, DWORD(std::max<LONGLONG>(0, LONGLONG(until) - LONGLONG(GetTickCount64())))) != WAIT_OBJECT_0;
    if (late) TerminateProcess(pi.hProcess, 1);
    DWORD code = DWORD(-1);
    if (!late) GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return late ? -1 : int(code);
}

// ---------------------------------------------------------------------------------------------------------------
// the internet: WinHTTP, redirects followed (GitHub's downloads go to its file servers), TLS checked by Windows
struct Net {
    HINTERNET s = nullptr, c = nullptr, r = nullptr;
    ~Net() {
        if (r) WinHttpCloseHandle(r);
        if (c) WinHttpCloseHandle(c);
        if (s) WinHttpCloseHandle(s);
    }
};
static bool Open(Net& n, const std::string& url, DWORD timeoutMs, std::string& err) {
    std::wstring wurl = W(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof uc;
    wchar_t host[256] = {}, path[2048] = {};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
    wchar_t extra[2048] = {};
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 2048;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) { err = "not an https address"; return false; }
    n.s = WinHttpOpen(L"SkyRoad-Launcher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!n.s) n.s = WinHttpOpen(L"SkyRoad-Launcher", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);   // Windows 7, Wine
    if (!n.s) { err = "no internet library"; return false; }
    WinHttpSetTimeouts(n.s, int(timeoutMs), int(timeoutMs), int(timeoutMs), int(timeoutMs));
    DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    WinHttpSetOption(n.s, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls);
    n.c = WinHttpConnect(n.s, host, uc.nPort, 0);
    const std::wstring obj = std::wstring(path) + extra;
    n.r = n.c ? WinHttpOpenRequest(n.c, L"GET", obj.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    if (!n.r) { err = "couldn't reach " + U(host); return false; }
    const wchar_t* hdr = L"Accept: application/vnd.github+json, */*\r\n";
    if (!WinHttpSendRequest(n.r, hdr, DWORD(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(n.r, nullptr)) {
        err = "no answer from " + U(host) + " (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    DWORD status = 0, len = sizeof status;
    WinHttpQueryHeaders(n.r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &len, nullptr);
    if (status != 200) { err = U(host) + " answered " + std::to_string(status); return false; }
    return true;
}
bool HttpGet(const std::string& url, std::string& body, DWORD timeoutMs) {
    Net n;
    std::string err;
    if (!Open(n, url, timeoutMs, err)) return false;
    body.clear();
    char buf[16384];
    for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(n.r, buf, sizeof buf, &got)) return false;
        if (!got) return true;
        body.append(buf, got);
        if (body.size() > (size_t(32) << 20)) return false;   // no page is this big
    }
}
bool HttpDownload(const std::string& url, const fs::path& to, const std::function<bool(uint64_t, uint64_t)>& progress, std::string& err) {
    Net n;
    if (!Open(n, url, 30000, err)) return false;
    uint64_t total = 0;
    wchar_t lenText[32] = {};
    DWORD ll = sizeof lenText;
    if (WinHttpQueryHeaders(n.r, WINHTTP_QUERY_CONTENT_LENGTH, nullptr, lenText, &ll, nullptr)) total = _wcstoui64(lenText, nullptr, 10);
    HANDLE f = CreateFileW(to.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) { err = "couldn't write " + PathText(to.filename()); return false; }
    std::vector<char> buf(1 << 18);
    uint64_t done = 0;
    bool ok = true;
    for (;;) {
        DWORD got = 0, put = 0;
        if (!WinHttpReadData(n.r, buf.data(), DWORD(buf.size()), &got)) { err = "the download stopped (" + std::to_string(GetLastError()) + ")"; ok = false; break; }
        if (!got) break;
        if (!WriteFile(f, buf.data(), got, &put, nullptr) || put != got) { err = "the disk is full, or the file can't be written"; ok = false; break; }
        done += got;
        if (progress && !progress(done, total)) { err = Ts("stopped"); ok = false; break; }
    }
    if (ok && total && done != total) { err = "the download was cut short"; ok = false; }
    FlushFileBuffers(f);
    CloseHandle(f);
    return ok;
}

// ---------------------------------------------------------------------------------------------------------------
// zips (miniz): written beside, named .zip by the caller only once whole
struct ZipOut { mz_zip_archive z{}; fs::path file; FILE* fp = nullptr; };
void ZipOutDel::operator()(ZipOut* z) const {
    if (z && z->fp) { mz_zip_writer_end(&z->z); fclose(z->fp); }   // given up part way: closed, the caller names it
    delete z;
}
ZipPtr ZipCreate(const fs::path& file, std::string& err) {
    ZipPtr z(new ZipOut());
    z->file = file;
    if (_wfopen_s(&z->fp, file.c_str(), L"wb") || !z->fp) { err = "couldn't make " + PathText(file.filename()); return nullptr; }
    if (!mz_zip_writer_init_cfile(&z->z, z->fp, 0)) { fclose(z->fp); z->fp = nullptr; err = "couldn't start the zip"; return nullptr; }
    return z;
}
bool ZipAddText(ZipOut& z, const std::string& name, const std::string& text) {
    return mz_zip_writer_add_mem(&z.z, name.c_str(), text.data(), text.size(), MZ_DEFAULT_COMPRESSION) != 0;
}
bool ZipAddFile(ZipOut& z, const std::string& name, const fs::path& file) {
    FILE* in = nullptr;
    if (_wfopen_s(&in, file.c_str(), L"rb") || !in) return false;
    _fseeki64(in, 0, SEEK_END);
    const int64_t size = _ftelli64(in);
    _fseeki64(in, 0, SEEK_SET);
    const bool ok = size >= 0 && mz_zip_writer_add_cfile(&z.z, name.c_str(), in, mz_uint64(size), nullptr, nullptr, 0,
                                                         MZ_DEFAULT_COMPRESSION, nullptr, 0, nullptr, 0) != 0;
    fclose(in);
    return ok;
}
bool ZipFinish(ZipPtr z, std::string& err) {
    bool ok = mz_zip_writer_finalize_archive(&z->z) != 0;
    ok = mz_zip_writer_end(&z->z) != 0 && ok;
    ok = fflush(z->fp) == 0 && ok;
    ok = fclose(z->fp) == 0 && ok;
    z->fp = nullptr;
    if (!ok) err = Ts("the zip couldn't be finished (is the disk full?)");
    return ok;
}
// (TODO #57) a finished zip named .zip only once it's really there and reads back with every entry; else .incomplete
bool ZipPublish(const fs::path& tmp, const fs::path& zip, size_t entries, std::string& err) {
    if (!MoveFileExW(tmp.c_str(), zip.c_str(), 0)) {
        err = Ts("the finished zip couldn't be named ") + PathText(zip.filename()) + " (" + std::to_string(GetLastError()) + ")";
        MoveFileExW(tmp.c_str(), (zip.wstring() + L".incomplete").c_str(), 0);
        return false;
    }
    std::vector<std::pair<std::string, uint64_t>> list;
    std::string e2;
    if (!ZipList(zip, list, e2) || list.size() != entries) {
        err = Ts("the finished zip doesn't read back whole") + (e2.empty() ? "" : " (" + e2 + ")");
        MoveFileExW(zip.c_str(), (zip.wstring() + L".incomplete").c_str(), 0);
        return false;
    }
    return true;
}
static bool ZipOpen(mz_zip_archive& z, FILE*& fp, const fs::path& file, std::string& err) {
    fp = nullptr;
    if (_wfopen_s(&fp, file.c_str(), L"rb") || !fp) { err = "couldn't open " + PathText(file.filename()); return false; }
    _fseeki64(fp, 0, SEEK_END);
    const int64_t size = _ftelli64(fp);
    _fseeki64(fp, 0, SEEK_SET);
    if (!mz_zip_reader_init_cfile(&z, fp, mz_uint64(size), 0)) { fclose(fp); err = Ts("it isn't a zip that can be read"); return false; }
    return true;
}
bool ZipList(const fs::path& file, std::vector<std::pair<std::string, uint64_t>>& entries, std::string& err) {
    mz_zip_archive z{};
    FILE* fp;
    if (!ZipOpen(z, fp, file, err)) return false;
    entries.clear();
    const mz_uint n = mz_zip_reader_get_num_files(&z);
    for (mz_uint i = 0; i < n; i++) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&z, i, &st)) continue;
        std::string name = st.m_filename;
        std::replace(name.begin(), name.end(), '\\', '/');
        entries.push_back({name, st.m_uncomp_size});
    }
    mz_zip_reader_end(&z);
    fclose(fp);
    return true;
}
bool ZipExtract(const fs::path& file, const std::string& name, const fs::path& to, std::string& err) {
    mz_zip_archive z{};
    FILE* fp;
    if (!ZipOpen(z, fp, file, err)) return false;
    bool ok = false;
    const mz_uint n = mz_zip_reader_get_num_files(&z);
    for (mz_uint i = 0; i < n; i++) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&z, i, &st)) continue;
        std::string nm = st.m_filename;
        std::replace(nm.begin(), nm.end(), '\\', '/');
        if (nm != name) continue;
        std::error_code ec;
        fs::create_directories(to.parent_path(), ec);
        FILE* out = nullptr;
        if (_wfopen_s(&out, to.c_str(), L"wb") || !out) { err = "couldn't write " + PathText(to.filename()); break; }
        ok = mz_zip_reader_extract_to_cfile(&z, i, out, 0) != 0;
        ok = fclose(out) == 0 && ok;
        if (!ok) err = Ts("a file in the zip couldn't be unpacked: ") + name;
        break;
    }
    if (!ok && err.empty()) err = "not in the zip: " + name;
    mz_zip_reader_end(&z);
    fclose(fp);
    return ok;
}

// SkyRoad's launcher: what its parts share (main.cpp draws the window; util.cpp the files, settings, internet and
// zips; features.cpp what the buttons do: updates, saves, mods, Online, Add to Steam, reports, the disc).
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// ---- text and files (util.cpp)
std::wstring W(const std::string& s);
std::string U(const std::wstring& w);
std::string Trim(std::string s);
std::string Lower(std::string s);
std::string Env(const char* name);
fs::path Root();                                       // the launcher's folder
std::string PathText(const fs::path& p);               // a path as UTF-8 text
std::string ReadSmall(const fs::path& p, const std::string& def);
void WriteSmall(const fs::path& p, const std::string& v);
bool ReadFile(const fs::path& p, std::string& out, size_t max = size_t(64) << 20);
std::string Stamp(const char* fmt = "%Y-%m-%d_%H-%M-%S");   // the time now, for file names
fs::path Unused(const fs::path& dir, const std::string& name, const std::string& ext);   // name, name-2, name-3...
bool MoveToOldFiles(const fs::path& p);                // moved into _old-files (Shagg's rule: nothing deleted)
std::string Sha256File(const fs::path& p);             // lower-case hex, "" when unreadable
bool FlushFile(const fs::path& p);                     // on the disk, not only in Windows' cache

// ---- languages
std::string Language();
std::string WindowsLanguage();
const char* T(const char* en);
std::string Ts(const std::string& en);
void LoadTranslations();
extern const char* kLangCodes[14];
extern const char* kLangNames[14];

// ---- settings.toml (as the C# launcher's LoadToml / Get / Set / SaveToml)
fs::path SettingsPath();
void LoadToml();
bool SettingsHeld();
std::string Get(const std::string& section, const std::string& key, const std::string& def);
void Set(const std::string& section, const std::string& key, const std::string& value, bool quote);
bool SaveToml();
double Dec(const std::string& v, double def);
std::string HeldNote();

// ---- this PC and the game
bool OnWine();
bool HasRtx();
bool GameRunning();
fs::path GameExeDir();                                 // where CrimsonSkies.exe is (this folder, or a build's)
std::string GameFolder(bool us);                       // the game's files, for --game
bool UnderRecompLauncher();
std::string AppVersion();                              // version.txt, "dev" without one
void GpuInfo(std::string& name, uint64_t& bytes);
int RecommendedPreset();
std::string PcSummary();

// ---- programs, folders, links
void OpenFolder(const fs::path& p);                    // in Explorer
void ShowInFolder(const fs::path& file);               // Explorer with the file chosen
void OpenUrl(const std::string& url);
// a program run without a window; its exit code (-1 when it couldn't start or ran over the time); its output when asked
int RunHidden(const std::wstring& exe, const std::wstring& args, const fs::path& dir, std::string* out, DWORD timeoutMs);

// ---- the internet (WinHTTP; GitHub's API asks for a User-Agent)
bool HttpGet(const std::string& url, std::string& body, DWORD timeoutMs = 15000);
// a download into a file; progress(done, total) returns false to stop; err says why it failed
bool HttpDownload(const std::string& url, const fs::path& to, const std::function<bool(uint64_t, uint64_t)>& progress, std::string& err);

// ---- zips (miniz)
struct ZipOut;   // a zip being written
struct ZipOutDel { void operator()(ZipOut* z) const; };
using ZipPtr = std::unique_ptr<ZipOut, ZipOutDel>;
ZipPtr ZipCreate(const fs::path& file, std::string& err);
bool ZipAddText(ZipOut& z, const std::string& name, const std::string& text);
bool ZipAddFile(ZipOut& z, const std::string& name, const fs::path& file);
bool ZipFinish(ZipPtr z, std::string& err);
bool ZipPublish(const fs::path& tmp, const fs::path& zip, size_t entries, std::string& err);   // named only once it reads back whole
// a zip's entries (names with '/'), each with its size; false when it can't be read
bool ZipList(const fs::path& file, std::vector<std::pair<std::string, uint64_t>>& entries, std::string& err);
// one entry out to a file
bool ZipExtract(const fs::path& file, const std::string& name, const fs::path& to, std::string& err);

// ---- the window's side: messages, questions and work in the background (main.cpp)
void Message(const std::string& title, const std::string& text);
void Ask(const std::string& title, const std::string& text, const std::string& yes, const std::string& no, std::function<void(bool)> then);
// work on a thread of its own, a box over the window saying status; then() on the window's thread when it ends
struct Job {
    std::atomic<bool> cancel{false};
    std::mutex m;
    std::string status;
    int percent = -1;
    void Say(const std::string& s, int pct = -1) { std::lock_guard<std::mutex> l(m); status = s; percent = pct; }
};
void RunJob(const std::string& title, bool cancellable, std::function<void(Job&)> work, std::function<void()> then = nullptr);
void Post(std::function<void()> f);                    // run on the window's thread, next frame
// a file chosen in Windows' own box (zip filters etc.); then(path) on the window's thread, empty when cancelled
void PickFile(const std::string& title, const char* filterName, const char* pattern, const fs::path& start, std::function<void(fs::path)> then);
void ReopenLauncher();                                 // closes this window (settings saved) and starts the launcher again
void SetGameVersion(const std::string& v);             // the Game version row ("jp" / "us")
std::string GameVersionNow();
std::string CurrentMods();                             // the mods ticked now (comma separated)

// ---- what the buttons do (features.cpp)
// updates
struct Release { std::string tag, archive, sha; };
bool NewerRelease(Release& r);                         // false when none is newer or GitHub doesn't answer
void RunUpdate(const Release& r);
bool UndoUnfinishedUpdate(std::string& note);          // at start: true when put back (the launcher starts again)
bool UpdatePending();
// the AI upscaler's parts, fetched once (true when in place)
bool EnsureUpscaler(const fs::path& exeDir, Job& job, std::string& err);
bool VcRuntimeMissing(const fs::path& exeDir);
// saves
void BackUpSavesClick();
void RestoreSavesClick();
// help
void ReportProblem();
void WhatsNew();
void ClearShaders();
void OpenLogs();
void MakeShortcut();
void AddToSteam();
std::vector<std::string> PcProblems();
void ShowPcCheck(bool firstRun);
std::string PlayTimeText();
// mods
struct Mod { std::string name; bool on; };
std::vector<Mod> ReadMods();                           // every folder in mods\, the ticked ones first in their order
std::map<std::string, std::string> ModInfo(const fs::path& dir);
fs::path ModsDir();
void AddModZip(std::function<void(std::string)> added);
// Online
std::string MakeCode(uint32_t ip);                     // a join code from an IPv4 address (host order)
bool ReadCode(const std::string& text, std::string& address, bool& wasCode, std::string& modsTag);
std::string ModsTag();
bool PublicAddress(uint32_t& ip);                      // STUN; false when none answers
std::string TestConnection();
std::string WindowsNetworkCheck();
// the game dropped on the window
void InstallDropped(const fs::path& p, const std::string& replaceWhy = "", std::function<void()> declined = nullptr);   // replaceWhy: the reason, when a game there would be replaced; declined: No to that
// RecompLauncher's Easy Setup (--game <the player's disc folder or .iso>): that disc picked when it is already
// installed, installed as a dropped one when it isn't
int PrepareGame(const fs::path& copy);   // --prepare: RecompLauncher's windowless setup step (features.cpp)
void UseGivenCopy(const fs::path& p);
// the game's pictures from its own menu.bin, when the game hasn't written them yet: RGBA, w, h
bool MenuBinPicture(const fs::path& gameDir, const char* name, int keepH, bool trim, std::vector<uint8_t>& rgba, int& w, int& h);

// The in-game settings menu in the launcher's language (Shagg 2026-11-15 "Do all the languages I've asked for"):
// the launcher keeps its language in launcher_language.txt beside the exe ("auto", or none: Windows' own); the menu
// takes the same one. XBE_MENU_LANG=<code> sets it for a test run. Japanese, Chinese and Korean take their letters
// from a Windows font.
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "app/app.h"
#include "core/log.h"
#include "menu_text_data.h"

namespace cs {
namespace {
int g_col = -1;  // the column of kMenuLines' tr: fr de es it pt ru pl ja es-419 zh zh-TW ko tr

const char* Find(const char* en) {
    const MenuLine* b = std::begin(kMenuLines);
    const MenuLine* e = std::end(kMenuLines);
    const MenuLine* it = std::lower_bound(b, e, en, [](const MenuLine& l, const char* s) { return std::strcmp(l.en, s) < 0; });
    return it != e && std::strcmp(it->en, en) == 0 ? it->tr[g_col] : nullptr;
}

std::string Code() {
    if (const char* e = std::getenv("XBE_MENU_LANG"); e && *e) return e;
    std::string pick;
    std::ifstream f(app::ExeDir() / "launcher_language.txt");
    if (f) std::getline(f, pick);
    while (!pick.empty() && (pick.back() == '\r' || pick.back() == ' ')) pick.pop_back();
    if (!pick.empty() && pick != "auto") return pick;
    LANGID id = GetUserDefaultUILanguage();
    switch (PRIMARYLANGID(id)) {
    case LANG_FRENCH: return "fr";
    case LANG_GERMAN: return "de";
    case LANG_SPANISH: return SUBLANGID(id) == SUBLANG_SPANISH || SUBLANGID(id) == SUBLANG_SPANISH_MODERN ? "es" : "es-419";
    case LANG_ITALIAN: return "it";
    case LANG_PORTUGUESE: return "pt";
    case LANG_RUSSIAN: return "ru";
    case LANG_POLISH: return "pl";
    case LANG_JAPANESE: return "ja";
    case LANG_KOREAN: return "ko";
    case LANG_TURKISH: return "tr";
    case LANG_CHINESE:  // Taiwan, Hong Kong and Macau write Traditional (0x7C04: Traditional, no country); China and
                        // Singapore Simplified
        return id == 0x7C04 || SUBLANGID(id) == SUBLANG_CHINESE_TRADITIONAL || SUBLANGID(id) == SUBLANG_CHINESE_HONGKONG ||
                       SUBLANGID(id) == SUBLANG_CHINESE_MACAU
                   ? "zh-TW"
                   : "zh";
    default: return "en";
    }
}
}  // namespace

void MenuTextInit() {
    static const char* const kCodes[] = {"fr", "de", "es", "it", "pt", "ru", "pl", "ja", "es-419", "zh", "zh-TW", "ko", "tr"};
    const std::string code = Code();
    for (int i = 0; i < int(std::size(kCodes)); i++)
        if (code == kCodes[i]) g_col = i;
    if (g_col < 0) return;  // English: the menu's own words
    // the letters the menu's fonts lack, from a font every Windows has for that language (first found)
    static const wchar_t* const kJapanese[] = {L"YuGothM.ttc", L"meiryo.ttc", L"msgothic.ttc", nullptr};
    static const wchar_t* const kSimplified[] = {L"msyh.ttc", L"simsun.ttc", nullptr};
    static const wchar_t* const kTraditional[] = {L"msjh.ttc", L"mingliu.ttc", nullptr};
    static const wchar_t* const kKorean[] = {L"malgun.ttf", L"gulim.ttc", nullptr};
    app::SetTranslation(Find, g_col == 7 ? kJapanese : g_col == 9 ? kSimplified : g_col == 10 ? kTraditional :
                              g_col == 11 ? kKorean : nullptr);
    LOGI("menu: in %s", code.c_str());
}
}  // namespace cs

// the settings file: beside the exe, or where --config says (core/settings_file.h for its form)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <fstream>
#include <map>
#include <sstream>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "kernel/lockstep.h"
#include "xdk/netplay.h"
#include "core/log.h"
#include "core/input.h"

namespace app {

namespace {

std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

}  // namespace

Settings& Get() {
    static Settings s = [] {
        Settings d;
        for (uint32_t i = 0; i < keys::kCount; i++) d.keys[i] = keys::kDefaults[i];
        for (const auto& [action, value] : kGame.key_defaults)
            if (action < keys::kCount) d.keys[action] = value;
        return d;
    }();
    return s;
}

std::filesystem::path SettingsFile() {
    if (auto p = netplay::SessionSettings(); !p.empty()) return p;  // online co-op, player 2: player 1's settings
    return Args().config.empty() ? ExeDir() / kGame.settings : Args().config;
}

// each setting's default: its value before the settings file is read (ResetToDefault)
namespace {
struct Kept {
    bool flag = false;
    uint32_t value = 0;
    float real = 0;
    std::string text;
};
std::map<std::string, Kept> g_defaults;
void KeepDefaults() {
    for (const cfg::Desc& d : SettingsList()) {
        Kept k;
        if (d.flag) k.flag = *d.flag;
        if (d.value) k.value = *d.value;
        if (d.real) k.real = *d.real;
        if (d.text) k.text = *d.text;
        g_defaults[std::string(d.section) + "." + d.key] = k;
    }
}
}  // namespace

// the PC's language as one of [system] language's words: the first of the user's preferred languages that is one of
// them, English when none is
static std::string HostLanguage() {
    static const struct { const char* code; const char* word; } kCodes[] = {
        {"en", "english"}, {"zh", "chinese"}, {"hi", "hindi"}, {"es", "spanish"}, {"fr", "french"},
        {"ar", "arabic"}, {"bn", "bengali"}, {"pt", "portuguese"}, {"ru", "russian"}, {"ur", "urdu"}};
    for (const std::string& lang : input::PreferredLanguages())
        for (const auto& c : kCodes)
            if (lang == c.code) return c.word;
    return "english";
}

uint32_t ConsoleLanguage() {
    static const struct { const char* word; uint32_t code; } kCodes[] = {
        {"english", 1}, {"french", 4}, {"spanish", 5}, {"chinese", 8}, {"portuguese", 9}};
    for (const auto& c : kCodes)
        if (Get().language == c.word) return c.code;
    return 1;
}

bool ResetToDefault(const cfg::Desc& d) {
    auto it = g_defaults.find(std::string(d.section) + "." + d.key);
    if (it == g_defaults.end()) return false;
    const Kept& k = it->second;
    bool changed = false;
    if (d.flag && *d.flag != k.flag) *d.flag = k.flag, changed = true;
    if (d.value && *d.value != k.value) *d.value = k.value, changed = true;
    if (d.real && *d.real != k.real) *d.real = k.real, changed = true;
    if (d.text && *d.text != k.text) *d.text = k.text, changed = true;
    return changed;
}

void Load() {
    // online co-op: this PC's own settings say whether to host or join; then the PCs connect and player 2 gets player
    // 1's settings and saves, which are what is read below
    static bool prepared = [] {
        std::string e;
        // the language's default is the PC's own, so a first start (and the Default button) takes it
        if (Get().language.empty()) Get().language = HostLanguage();
        KeepDefaults();
        cfg::Read(SettingsFile().string(), SettingsList(), e);
        netplay::Prepare();
        return true;
    }();
    (void)prepared;
    std::filesystem::path file = SettingsFile();
    std::error_code ec;
    bool fresh = !std::filesystem::exists(file, ec);
    std::string error;
    bool old_layout = false;
    if (!cfg::Read(file.string(), SettingsList(), error, &old_layout))
        Fail(kExitBadSettings, L"The settings file " + file.wstring() + L" could not be read: " + Wide(error) +
                                   L"\n\nFix it, or delete it to start again with the defaults.");
    if (kGame.load) {
        try {
            toml::table t = fresh ? toml::table{} : toml::parse_file(file.string());
            kGame.load(&t);
        } catch (...) {
        }
    }
    logx::SetLevel(int(Get().log_level));
    // the first start chose the language from the PC's: written down at once, so a later change of the PC's language
    // does not change the game's
    bool language_kept = false;
    if (!fresh) {
        try {
            language_kept = toml::parse_file(file.string())["system"]["language"].is_string();
        } catch (...) {
        }
    }
    if (!language_kept) {
        LOGR("settings: first start, language \"%s\" from this computer's language", Get().language.c_str());
        Save();
    }
    // a launcher's new settings file starts with every setting at its default; an older flat file is written again
    // in sections at once, its values kept, so a launcher finds the layout it edits
    if ((fresh && !Args().config.empty()) || old_layout) {
        if (old_layout) LOGR("settings: %s rewritten in sections, values kept", file.string().c_str());
        Save();
    }
}

void Save() {
    if (!cfg::Write(SettingsFile().string(), SettingsList()))
        LOGW("settings: could not write %s", SettingsFile().string().c_str());
}

void LogSettings() {
    std::istringstream lines(cfg::Text(SettingsList()));
    LOGR("Settings: %s", SettingsFile().string().c_str());
    for (std::string line; std::getline(lines, line);)
        if (!line.empty()) LOGR("  %s", line.c_str());
}

#ifdef _WIN32   // (Linux: the screens are SDL's, linux/host.cpp)
namespace {

// "\\.\DISPLAY2" as the setting names it: DISPLAY2
std::string ScreenName(const wchar_t* device) {
    std::wstring d = device;
    if (d.rfind(L"\\\\.\\", 0) == 0) d = d.substr(4);
    return std::string(d.begin(), d.end());
}

struct Screen {
    HMONITOR mon;
    std::string name;
    bool primary;
};

std::vector<Screen> Screens() {
    std::vector<Screen> out;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(m, &mi))
            reinterpret_cast<std::vector<Screen>*>(p)->push_back({m, ScreenName(mi.szDevice), (mi.dwFlags & MONITORINFOF_PRIMARY) != 0});
        return TRUE;
    }, reinterpret_cast<LPARAM>(&out));
    std::sort(out.begin(), out.end(), [](const Screen& a, const Screen& b) { return a.name < b.name; });
    return out;
}

}  // namespace

const std::vector<std::string>& ScreenNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> n{"main"};
        for (const Screen& s : Screens()) n.push_back(s.name);
        return n;
    }();
    return names;
}

// read each time: a screen plugged in or out while the game runs is seen at the next display change
void* ScreenMonitor() {
    const std::string& want = Get().screen;
    HMONITOR main = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    if (want.empty() || want == "main") return main;
    for (const Screen& s : Screens())
        if (_stricmp(s.name.c_str(), want.c_str()) == 0) return s.mon;
    static bool logged = false;
    if (!logged) {
        logged = true;
        LOGR("display: screen %s is not connected, using the main one", want.c_str());
    }
    return main;
}

Mode Desktop() {
    HMONITOR mon = static_cast<HMONITOR>(ScreenMonitor());
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (GetMonitorInfoW(mon, &mi) && EnumDisplaySettingsW(mi.szDevice, ENUM_REGISTRY_SETTINGS, &dm))
        return {dm.dmPelsWidth, dm.dmPelsHeight};
    return {uint32_t(GetSystemMetrics(SM_CXSCREEN)), uint32_t(GetSystemMetrics(SM_CYSCREEN))};
}
#endif

Mode Output() {
    const Settings& s = Get();
    if (s.width && s.height) return {s.width, s.height};
    return Desktop();
}

bool Widescreen() {
    // asked per frame and per HUD quad: the desktop mode lookup only runs when the resolution setting changes
    static std::atomic<uint64_t> key{~0ull};
    static std::atomic<bool> wide{true};
    const Settings& s = Get();
    if (!s.widescreen) return false;  // the console's 4:3, side bars on a wide display
    // lockstep (online co-op): the game's camera and viewports are made from this, so it must be the same on both PCs:
    // the shared setting alone, not this PC's screen (a 4:3 monitor gets the 16:9 picture with bars)
    if (kernel::ls::g_on) return true;
    uint64_t k = uint64_t(s.width) << 32 | s.height;
    if (key.exchange(k) != k) {
        Mode m = Output();
        wide = m.width * 2 >= m.height * 3;  // 3:2 or wider
    }
    return wide;
}

float g_max_frame_aspect = 16.0f / 9.0f;
float g_min_frame_aspect = 16.0f / 9.0f;
bool g_vulkan_fallback = false;

float FrameAspect() {
    if (!Widescreen()) return 4.0f / 3.0f;
    if (kernel::ls::g_on) return 16.0f / 9.0f;  // the same on both PCs (Widescreen), bars on other screen shapes
    static std::atomic<uint64_t> key{~0ull};
    static std::atomic<float> aspect{16.0f / 9.0f};
    const Settings& s = Get();
    uint64_t k = uint64_t(s.width) << 32 | s.height;
    if (key.exchange(k) != k) {
        Mode m = Output();
        aspect = m.height ? float(m.width) / float(m.height) : 16.0f / 9.0f;
    }
    // between the game's narrowest and widest (16:9 both unless the game handles other shapes): a 16:10 screen (the
    // Steam Deck's 1280x800) shows a 16:10 picture in a game that sets g_min_frame_aspect lower, not 16:9 with bars
    // above and below (GitHub #80). (Widescreen() is only on from 3:2: narrower screens get the console's 4:3.)
    const float lo = std::min(g_min_frame_aspect, 16.0f / 9.0f), hi = std::max(g_max_frame_aspect, 16.0f / 9.0f);
    return std::clamp(aspect.load(), lo, hi);
}

float RenderScale(uint32_t guest_height) {
    float h = Output().height * (Get().render_percent / 100.0f);
    return guest_height ? std::max(h / guest_height, 0.1f) : 1.0f;
}

}  // namespace app

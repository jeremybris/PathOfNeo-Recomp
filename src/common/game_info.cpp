#include "app/app.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "gpu/common.h"
#include "options_row.h"
#include "app/menu_look.h"
#include "gpu/backend.h"
#include "xdk/d3d8.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// Widescreen is the game's own: its options keep a widescreen switch at 0x2EF5A4, which its display code
// (sub_000A748E) and its menus read. The hooks hold that switch at this port's setting every frame
// (src/game/hooks.cpp, HoldWide), so the game draws, and chooses what is in view, for the wide frame itself.
// (Tried before: narrowing the 3D in the renderer, gpu::g_program_widen. The proportions were right, but the game
// went on choosing what to draw for a 4:3 view and things at the sides came and went as the camera turned.)
static void SetWide() {}

// The picture's size as one choice, "Desktop" (width and height 0: the screen's own) then the sizes the main screen
// offers. The settings file keeps width and height; the choice is made from them at each start.
static uint32_t g_resolution = 0;
static std::deque<std::string> g_sizes;
static std::vector<const char*> Sizes() {
    if (g_sizes.empty()) {
        g_sizes.push_back("Desktop");
        std::vector<std::pair<uint32_t, uint32_t>> seen;
#ifdef _WIN32
        DEVMODEW dm{};
        dm.dmSize = sizeof(dm);
        for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &dm); i++) {
            std::pair<uint32_t, uint32_t> m{dm.dmPelsWidth, dm.dmPelsHeight};
            if (dm.dmBitsPerPel != 32 || m.second < 480 || m.first < m.second) continue;
            if (std::find(seen.begin(), seen.end(), m) == seen.end()) seen.push_back(m);
        }
#else
        // Linux: this list is made before the window system is asked anything, so the usual sizes; windowed takes
        // any of them, fullscreen the screen's mode nearest to the one chosen
        seen = {{1280, 720}, {1280, 800}, {1366, 768}, {1600, 900}, {1920, 1080}, {1920, 1200}, {2560, 1080},
                {2560, 1440}, {2560, 1600}, {3440, 1440}, {3840, 2160}};
#endif
        std::sort(seen.begin(), seen.end());
        for (auto& m : seen) g_sizes.push_back(std::to_string(m.first) + "x" + std::to_string(m.second));
    }
    std::vector<const char*> v;
    for (const std::string& t : g_sizes) v.push_back(t.c_str());
    return v;
}

static void SizeFromSettings() {
    const app::Settings& s = app::Get();
    g_resolution = 0;
    if (!s.width || !s.height) return;
    std::string want = std::to_string(s.width) + "x" + std::to_string(s.height);
    Sizes();
    for (size_t i = 1; i < g_sizes.size(); i++)
        if (g_sizes[i] == want) g_resolution = uint32_t(i);
    if (!g_resolution) {  // a size typed into the settings file that the screen does not list: offered too
        g_sizes.push_back(want);
        g_resolution = uint32_t(g_sizes.size() - 1);
    }
}

// The frame rate cap as one choice. The game itself waits for two screen refreshes each frame, 30 frames a second
// (the first choice: nothing changed). The others leave that wait out (pon::g_unlock_fps, src/game/hooks.cpp) and the
// runtime waits out the rest of each frame instead (app::Settings::fps_cap, 0 for no cap).
static uint32_t g_cap = 0;
static const uint32_t kCaps[] = {30, 60, 90, 120, 144, 165, 240, 0};
static void SetCap() {
    if (g_cap >= sizeof(kCaps) / sizeof(kCaps[0])) g_cap = 0;
    pon::g_unlock_fps = g_cap != 0;
    app::Get().fps_cap = g_cap ? kCaps[g_cap] : 0;
}

// The Bloom setting as the settings file keeps it (pon::g_bloom is what the game's side reads).
static uint32_t g_bloom_choice = pon::kBloomHigh;
// The Depth of field setting, kept the same way.
static uint32_t g_dof_choice = pon::kDofOriginal;
// The HUD opacity setting, kept the same way.
static uint32_t g_hud_choice = 100;
std::atomic<uint32_t> pon::g_hud_opacity{100};

// the settings screen changed one: the display ones take effect at once
static void Changed(const cfg::Desc& d) {
    const bool display = std::strcmp(d.section, "display") == 0;
    if (display && std::strcmp(d.key, "resolution") == 0) {
        app::Settings& s = app::Get();
        s.width = s.height = 0;
        if (g_resolution && g_resolution < g_sizes.size())
            std::sscanf(g_sizes[g_resolution].c_str(), "%ux%u", &s.width, &s.height);
        app::ApplyDisplay();
    }
    if (display && std::strcmp(d.key, "mode") == 0) app::ApplyDisplay();
    SetCap();
    SetWide();
    pon::g_bloom = std::min(g_bloom_choice, pon::kBloomVeryHigh);
    pon::g_dof = std::min(g_dof_choice, pon::kDofStrong);
    pon::g_hud_opacity = std::min(g_hud_choice, 100u);
}

// each frame: the Options row, and a test of the display settings changing while the game runs, as the settings screen
// changes them (a test's pad script does not reach that screen). PON_TEST_DISPLAY=<seconds>: widescreen is switched
// then, a 1280x720 window 6 seconds later, widescreen back 6 seconds after that.
static void Ui(double fps) {
    pon::OptionsUi(fps);
    // PON_TRACE_TARGETS=<seconds>: then, for two seconds, the log tells what each frame draws into which surface
    static const char* trace = std::getenv("PON_TRACE_TARGETS");
    static bool traced = false;
    static const ULONGLONG start = GetTickCount64();
    if (trace && !traced && double(GetTickCount64() - start) / 1000.0 >= std::atof(trace)) {
        traced = true;
        gpu::g_trace_targets_until = std::chrono::duration_cast<std::chrono::milliseconds>(
                                         std::chrono::steady_clock::now().time_since_epoch()).count() + 300;
    }
    static const char* test = std::getenv("PON_TEST_DISPLAY");
    if (!test) return;
    static const ULONGLONG t0 = GetTickCount64();
    static int step = 0;
    const double t = double(GetTickCount64() - t0) / 1000.0 - std::atof(test);
    app::Settings& s = app::Get();
    if ((step == 0 && t >= 0) || (step == 2 && t >= 12)) {
        s.widescreen = !s.widescreen;
        Changed(cfg::Desc{"graphics", "widescreen", cfg::Type::Bool, "", ""});
        step++;
    } else if (step == 1 && t >= 6) {
        s.display_mode = app::DisplayMode::Windowed;
        Changed(cfg::Desc{"display", "mode", cfg::Type::Choice, "", ""});
        Sizes();
        for (size_t i = 1; i < g_sizes.size(); i++)
            if (g_sizes[i] == "1280x720") g_resolution = uint32_t(i);
        Changed(cfg::Desc{"display", "resolution", cfg::Type::Choice, "", ""});
        step++;
    }
}

// The game renders at 720x480 and copies that to the 640x480 display buffer itself, between Swap(BYPASSCOPY) and
// Swap(FINISH).
static void Init() {
    d3d::g_title_copies_to_front = true;
    // new shaders are compiled in the background: an effect's first frames are missing rather than the game stalling
    const char* sync = std::getenv("XBE_SYNC_SHADERS");
    gpu::g_background_shaders = !(sync && *sync && *sync != '0');
    // a test left in: blended draws that test depth without writing it, pulled toward the camera (off unless asked for;
    // the split floor markers it was tried on were the W-buffer's interpolation, PixelKey::wdepth)
    const char* bias = std::getenv("PON_DECAL_BIAS");
    gpu::g_decal_bias = bias ? std::atoi(bias) : 0;
    // (g_wide_targets stays off: the game's own copy of its 720x480 frame to the display buffer does not follow
    // wider targets, the picture came out in a part of the frame; the frame is stretched to the wide shape instead)
    pon::g_bloom = std::min(g_bloom_choice, pon::kBloomVeryHigh);
    pon::g_dof = std::min(g_dof_choice, pon::kDofStrong);
    pon::g_hud_opacity = std::min(g_hud_choice, 100u);
    pon::InstallBloom();
    // the settings screen in the game's look: green on black, square, its heavy letters
    app::look::g_theme.green = true;
    app::look::g_theme.title = "RECOMP SETTINGS";
    SizeFromSettings();
    SetCap();
    SetWide();
}

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"The Matrix: Path of Neo",               // window and splash
    .short_title = L"Path of Neo",               // message boxes
    .name = L"PathOfNeo",                      // window classes, crash dumps, handover event
    .log = "pathofneo",                        // log file prefix
    .settings = "settings.toml",          // settings file beside the exe
    .splash = L"splash",                  // optional splash.png or splash.bmp beside the exe
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xbe with its folders beside it.",
    .title_id = 0x4947007C,               // another title on a disc is another game, not offered as a release
    .images = {{"default.xbe", "PathOfNeo"}},  // each recompiled xbe and its exe, for title launches
    .options = {{"display", "resolution", cfg::Type::Choice, "Resolution",
                 "The size of the picture: the window's size when windowed, the screen's mode in fullscreen. Desktop "
                 "uses the screen's own size.",
                 nullptr, &g_resolution, nullptr, 0, 0, Sizes()},
                {"display", "fps_cap", cfg::Type::Choice, "Frame rate cap",
                 "The most frames the game runs each second. The original game runs at 30; above that it has not "
                 "been tested by its makers, so something may behave differently.",
                 nullptr, &g_cap, nullptr, 0, 0, {"30 (original)", "60", "90", "120", "144", "165", "240", "Unlimited"}},
                {"graphics", "bloom", cfg::Type::Choice, "Bloom",
                 "The glow around bright things. Off: none. Original: drawn as coarsely as on the console. High: "
                 "drawn at the picture's own resolution. Very High: at twice that, the finest and tightest glow.",
                 nullptr, &g_bloom_choice, nullptr, 0, 0, {"Off", "Original", "High", "Very High"}},
                {"graphics", "depth_of_field", cfg::Type::Choice, "Depth of field",
                 "The blur of things out of focus in cutscenes. Off: none, everything sharp. Light: half as wide as "
                 "on the console. Original: as on the console. Strong: twice as wide.",
                 nullptr, &g_dof_choice, nullptr, 0, 0, {"Off", "Light", "Original", "Strong"}},
                {"graphics", "hud_opacity", cfg::Type::Int, "HUD opacity",
                 "How solid the health and focus bars, the weapon selector, the aiming mark, enemies' health bars, "
                 "counters and timers are drawn, in %. 100: as on the console. 0: hidden. Button prompts, hints, "
                 "subtitles and menus are not changed.",
                 nullptr, &g_hud_choice, nullptr, 0, 100},
                {"system", "resume_checkpoint", cfg::Type::Bool, "Resume at the last checkpoint",
                 "The game forgets a level's checkpoints when it closes. On: starting or loading the level you last "
                 "played puts you back at its last checkpoint. Off: the level begins from its start, as on the console.",
                 &pon::g_resume_checkpoint}},
    .load = nullptr,                      // reads more from the settings file's toml::table
    .save = nullptr,                      // writes more into it
    .init = Init,                         // after the settings load, before the window and boot
    .loaded = nullptr,                    // image in memory, before its entry point runs
    .window = nullptr,                    // the game window is up
    .message = nullptr,                   // window messages first; true takes one
    .ui = Ui,                             // ImGui drawing each frame: the "Recomp Settings" row in Options
    .pad = nullptr,                       // changes a polled pad
    .rumble = nullptr,                    // changes a rumble before it is set
    .live_settings = {"graphics.widescreen", "display.mode", "display.resolution", "display.fps_cap", "graphics.bloom", "graphics.depth_of_field", "graphics.hud_opacity",
                      "graphics.hdr", "graphics.hdr_paper_white", "graphics.hdr_peak", "system.resume_checkpoint", "system.language"},  // shown in the settings screen
    .live_settings_first = true,          // ...at the top of its Picture page
    .pad_read = pon::OptionsPad,          // that row's presses, kept from the game
    .setting_changed = Changed,           // those take effect at once
};

// The host on Linux: the window and its events through SDL, the start-up, the command line and the folders, the
// frame limit, crash notes. What app/main.cpp, app/system_info.cpp, app/splash.cpp, app/handover.cpp,
// app/netplay_window.cpp and app/discord.cpp are on Windows. The picture is the Vulkan renderer's (gpu/vk.cpp), the
// sound SDL's (linux/audio.cpp).
//
// SDL's events become the window messages the shared code already reads (WM_KEYDOWN with Windows' key numbers and so
// on, linux/compat/windows.h): the in-game menu (app/overlay.cpp), the keyboard player (app/keyboard.cpp) and a game's
// GameInfo::message work as they are. The menu's ImGui input is fed here too, on this thread; the renderer's thread
// only starts ImGui's frame (UiNewFrame), so nothing of SDL's window side is called from it.
#ifndef _WIN32
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <signal.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include <imgui.h>
#include <windows.h>

#include "app/app.h"
#include "core/diag.h"
#include "core/input.h"
#include "core/keys.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "image_symbols.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/netplay.h"

namespace dsound {
void LogSnapshot();
}

namespace {

SDL_Window* g_window = nullptr;
std::atomic<bool> g_window_gone{false};
std::atomic<bool> g_has_focus{true};
std::atomic<uint8_t> g_down[256];                      // keys and mouse buttons down now, by Windows' key number
std::atomic<int> g_mouse_x{0}, g_mouse_y{0};           // the pointer, in the window's pixels
std::atomic<int> g_pixels_w{1280}, g_pixels_h{720};    // the window's picture size
std::atomic<uint32_t> g_desktop_w{1920}, g_desktop_h{1080};
uint32_t g_apply_event = 0;                            // SDL user event: the display settings changed
int g_argc = 0;
char** g_argv = nullptr;

std::string Utf8(const std::wstring& w) {
    std::string s;
    for (wchar_t wc : w) {
        uint32_t c = uint32_t(wc);
        if (c < 0x80) s += char(c);
        else if (c < 0x800) s += char(0xC0 | (c >> 6)), s += char(0x80 | (c & 0x3F));
        else if (c < 0x10000) s += char(0xE0 | (c >> 12)), s += char(0x80 | ((c >> 6) & 0x3F)), s += char(0x80 | (c & 0x3F));
        else s += char(0xF0 | (c >> 18)), s += char(0x80 | ((c >> 12) & 0x3F)), s += char(0x80 | ((c >> 6) & 0x3F)), s += char(0x80 | (c & 0x3F));
    }
    return s;
}

// an SDL key as Windows numbers it (core/keys.h's table and the ports' hotkeys), 0 for one nothing reads
uint32_t VkOf(SDL_Scancode sc) {
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) return uint32_t('A' + (sc - SDL_SCANCODE_A));
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return uint32_t('1' + (sc - SDL_SCANCODE_1));
    if (sc == SDL_SCANCODE_0) return '0';
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return uint32_t(0x70 + (sc - SDL_SCANCODE_F1));
    if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_9) return uint32_t(0x61 + (sc - SDL_SCANCODE_KP_1));
    switch (sc) {
        case SDL_SCANCODE_SPACE: return 0x20;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return 0x0D;
        case SDL_SCANCODE_ESCAPE: return 0x1B;
        case SDL_SCANCODE_TAB: return 0x09;
        case SDL_SCANCODE_BACKSPACE: return 0x08;
        case SDL_SCANCODE_CAPSLOCK: return 0x14;
        case SDL_SCANCODE_LSHIFT: return VK_LSHIFT;
        case SDL_SCANCODE_RSHIFT: return VK_RSHIFT;
        case SDL_SCANCODE_LCTRL: return VK_LCONTROL;
        case SDL_SCANCODE_RCTRL: return VK_RCONTROL;
        case SDL_SCANCODE_LALT: return VK_LMENU;
        case SDL_SCANCODE_RALT: return VK_RMENU;
        case SDL_SCANCODE_UP: return 0x26;
        case SDL_SCANCODE_DOWN: return 0x28;
        case SDL_SCANCODE_LEFT: return 0x25;
        case SDL_SCANCODE_RIGHT: return 0x27;
        case SDL_SCANCODE_INSERT: return 0x2D;
        case SDL_SCANCODE_DELETE: return 0x2E;
        case SDL_SCANCODE_HOME: return 0x24;
        case SDL_SCANCODE_END: return 0x23;
        case SDL_SCANCODE_PAGEUP: return 0x21;
        case SDL_SCANCODE_PAGEDOWN: return 0x22;
        case SDL_SCANCODE_KP_0: return 0x60;
        case SDL_SCANCODE_KP_MULTIPLY: return 0x6A;
        case SDL_SCANCODE_KP_PLUS: return 0x6B;
        case SDL_SCANCODE_KP_MINUS: return 0x6D;
        case SDL_SCANCODE_KP_PERIOD: return 0x6E;
        case SDL_SCANCODE_KP_DIVIDE: return 0x6F;
        case SDL_SCANCODE_MINUS: return 0xBD;
        case SDL_SCANCODE_EQUALS: return 0xBB;
        case SDL_SCANCODE_COMMA: return 0xBC;
        case SDL_SCANCODE_PERIOD: return 0xBE;
        case SDL_SCANCODE_SLASH: return 0xBF;
        case SDL_SCANCODE_SEMICOLON: return 0xBA;
        case SDL_SCANCODE_APOSTROPHE: return 0xDE;
        case SDL_SCANCODE_GRAVE: return VK_OEM_3;
        case SDL_SCANCODE_LEFTBRACKET: return VK_OEM_4;
        case SDL_SCANCODE_BACKSLASH: return VK_OEM_5;
        case SDL_SCANCODE_RIGHTBRACKET: return VK_OEM_6;
        default: return 0;
    }
}

// the keys the in-game menu is moved with
ImGuiKey ImGuiKeyOf(SDL_Scancode sc) {
    switch (sc) {
        case SDL_SCANCODE_UP: return ImGuiKey_UpArrow;
        case SDL_SCANCODE_DOWN: return ImGuiKey_DownArrow;
        case SDL_SCANCODE_LEFT: return ImGuiKey_LeftArrow;
        case SDL_SCANCODE_RIGHT: return ImGuiKey_RightArrow;
        case SDL_SCANCODE_RETURN: return ImGuiKey_Enter;
        case SDL_SCANCODE_KP_ENTER: return ImGuiKey_KeypadEnter;
        case SDL_SCANCODE_ESCAPE: return ImGuiKey_Escape;
        case SDL_SCANCODE_SPACE: return ImGuiKey_Space;
        case SDL_SCANCODE_TAB: return ImGuiKey_Tab;
        case SDL_SCANCODE_BACKSPACE: return ImGuiKey_Backspace;
        case SDL_SCANCODE_PAGEUP: return ImGuiKey_PageUp;
        case SDL_SCANCODE_PAGEDOWN: return ImGuiKey_PageDown;
        case SDL_SCANCODE_HOME: return ImGuiKey_Home;
        case SDL_SCANCODE_END: return ImGuiKey_End;
        case SDL_SCANCODE_LSHIFT: return ImGuiKey_LeftShift;
        case SDL_SCANCODE_RSHIFT: return ImGuiKey_RightShift;
        case SDL_SCANCODE_LCTRL: return ImGuiKey_LeftCtrl;
        case SDL_SCANCODE_RCTRL: return ImGuiKey_RightCtrl;
        default: return ImGuiKey_None;
    }
}

float PixelScale() {
    float d = g_window ? SDL_GetWindowPixelDensity(g_window) : 1.0f;
    return d > 0 ? d : 1.0f;
}

void ReadWindowSize() {
    int w = 0, h = 0;
    if (g_window && SDL_GetWindowSizeInPixels(g_window, &w, &h) && w > 0 && h > 0) g_pixels_w = w, g_pixels_h = h;
}

// the screens, main first: SDL's ids in its own order
std::vector<SDL_DisplayID> Displays() {
    std::vector<SDL_DisplayID> out;
    int n = 0;
    if (SDL_DisplayID* ids = SDL_GetDisplays(&n)) {
        SDL_DisplayID main = SDL_GetPrimaryDisplay();
        for (int i = 0; i < n; i++)
            if (ids[i] == main) out.push_back(ids[i]);
        for (int i = 0; i < n; i++)
            if (ids[i] != main) out.push_back(ids[i]);
        SDL_free(ids);
    }
    return out;
}

void ReadDesktop() {
    SDL_DisplayID d = SDL_DisplayID(reinterpret_cast<uintptr_t>(app::ScreenMonitor()));
    if (const SDL_DisplayMode* m = d ? SDL_GetDesktopDisplayMode(d) : nullptr) {
        float k = m->pixel_density > 0 ? m->pixel_density : 1.0f;
        g_desktop_w = uint32_t(float(m->w) * k + 0.5f);
        g_desktop_h = uint32_t(float(m->h) * k + 0.5f);
    }
}

}  // namespace

// ---- the Win32 calls of linux/compat/windows.h ----

short GetAsyncKeyState(int vk) {
    auto down = [](int v) { return v >= 0 && v < 256 && g_down[v].load() != 0; };
    bool d = vk == VK_SHIFT ? down(VK_LSHIFT) || down(VK_RSHIFT)
             : vk == VK_CONTROL ? down(VK_LCONTROL) || down(VK_RCONTROL)
             : vk == VK_MENU ? down(VK_LMENU) || down(VK_RMENU)
             : down(vk);
    return d && g_has_focus.load() ? short(0x8000) : short(0);
}
HWND GetForegroundWindow() { return g_has_focus.load() ? static_cast<HWND>(g_window) : nullptr; }
BOOL IsWindow(HWND w) { return w && w == g_window && !g_window_gone.load(); }
BOOL GetCursorPos(POINT* p) {
    p->x = g_mouse_x.load();
    p->y = g_mouse_y.load();
    return TRUE;
}
BOOL ScreenToClient(HWND, POINT*) { return TRUE; }
BOOL GetClientRect(HWND, RECT* r) {
    *r = RECT{0, 0, g_pixels_w.load(), g_pixels_h.load()};
    return TRUE;
}
BOOL PostMessageW(HWND, UINT msg, WPARAM, LPARAM) {
    if (msg != WM_CLOSE) return FALSE;
    SDL_Event e{};
    e.type = SDL_EVENT_QUIT;
    return SDL_PushEvent(&e) ? TRUE : FALSE;
}
int MessageBoxW(HWND, const wchar_t* text, const wchar_t* title, UINT flags) {
    std::string t = Utf8(text ? text : L""), head = Utf8(title ? title : L"");
    std::fprintf(stderr, "%s: %s\n", head.c_str(), t.c_str());
    SDL_MessageBoxData d{};
    d.flags = (flags & MB_ICONERROR) ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_WARNING;
    d.title = head.c_str();
    d.message = t.c_str();
    const SDL_MessageBoxButtonData ok[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDOK, "OK"}};
    const SDL_MessageBoxButtonData yes_no[] = {{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, IDNO, "No"},
                                               {0, IDYES, "Yes"}};
    bool ask = (flags & 0xF) == MB_YESNO;
    d.buttons = ask ? yes_no : ok;
    d.numbuttons = ask ? 2 : 1;
    int hit = ask ? IDNO : IDOK;
    if (!SDL_ShowMessageBox(&d, &hit)) return ask ? IDNO : IDOK;   // no way to show it: the careful answer
    return hit;
}

// ---- parts that are their own programs or windows on Windows ----

namespace discord {
void Start() {}
}  // namespace discord

namespace app {

std::atomic<int64_t> g_snapshot_ms{0};
std::atomic<int> g_quit_code{kExitOk};

namespace {
std::atomic<int> g_exiting_with{-1};
std::atomic<int> g_snapshot_level{-1};
std::atomic<bool> g_ff_on{false};
std::atomic<uint32_t> g_game_speed{1};
std::atomic<bool> g_game_speed_sound{false};
std::atomic<bool> g_speed_mutes{false};
}  // namespace

bool OpenSplash() { return false; }
void SplashFirstFrame() {}
void CloseSplash() {}
bool StartHandover() { return false; }
bool HandingOver() { return false; }
void FinishHandover() {}
void OpenGameWindow(bool) {}   // the window is up from the start here
void NetplayStatus(const std::string& text) { LOGR("online co-op: %s", text.c_str()); }
bool NetplayCancelled() { return false; }
bool NetplayWindowless() { return true; }

void* Window() { return g_window; }
int ExitingWith() { return g_exiting_with.load(); }
int Instance() { return Args().instance; }

std::recursive_mutex& UiLock() {
    static std::recursive_mutex m;
    return m;
}

std::filesystem::path ExeDir() {
    static const std::filesystem::path dir = [] {
        std::error_code ec;
        std::filesystem::path p = std::filesystem::read_symlink("/proc/self/exe", ec);
        // an AppImage is mounted read-only: what the game writes goes beside the .AppImage file itself
        if (const char* image = std::getenv("APPIMAGE"); image && *image) p = image;
        return ec || p.empty() ? std::filesystem::current_path(ec) : p.parent_path();
    }();
    return dir;
}

const CommandLine& Args() {
    static const CommandLine c = [] {
        CommandLine c;
        for (int i = 1; i < g_argc; i++) {
            std::string a = g_argv[i];
            auto next = [&]() -> std::filesystem::path { return i + 1 < g_argc ? std::filesystem::path(g_argv[++i]) : std::filesystem::path(); };
            if (a == "--game") c.game = next();
            else if (a == "--config") c.config = next();
            else if (a == "--textures") c.textures = next();
            else if (a == "--log") c.log = next();
            else if (a == "--saves") c.saves = next();
            else if (a == "--shader-cache") c.shader_cache = next();
            else if (a == "--screenshots") c.screenshots = next();
            else if (a == "--instance") c.instance = std::max(0, std::min(8, std::atoi(next().c_str())));
            else if (a == "--no-dialogs") c.no_dialogs = true;
            else if (a == "--any-release") c.any_release = true;
            else if (a == "--launcher") c.launcher = true;
            else if (a == "--version") c.version = true;
            else if (a == "--describe-settings") c.describe = true;
        }
        std::error_code ec;
        for (auto* p : {&c.game, &c.config, &c.textures, &c.log, &c.saves, &c.shader_cache, &c.screenshots})
            if (!p->empty()) *p = std::filesystem::absolute(*p, ec);
        return c;
    }();
    return c;
}

std::filesystem::path TextureDir() { return Args().textures.empty() ? ExeDir() / "textures" : Args().textures; }
std::filesystem::path LogFolder() { return Args().log.empty() ? ExeDir() / "logs" : Args().log.parent_path(); }
std::filesystem::path ScreenshotDir() { return Args().screenshots.empty() ? ExeDir() / "Screenshots" : Args().screenshots; }
std::filesystem::path ShaderCacheDir() { return Args().shader_cache.empty() ? ExeDir() / "shadercache" : Args().shader_cache; }

std::filesystem::path SavesDir() {
    if (auto p = netplay::SessionSaves(); !p.empty()) return p;
    std::error_code ec;
    std::filesystem::path own = std::filesystem::is_directory(ExeDir() / "saves", ec) ? ExeDir() / "saves" : ExeDir() / "hdd";
    std::filesystem::path base = !Args().saves.empty() ? Args().saves : own;
    if (Instance() > 1) base += std::to_string(Instance());
    return base;
}

void Fail(int code, const std::wstring& message) {
    LOGE("Exit (%d): %s", code, Utf8(message).c_str());
    logx::Flush();
    if (!Args().no_dialogs) MessageBoxW(nullptr, message.c_str(), kGame.short_title, MB_ICONERROR);
    else std::fprintf(stderr, "%s\n", Utf8(message).c_str());
    netplay::End();
    g_exiting_with = code;
    std::_Exit(code);
}

// ---- screens ----

const std::vector<std::string>& ScreenNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> n{"main"};
        size_t count = Displays().size();
        for (size_t i = 0; i < count; i++) n.push_back("DISPLAY" + std::to_string(i + 1));
        return n;
    }();
    return names;
}

// SDL's display id of the screen setting's screen (as a pointer, as Windows' monitor handle is)
void* ScreenMonitor() {
    std::vector<SDL_DisplayID> all = Displays();
    if (all.empty()) return nullptr;
    const std::string& want = Get().screen;
    if (want.size() > 7 && strncasecmp(want.c_str(), "DISPLAY", 7) == 0) {
        size_t i = size_t(std::atoi(want.c_str() + 7));
        if (i >= 1 && i <= all.size()) return reinterpret_cast<void*>(uintptr_t(all[i - 1]));
    }
    return reinterpret_cast<void*>(uintptr_t(all[0]));
}

Mode Desktop() { return {g_desktop_w.load(), g_desktop_h.load()}; }

// ---- the log's first lines ----

uint64_t OneCoreMask() { return 1; }

void LogSystem() {
    std::time_t now = std::time(nullptr);
    char date[32] = {};
    std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    LOGR("%s (%s), %s", Utf8(kGame.title).c_str(), IMAGE_XBE, date);
    // the user's own folder written ~ (logs are attached to public reports)
    auto no_user = [](std::string s) {
        const char* home = std::getenv("HOME");
        if (home && *home && std::strlen(home) > 1)
            for (size_t at; (at = s.find(home)) != std::string::npos;) s.replace(at, std::strlen(home), "~");
        return s;
    };
    LOGR("Path: %s", no_user(ExeDir().string()).c_str());
    std::string env;
    auto has = [&](const char* v, const char* say) { if (std::getenv(v)) env += std::string(env.empty() ? "" : ", ") + say; };
    has("SteamAppId", "Steam");
    has("GAMESCOPE_WAYLAND_DISPLAY", "gamescope");
    has("LUTRIS_GAME_UUID", "Lutris");
    has("HEROIC_APP_NAME", "Heroic");
    has("FLATPAK_ID", "a Flatpak");
    has("APPIMAGE", "an AppImage");
    LOGR("Started by: %s%s%s", Args().launcher ? "a launcher (--launcher)" : "its own program", env.empty() ? "" : "; environment: ",
         env.c_str());
    std::string cmd;
    for (int i = 1; i < g_argc; i++) cmd += std::string(i > 1 ? " " : "") + g_argv[i];
    LOGR("Command line: %s", no_user(cmd).c_str());
    std::string os = "Linux";
    {
        std::ifstream f("/etc/os-release");
        for (std::string line; std::getline(f, line);)
            if (line.rfind("PRETTY_NAME=", 0) == 0) {
                os = line.substr(12);
                os.erase(std::remove(os.begin(), os.end(), '"'), os.end());
            }
    }
    utsname u{};
    uname(&u);
    LOGR("OS: %s, Linux %s (%s session)", os.c_str(), u.release, SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "no video");
    std::string cpu = "unknown";
    {
        std::ifstream f("/proc/cpuinfo");
        for (std::string line; std::getline(f, line);)
            if (line.rfind("model name", 0) == 0) {
                size_t at = line.find(':');
                if (at != std::string::npos) cpu = line.substr(at + 2);
                break;
            }
    }
    LOGR("CPU: %s (%u threads)", cpu.c_str(), std::thread::hardware_concurrency());
    LOGR("Build: Linux x64");
    LOGR("RAM: %.1f GB", double(sysconf(_SC_PHYS_PAGES)) * double(sysconf(_SC_PAGE_SIZE)) / 1073741824.0);
    Mode desk = Desktop();
    LOGR("Desktop: %ux%u", desk.width, desk.height);
    LogSettings();
}

// ---- the snapshot (\): a screenshot, a frame capture and a block in the log of where the game is ----

void Snapshot() {
    int64_t now = int64_t(GetTickCount64());
    if (now - g_snapshot_ms.load() < 1000) return;
    g_snapshot_ms = now;
    {
        std::lock_guard<std::mutex> l(gpu::g_snapshot_m);
        gpu::g_snapshot_dir.clear();
        gpu::g_snapshot_recent_dir.clear();
    }
    std::filesystem::path dir = gpu::NewCaptureDir();
    std::error_code ec;
    std::filesystem::copy_file(SettingsFile(), dir / "settings.toml", std::filesystem::copy_options::overwrite_existing, ec);
    {
        std::lock_guard<std::mutex> l(gpu::g_snapshot_m);
        gpu::g_snapshot_dir = dir;
        gpu::g_snapshot_recent_dir = dir;
    }
    int was = -1;
    if (g_snapshot_level.compare_exchange_strong(was, logx::GetLevel())) logx::SetLevel(2);
    gpu::g_snapshot_frames = 3;
    gpu::g_capture = true;
    const Settings& s = Get();
    static int n = 0;
    LOGR("==== snapshot %d (\\ pressed) ====", ++n);
    LOGR("  %s; frame %u, %.0f fps (cap %u), speed %ux", kGame.version, gpu::g_backend_presents.load(),
         double(gpu::g_backend_fps.load()), s.fps_cap, kernel::Speed());
    LOGR("  window %dx%d; renderer Vulkan, render %u%%, widescreen %s, vsync %s%s", g_pixels_w.load(), g_pixels_h.load(),
         s.render_percent, s.widescreen ? "on" : "off", s.vsync ? "on" : "off", gpu::g_movie ? "; a movie is playing" : "");
    auto files = kernel::RecentFiles();
    LOGR("  the last %zu files the game opened (oldest first):", files.size());
    for (auto& f : files) LOGR("    %s", f.c_str());
    kernel::LogThreadStacks(32);
    {
        std::vector<float> ft = gpu::RecentFrameTimes();
        if (FILE* f = std::fopen((dir / "frame times.csv").c_str(), "w")) {
            std::fprintf(f, "frame,ms\n");
            for (size_t i = 0; i < ft.size(); i++) std::fprintf(f, "%zu,%.3f\n", i, double(ft[i]));
            std::fclose(f);
        }
    }
    input::LogSnapshot();
    dsound::LogSnapshot();
    LOGR("  saved to %s (with the frame capture, frame times and the settings)", dir.string().c_str());
    LOGR("==== snapshot %d: the next frames are logged in full ====", n);
    logx::Flush();
}

void SnapshotDone() {
    int was = g_snapshot_level.exchange(-1);
    if (was >= 0) logx::SetLevel(was);
    LOGR("==== snapshot: full logging off again ====");
}

// ---- speed and the frame limit (as app/main.cpp) ----

bool FastForward() { return kernel::Speed() > 1; }
void SetGameSpeedSound(bool keep) { g_game_speed_sound = keep; }
bool SpeedMutes() { return g_speed_mutes.load(); }
void ToggleFastForward() {
    bool on = !g_ff_on.load();
    g_ff_on = on;
    LOGR("fast forward: %s", on ? "on" : "off");
}
void SetGameSpeed(uint32_t times) { g_game_speed = std::max(1u, std::min(8u, times)); }

void Pace() {
    using clock = std::chrono::steady_clock;
    static clock::time_point next = clock::now();
    bool f9 = Focused() && (GetAsyncKeyState(VK_F9) & 0x8000);
    static bool f9_was = false;
    static bool toggle_was = Get().fast_forward_toggle;
    if (toggle_was && !Get().fast_forward_toggle && g_ff_on.load()) ToggleFastForward();
    toggle_was = Get().fast_forward_toggle;
    if (Get().fast_forward_toggle && f9 && !f9_was && !Paused()) ToggleFastForward();
    f9_was = f9;
    bool ff = g_ff_on.load() || (!Get().fast_forward_toggle && f9);
    uint32_t times = 1;
    if (!Paused()) {
        if (ff && !netplay::Active()) times = std::max(2u, std::min(8u, Get().fast_forward_speed));
        times = std::max(times, g_game_speed.load());
    }
    static bool told = false;
    if (ff && times > 1 && !told) {
        told = true;
        LOGR("fast forward: %ux (sound off while it runs)", times);
    }
    kernel::SetSpeed(times);
    g_speed_mutes = times > 1 && (!g_game_speed_sound.load() || (ff && !netplay::Active()));
    uint32_t cap = Get().fps_cap * times;
    auto now = clock::now();
    if (!cap) {
        next = now;
        return;
    }
    auto period = std::chrono::nanoseconds(1000000000ull / cap);
    next += period;
    if (next < now - period) next = now;
    // Linux's sleeps wake within a tenth of a millisecond or so: the last 200 microseconds are spun
    if (next - clock::now() > std::chrono::microseconds(300)) std::this_thread::sleep_until(next - std::chrono::microseconds(200));
    while (clock::now() < next) std::this_thread::yield();
}

// ---- the window ----

void ApplyDisplay() {
    if (!g_apply_event) return;
    SDL_Event e{};
    e.type = g_apply_event;
    SDL_PushEvent(&e);
}

// the renderer's thread, at the start of the menu's ImGui frame (UiLock held): the picture's size and the time
void UiNewFrame() {
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(float(g_pixels_w.load()), float(g_pixels_h.load()));
    io.DisplayFramebufferScale = ImVec2(1, 1);
    static auto last = std::chrono::steady_clock::now();
    auto now = std::chrono::steady_clock::now();
    io.DeltaTime = std::clamp(std::chrono::duration<float>(now - last).count(), 0.0001f, 0.25f);
    last = now;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;   // app/overlay.cpp feeds the controllers itself
}

namespace {

// main thread: the window as the display settings say
void ApplyNow() {
    const Settings& s = Get();
    SDL_DisplayID disp = SDL_DisplayID(reinterpret_cast<uintptr_t>(ScreenMonitor()));
    ReadDesktop();
    Mode out = Output();
    // gamescope (Steam Deck's Game Mode) scales the game itself and owns the screen: always its whole screen
    static const bool gamescope = std::getenv("GAMESCOPE_WAYLAND_DISPLAY") != nullptr;
    if (s.display_mode == DisplayMode::Windowed && !gamescope) {
        SDL_SetWindowFullscreen(g_window, false);
        SDL_SetWindowBordered(g_window, true);
        float k = PixelScale();
        SDL_SetWindowSize(g_window, std::max(320, int(float(out.width) / k + 0.5f)), std::max(240, int(float(out.height) / k + 0.5f)));
        SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED_DISPLAY(disp), SDL_WINDOWPOS_CENTERED_DISPLAY(disp));
    } else {
        // fullscreen at another size or refresh rate switches the screen's mode; else the desktop's own mode is kept
        // (borderless: always)
        const SDL_DisplayMode* mode = nullptr;
        SDL_DisplayMode found{};
        if (s.display_mode == DisplayMode::Fullscreen && !gamescope && s.width && s.height &&
            (s.width != g_desktop_w.load() || s.height != g_desktop_h.load() || s.refresh)) {
            if (SDL_GetClosestFullscreenDisplayMode(disp, int(s.width), int(s.height), float(s.refresh), true, &found)) mode = &found;
            LOGR("display: fullscreen %ux%u at %u Hz%s", s.width, s.height, s.refresh, mode ? "" : " is not a mode of the screen, the desktop's kept");
        }
        if (!(SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN))
            SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED_DISPLAY(disp), SDL_WINDOWPOS_CENTERED_DISPLAY(disp));
        SDL_SetWindowFullscreenMode(g_window, mode);
        SDL_SetWindowFullscreen(g_window, true);
    }
    SDL_SyncWindow(g_window);
    ReadWindowSize();
}

// a window message, in the order app/main.cpp's WndProc takes them: the menu, the game, then the ports' own keys
void Message(uint32_t msg, uintptr_t wp, intptr_t lp) {
    if (intptr_t result = 0; OverlayMessage(g_window, msg, wp, lp, &result)) return;
    if (intptr_t result = 0; kGame.message && kGame.message(g_window, msg, wp, lp, &result)) return;
    if (msg != WM_KEYDOWN || (lp & (intptr_t(1) << 30))) return;
    if (wp == VK_OEM_5) {
        gpu::g_screenshot = true;
        Snapshot();
    }
    if (wp == 'M' && !diag::CaptureDir().empty()) Snapshot();
    if (wp == VK_F8) {
        bool off = !gpu::g_pack_off;
        gpu::g_pack_off = off;
        LOGR("texture packs %s (F8)", off ? "off" : "on");
    }
    if (wp == VK_F7) gpu::g_pack_pair = true;
    if (wp == VK_OEM_6) {
        static const char* const kNames[] = {"original", "film", "vivid", "dark fantasy"};
        uint32_t n = (gpu::g_colour_look + 1) % gpu::kColourLooks;
        gpu::g_colour_look = n;
        LOGR("colour look %s (])", kNames[n]);
    }
    if (wp == VK_OEM_4 && Get().sharpening) {
        bool off = !gpu::g_sharpen_off;
        gpu::g_sharpen_off = off;
        LOGR("sharpening %s ([)", off ? "off" : "on");
    }
}

void OnEvent(const SDL_Event& e) {
    // the menu's ImGui input first
    {
        std::lock_guard lock(UiLock());
        if (ImGui::GetCurrentContext()) {
            ImGuiIO& io = ImGui::GetIO();
            float k = PixelScale();
            switch (e.type) {
                case SDL_EVENT_MOUSE_MOTION: io.AddMousePosEvent(e.motion.x * k, e.motion.y * k); break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                case SDL_EVENT_MOUSE_BUTTON_UP: {
                    int b = e.button.button == SDL_BUTTON_LEFT ? 0 : e.button.button == SDL_BUTTON_RIGHT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2 : -1;
                    if (b >= 0) io.AddMouseButtonEvent(b, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
                    break;
                }
                case SDL_EVENT_MOUSE_WHEEL: io.AddMouseWheelEvent(e.wheel.x, e.wheel.y); break;
                case SDL_EVENT_KEY_DOWN:
                case SDL_EVENT_KEY_UP:
                    if (ImGuiKey key = ImGuiKeyOf(e.key.scancode); key != ImGuiKey_None) io.AddKeyEvent(key, e.type == SDL_EVENT_KEY_DOWN);
                    break;
                case SDL_EVENT_WINDOW_FOCUS_GAINED: io.AddFocusEvent(true); break;
                case SDL_EVENT_WINDOW_FOCUS_LOST: io.AddFocusEvent(false); break;
                case SDL_EVENT_WINDOW_MOUSE_LEAVE: io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); break;
                default: break;
            }
        }
    }
    switch (e.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            uint32_t vk = VkOf(e.key.scancode);
            if (!vk) break;
            bool down = e.type == SDL_EVENT_KEY_DOWN;
            g_down[vk] = down;
            // Alt+Enter is the window manager's or nobody's here; the menu key and the rest as on Windows
            Message(down ? WM_KEYDOWN : WM_KEYUP, vk, down && e.key.repeat ? intptr_t(1) << 30 : 0);
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            bool down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            uint32_t vk = 0, msg = 0;
            uintptr_t wp = 0;
            switch (e.button.button) {
                case SDL_BUTTON_LEFT: vk = VK_LBUTTON, msg = down ? WM_LBUTTONDOWN : WM_LBUTTONUP; break;
                case SDL_BUTTON_RIGHT: vk = VK_RBUTTON, msg = down ? WM_RBUTTONDOWN : 0; break;
                case SDL_BUTTON_MIDDLE: vk = VK_MBUTTON, msg = down ? WM_MBUTTONDOWN : 0; break;
                case SDL_BUTTON_X1: vk = VK_XBUTTON1, msg = down ? WM_XBUTTONDOWN : 0, wp = uintptr_t(XBUTTON1) << 16; break;
                case SDL_BUTTON_X2: vk = VK_XBUTTON2, msg = down ? WM_XBUTTONDOWN : 0, wp = uintptr_t(XBUTTON2) << 16; break;
            }
            if (vk) g_down[vk] = down;
            if (msg) Message(msg, wp, 0);
            break;
        }
        case SDL_EVENT_MOUSE_MOTION: {
            float k = PixelScale();
            g_mouse_x = int(e.motion.x * k);
            g_mouse_y = int(e.motion.y * k);
            // the movement itself, for mouse aiming (app/keyboard.cpp reads it as Windows' raw input)
            keys::Mouse(g_window, WM_INPUT, uintptr_t(intptr_t(e.motion.xrel * k)), intptr_t(e.motion.yrel * k));
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL:
            keys::Mouse(g_window, WM_MOUSEWHEEL, uintptr_t(uint16_t(int16_t(e.wheel.y * float(WHEEL_DELTA)))) << 16, 0);
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
        case SDL_EVENT_WINDOW_FOCUS_LOST: {
            bool focus = e.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
            g_has_focus = focus;
            if (!focus)
                for (auto& d : g_down) d = 0;   // a key let go behind another window is never seen released
            SetFocus(focus);
            Message(WM_ACTIVATE, focus ? WA_ACTIVE : WA_INACTIVE, 0);
            break;
        }
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED: ReadWindowSize(); break;
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
        case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
            ReadDesktop();
            ReadWindowSize();
            break;
        case SDL_EVENT_GAMEPAD_ADDED: input::DeviceEvent(true, e.gdevice.which); break;
        case SDL_EVENT_GAMEPAD_REMOVED: input::DeviceEvent(false, e.gdevice.which); break;
        default:
            if (g_apply_event && e.type == g_apply_event) ApplyNow();
            break;
    }
}

// a fault: the guest thread's registers and return addresses to the log (as Windows' crash dump handler notes them),
// then the fault takes its normal course (a core dump, where the system keeps them)
void OnFault(int sig, siginfo_t* info, void*) {
    static std::atomic<bool> once{false};
    if (!once.exchange(true)) {
        kernel::Thread* t = kernel::Current();
        LOGE("signal %d (%s) at address %p%s", sig, strsignal(sig), info ? info->si_addr : nullptr, t ? "" : " on a host thread");
        if (t && t->ctx) {
            if (info && (sig == SIGSEGV || sig == SIGBUS)) {
                uint64_t va = uint64_t(reinterpret_cast<uintptr_t>(info->si_addr)), g = uint64_t(reinterpret_cast<uintptr_t>(kernel::g_base));
                LOGE("  guest thread %X, guest address %08llX", t->id, (unsigned long long)(va - g));
            }
            kernel::LogGuestStack(*t->ctx, 256);
            if (g_crash_note) g_crash_note(t->id);
        }
        logx::Flush();
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

}  // namespace
}  // namespace app

int main(int argc, char** argv) {
    g_argc = argc;
    g_argv = argv;
    std::setlocale(LC_CTYPE, "C.UTF-8");
    // a launcher's questions, answered before anything else starts
    if (app::Args().version) {
        std::printf("%s\n", app::kGame.version ? app::kGame.version : "PathOfNeo");  // a game may leave it unset
        return app::kExitOk;
    }
    if (app::Args().describe) {
        std::fputs(cfg::Describe(app::SettingsList(), app::kGame.presets).c_str(), stdout);
        return app::kExitOk;
    }
    {
        struct sigaction sa{};
        sa.sa_sigaction = app::OnFault;
        sa.sa_flags = SA_SIGINFO | SA_NODEFER;
        for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) sigaction(sig, &sa, nullptr);
    }
    bool relaunched = false;
    for (int i = 1; i < argc; i++) relaunched |= !std::strcmp(argv[i], "--relaunched");
    std::string log = app::kGame.log;
    if (app::Instance() > 1) log += "-" + std::to_string(app::Instance());
    if (!app::Args().log.empty()) log = app::Args().log.stem().string();
    logx::Init(app::LogFolder().string(), log, relaunched);
    netplay::g_status = app::NetplayStatus;
    netplay::g_cancelled = app::NetplayCancelled;
    netplay::g_windowless = app::NetplayWindowless;

    SDL_SetHint(SDL_HINT_APP_NAME, Utf8(app::kGame.title).c_str());
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::string why = SDL_GetError();
        LOGE("window: SDL could not start its video side: %s", why.c_str());
        app::Fail(app::kExitNoD3D12, L"The game couldn't open a window: no display was found (X11 or Wayland).");
    }
    g_apply_event = SDL_RegisterEvents(1);
    {   // the main screen's size, before the settings are read against it
        if (const SDL_DisplayMode* m = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay())) {
            float k = m->pixel_density > 0 ? m->pixel_density : 1.0f;
            g_desktop_w = uint32_t(float(m->w) * k + 0.5f);
            g_desktop_h = uint32_t(float(m->h) * k + 0.5f);
        }
    }
    app::Load();
    ReadDesktop();
    if (app::kGame.init) app::kGame.init();
    app::LogSystem();

    app::GameFiles game;
    if (!app::FindGame(game)) return app::kExitNoGame;

    std::string title = Utf8(app::kGame.title);
    if (app::Instance()) title += " [" + std::to_string(app::Instance()) + "]";
    g_window = SDL_CreateWindow(title.c_str(), 1280, 720, SDL_WINDOW_VULKAN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    if (!g_window) {
        std::string why = SDL_GetError();
        LOGE("window: %s", why.c_str());
        app::Fail(app::kExitNoD3D12, L"The game couldn't open its window: this system has no Vulkan graphics driver "
                                     L"(install your graphics card's Vulkan driver, for example the Mesa Vulkan drivers).");
    }
    app::ApplyNow();
    SDL_ShowWindow(g_window);
    SDL_RaiseWindow(g_window);
    SDL_SyncWindow(g_window);
    ReadWindowSize();
    SDL_HideCursor();
    LOGR("window: %dx%d pixels (%s)", g_pixels_w.load(), g_pixels_h.load(), SDL_GetCurrentVideoDriver());

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.BackendPlatformName = "athelas_sdl";
    io.DisplaySize = ImVec2(float(g_pixels_w.load()), float(g_pixels_h.load()));
    app::OverlayInit();

    input::Init();
    ach::Start();
    discord::Start();
    if (app::kGame.window) app::kGame.window(g_window);
    if (app::Get().one_core) LOGR("system: one_core is not used on Linux (the game's threads run on every core)");
    if (!kernel::Boot(std::move(game.xbe), IMAGE_XBE, game.dir.string(), app::SavesDir().string())) {
        if (kernel::g_boot_wrong_release)
            app::Fail(app::kExitWrongRelease,
                      L"This copy of the game is a different version from the US release this port was made from, so it "
                      L"can't start. Only the US version is supported for now.");
        MessageBoxW(g_window, L"The game failed to start, see the log in the logs folder.", app::kGame.short_title, MB_ICONERROR);
        return 1;
    }

    bool cursor = false;
    for (bool run = true; run;) {
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, 20)) {
            do {
                if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) run = false;
                else app::OnEvent(e);
            } while (run && SDL_PollEvent(&e));
        }
        // the pointer is hidden over the game, shown with the menu
        if (bool want = app::OverlayOpen(); want != cursor) {
            cursor = want;
            if (want) SDL_ShowCursor();
            else SDL_HideCursor();
        }
    }
    g_window_gone = true;
    ach::Flush();
    logx::Flush();
    kernel::Shutdown(app::g_quit_code.load());
}
#endif  // !_WIN32

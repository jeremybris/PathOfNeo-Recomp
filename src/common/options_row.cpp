// "Recomp Settings": a sixth row in the game's own Options screen (Audio, Video, Languages, Controller Options,
// Controller Configuration), which opens the port's settings (the picture: resolution, widescreen and the rest).
//
// The game's menus are timelines in its data files (Louie), so the row is not added to them: it is drawn over the
// game's picture where a sixth row would be, and the controller is read on its way to the game. Down from the game's
// last row (or up from its first) selects it and the game never sees that press; while it is selected up and down
// leave it and A opens the settings. src/game/hooks.cpp follows the game's side: whether the Options screen is the
// one in front and which of its rows is lit (pon::g_options_row).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cfloat>
#include <cmath>

#include "app/app.h"
#include "core/input.h"
#include "core/log.h"
#include "imgui.h"
#include "options_row.h"

namespace pon {

std::atomic<int> g_options_row{kOptionsHidden};
std::atomic<bool> g_unlock_fps{false};
std::atomic<uint32_t> g_menu_opened{0};
std::atomic<uint32_t> g_accept_presses{0};
std::atomic<int> g_main_item{-1};
std::atomic<bool> g_quit_lit{false};
bool g_resume_checkpoint = true;

namespace {
constexpr int kRows = 5;           // the game's own rows
std::atomic<bool> g_mine{false};   // the sixth row is the selected one

// buttons kept from the game until they are let go: a press that selected, left or used the row
struct Held {
    bool up = false, down = false, accept = false;
};
Held g_kept[4];
bool g_was_up[4], g_was_down[4], g_was_accept[4];

bool Showing() { return g_options_row.load() != kOptionsHidden && !app::OverlayOpen(); }
}  // namespace

namespace {
// A press that opened a menu screen and is still held when the screen arrives. The game takes a held button again
// after a number of its frames, which at 30 frames a second is longer than anyone holds a button; with the frame
// rate cap above 30 those frames go by sooner, and choosing Options went straight on into Audio. So with the cap
// above 30, A, B and Start held as a screen opens stay unpressed for the game until let go (or half a second, about
// what the game itself waited).
void HoldOver(int port, input::Pad& p) {
    using clock = std::chrono::steady_clock;
    static uint32_t seen[4];
    static bool a[4], b[4], start[4];
    static clock::time_point until[4];
    const bool a_now = p.analog[0] > 30, b_now = p.analog[1] > 30, start_now = (p.buttons & 0x10) != 0;
    const uint32_t opened = g_menu_opened.load();
    const clock::time_point now = clock::now();
    if (opened != seen[port]) {
        seen[port] = opened;
        if (g_unlock_fps.load()) {
            a[port] = a[port] || a_now, b[port] = b[port] || b_now, start[port] = start[port] || start_now;
            until[port] = now + std::chrono::milliseconds(500);
        }
    }
    if (now >= until[port]) a[port] = b[port] = start[port] = false;
    if (!a_now) a[port] = false;
    if (!b_now) b[port] = false;
    if (!start_now) start[port] = false;
    if (a[port]) p.analog[0] = 0;
    if (b[port]) p.analog[1] = 0;
    if (start[port]) p.buttons &= uint16_t(~0x10u);
}
}  // namespace

namespace {
// "Quit": a fourth item in the main menu (Start, Load Game, Options), drawn bottom right where the menu has room. The
// game's three go Start, Load Game, Options with down (right from Load Game is Start) and down does nothing at
// Options, so down or right from Options selects Quit and up or left goes back; A or Start on it closes the game as
// the window's close button does. Those presses are kept from the game, like the Options row's.
struct MenuHeld {
    bool up = false, down = false, left = false, right = false, accept = false;
};
MenuHeld g_menu_kept[4];
bool g_menu_was[4][5];

bool MenuShowing() { return g_main_item.load() >= 0 && !app::OverlayOpen(); }

void QuitPad(int port, input::Pad& p) {
    const bool now[5] = {(p.buttons & 1) || p.ly > 20000, (p.buttons & 2) || p.ly < -20000, (p.buttons & 4) || p.lx < -20000,
                         (p.buttons & 8) || p.lx > 20000, p.analog[0] > 30 || (p.buttons & 0x10)};
    bool pressed[5];
    for (int i = 0; i < 5; i++) pressed[i] = now[i] && !g_menu_was[port][i], g_menu_was[port][i] = now[i];
    MenuHeld& k = g_menu_kept[port];
    if (!now[0]) k.up = false;
    if (!now[1]) k.down = false;
    if (!now[2]) k.left = false;
    if (!now[3]) k.right = false;
    if (!now[4]) k.accept = false;
    if (!MenuShowing()) {
        g_quit_lit = false;
    } else if (!g_quit_lit.load()) {
        if (g_main_item.load() == 2) {
            if (pressed[1]) g_quit_lit = true, k.down = true;
            else if (pressed[3]) g_quit_lit = true, k.right = true;
        }
    } else {
        if (pressed[0]) g_quit_lit = false, k.up = true;
        else if (pressed[2]) g_quit_lit = false, k.left = true;
        else if (pressed[4]) {
            k.accept = true;
            LOGR("menu: Quit chosen in the main menu");
            PostMessageW(static_cast<HWND>(app::Window()), WM_CLOSE, 0, 0);
        }
        // nothing of the pad's moves the game's menu while Quit is the lit item
        if (now[0]) k.up = true;
        if (now[1]) k.down = true;
        if (now[2]) k.left = true;
        if (now[3]) k.right = true;
        if (now[4]) k.accept = true;
    }
    if (k.up) {
        p.buttons &= uint16_t(~1u);
        if (p.ly > 0) p.ly = 0;
    }
    if (k.down) {
        p.buttons &= uint16_t(~2u);
        if (p.ly < 0) p.ly = 0;
    }
    if (k.left) {
        p.buttons &= uint16_t(~4u);
        if (p.lx < 0) p.lx = 0;
    }
    if (k.right) {
        p.buttons &= uint16_t(~8u);
        if (p.lx > 0) p.lx = 0;
    }
    if (k.accept) {
        p.analog[0] = 0;
        p.buttons &= uint16_t(~0x10u);
    }
}
}  // namespace

void OptionsPad(int port, input::Pad& p) {
    if (port < 0 || port > 3) return;
    HoldOver(port, p);
    QuitPad(port, p);
    const bool up = (p.buttons & 1) || p.ly > 20000, down = (p.buttons & 2) || p.ly < -20000;
    const bool accept = p.analog[0] > 30 || (p.buttons & 0x10);  // A or Start
    const bool up_now = up && !g_was_up[port], down_now = down && !g_was_down[port], accept_now = accept && !g_was_accept[port];
    g_was_up[port] = up;
    g_was_down[port] = down;
    g_was_accept[port] = accept;
    if (accept_now) g_accept_presses++;
    Held& k = g_kept[port];
    if (!up) k.up = false;
    if (!down) k.down = false;
    if (!accept) k.accept = false;
    const int row = g_options_row.load();
    if (!Showing()) {
        g_mine = false;
    } else if (!g_mine.load()) {
        // the list goes round: down from the last row and up from the first both come here
        if (down_now && row == kRows - 1) g_mine = true, k.down = true;
        else if (up_now && row == 0) g_mine = true, k.up = true;
    } else {
        if (up_now) {
            g_mine = false;
            // the game's last row is still its lit one: nothing for it to do. From its first row this press takes it
            // round to the last
            if (row != 0) k.up = true;
        } else if (down_now) {
            g_mine = false;
            if (row != kRows - 1) k.down = true;
        } else if (accept_now) {
            k.accept = true;
            app::OpenOverlay();
        }
        if (accept) k.accept = true;  // held since before the row was selected: still not the game's
    }
    if (k.up) {
        p.buttons &= uint16_t(~1u);
        if (p.ly > 0) p.ly = 0;
    }
    if (k.down) {
        p.buttons &= uint16_t(~2u);
        if (p.ly < 0) p.ly = 0;
    }
    if (k.accept) {
        p.analog[0] = 0;
        p.buttons &= uint16_t(~0x10u);
    }
}

namespace {
ImFont* g_font = nullptr;

// text drawn at 2/3 of its width: the game's own letters are a narrow bold face
void NarrowText(ImDrawList* dl, ImFont* font, float size, ImVec2 at, ImU32 colour, const char* text, float squeeze) {
    const int first = dl->VtxBuffer.Size;
    dl->AddText(font, size, at, colour, text);
    for (int i = first; i < dl->VtxBuffer.Size; i++) dl->VtxBuffer[i].pos.x = at.x + (dl->VtxBuffer[i].pos.x - at.x) * squeeze;
}

void Box(ImDrawList* dl, ImVec2 c, float half, float a, bool lit, float wide) {
    const ImVec2 p0(c.x - half * wide, c.y - half), p1(c.x + half * wide, c.y + half);
    // the game's boxes: a near black green with a green rim, and the lit one olive with a soft glow about it
    if (lit) {
        for (int i = 3; i >= 1; i--) {
            const float g = half * 0.10f * float(i);
            dl->AddRectFilled(ImVec2(p0.x - g * wide, p0.y - g), ImVec2(p1.x + g * wide, p1.y + g), IM_COL32(120, 150, 20, int(22 * a)), g);
        }
    }
    dl->AddRectFilled(p0, p1, lit ? IM_COL32(52, 62, 8, int(255 * a)) : IM_COL32(3, 20, 6, int(255 * a)));
    dl->AddRect(p0, p1, lit ? IM_COL32(60, 132, 40, int(255 * a)) : IM_COL32(24, 100, 34, int(255 * a)), 0, 0, std::max(2.0f, half * 0.11f));
    if (!lit) return;
    // the lit row's mark: a yellow chevron (the game's own is a letter of its code rain)
    const float s = half * 0.42f, w = std::max(2.0f, half * 0.16f);
    const ImU32 y = IM_COL32(250, 214, 40, int(255 * a));
    dl->AddLine(ImVec2(c.x - s * 0.6f * wide, c.y - s), ImVec2(c.x + s * 0.6f * wide, c.y), y, w);
    dl->AddLine(ImVec2(c.x + s * 0.6f * wide, c.y), ImVec2(c.x - s * 0.6f * wide, c.y + s), y, w);
}
}  // namespace

namespace {
ImFont* g_menu_font = nullptr;

void QuitUi() {
    using clock = std::chrono::steady_clock;
    static clock::time_point last = clock::now();
    static float shown = 0, lit = 0;  // 0..1: the item faded in, and lit
    const clock::time_point now = clock::now();
    const float dt = std::min(std::chrono::duration<float>(now - last).count(), 0.1f);
    last = now;
    const bool show = MenuShowing();
    shown = std::clamp(shown + (show ? dt / 0.30f : -dt / 0.15f), 0.0f, 1.0f);
    lit = std::clamp(lit + (g_quit_lit.load() ? dt : -dt) / 0.10f, 0.0f, 1.0f);
    if (shown <= 0) return;
    if (!g_menu_font) {
        ImFontAtlas* atlas = ImGui::GetIO().Fonts;
        g_menu_font = atlas->AddFontFromFileTTF("C:\\Windows\\Fonts\\arialbd.ttf");  // near the menu's narrow bold face
        if (!g_menu_font) g_menu_font = ImGui::GetFont();
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float aspect = app::FrameAspect();
    float h = vp->Size.y, w = h * aspect;
    if (w > vp->Size.x) w = vp->Size.x, h = w / aspect;
    const float wide = w / (h * 4.0f / 3.0f);
    const float x0 = vp->Pos.x + (vp->Size.x - w) * 0.5f, y0 = vp->Pos.y + (vp->Size.y - h) * 0.5f;
    // the game's items, in shares of the picture: Start's left edge is at 0.647 across and Options' top at 0.733
    // down; unlit capitals are 0.045 of the height tall, a lit item a fifth larger about its middle
    const float base = h * 0.056f, squeeze = 0.78f * wide;
    const float size = base * (1.0f + 0.2f * lit);
    const float width0 = g_menu_font->CalcTextSizeA(base, FLT_MAX, 0, "QUIT").x * squeeze;
    const float cx = x0 + w * 0.647f + width0 * 0.5f, cy = y0 + h * 0.729f + base * 0.5f;
    const float width = width0 * size / base;
    const ImVec2 at(cx - width * 0.5f, cy - size * 0.5f);
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    // unlit: white at half strength; lit: the menu's pale yellow, with a dark soft edge
    const float a = shown;
    for (int i = 0; i < 8; i++) {
        const float r = size * 0.05f, ang = 0.785398f * float(i);
        NarrowText(dl, g_menu_font, size, ImVec2(at.x + std::cos(ang) * r * wide, at.y + std::sin(ang) * r),
                   IM_COL32(0, 0, 0, int((30 + 50 * lit) * a)), "QUIT", squeeze);
    }
    const int blue = int(255 - 75 * lit), alpha = int((127 + 128 * lit) * a);
    NarrowText(dl, g_menu_font, size, at, IM_COL32(255, 255, blue, alpha), "QUIT", squeeze);
}
}  // namespace

void OptionsUi(double) {
    QuitUi();
    using clock = std::chrono::steady_clock;
    static clock::time_point since;
    static bool was = false;
    const bool show = Showing();
    if (show && !was) since = clock::now();
    was = show;
    if (!show) return;
    // the game's rows fade in as the screen opens
    const float age = std::chrono::duration<float>(clock::now() - since).count();
    const float a = std::clamp((age - 0.45f) / 0.25f, 0.0f, 1.0f);
    if (a <= 0) return;
    if (!g_font) {
        ImFontAtlas* atlas = ImGui::GetIO().Fonts;
        g_font = atlas->AddFontFromFileTTF("C:\\Windows\\Fonts\\ariblk.ttf");  // Arial Black: near the game's heavy face
        if (!g_font) g_font = atlas->AddFontFromFileTTF("C:\\Windows\\Fonts\\arialbd.ttf");
        if (!g_font) g_font = ImGui::GetFont();
    }
    // the menu's picture in the window: the frame is in the middle in its own shape and the menu fills it. With
    // widescreen the game draws its menus as for 4:3 and they are shown across the wide frame, so the row is drawn
    // wider by the same amount
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float aspect = app::FrameAspect();
    float h = vp->Size.y, w = h * aspect;
    if (w > vp->Size.x) w = vp->Size.x, h = w / aspect;
    const float wide = w / (h * 4.0f / 3.0f);
    const float x0 = vp->Pos.x + (vp->Size.x - w) * 0.5f, y0 = vp->Pos.y + (vp->Size.y - h) * 0.5f;
    // the rows as the game lays them out, in shares of the picture: boxes at 0.358 across, a row every 0.0994 down
    // from 0.2917, the words from 0.3975 across
    const float half = h * 0.0285f, step = h * 0.0994f, top = y0 + h * 0.2917f;
    const float bx = x0 + w * 0.3578f, tx = x0 + w * 0.3975f, size = h * 0.0655f;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const bool mine = g_mine.load();
    const int row = g_options_row.load();
    // while the sixth row is the selected one the game's own lit row is drawn over as an unlit one
    if (mine && row >= 0 && row < kRows) Box(dl, ImVec2(bx, top + step * float(row)), half * 1.06f, a, false, wide);
    const float cy = top + step * float(kRows);
    Box(dl, ImVec2(bx, cy), half, a, mine, wide);
    const ImVec2 at(tx, cy - size * 0.56f);
    // the game's letters: a heavy face in light grey with a dark soft edge
    const float squeeze = 0.66f * wide;
    for (int i = 0; i < 8; i++) {
        const float r = size * 0.045f, ang = 0.785398f * float(i);
        NarrowText(dl, g_font, size, ImVec2(at.x + std::cos(ang) * r * wide, at.y + std::sin(ang) * r), IM_COL32(0, 0, 0, int(70 * a)), "Recomp Settings", squeeze);
    }
    NarrowText(dl, g_font, size, at, IM_COL32(206, 208, 206, int(255 * a)), "Recomp Settings", squeeze);
}

}  // namespace pon

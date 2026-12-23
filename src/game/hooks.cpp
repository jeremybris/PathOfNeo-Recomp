// Hooks for default.xbe (The Matrix: Path of Neo, USA). A strong definition replaces the recompiled function at
// that address; __imp__sub_XXXXXXXX is the original.
//
// XDK functions of this image that the SDK has no host version of. Left alone they would run the Xbox library's
// own code, which writes NV2A commands into a push buffer that does not exist here.
#include <filesystem>
#include <cstring>
#include <unordered_map>
#include <string>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <windows.h>  // Linux: _wfopen and the like (sdk/runtime/linux/compat)
#endif

#include "app/app.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "xdk/d3d8.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

#include "../common/options_row.h"

// D3DDevice_SetDepthClipPlanes(float Near, float Far, DWORD Flags) at 0x21EAC0: identified by its three arguments
// and the switch on Flags 1..4 (D3DSDCP_*). The host renderer takes its depth range from the viewport.
X86_FUNC(sub_0021EAC0) {
    (void)base;
    kernel::Return(ctx, 0, 3);
}

// Skipping the intro movies (THX, Atari, Warner Bros., Shiny) and the legal text after them. Each is a movie object named "<x>_logo" that a logo
// level queues with itself as the listener; the CRI movie player's update (0x165A99) asks the Sofdec handle for its
// status every frame and tells the listener when it reads 3, the film's end. For a logo movie the status reads 3 as
// soon as it plays, so the level moves on at once. PON_INTROS=1 in the environment keeps the movies.
extern "C" void __imp__sub_0003E04D(X86Context& ctx, uint8_t* base);  // queue a movie: (movie object, flag, listener)
extern "C" void __imp__sub_00165A99(X86Context& ctx, uint8_t* base);  // sgMoviePlayer_CRI update
extern "C" void __imp__sub_001D7AD0(X86Context& ctx, uint8_t* base);  // Sofdec status of a handle

static uint32_t g_logo_listeners[8];  // listeners of queued logo movies
static uint32_t g_logo_handle = 0;    // the Sofdec handle of one, during the update
static uint32_t g_logo_listener = 0;

static int g_logos_ended = 0;

// The legal text after the logos is the start screen level's script waiting some seconds; nothing in it to end
// early. The game's time runs eight times as fast (app::SetGameSpeed, sound off) for that long on the game's clock.
static void RushLegalScreen() {
    constexpr int64_t kLegalNs = 7'500'000'000;
    int64_t until = kernel::GuestNs() + kLegalNs;
    app::SetGameSpeed(8);
    std::thread([until] {
        for (int i = 0; i < 1000 && kernel::GuestNs() < until; i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        app::SetGameSpeed(1);
        LOGI("intro: legal screen rushed");
    }).detach();
}

static bool SkipIntros() {
    static const bool on = [] {
        const char* e = std::getenv("PON_INTROS");
        return !(e && *e && *e != '0');
    }();
    return on;
}

X86_FUNC(sub_0003E04D) {
    uint32_t movie = *(uint32_t*)(base + ctx.esp + 4), listener = *(uint32_t*)(base + ctx.esp + 12);
    if (SkipIntros() && movie && listener) {
        char name[33] = {};
        std::memcpy(name, base + movie + 4, 32);
        // the four at boot only: the start screen queues its own film later under a logo's name
        static int logos = 0;
        if (std::strstr(name, "_logo") && logos < 4) {
            logos++;
            LOGI("intro: %s will be skipped", name);
            for (uint32_t& l : g_logo_listeners) {
                if (l == listener) break;
                if (!l) {
                    l = listener;
                    break;
                }
            }
        }
    }
    __imp__sub_0003E04D(ctx, base);
}

X86_FUNC(sub_00165A99) {
    auto R = [&](uint32_t a) { return *(uint32_t*)(base + a); };
    g_logo_handle = 0;
    for (uint32_t node = R(ctx.ecx + 8), n = 0; node && n < 64 && !g_logo_handle; node = R(node), n++) {
        uint32_t movie = R(node + 8);
        if (!movie || !R(movie + 0x20)) continue;
        for (uint32_t l : g_logo_listeners) {
            if (l && l == R(movie + 0x20)) {
                g_logo_handle = R(movie + 0xC0);
                g_logo_listener = l;
            }
        }
    }
    __imp__sub_00165A99(ctx, base);
    g_logo_handle = 0;
}

X86_FUNC(sub_001D7AD0) {
    uint32_t handle = *(uint32_t*)(base + ctx.esp + 4);
    __imp__sub_001D7AD0(ctx, base);
    // 0 and 1: not started yet; 4: an error the player handles itself
    if (g_logo_handle && handle == g_logo_handle && ctx.eax != 0 && ctx.eax != 1 && ctx.eax != 3 && ctx.eax != 4) {
        ctx.eax = 3;
        if (++g_logos_ended == 4) RushLegalScreen();
        for (uint32_t& l : g_logo_listeners)
            if (l == g_logo_listener) l = 0;
        g_logo_handle = 0;
    }
}

// CDiskManFront::captureFile (0xF469A, thiscall, request and a pointer for the file's slot): finds or opens the file
// a disk request names, comparing the name with those of the files already open. A request reached it with no name
// (a null pointer at +0x2C) once, at the end of the opening level, 130 seconds into a played run, and the compare
// read address 0. The cause is not known and a scripted run does not get there. A nameless request is failed here,
// the way the function fails itself when a file cannot be set up: the caller logs it and drops the request.
extern "C" void __imp__sub_000F469A(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_000F469A) {
    uint32_t req = *(uint32_t*)(base + ctx.esp + 4);
    if (req && *(uint32_t*)(base + req + 0x2C) == 0) {
        char hex[16 * 9 + 1] = {};
        for (int i = 0; i < 16; i++) std::snprintf(hex + i * 9, 10, "%08X ", *(uint32_t*)(base + req + i * 4));
        LOGW("disk: request %08X has no file name, failed instead of opened | %s| from %08X", req, hex,
             *(uint32_t*)(base + ctx.esp));
        uint32_t slot = *(uint32_t*)(base + ctx.esp + 8);
        if (slot) *(uint32_t*)(base + slot) = 0xFFFFFFFF;
        kernel::Return(ctx, 0, 2);
        return;
    }
    __imp__sub_000F469A(ctx, base);
}

// Film mode. The renderer's end of frame (0x161208) spins until the game's count of vertical blanks is two past the
// last frame's, so the game runs at 30 frames a second, and a 24 frames a second film (Sofdec times its frames by the
// film's own clock) showed four pictures in every five frames: three for 33 ms and one for 67 ms, a judder. While a
// film fills the screen (the movie player asks Sofdec for a frame and the game draws next to nothing else) the
// vertical blanks come at twice the film's rate instead of 60 a second, so each frame of the game shows one picture of
// the film and all of them last as long. The game's own clock counts blanks, which matters to nothing while a film
// plays; a film behind a menu or in the game's world (more draws) is left at the game's 30.
extern "C" void __imp__sub_001D0A30(X86Context& ctx, uint8_t* base);  // mwPlyGetCurFrm(handle, frame out)
extern "C" void __imp__sub_00161208(X86Context& ctx, uint8_t* base);  // the renderer's end of frame
static uint32_t g_film_draws = 0;  // draws since the last end of frame
static uint32_t g_film_asked = 0;  // the movie player asked for a film frame since then...
static uint32_t g_film_got = 0;    // ...and got one
static uint32_t g_film_rate = 0;   // the film's frames a second, times 1000 (the frame's time scale)
static void FilmDraw(const gpu::State&) { g_film_draws++; }
static const bool g_film_hooked = (d3d::g_guest_draw = FilmDraw, true);

X86_FUNC(sub_001D0A30) {
    uint32_t frame = *(uint32_t*)(base + ctx.esp + 8);
    __imp__sub_001D0A30(ctx, base);
    if (!frame) return;
    g_film_asked++;
    if (*(uint32_t*)(base + frame)) {
        g_film_got++;
        g_film_rate = *(uint32_t*)(base + frame + 0x1C);
    }
}

static void FollowOptions(uint8_t* base);

// The game's glow pass (ApplyGlow, named by its own strings): left out with the Bloom setting off
// (src/common/bloom.cpp has the rest of that setting).
extern "C" void __imp__sub_00159F33(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_00159F33) {
    if (pon::g_bloom.load() == pon::kBloomOff) {
        kernel::Return(ctx, 0, 0);
        return;
    }
    __imp__sub_00159F33(ctx, base);
}

// The game's depth of field pass (ApplyDepthOfField, named by its own strings; it runs in cutscenes that switch it
// on): left out with the Depth of field setting off, else its blur as wide as the setting says. The width is the
// step between the blur's taps (0x2E11C8, 0.3 on the console), put back after the pass.
// PON_DOF_TEST: the pass runs during play too, for a test without a cutscene.
extern "C" void __imp__sub_00159B7E(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_00159B7E) {
    const uint32_t dof = pon::g_dof.load();
    if (dof == pon::kDofOff) {
        kernel::Return(ctx, 0, 0);
        return;
    }
    static const bool test = std::getenv("PON_DOF_TEST") != nullptr;
    const uint32_t game = *(uint32_t*)(base + 0x2EEC54);
    const bool force = test && game && !(*(uint32_t*)(base + game) & 0x10);
    if (force) *(uint32_t*)(base + game) |= 0x10;  // the cutscene flag the pass asks for
    float& step = *(float*)(base + 0x2E11C8);
    const float own = step;
    step = own * (dof == pon::kDofLight ? 0.5f : dof == pon::kDofStrong ? 2.0f : 1.0f);
    __imp__sub_00159B7E(ctx, base);
    step = own;
    if (force) *(uint32_t*)(base + game) &= ~0x10u;
}

// The game's own widescreen switch (0x2EF5A4, among its options) held at the port's setting. When it changes, the two
// numbers the game's display code (sub_000A748E) makes from it are made the same way here, so the change shows at
// once: the shape of a pixel, the screen's shape (1.777 wide, 1.2121 not) over the frame's width over height, at
// 0x2EF270 and one over it at 0x2EF274.
static void HoldWide(uint8_t* base) {
    static uint32_t held = ~0u;
    const uint32_t want = app::Widescreen() ? 1 : 0;
    uint32_t& flag = *(uint32_t*)(base + 0x2EF5A4);
    if (flag == want && held == want) return;
    flag = want;
    int32_t w = *(int32_t*)(base + 0x2EF24C), h = *(int32_t*)(base + 0x2EF250);
    if (want && *(int32_t*)(base + 0x2EF258)) w = *(int32_t*)(base + 0x2EF258), h = *(int32_t*)(base + 0x2EF25C);
    if (w <= 0 || h <= 0) return;  // the display is not set up yet: again next frame
    const float pixel = (want ? 1.777f : 1.2121212f) / (float(w) / float(h));
    *(float*)(base + 0x2EF270) = pixel;
    *(float*)(base + 0x2EF274) = 1.0f / pixel;
    if (held != want) LOGI("widescreen: the game's own switch %s (frame %dx%d)", want ? "on" : "off", w, h);
    held = want;
}

// the game's own step (0 while the frame rate is the game's own 30) and the one the frame rate cap gives it
static float g_clock_own = 0, g_clock_step = 0;
static bool g_louie_go = true;  // this frame moves the overlays' timelines

X86_FUNC(sub_00161208) {
    static bool on = false;
    static int none = 0, since_shift = 0;
    // a film's frame and the copy to the front buffer are two draws
    bool film = g_film_asked && g_film_draws <= 6 && g_film_rate >= 10000 && g_film_rate <= 31000;
    static const bool off = [] { const char* e = std::getenv("PON_FILM_PACE"); return e && *e == '0'; }();
    if (off) film = false;
    since_shift++;
    if (film && g_film_got) {
        uint32_t ns = uint32_t(500000000000ull / g_film_rate);  // half a film frame
        if (!on || d3d::g_blank_ns.load() != ns) LOGR("film: the game runs at the film's %.3f frames a second", g_film_rate / 1000.0);
        on = true;
        none = 0;
        d3d::g_blank_ns = ns;
    } else if (film && on && ++none < 12) {
        // the game's frame came just before the film's next one was due: the blanks a quarter of a film frame
        // later, once, and each frame of the game finds its picture ready
        if (since_shift > 8) {
            d3d::g_blank_shift_ns = d3d::g_blank_ns.load() / 2;
            since_shift = 0;
        }
    } else if (on) {
        on = false;
        d3d::g_blank_ns = 0;
        LOGR("film: over, the game runs at its own 30 frames a second");
    }
    static const bool film_log = std::getenv("PON_FILM_LOG") != nullptr;
    if (film_log && (g_film_asked || on))
        LOGI("film: frame asked %u got %u draws %u rate %u skip %u", g_film_asked, g_film_got, g_film_draws, g_film_rate, *(uint8_t*)(base + 0x32C539));
    g_film_draws = g_film_asked = g_film_got = 0;
    FollowOptions(base);
    HoldWide(base);
    // The game's frame rate: here it spins until its count of screen refreshes (0x328328, counted by its vertical
    // blank callback) is two or more past the last frame's (0x32C534), then makes the frame's length in seconds
    // from the difference (0x2E14A4; everything moves by that). With the frame rate cap above 30 the last frame's
    // wait is left out and the frame's length is measured instead. Not during a film,
    // which is timed by those refreshes.
    using clock = std::chrono::steady_clock;
    static clock::time_point last;
    const clock::time_point now = clock::now();
    const float took = std::chrono::duration<float>(now - last).count();
    last = now;
    const bool unlock = pon::g_unlock_fps.load() && !film && !on && !*(uint8_t*)(base + 0x32C539);
    static bool was = false;
    if (unlock != was) LOGR("frame rate: %s", unlock ? "the game's wait for 30 frames a second left out" : "the game's own 30 frames a second");
    was = unlock;
    // (bit 0x2000 of the game's flags at *0x2EEC54 is its own way past the wait; set for this call only)
    uint32_t* flags = nullptr;
    if (unlock) {
        const uint32_t at = *(uint32_t*)(base + 0x2EEC54);
        if (at >= 0x10000 && at < 0x03F00000 && !(*(uint32_t*)(base + at) & 0x2000)) flags = (uint32_t*)(base + at);
    }
    if (flags) *flags |= 0x2000;
    __imp__sub_00161208(ctx, base);
    if (flags) *flags &= ~0x2000u;
    // The game's clock: each frame moves everything by a step in 60ths of a second (0x2EECA4: 2.0, or 2.4 where
    // the television shows 50 a second), and it takes two steps in a frame when the measured frame rate (0x2EECCC)
    // falls under the one it aims for (0x2EECB4 and 0x2EED18: 30, or 25). Left at 2.0 with the wait gone the game
    // ran twice as fast at 60 frames a second, so the step and the aim follow the frame rate: the cap's when there
    // is one, the measured frame's without.
    static float own_step = 0, own_aim = 0, own_aim2 = 0;
    float length = std::clamp(took, 1.0f / 1000.0f, 1.0f / 10.0f);
    float& step = *(float*)(base + 0x2EECA4);
    float& aim = *(float*)(base + 0x2EECB4);
    float& aim2 = *(float*)(base + 0x2EED18);
    if (unlock) {
        if (own_step == 0) own_step = step, own_aim = aim, own_aim2 = aim2;
        const uint32_t cap = app::Get().fps_cap;
        if (cap) {
            step = 60.0f / float(cap);
            aim = aim2 = float(cap);
            // told as the cap's own frame while the real one is near it: the limiter lands a little under the
            // cap (142 for 144), and the game, finding itself more than one frame a second short of its aim,
            // took a step and a half in such frames: it ran fast in bursts (12 Dec)
            if (length < 1.15f / float(cap)) {
                length = 1.0f / float(cap);
                float& measured = *(float*)(base + 0x2EECCC);  // what 0x40D80 holds against the aim
                if (measured < aim) measured = aim;
            }
        } else {
            static float smooth = 1.0f / 60.0f;
            smooth += (std::clamp(took, 1.0f / 1000.0f, 1.0f / 10.0f) - smooth) * 0.25f;
            step = smooth * 60.0f;
            aim = aim2 = 1.0f / smooth;  // and the same told as measured, below: never two steps
            length = smooth;
        }
        *(float*)(base + 0x2E14A4) = length;
    } else if (own_step != 0) {
        step = own_step, aim = own_aim, aim2 = own_aim2;
        own_step = 0;
    }
    g_clock_own = unlock ? own_step : 0.0f;
    g_clock_step = step;
    // one go for the overlays' timelines (0x141ACE, below) each 30th of a second of the game's clock
    static float louie = 0;
    if (!unlock || own_step == 0) g_louie_go = true, louie = 0;
    else if ((louie += step / own_step) >= 1.0f) g_louie_go = true, louie = std::min(louie - 1.0f, 1.0f);
    else g_louie_go = false;
    // The camera behind the player (CFollowCamera2's update, 0x55471) turns by the right stick times a number of
    // degrees a frame, not by the clock: 3.0 across (0x284DD8, -3.0) and 3.5 up and down (0x284E54, -3.5), read only
    // there. At 144 frames a second it turned 4.8 times as fast as at 30 (12 Dec). Both follow the step as the
    // clock does, so a full push turns as far in a second as it did at 30.
    static float own_turn = 0, own_tilt = 0;
    float& turn = *(float*)(base + 0x284DD8);
    float& tilt = *(float*)(base + 0x284E54);
    if (unlock && own_step != 0) {
        if (own_turn == 0) own_turn = turn, own_tilt = tilt;
        const float scale = std::clamp(step / own_step, 0.02f, 1.0f);
        turn = own_turn * scale, tilt = own_tilt * scale;
    } else if (own_turn != 0) {
        turn = own_turn, tilt = own_tilt;
        own_turn = 0;
    }
}

// Timers counted in frames (config/game.toml, the [[hook]] list): around each division of the world's step by the
// frame's step the game's own step stands at 0x2EECA4, so the quotient is the part of a 30th of a second the frame
// took and not one a frame. (The lift in the second level's shaft took its rail down by such a timer while it rose
// by the clock: above 30 frames a second the two no longer met and the rail stayed up, 12 Dec.)
void PonClockOwn(X86Context&, uint8_t* base) {
    if (g_clock_own != 0) *(float*)(base + 0x2EECA4) = g_clock_own;
}
void PonClockStep(X86Context&, uint8_t* base) {
    if (g_clock_own != 0) *(float*)(base + 0x2EECA4) = g_clock_step;
}

// The Options screen, for the "Recomp Settings" row drawn into it (src/common/options_row.cpp). The game's menus are
// Louie files, timelines; a file is put in front by number (0x14565C: LouieManager's link, the file waiting in the
// manager's +0x634) and taken away again through the manager's +0x638. Options is file 28 of
// common\Louie\AvailableOverlays. Each of its five rows is 0xE4 bytes in the block its +0x234 points to, with 2 at
// +0x1C of the one that is lit.
extern "C" void __imp__sub_0014565C(X86Context& ctx, uint8_t* base);
namespace {
constexpr uint32_t kLouieManager = 0x2EFB4C, kOptionsFile = 28;
struct Linked {
    uint32_t file, number;
};
std::vector<Linked> g_numbers;   // the number each file was asked for by
std::vector<uint32_t> g_shown;   // the files on the screen, the last put there on top

bool Mapped(uint32_t at, uint32_t size) {
    if (at < 0x10000 || at >= 0x03F00000 || size > 0x10000) return false;
    for (uint32_t page = at & ~0xFFFu; page < at + size; page += 0x1000)
        if (!mem::IsCommitted(page)) return false;
    return true;
}
}  // namespace

X86_FUNC(sub_0014565C) {
    uint32_t number = *(uint32_t*)(base + ctx.esp + 4);
    __imp__sub_0014565C(ctx, base);
    uint32_t mgr = *(uint32_t*)(base + kLouieManager);
    uint32_t file = mgr ? *(uint32_t*)(base + mgr + 0x634) : 0;
    if (!file) return;
    std::erase_if(g_numbers, [&](const Linked& l) { return l.file == file; });
    g_numbers.push_back({file, number});
    if (g_numbers.size() > 64) g_numbers.erase(g_numbers.begin());
}

// The manager's two steps (0x145B0F runs them): 0x145A2D puts a file on the screen, 0x145AB5 takes one off. Opening
// a screen from another takes the first off and puts the new one on; leaving it does the reverse. (The file waiting
// to be taken off, the manager's +0x638, was read once a frame before: set and done within one frame it was missed,
// and the row stayed on the main menu after Options, Audio, back, back.)
extern "C" void __imp__sub_00145A2D(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00145AB5(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_00145A2D) {
    const uint32_t file = *(uint32_t*)(base + ctx.esp + 4);
    std::erase(g_shown, file);
    if (file) g_shown.push_back(file);
    if (g_shown.size() > 32) g_shown.erase(g_shown.begin());
    for (const Linked& l : g_numbers)
        if (l.file == file) {  // one of the menu screens (asked for by number)
            pon::g_menu_opened++;
            if (std::getenv("PON_MENU_LOG")) LOGI("menu: screen %u opened", l.number);
        }
    __imp__sub_00145A2D(ctx, base);
}
X86_FUNC(sub_00145AB5) {
    std::erase(g_shown, *(uint32_t*)(base + ctx.esp + 4));
    __imp__sub_00145AB5(ctx, base);
}

// Checkpoints kept between runs. A level's script sets a checkpoint with two numbers (SetCheckpoint, 0x48414: the
// game's state object at *0x2CF220 keeps them at +0x4C and +0x50) and asks for the first again when the level
// starts (0x125799), to put the player and the level where the checkpoint was: that is how a death goes back to
// one. The numbers live in memory only, so leaving the game lost them and the level began from its start. Each one
// set is written to checkpoint.txt in the saves folder with its level (the game's +0x120 and +0x124 at *0x2EEC54),
// and given back when that level next starts with none set (0x43913, the level's start, which also reads +0x4C to
// decide on the level's opening scene).
extern "C" void __imp__sub_00048414(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00043913(X86Context& ctx, uint8_t* base);
namespace {
std::filesystem::path CheckpointFile() { return app::SavesDir() / "checkpoint.txt"; }
bool Level(const uint8_t* base, uint32_t& level, uint32_t& part) {
    const uint32_t game = *(const uint32_t*)(base + 0x2EEC54);
    if (game < 0x10000 || game >= 0x03F00000) return false;
    level = *(const uint32_t*)(base + game + 0x120);
    part = *(const uint32_t*)(base + game + 0x124);
    return true;
}
}  // namespace

X86_FUNC(sub_00048414) {
    const uint32_t a = *(uint32_t*)(base + ctx.esp + 4), b = *(uint32_t*)(base + ctx.esp + 8);
    __imp__sub_00048414(ctx, base);
    uint32_t level = 0, part = 0;
    if (!Level(base, level, part)) return;
    if (FILE* f = _wfopen(CheckpointFile().c_str(), L"w")) {
        std::fprintf(f, "%u %u %u %u\n", level, part, a, b);
        std::fclose(f);
        LOGR("checkpoint: level %u.%u, checkpoint %08X %08X kept", level, part, a, b);
    } else {
        LOGR("checkpoint: level %u.%u, checkpoint %08X %08X could not be written", level, part, a, b);
    }
}

X86_FUNC(sub_00043913) {
    uint32_t level = 0, part = 0;
    const uint32_t state = *(uint32_t*)(base + 0x2CF220);
    if (Level(base, level, part) && state >= 0x10000 && state < 0x03F00000) {
        uint32_t& a = *(uint32_t*)(base + state + 0x4C);
        uint32_t& b = *(uint32_t*)(base + state + 0x50);
        uint32_t kl = 0, kp = 0, ka = 0, kb = 0;
        bool kept = false;
        if (FILE* f = _wfopen(CheckpointFile().c_str(), L"r")) {
            kept = std::fscanf(f, "%u %u %u %u", &kl, &kp, &ka, &kb) == 4;
            std::fclose(f);
        }
        if (pon::g_resume_checkpoint && kept && kl == level && kp == part && ka && !a) {
            a = ka, b = kb;
            LOGR("checkpoint: level %u.%u starts at the kept checkpoint %08X %08X", level, part, ka, kb);
        } else {
            LOGR("checkpoint: level %u.%u starts, checkpoint %08X %08X", level, part, a, b);
        }
    }
    __imp__sub_00043913(ctx, base);
}

// The red pill before the start screen. The renderer leaves the 3D world out while bit 8 of the game's flags
// (at *[0x2EEC54], read by 0xA7F44) is set: the game sets it for the logo films, the legal text and the "press
// START" screen, and clears it in between for the Autosave notice that comes up first, so the main menu's pill
// showed behind that notice and went away again for the start screen. The world stays out from the first time the
// game sets the bit until the start screen opens (the first numbered menu screen), or until A or Start is pressed
// at the notice, which goes on to the main menu without one. The game's own flag is left alone: only the renderer's
// question (0xA7F44, "is the world drawn") is answered no for that time.
static bool g_world_held = false;

static void HoldWorldHidden(uint8_t* base) {
    static bool seen = false, done = false;
    static int shown = 0;  // frames the game has had the world on, the notice's time
    static uint32_t presses = 0;
    if (done) return;
    uint32_t flags = *(uint32_t*)(base + 0x2EEC54);
    if (!flags) return;
    const uint32_t pressed = pon::g_accept_presses.load();
    if (*(uint8_t*)(base + flags) & 8) {
        seen = true;
        shown = 0;
    } else if (seen && shown < 1000) {
        shown++;
    }
    if (shown <= 10) presses = pressed;  // not the gap of a frame or two between the logo films
    if (pon::g_menu_opened.load() != 0 || pressed != presses) {
        done = true;
        g_world_held = false;
        return;
    }
    g_world_held = seen;
}

extern "C" void __imp__sub_000A7F44(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_000A7F44) {
    __imp__sub_000A7F44(ctx, base);
    if (g_world_held) ctx.eax = 0;
}

// The main menu, for the "Quit" item drawn into it (src/common/options_row.cpp). The start screen's Louie file is put
// on the screen without a number, with the game's state (0x30B910) at 12; the frame its timeline stands at is at its
// +0xC: 1 is the Autosave notice, 6 Start lit, 0xB Load Game, 0x10 Options, and the frames between are the lit mark
// going from one to the next (2..6 to Start, 7..0xB to Load Game, 0xC..0x10 to Options).
//
// While Quit is the lit item the game's own lit one (Options) is shown unlit: its letters are records of 0x70 bytes
// in the file's memory, with the letter's height at +0x10 and its colour at +0x18, 0xFFFFA0FF lit and 0xFFFFFF7F
// unlit. The lit ones are looked for once when Quit is selected and written as unlit until it no longer is.
// The game sets the letters again each frame before it draws them, so they are written where its frame's drawing
// starts (0x15B7F1) as well as at the frame's end.
namespace {
constexpr uint32_t kLit = 0xFFFFA0FF, kUnlit = 0xFFFFFF7F, kLitHeight = 0x3D91EB86;
std::vector<uint32_t> g_dimmed;  // the colours written
bool g_dim = false;

void DimLit(uint8_t* base) {
    if (!g_dim) return;
    for (uint32_t at : g_dimmed)
        if (mem::IsCommitted(at & ~0xFFFu) && *(uint32_t*)(base + at) == kLit) *(uint32_t*)(base + at) = kUnlit;
    // the letters as the game has already laid them out for this frame: a table in its own data, each with its
    // colour as four floats (red, green, blue, alpha): 1, 1, 0.625, 1 lit and 1, 1, 1, 0.492 unlit
    uint32_t* w = (uint32_t*)(base + 0x350000);
    for (uint32_t i = 0; i + 3 < 0x10000 / 4; i++)
        if (w[i] == 0x3F800000 && w[i + 1] == 0x3F800000 && w[i + 2] == 0x3F200000 && w[i + 3] == 0x3F800000)
            w[i + 2] = 0x3F800000, w[i + 3] = 0x3EFC0000;
}
}  // namespace

extern "C" void __imp__sub_0015B7F1(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_0015B7F1) {
    DimLit(base);
    __imp__sub_0015B7F1(ctx, base);
}

// Is this file the start screen, with nothing over it? "Unnumbered, with the state at 12" is also true of the level's
// own files (the state stays 12 in a level, and the hint box's timeline runs through the same frame numbers: Quit
// became the lit item unseen there, and the next A closed the game, 12 Dec), and of the New Game, overwrite and Load
// Game screens, which the start screen's file stays under without the manager being told (Quit was drawn on them).
// So: the file's class (its vtable; a level's are others: 0x29E140, 0x29E60C and 0x29E7E8 were on top in the first
// one), no screen attached to it (its +0x1EC points back at its own +4 until New Game or Load Game opens, and again
// once they close), and the manager's handler (+0x628) the start screen's (0x2EC300 on all three items; 0x2EB870
// with a screen over it, Options included, and in a level).
static bool StartScreen(const uint8_t* base, uint32_t mgr, uint32_t file) {
    constexpr uint32_t kStartClass = 0x0029E918, kStartHandler = 0x002EC300;
    return *(const uint32_t*)(base + file) == kStartClass && *(const uint32_t*)(base + file + 0x1EC) == file + 4 &&
           *(const uint32_t*)(base + mgr + 0x628) == kStartHandler;
}

static void FollowMainMenu(uint8_t* base, uint32_t mgr) {
    std::vector<uint32_t>& dimmed = g_dimmed;
    int item = -1;
    if (mgr && !g_shown.empty() && *(uint32_t*)(base + 0x30B910) == 12) {
        uint32_t file = g_shown.back();
        bool numbered = false;
        for (const Linked& l : g_numbers)
            if (l.file == file) numbered = true;
        if (!numbered && Mapped(file, 0x1F0) && StartScreen(base, mgr, file)) {
            uint32_t frame = *(uint32_t*)(base + file + 0xC);
            if (frame >= 2 && frame <= 0x10) item = frame <= 6 ? 0 : frame <= 0xB ? 1 : 2;
        }
    }
    if (pon::g_main_item.exchange(item) != item && std::getenv("PON_MENU_LOG")) LOGI("main menu: item %d", item);
    const bool dim = item == 2 && pon::g_quit_lit.load();
    if (dim && dimmed.empty()) {
        for (uint32_t page = 0x400000; page < 0x03F00000; page += 0x1000) {
            if (!mem::IsCommitted(page)) continue;
            const uint32_t* w = (const uint32_t*)(base + page);
            for (uint32_t i = 2; i < 1024; i++)
                if (w[i] == kLit && w[i - 2] == kLitHeight) dimmed.push_back(page + i * 4);
        }
        if (std::getenv("PON_MENU_LOG")) LOGI("main menu: %zu lit letters shown unlit", dimmed.size());
    }
    g_dim = dim;
    if (dim) {
        DimLit(base);
    } else if (!dimmed.empty()) {
        for (uint32_t at : dimmed)
            if (mem::IsCommitted(at & ~0xFFFu) && *(uint32_t*)(base + at) == kUnlit && *(uint32_t*)(base + at - 8) == kLitHeight)
                *(uint32_t*)(base + at) = kLit;
        dimmed.clear();
    }
}

static void FollowOptions(uint8_t* base) {
    HoldWorldHidden(base);
    int row = pon::kOptionsHidden;
    uint32_t mgr = *(uint32_t*)(base + kLouieManager);
    if (!mgr) {
        g_shown.clear();
        g_numbers.clear();
    } else {
        uint32_t number = ~0u;
        if (!g_shown.empty())
            for (const Linked& l : g_numbers)
                if (l.file == g_shown.back()) number = l.number;
        if (number == kOptionsFile) {
            row = pon::kOptionsUnknown;
            uint32_t file = g_shown.back();
            uint32_t rows = Mapped(file, 0x238) ? *(uint32_t*)(base + file + 0x234) : 0;
            if (rows && Mapped(rows, 5 * 0xE4)) {
                int lit = -1, count = 0;
                for (int i = 0; i < 5; i++)
                    if (*(uint32_t*)(base + rows + 0x1C + uint32_t(i) * 0xE4) == 2) lit = i, count++;
                // (the lit row's mark blinks: for a frame in each second no row reads as lit. The last one told stands)
                static int last = pon::kOptionsUnknown;
                if (pon::g_options_row.load() == pon::kOptionsHidden) last = pon::kOptionsUnknown;
                if (count == 1) last = lit;
                row = last;
            }
        }
    }
    FollowMainMenu(base, mgr);
    if (pon::g_options_row.exchange(row) != row && std::getenv("PON_MENU_LOG")) LOGI("options: row %d", row);
}

// The level scripts' timers (CScriptObjects, 15 of them: SetTimer 0x1ADE8, HasTimerElapsed 0x1AE11) count down by
// one each time the game updates (0x1B3A7, from 0x26F80), so by 30ths of a second at the game's own rate. Above 30
// frames a second they ran out early: on the lift of the scaffolding level the scripts' order came out wrong and
// its rail stayed up (12 Dec). The countdown runs only when a whole 30th has gone by.
extern "C" void __imp__sub_0001B3A7(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_0001B3A7) {
    static float part = 0;
    if (g_clock_own == 0) {
        part = 0;
    } else if ((part += g_clock_step / g_clock_own) < 1.0f) {
        ctx.esp += 4;  // as its ret
        return;
    } else {
        part = std::min(part - 1.0f, 1.0f);
    }
    __imp__sub_0001B3A7(ctx, base);
}

// The window washers' lift of the scaffolding level (its state at 0x2CD714, updated by 0x1898F: the lift and its two
// rails are objects played as animations, frame at +0 and rate at +8 of *(*(object + 0x64) + 0x4C)). When the lift has
// arrived the update starts the rails' animation whenever their frame, as a whole number, is 0, and it comes back
// here every frame while the lift stands. At 30 frames a second the rails are at frame 1 a frame later; above that
// they are at a part of a frame, which is 0 again as a whole number: the rails were started again every frame and
// never moved, the lift stayed "moving" for the scripts, and the last step up could not be climbed (12 Dec). A rail
// that has started forward is put at frame 1.
extern "C" void __imp__sub_0001898F(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_0001898F) {
    const uint32_t self = ctx.ecx;
    const uint32_t group = self ? *(uint32_t*)(base + self + 4) : 0, level = self ? *(uint32_t*)(base + self + 0xC) : 0;
    const uint32_t parts = group ? *(uint32_t*)(base + group + 0x7C) : 0, objects = level ? *(uint32_t*)(base + level + 0x68) : 0;
    if (parts && objects)
        for (uint32_t at : {2u, 4u}) {
            const uint32_t object = objects + *(uint16_t*)(base + parts + at) * 0x90u;
            const uint32_t anim = *(uint32_t*)(base + object + 0x64);
            const uint32_t state = anim ? *(uint32_t*)(base + anim + 0x4C) : 0;
            if (!state) continue;
            float& frame = *(float*)(base + state);
            if (*(float*)(base + state + 8) > 0 && frame > 0 && frame < 1.0f) frame = 1.0f;
        }
    __imp__sub_0001898F(ctx, base);
}

// Script trace, for finding what a level's scripts ("rims") do differently at another frame rate: with a file
// named rim_trace.on in the saves folder, every step a script track takes (0x12C41B), every command it runs with its
// answer when that changes (0x12BA19), and every line the game's own debug print formats (0x117227, into 0x30D570)
// go to rim_trace_<frame rate cap>_<time>.txt beside it. Each line starts with the game's frame count and its time
// in 30ths of a second (+4 and +8 of *0x2EEC54). This is how the lift's rail was found (12 Dec).
extern "C" void __imp__sub_0012C41B(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0012BA19(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00117227(X86Context& ctx, uint8_t* base);
namespace {
int g_rim_lines = 0;  // written so far: the trace stops at three million
FILE* RimTrace(const uint8_t* base) {
    static FILE* f = nullptr;
    static int state = 0;  // 0 not looked yet, 1 on, 2 off
    if (state == 0) {
        std::error_code ec;
        state = std::filesystem::exists(app::SavesDir() / "rim_trace.on", ec) ? 1 : 2;
    }
    uint32_t level = 0, part = 0;
    if (state != 1 || !Level(base, level, part) || g_rim_lines > 3000000) return nullptr;
    if (!f) {
        const std::string name = "rim_trace_" + std::to_string(app::Get().fps_cap) + "_" +
                                 std::to_string((long long)time(nullptr) % 100000) + ".txt";
        f = _wfopen((app::SavesDir() / name).c_str(), L"w");
        if (!f) state = 2;
    }
    return f;
}
void RimStamp(FILE* f, const uint8_t* base) {
    g_rim_lines++;
    const uint32_t game = *(const uint32_t*)(base + 0x2EEC54);
    std::fprintf(f, "%7u %9.1f ", *(const uint32_t*)(base + game + 4), *(const float*)(base + game + 8));
}
bool There(uint32_t a) { return a >= 0x10000 && (a & 0x7FFFFFFF) < 0x03F00000; }  // also the 0x80000000 view
const char* RimName(const uint8_t* base, uint32_t track) {
    const uint32_t name = There(track) ? *(const uint32_t*)(base + track + 0x24) : 0;
    return There(name) ? (const char*)(base + name) : "?";
}
}  // namespace

X86_FUNC(sub_0012C41B) {
    if (FILE* f = RimTrace(base)) {
        const uint32_t track = *(uint32_t*)(base + ctx.esp + 4);
        static std::unordered_map<uint32_t, uint32_t> last;  // the key each track was at
        const uint32_t at = There(track) ? uint32_t(*(uint16_t*)(base + track + 0x10)) << 16 | *(uint16_t*)(base + track + 4) : 0;
        if (There(track) && (!last.count(track) || last[track] != at)) {
            last[track] = at;
            RimStamp(f, base);
            std::fprintf(f, "key  %-44.60s frame %5d key %3d flags %04X\n", RimName(base, track), *(int16_t*)(base + track + 0xC),
                         *(int16_t*)(base + track + 0x10), *(uint16_t*)(base + track + 4));
        }
    }
    __imp__sub_0012C41B(ctx, base);
}

X86_FUNC(sub_0012BA19) {
    const uint32_t self = ctx.ecx, cmd = *(uint32_t*)(base + ctx.esp + 8), out = *(uint32_t*)(base + ctx.esp + 12);
    const uint32_t track = *(uint32_t*)(base + 0x30F77C);
    __imp__sub_0012BA19(ctx, base);
    const uint32_t ok = ctx.eax & 0xFF;
    FILE* f = RimTrace(base);
    if (!f || !There(track) || !There(cmd)) return;
    const int kind = *(int16_t*)(base + cmd), number = *(uint16_t*)(base + cmd + 2);
    const uint32_t a = There(out) ? *(uint32_t*)(base + out) : 0, b = There(out) ? *(uint32_t*)(base + out + 4) : 0;
    struct Seen { uint32_t a, b, ok; };
    static std::unordered_map<uint32_t, Seen> last;
    auto it = last.find(cmd);
    if (it != last.end() && it->second.a == a && it->second.b == b && it->second.ok == ok) return;
    last[cmd] = {a, b, ok};
    const uint32_t group = kind >= 0 && kind < 32 && There(self) ? *(uint32_t*)(base + self + 0x28 + 4 * kind) : 0;
    const uint32_t args = *(uint32_t*)(base + cmd + 8);
    RimStamp(f, base);
    std::fprintf(f, "cmd  %-44.60s frame %5d class %2d %-10.10s op %3d flags %04X -> ok %u answer %08X %08X", RimName(base, track),
                 *(int16_t*)(base + track + 0xC), kind, There(group) ? (const char*)(base + group + 12) : "?", number,
                 *(uint16_t*)(base + cmd + 4), ok, a, b);
    if (There(args))
        std::fprintf(f, " args %08X %08X %08X", *(uint32_t*)(base + args + 4), *(uint32_t*)(base + args + 0xC),
                     *(uint32_t*)(base + args + 0x14));
    std::fputc('\n', f);
}

X86_FUNC(sub_00117227) {
    __imp__sub_00117227(ctx, base);
    if (FILE* f = RimTrace(base)) {
        RimStamp(f, base);
        std::fprintf(f, "say  %.300s\n", (const char*)(base + 0x30D570));
        std::fflush(f);
    }
}

// The overlays (Louie files: the menus, the prompts, the button of a quick time event) are timelines that move 33
// thousandths of a second every frame, whatever the frame took (0x141ACE: +0 the time, +0x18 held, +0x1C a jump
// asked for). At 144 frames a second they ran 4.8 times as fast: the "Y" to break a policeman's hold in the office
// level was gone almost as soon as it came, and came back with each new try (12 Dec). A timeline that is running
// moves once each 30th of a second of the game's clock; one that is held, starting or jumping goes as it did.
extern "C" void __imp__sub_00141ACE(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_00141ACE) {
    const uint32_t self = ctx.ecx;
    if (!g_louie_go && *(uint32_t*)(base + self + 0x18) == 0 && *(int32_t*)(base + self) >= 0 &&
        *(int32_t*)(base + self + 0x1C) <= 0) {
        ctx.esp += 4;
        return;
    }
    __imp__sub_00141ACE(ctx, base);
}

// Button sequences (the "press Y" escapes and other timed presses). The matcher is given
// (&done, &asked, &allowed, the actor's moves, the pad state) once a frame and counts each move's
// time limit - so many frames to the next press, so many frames held - by adding 1 to a timer per
// call. Above 30 the limit ran out that much sooner: at 144 the 20 frames between two presses of
// an escape were 0.14 s, not 0.67 s, so the move was taken away before the presses could arrive.
// The timers are kept in the game's own 30ths: each call's +1 becomes the frame's share of one.
extern "C" void __imp__sub_00082154(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_00082154) {
    const uint32_t moves = *(uint32_t*)(base + ctx.esp + 16), pad = *(uint32_t*)(base + ctx.esp + 20);
    const float share = *(float*)(base + 0x2EECA4) * 0.5f;  // the step is in 60ths: 2 at 30
    float before[32];
    uint32_t n = 0;
    if (share > 0.0f && share < 1.0f && There(moves) && There(pad)) {
        n = std::min<uint32_t>(*(uint32_t*)(base + moves + 0x60), 32);
        std::memcpy(before, base + pad + 0xB4, n * sizeof(float));
    }
    __imp__sub_00082154(ctx, base);
    for (uint32_t i = 0; i < n; i++) {
        float& timer = *(float*)(base + pad + 0xB4 + i * 4);
        if (timer == before[i] + 1.0f) timer = before[i] + share;
        else if (timer == 1.0f) timer = share;  // set back to 0 at a step, then counted
    }
}

// The game's language (0x156CF7). The game asks the console for its language and its region, and takes the console's
// language only on a European console (region 4): German 4, French 1, Spanish 3, Italian 5 in its own numbering, and
// English (0) for anything else and on every American or Japanese console, although this disc carries the menus' and
// subtitles' text in all five. Here the language comes from [system] language whatever the region. The text's
// language (0x2EF59C) alone: the speech's (0x2EF5A0: the dialog sounds and lip movements under common\dialog\<language>)
// stays English, the only speech on this disc.
extern "C" void __imp__sub_00156CF7(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_00156CF7) {
    __imp__sub_00156CF7(ctx, base);
    const std::string& want = app::Get().language;
    uint32_t text = want == "french" ? 1 : want == "spanish" ? 3 : 0;
    *(uint32_t*)(base + 0x2EF59C) = text;
    *(uint32_t*)(base + 0x2EF5A0) = 0;
    LOGR("language: %s%s", want.c_str(), text || want == "english" ? "" : " is not in this game, shown in English");
}

// The HUD opacity setting. Everything drawn over the game's picture, menus included, is an overlay file, with its
// number in common\Louie\AvailableOverlays at its +0x208 (written where it is made, 0x14501B). 0x144A6C draws one
// object of a file (object, file, depth) by queueing a quad (0x16F5D1), whose alpha is its eighth argument. The quads
// of the HUD's files get their alpha scaled there. Prompts, hints and subtitles are other files and stay as they are:
// a faded "press Y" could not be answered.
namespace {
bool g_hud_quad = false;  // the object being drawn belongs to the HUD

bool HudFile(uint32_t number) {
    switch (number) {
        case 2:  // focusbar
        case 3:  // healthbar
        case 5:  // reticle
        case 7:  // weaponselector
        case 84:  // NPC_healthbar
        case 85:  // score_counter
        case 90:  // aa_countdown_timer
        case 91:  // countdown_timer
        case 93:  // RPG_skillcount
        case 134:  // jw_healthbar
        case 135:  // jw_focusbar
        case 136:  // jw_weaponselector
        case 143:  // focusbar2
            return true;
        default: return false;
    }
}
}  // namespace

extern "C" void __imp__sub_00144A6C(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_00144A6C) {
    const uint32_t file = *(uint32_t*)(base + ctx.esp + 8), number = *(uint32_t*)(base + file + 0x208);
    static const bool log = std::getenv("PON_MENU_LOG") != nullptr;
    if (log) {
        static std::vector<uint32_t> told;
        if (std::find(told.begin(), told.end(), number) == told.end()) {
            told.push_back(number);
            LOGI("overlay: file %d drawn%s", int(number), HudFile(number) ? " (HUD)" : "");
        }
    }
    g_hud_quad = HudFile(number);
    __imp__sub_00144A6C(ctx, base);
    g_hud_quad = false;
}

extern "C" void __imp__sub_0016F5D1(X86Context& ctx, uint8_t* base);
X86_FUNC(sub_0016F5D1) {
    if (g_hud_quad) *(float*)(base + ctx.esp + 0x20) *= float(pon::g_hud_opacity.load()) / 100.0f;
    __imp__sub_0016F5D1(ctx, base);
}

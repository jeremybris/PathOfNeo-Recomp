// The "Recomp Settings" row in the game's Options screen (options_row.cpp).
#pragma once
#include <atomic>

#include "core/input.h"

namespace pon {
constexpr int kOptionsHidden = -2;   // the Options screen is not the one in front
constexpr int kOptionsUnknown = -1;  // it is, but which row is lit could not be told
// the game's lit row (0 Audio .. 4 Controller Configuration), or one of the two above; written by the game's thread
// each frame (src/game/hooks.cpp)
extern std::atomic<int> g_options_row;
// the game's own wait for two screen refreshes a frame (30 frames a second) is left out: the frame rate cap setting
// asks for more than 30 (game_info.cpp sets it, src/game/hooks.cpp does it)
extern std::atomic<bool> g_unlock_fps;
// counts the game's menu screens coming onto the screen (src/game/hooks.cpp), for OptionsPad: a press held while
// one opens is not the new screen's
extern std::atomic<uint32_t> g_menu_opened;
// counts presses of A or Start as the game gets them (OptionsPad), for the start-up notice (src/game/hooks.cpp)
extern std::atomic<uint32_t> g_accept_presses;
// The main menu's lit item as the game has it (0 Start, 1 Load Game, 2 Options), or -1 when the main menu is not the
// screen in front; written by the game's thread each frame (src/game/hooks.cpp). For the Quit item drawn into it
extern std::atomic<int> g_main_item;
// Quit is the main menu's lit item: the game's own lit one (Options) is shown unlit meanwhile (src/game/hooks.cpp)
extern std::atomic<bool> g_quit_lit;
// "Resume at the last checkpoint" (game_info.cpp): a level starts where its last checkpoint was (src/game/hooks.cpp)
extern bool g_resume_checkpoint;
// the Bloom setting (bloom.cpp): how sharp the game's glow is drawn, or not at all
constexpr uint32_t kBloomOff = 0, kBloomOriginal = 1, kBloomHigh = 2, kBloomVeryHigh = 3;
extern std::atomic<uint32_t> g_bloom;
void InstallBloom();  // before the renderer is made
// the Depth of field setting: how far the game's cutscene blur spreads, or not at all (src/game/hooks.cpp)
constexpr uint32_t kDofOff = 0, kDofLight = 1, kDofOriginal = 2, kDofStrong = 3;
extern std::atomic<uint32_t> g_dof;
// the HUD opacity setting, in percent (src/game/hooks.cpp)
extern std::atomic<uint32_t> g_hud_opacity;

void OptionsPad(int port, input::Pad& pad);  // GameInfo::pad_read
void OptionsUi(double fps);                  // GameInfo::ui
}  // namespace pon

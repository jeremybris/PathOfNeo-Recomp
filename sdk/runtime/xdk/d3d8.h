#pragma once
#include <atomic>
#include <mutex>

#include "gpu/state.h"

namespace d3d {

gpu::State& State();
std::recursive_mutex& Lock();
// Blocks until the next vertical blank has run (its count, event and the title's callback), or max_ms. For titles
// that wait for a blank by calling Sleep(0) in a loop: the thread sleeps instead of spinning a core.
void WaitVBlank(int max_ms);
// a game that waits for no blank itself (The Fellowship's 30): each Swap waits until this many vertical blanks have
// passed since the last, so its frames stay in step with the blanks (a frame cap on its own clock beside the 60 Hz
// blanks made frames of 1 and 3 blanks: uneven motion); 0 = not used (app::Pace's cap only)
extern uint32_t g_swap_blanks;
// A game's film mode (Path of Neo): while g_blank_ns is set the vertical blanks come that many nanoseconds apart, not
// 60 a second, so a game that counts blanks to pace its frames runs at a film's rate; g_blank_shift_ns puts the next
// blank that much later, once (the phase of the blanks against the film's clock)
extern std::atomic<uint32_t> g_blank_ns, g_blank_shift_ns;
// every draw the game makes, with the guest's own state, on the game's thread before the renderer sees it (the same on
// every PC and with either API, unlike the renderer's gpu::g_draw_observer): for game hooks that must decide the same
// on both PCs in lockstep (ROTK's movie frames, rotk_framerate.cpp)
extern void (*g_guest_draw)(const gpu::State& s);
// A title that copies its back buffer to the display buffer itself (The Matrix: Path of Neo: a 720x480 back buffer,
// a 640x480 front buffer, both its own surfaces). It calls Swap(D3DSWAP_BYPASSCOPY), draws the back buffer as a
// texture, then calls Swap(D3DSWAP_FINISH). With this set, the first call only turns the draws that follow to the front
// buffer and the second shows that buffer; the surfaces never rotate. Set from GameInfo::init.
extern bool g_title_copies_to_front;
// the transforms a title stored in the device itself (inlined SetTransform), into the renderer: what the
// library's state flush would load (a title's own override of that flush calls it)
void TakeDeviceTransforms();

}  // namespace d3d

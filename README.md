OUTDATED: Use https://github.com/TheRealAfsan/Path-of-Neo-Remastered-Recomp

# The Matrix: Path of Neo - XBE Recomp

An unofficial native PC port of the original Xbox version of The Matrix: Path of Neo (USA), with extended graphics options and other enhancements.

This port was created using the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

> [!NOTE]
> This project does not include any game assets. You must provide the files from your own legally acquired copy of the game to install or build.

## Status (work in progress, early)

`default.xbe` (USA, XDK 5849, SHA-256 `b7e55e47...cbaf86`) recompiles to 16,901 functions and builds. The game boots,
plays its intro movies (CRI Sofdec, decoded by the game's own recompiled code), shows the start screen and main menu,
takes controller input, starts a new game and plays the opening in-engine scene at 30 fps (D3D12 host renderer).

Tested only by a scripted run of about 100 seconds (`tools/pad/to_menu.txt`): nothing past the opening scene, no
gameplay, no saving, and sound has not been listened to.

What this game needed beyond the SDK:
- `config/game.toml`: four entry points the analysis missed (`[functions]`), six XDK functions the SDK's 5849
  signatures do not list, located with XbSymbolDatabase (`[symbols]`, marked `# xbsymdb`), and `XPP_GamepadType`.
- `sdk/runtime/xdk/d3d8.cpp`: `D3DDevice_LoadVertexShaderProgram` and `D3DDevice_SelectVertexShaderDirect` (the game
  uses "direct" vertex shaders only), `SetRenderState_ZBias`, and `d3d::g_title_copies_to_front`: the game renders at
  720x480 and copies that to its 640x480 display buffer itself, between `Swap(BYPASSCOPY)` and `Swap(FINISH)`.
- `sdk/runtime/gpu/d3d12.cpp`: `gpu::g_background_shaders` (on for this game): draw shaders and pipelines in no cache
  are made on background threads and the draws that need them are left out until ready, in place of stalling the
  frame. `XBE_SYNC_SHADERS=1` in the environment turns it off. Only draws into the title's frame buffers are left
  out; a draw into any other target (the highlight cube map, light and blur passes) waits for its shader.
- `sdk/runtime/gpu/d3d12.cpp`: `BindCubeTargets`: a cube map whose six faces the game draws into (the highlight map
  at 83F24000, redrawn every frame) is read from those targets. Before, it was read from guest memory the GPU never
  wrote, which gave characters yellow shoes, glasses and rims and the menu pill the wrong colour.
- W-buffer (`PixelKey::wdepth`, `sdk/runtime/gpu/shaders.cpp`): the game sets D3DZB_USEW and its vertex programs
  write w as the depth. The console interpolates that with perspective; a depth buffer interpolates z straight across
  the screen, which put the middle of a large quad farther away than the finely cut floor under it, so the green
  floor markers came out in two pieces. Under a W-buffer the pixel shader now writes the depth itself (`SV_Depth`,
  from `VOut::fogamt.y`). Confirmed by the user at the marker that split.
- Depth of field (`gpu::kDepthBits`, `sdk/runtime/gpu/shaders.h`): the game's cutscene blur (its ApplyDepthOfField,
  0x159B7E) lays a LIN_A8R8G8B8 texture over the depth buffer's memory and looks each pixel's blur up by the depth's
  bytes. The port read that texture from guest memory the GPU never wrote, so every pixel of a cutscene with the
  effect on was fully blurred. Such a texture now reads the depth buffer itself, as the bytes of the console's D24S8
  word. Confirmed by the user in a cutscene that was blurred; Vulkan carries the same change, not run.
- `gpu::g_decal_bias` (off; `PON_DECAL_BIAS=<n>` turns it on): pulls blended draws that test depth without writing
  it n depth units toward the camera. It was a first try at the split markers and did not fix them.
- Film mode (`src/game/hooks.cpp`, `sub_00161208` and `sub_001D0A30`): the renderer's end of frame spins until two
  vertical blanks have passed, so the game runs at 30 frames a second and a 24 frames a second Sofdec film showed
  four pictures in five frames (three for 33 ms, one for 67 ms). While a film fills the screen the vertical blanks
  come at twice the film's rate (`d3d::g_blank_ns`), so every frame of the game shows one picture and all last the
  same 41.7 ms. A film behind a menu or in the world (more than a few draws a frame) is left alone.
  `PON_FILM_PACE=0` turns it off. `D3DDevice_BlockUntilVerticalBlank` now waits for a steady 59.94 Hz blank
  instead of sleeping 16 ms: CRI counts those for the film's clock, which ran 0.7% slow and dropped pictures.
  Measured with the four intro films: runs of about 250 pictures without a miss; the first half second of a film
  still settles. On a 60 Hz screen 24 pictures a second cannot be perfectly even; on a variable refresh one they are.
- Recomp Settings (`src/common/options_row.cpp`, `src/game/hooks.cpp`): a sixth row under the game's Options list.
  The hooks follow which Louie file is in front (`sub_0014565C`, file 28 is Options) and which of its rows is lit;
  the row is drawn over the game's picture and takes up/down past the list's ends and A (`GameInfo::pad_read`), then
  opens the runtime's settings screen (`app::OpenOverlay`, the one F10 opens). Its Picture page starts with
  Widescreen correction, Display mode, Resolution and Frame rate cap (`GameInfo::live_settings`, `live_settings_first`), which take
  effect at once (`app::ApplyDisplay`). Resolution lists the main screen's sizes; the settings file keeps width and
  height.
- Quit (`QuitPad`, `QuitUi` in `src/common/options_row.cpp`, `FollowMainMenu` in `src/game/hooks.cpp`): a fourth item
  in the main menu, bottom right, drawn over the game's picture in the items' style. Down or right from Options
  selects it, up or left goes back, and A or Start closes the game as the window's close button does (exit code 0).
  The hook reads the lit item from the start screen file's timeline frame (+0xC: 6 Start, 0xB Load Game, 0x10
  Options) and shows Options unlit while Quit is the lit item. Seen in a scripted run (`tools/pad/menu_quit.txt`).
  The start screen is told from other screens by its file's class, nothing attached to it and the manager's handler
  (`StartScreen`): v0.1.1 and v0.1.2 went by the timeline's frame alone, which a level's files also run through, so
  Quit could become the lit item unseen in a level and the next A closed the game; it was also drawn over New Game.
  Checked by hand on the menu, its sub-screens and in the first level.
- Widescreen (`HoldWide` in `src/game/hooks.cpp`): the game has its own widescreen switch among its options
  (0x2EF5A4; `sub_000A748E` works out the pixel shape from it, 1.777 against 1.2121). The hooks hold it at the
  port's setting every frame, so the game draws the world for the wide frame and chooses what is in view for it.
  Seen right in the first level's cutscenes. The menus and HUD are drawn as for 4:3 and shown across the wide
  frame, as on a widescreen television; the Recomp Settings row is widened to match. Tried before: narrowing the
  3D in the renderer (`gpu::g_program_widen`, with `g_program_widen_depth` and `g_program_widen_2d` for menus;
  still in the SDK, unused here). The proportions were right, but the game went on choosing what to draw for a 4:3
  view and things at the sides came and went as the camera turned.
- Frame rate cap (`display.fps_cap`, `game_info.cpp`; `sub_00161208` in `src/game/hooks.cpp`): 30 (original), 60
  to 240, Unlimited. The game spins at the end of each frame until two screen refreshes have gone by (its count at
  0x328328 against 0x32C534): 30 frames a second. Above 30 the hook sets bit 0x2000 of the flags at `*0x2EEC54` for
  that call, the game's own way past the wait, and the runtime's cap paces instead (`app::Settings::fps_cap`). The
  game's clock is a step in 60ths of a second each frame (0x2EECA4, 2.0) with a frame rate it aims for (0x2EECB4,
  30): left alone the game ran twice as fast at 60, so both follow the cap (the measured frame without one), and
  the frame's length in seconds (0x2E14A4) is measured. Films keep their own timing. Seen at 60 in the front end
  and the first level (`tools/pad/wide60.toml`); the game was never made to run above 30, so watch for things that
  count frames instead of time. One that did: the camera behind the player (CFollowCamera2's update, 0x55471) turns
  by the right stick times degrees a frame (0x284DD8 across, 0x284E54 up and down), 4.8 times as fast at 144; both
  now follow the step. Checked by hand at 144. The other cameras (target lock, flight, turret) were not looked at.
  More that did (12 Dec), each found on the window washers' lift of the scaffolding level, whose rail stayed up above
  30 so the last step could not be climbed: (1) the lift's own code (0x1898F, state at 0x2CD714) starts the rails'
  animation whenever their frame is 0 as a whole number, and comes back every frame while the lift stands; above 30
  the rails had moved a part of a frame, 0 again, and were started over each frame. `sub_0001898F` puts a rail that
  has started at frame 1. This was the cause, checked by hand at 60. (2) The level scripts' 15 timers
  (`sub_0001B3A7`) count down once a frame; they now count once a 30th of a second. (3) Many timers add "the world's
  step over the frame's step" each frame, one a frame at 30 (0x2EECA4 as the divisor): the `[[hook]]` list in
  `config/game.toml` (`PonClockOwn`, `PonClockStep`) puts the game's own step there for 36 of those divisions. (2)
  and (3) were not the lift's cause and are checked only for running without errors.
  (4) The overlays (Louie files: menus, prompts, a quick time event's button) are timelines that move 33
  thousandths of a second a frame (0x141ACE), 4.8 times as fast at 144: the "Y" to break a policeman's hold in the
  office level was gone almost as it came. `sub_00141ACE` lets a running timeline move once each 30th of a second
  of the game's clock. Played by hand at 144: the prompt plays as at 30.
  (5) With a cap the limiter lands a little under it (142 for 144) and the game, more than one frame a second short
  of its aim, took a step and a half in such frames (0x40D80), about 45% of them in the menus: the frame is told as
  the cap's own while the real one is within 15% of it. Measured: under 1% after.
  (6) Button sequences are matched once a frame (0x82154) and their limits - frames to the next press, frames
  held - counted by adding 1 a call. That escape is five presses of "Y", each within 20 frames of the last: 0.67 s
  at 30, 0.14 s at 144, so the move was taken away before the presses could land. `sub_00082154` turns each call's
  +1 into the frame's share of a 30th. Played by hand at 144: the escape succeeds.
- Script trace (`RimTrace` in `src/game/hooks.cpp`): with a file named `rim_trace.on` in the saves folder, each step
  of a level's script tracks, each command with its answer, and the game's own debug lines go to
  `rim_trace_<cap>_<time>.txt` beside it. Off without the file. Two runs of one scene at 30 and at a higher cap,
  side by side, is how the lift and the overlays were found.
- Checkpoints kept (`system.resume_checkpoint`, `sub_00048414` and `sub_00043913` in `src/game/hooks.cpp`): a level's
  script sets a checkpoint with two numbers the game keeps in memory only, so leaving the game began the level
  again from its start. Each one set is written to `checkpoint.txt` in the saves folder with its level, and given
  back when that level next starts (Load Game, Continue Game). Checked by hand in the second level. Not checked:
  the setting turned off, and a record left over from a level since finished.
- Depth of field (`graphics.depth_of_field`, `sub_00159B7E` in `src/game/hooks.cpp`): Off returns from the game's
  pass at once; Light and Strong halve and double the step between the blur's taps (0x2E11C8) for the pass.
  `PON_DOF_TEST` runs the pass during play, for a test without a cutscene.
- HUD opacity (`graphics.hud_opacity`, `sub_00144A6C` and `sub_0016F5D1` in `src/game/hooks.cpp`): every overlay file
  carries its number in `common\Louie\AvailableOverlays` at +0x208; the quads of the HUD's files are queued with their
  alpha scaled. `PON_MENU_LOG=1` tells which files are drawn.
- Bloom (`graphics.bloom`, `src/common/bloom.cpp`, `sub_00159F33` in `src/game/hooks.cpp`): the game's glow pass
  (ApplyGlow by its own strings) draws into two 512x256 buffers. Off returns from the pass at once; Original, High
  and Very High give those buffers the console's size, the picture's scale (as before the setting; the default) or
  twice that, through the renderer's extension (`gpu::Extension::MakeTarget`; a change remakes the targets).
  Seen on the main menu with each; the difference between the three sizes is slight there.
- HDR (`graphics.hdr`, `graphics.hdr_paper_white`, `graphics.hdr_peak`; `sdk/runtime/gpu/d3d12.cpp`): the runtime's
  HDR picture (an FP16 scRGB swap chain on a screen with Windows HDR on, the frame's last pass raising the brightest
  parts) is in Recomp Settings with two sliders: paper white (80 to 500 nits, 200 by default: normal scenes, menus
  and the HUD) and peak brightness (400 to 4000 nits, 1000 by default: the brightest highlights). With Direct3D 12
  all three take effect at once: `ResizeSwap` changes the back buffers' format and makes Dear ImGui's pipeline
  again. With Vulkan or frame generation, HDR itself waits for the next start. The port's own drawing (Recomp
  Settings, the Quit item) is not adjusted by the sliders. Run on an HDR screen (Windows HDR on), started with HDR on and
  switched on and off while running; the HDR picture itself was only judged from window captures, which do not
  show HDR brightness.
- The Options row's tracking: which Louie file is on the screen is followed at the manager's two steps
  (`sub_00145A2D` puts one on, `sub_00145AB5` takes one off). Reading the manager's waiting file once a frame
  missed removals, and the row stayed on the main menu after Options, Audio, back, back
  (`tools/pad/options_back.txt` with `PON_MENU_LOG=1` walks that path). The row is drawn in Arial Black with the
  game's box colours. `PON_TRACE_TARGETS=<seconds>` logs what a few frames draw into which surface.
- The settings screen's look (`app::look::g_theme`, `sdk/runtime/app/menu_look.h`; set in `game_info.cpp`): green
  on black instead of the runtime's gold. Every colour of the look goes through one tint, corners are square, the
  ornaments plain lines, the lettering Arial Black and Arial Bold from Windows, the lit things yellow, and the
  title reads RECOMP SETTINGS. `XBE_MENU_OPEN=1` starts a run with the screen open.
- A press carried into the next menu (`HoldOver` in `options_row.cpp`): with the frame rate cap above 30, choosing
  Options sometimes went straight on into Audio. A, B and Start held while a menu screen opens (counted in the
  `sub_00145A2D` hook) are kept from the game until let go, or half a second. Not active at the original 30. The
  cause in the game is assumed (a held button taken again after a number of frames), not found.
- The film after a save loads flickered: every other frame black. The film's frames all arrived
  (`PON_FILM_LOG=1` logs each frame's asked / got / draws); one of its two 512x256 picture buffers lay at the
  address of a 64x64 render target the menus had used, and Direct3D 12 looked colour targets up by address alone
  when a texture is sampled, so that buffer was read as the old target. `sdk/runtime/gpu/d3d12.cpp` now drops a
  target when a picture of another size is sampled at its address, the GPU has not drawn into it for 60 frames and
  its memory was locked since (Vulkan already compared the sizes). Checked with a copy of a real save:
  `tools/try.ps1 -Saves <folder> -PadScript tools/pad/load.txt -Shots <frames>`, consecutive frames of the film.
- Tests: `tools/try.ps1 -Settings <file>` starts a run with that settings file (`tools/pad/wide.toml`: widescreen
  on); `tools/screencap.ps1 -Out <folder> -At <seconds,...>` saves the game window as the player sees it, the
  port's own drawing included; `tools/pad/options.txt` walks to Options, onto the new row and opens the settings;
  `PON_TEST_DISPLAY=<seconds>` switches widescreen, then a 1280x720 window, then widescreen back while running;
  `PON_MENU_LOG=1` logs the lit Options row.
- `tools/pad/continue.txt` loads the save, but menu timing varies from run to run.
- `tools/bmp2png.py` converts frame-capture images for viewing.
- `src/game/hooks.cpp`: `D3DDevice_SetDepthClipPlanes` as a stub.
- `src/game/hooks.cpp` also skips the four intro movies (THX, Atari, Warner Bros., Shiny) and fast-forwards through
  the legal text after them. Set `PON_INTROS=1` in the environment to see them.
- The red pill before the start screen: after the legal text the game puts up its Autosave notice with the 3D world
  switched back on (bit 8 of the flags at `*[0x2EEC54]`, which the renderer asks through 0xA7F44), so the main menu's
  pill showed behind the notice and went away again for the "press START" screen. `HoldWorldHidden` in
  `src/game/hooks.cpp` answers that question with no from the first logo until the start screen opens or A/Start is
  pressed at the notice (which goes straight on to the main menu). The game's own code does this with the intro
  movies kept too; it is a change to how the game starts, not a repair of the port.

Known open points: a disk request with no file name crashed the game once at the end of the opening level (not
reproduced; `hooks.cpp` now fails such a request and logs a `disk:` line); one caller (0x220413) still writes hardware push-buffer commands directly; `XBE_D3D_TRACE="<from>
<to>"` (seconds) logs the Direct3D calls of a stretch of the run.

Linux (native, `sdk/runtime/linux/`): the same sources build a Linux program, without Wine or Proton.
- `host.cpp` is the window and start-up through SDL 3 (X11 or Wayland), in place of the Win32 window
  (`app/main.cpp`). It turns SDL's events into the window messages and key numbers the shared code already reads
  (`compat/windows.h` holds those names and a handful of calls, nothing of Windows itself), so the settings screen,
  the keyboard player and the hooks are the same files on both systems. `audio.cpp` is the sound output through SDL
  (PipeWire, PulseAudio or ALSA), in place of XAudio2.
- The picture is the SDK's Vulkan renderer (`gpu/vk.cpp`), the only renderer there: no Direct3D 12, so no upscalers,
  frame generation or HDR output (those rows are left out of the settings screen). The window's surface comes from
  SDL. The splash screen, Discord status, the online co-op window and crash dump files are Windows-only; a crash
  writes the game thread's registers and stack to the log.
- `sdk/cmake/XbeRecomp.cmake` picks the sources by system; `build.sh` is the Linux `build.bat`. The release is
  built on Ubuntu 22.04 with the C++ library linked in, so it needs glibc 2.35 or newer (with its libgcc_s) and nothing else installed
  beyond a Vulkan driver.
- Checked in Ubuntu under WSL 2 with Mesa's software Vulkan driver (llvmpipe) on a virtual X11 screen and a
  headless Wayland one: the intro films, the menus, loading a save, a level with its HUD, the settings screen by
  keyboard and mouse, changing the display mode, sound (captured to a file: music at the Windows build's levels),
  closing the window. Not checked: a real graphics card and its speed, a real controller, a Steam Deck.

Helpers in `tools/`: `xiso.py` (list/extract the disc), `xbeinfo.py` (XBE header dump), `env.bat` (build
environment), `try.ps1` (build, run, show the log), `discover.ps1` (adds entry points the game reports missing),
`find_missed_entries.py` (code pointers in data the analysis skipped), `find_missed_code_refs.py` (code addresses
loaded as immediates that are no function yet; most hits are plain numbers, look for ones that start like a function).

Build note: configure into a short path (`tools\env.bat cmake --preset release -B C:\b\pon`). Git fails to clone the
dependencies when the build folder's path is long.

## Installation

- Put your game files in the `assets` folder. This can be an ISO, or the extracted data files.
- Run `PathOfNeo.exe`.
- Recomp settings can be adjusted in the game: Options, then Recomp Settings (or F10, or Back + Start on a
  controller). They are kept in `settings.toml` beside the exe.

### Linux

- Unpack `PathOfNeo-...-Linux-x64.tar.gz` anywhere you can write, for example your home folder.
- Put your game files in its `assets` folder (an ISO, or the extracted data files) and run `./PathOfNeo` from a
  terminal or your file manager. `./PathOfNeo --game /path/to/game.iso` reads the game from somewhere else.
- Settings, saves, logs and screenshots are kept beside the program, as on Windows, and the same options work
  (`--config`, `--saves`, `--log` and the others below).
- Keys are the same: F10 (or Back + Start) for the Recomp settings, `\` for a screenshot, F9 for fast forward.

### With RecompLauncher

The release has a `recomplauncher.json` for [RecompLauncher](https://recomplauncher.com): pick your disc image
(.iso) or the folder with `default.xbe` there and press Play. Started that way, the game keeps everything it writes
in the `recompdata` folder inside its own folder (settings, saves, logs, screenshots, texture packs and the shader
cache) through the options below, and the launcher shows the main settings on the game's page. Windows only; it has
not been tried through Proton on Linux or the Steam Deck.

The same options work without a launcher: `--game <iso or folder>`, `--config <file>`, `--saves <folder>`,
`--log <file>`, `--shader-cache <folder>`, `--screenshots <folder>`, `--textures <folder>` and `--no-dialogs`
(problems end the game with an exit code instead of a message box). Without them nothing changes: the game is read
from `assets` and everything is kept beside the exe.

`release.bat` packs `PathOfNeo-Windows-x64.zip` (`release.bat 1.2.0` for `PathOfNeo-v1.2.0-Windows-x64.zip`) with
`recomplauncher.json` at its top.

## Features

### Display
- **Widescreen** - the game's own widescreen view: more of the world at the sides on a wide screen. Menus are
  stretched across the frame, as on a widescreen television. Off gives the original 4:3 picture.
- **Display mode and resolution** - borderless, fullscreen or a window, at the screen's size or another one.
  Changed from the game's Options menu, without a restart.
- **Frame rate cap** - the original 30 frames a second, or 60 and above, from the same menu.
- **Bloom** - the game's glow off, at the console's resolution, or finer (High, Very High).
- **Default** - a button in the same menu puts every setting it shows back to what a new install starts with,
  after asking.
- **Depth of field** - the cutscenes' blur of things out of focus off, half as wide (Light), as on the console
  (Original) or twice as wide (Strong).
- **HUD opacity** - how solid the health and focus bars, the weapon selector, the aiming mark, enemies' health bars,
  counters and timers are, from 100% (as on the console) to 0% (hidden). Button prompts, hints, subtitles and menus
  stay as they are.


### Graphics

### Controller
Supports Xbox, PlayStation and Switch controllers, with hot plugging and rumble.

### General
- **Resume at the last checkpoint** - Continue Game goes back to the last checkpoint reached, not the level's start.
- **Language** - as on the Xbox, the game takes its language from the console's, which is the Language setting on
  the Recomp menu's Game page. The first start sets it from your computer's language; after that it is yours to
  change, and a change is read the next time the game starts. The menu, subtitles and other text of this disc exist
  in English, Spanish and French among the ten languages offered (English, Chinese, Hindi, Spanish, French, Arabic,
  Bengali, Portuguese, Russian, Urdu); the others are kept as choices and shown in English. Voices are English. The
  original game reads the console's language on a European console only; here it does on any.

### Miscellaneous
- **Boot Splash** - Place a `splash.png` (or `.bmp`) beside the exe to display a splash screen at launch.

## System Requirements

### Minimum
- **OS**
  - Windows 10 64-bit
  - Linux x86-64 with glibc 2.35 or newer (Ubuntu 22.04, Debian 12, Fedora 36, SteamOS 3 and later), X11 or Wayland
- **GPU** with support for Direct3D 12 (Windows), or a Vulkan 1.2 driver (Linux)

## Building

### 1. Clone the Repository
Clone this repository using [Git](https://git-scm.com/).

### 2. Add the Required Game Files
Place your extracted game data files in the `assets` folder. `default.xbe` must be there, with the game's folders beside it.

### 3. Install Dependencies
Install Visual Studio 2022 with **Desktop development with C++**, **C++ Clang tools for Windows** and **C++ CMake tools for Windows** (`build.bat` offers to add the last two).

### 4. Build the Project
Run `build.bat`. The first build recompiles the game and takes a while. The exe is written to `out\build\release`.

### Linux
Install clang, lld, cmake (3.25 or newer), ninja, git, python3 and the libraries SDL builds against (the `apt` line is
at the top of `build.sh`), put `default.xbe` in `assets` and run `./build.sh`. The program is written to
`out/build/linux`; `./build.sh package 1.2.0` also packs `PathOfNeo-v1.2.0-Linux-x64.tar.gz`.

## Credits

- [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp), the recompiler and runtime this is built on.
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) for the overridable function layout and instruction hooks.
- [Zydis](https://github.com/zyantific/zydis) for decoding x86 instructions, [toml++](https://github.com/marzer/tomlplusplus) for the configs, [Dear ImGui](https://github.com/ocornut/imgui) for the settings overlay and [SDL](https://github.com/libsdl-org/SDL) for the window, input and controllers.

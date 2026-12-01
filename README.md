# libglover64

Glover (N64, USA) as a drop-in character library, in the style of libsm64, librayman64, libjim64 and liblink64.
The game code is statically recompiled from the user's own ROM with N64Recomp and runs on a small libultra
runtime inside the library. The host gets Glover and his ball as triangles each tick, can give him its own level
collision, and reads his sound from the game's own sound engine. No ROM data ships with the library.

ROM: `Glover (USA).z64`, header name "Glover", game code `NGVE`. Any byte order is accepted.

## Download (no build needed)

The [Releases](https://github.com/groovyguy99/libglover64/releases) page has a ready-made Windows x64 build:
`glover64.dll`, `glover64.lib` and `include/libglover64.h`. All you need with it is your own Glover (USA) ROM:
link `glover64.lib` (or load `glover64.dll`) in your game, include `libglover64.h` and pass the ROM to
`glover64_global_init`. No compiler, Python or Visual C++ redistributable is needed. To build it yourself instead,
see Build below.

## API (include/libglover64.h)

| libsm64 | libglover64 | notes |
|---|---|---|
| sm64_global_init | glover64_global_init(rom, size) | returns 1 on success |
| sm64_global_terminate | glover64_global_terminate | |
| sm64_register_debug_print_function | glover64_register_debug_print_function | |
| sm64_mario_create | glover64_create(x, y, z) | the first call boots the game into its hub (about 0.35 s); one Glover only, id 0 |
| sm64_mario_delete | glover64_delete | |
| sm64_set_mario_position | glover64_set_position | |
| sm64_mario_tick | glover64_tick(id, inputs, state, geometry) | one tick = 3 retraces = one game update (20 Hz) |
| sm64_static_surfaces_load | glover64_set_collision(callbacks, user) | find_floor / find_ceiling / resolve_walls / find_water |
| (texture) | glover64_texture_atlas / _count / _info | 1024x1024 RGBA8 atlas; tex_index per triangle |
| (audio) | glover64_audio_sample_rate / _available / _read | 16-bit stereo; set_volume / set_music_volume / set_sfx_volume |
| | glover64_powerup(id, powerup, duration) | the game's potion power-ups; -1 clears |
| | glover64_set_ball_form(id, form) | 0 rubber, 1 bowling, 2 power, 3 bearing, 4 beach, 5 snow, 6 crystal |
| | glover64_hurt(id, amount) | the game's own hurt routine (animation, sound, invulnerability) |
| | glover64_set_health(id, hp) | 0 to 3 |
| | glover64_set_retraces_per_tick(n) | default 3 |

Glover64State: position, velocity (units per game update), face_angle, ball_position, ball_velocity, health,
lives, action (the game's player state number), ball_form, flags, game_frame (counts game updates).

Geometry: positions are relative to Glover's position, world orientation, y up. `part` is 1 for Glover and 2 for
the ball. About 429 triangles for Glover and 180 for the ball.

Inputs: the stick is -1..1 relative to the host camera, whose horizontal look direction is
(cam_look_x, cam_look_z). Buttons follow the game: A jump / throw, B dribble / slap, Z let go of the ball,
C buttons and L/R as in the game.

## How it works

- `recomp/`: N64Recomp config (glover.us.toml) and symbols (glover.us.syms.toml, made by tools/gen_syms.py).
- `tools/gen_recomp.py` turns N64Recomp's output into `gen/`. It renames overridden functions to
  `glover64_orig_<name>`, and makes busy-wait loops yield to the next retrace so the game can't hang.
- `src/glover64_runtime.c`: libultra threads as Windows fibers, message queues, timers, VI/SP/DP events, PI DMA,
  controller, EEPROM in memory.
- `src/glover64_player.c`: boots the game into the hub with a scripted pad, then plays it. Glover, his ball and
  the camera are moved back near the origin every 150 units, and the host offset grows by the same amount.
- `src/glover64_render.c`: wraps the game's object draw (func_801437E4) to find Glover's and the ball's display
  lists, interprets them on the CPU (`src/glover64_gfx.c`, F3DEX 1.21) and builds the texture atlas.
- `src/glover64_collision.c`: wraps the game's collision calls (func_80157708, func_8015B524) and builds small
  planes from the host's answers. It also runs host-requested power-ups and damage on the game thread.
- `src/glover64_audio.c` + `src/rsp/`: the game's audio tasks run on the recompiled RSP audio microcode
  (aspMain). Only sounds near Glover and his ball are kept, so the hub's ambience is not heard. Music volume
  defaults to 0.

## Build

Windows, with Python 3, git, and Visual Studio 2022 or newer ("Desktop development with C++" plus "C++ Clang tools").

1. `python tools/setup.py "path/to/Glover (USA).z64"` (once). It checks the ROM, builds N64Recomp, and makes the
   recompiled game code in `gen/` from your ROM. Any byte order (.z64, .n64, .v64) works.
2. `build.bat` makes `build/glover64.dll`, `build/glover64.lib` and the test programs.
3. Check it: `build\play_probe.exe recomp/glover.us.z64 120` should end with `textured tris 609 of 609`.

To use it in your game, link `glover64.lib`, include `include/libglover64.h`, and pass the ROM bytes to
`glover64_global_init`. To regenerate the code after changing overrides in `tools/gen_recomp.py`, run setup again.

## Test programs (build/)

- `glover64_test ROM N`: boots and runs N retraces.
- `play_probe ROM N`: plays N ticks and prints the state. Env: `SCRIPT="t0-t1:sx:sy:buttons,..."` (buttons:
  1 A, 2 B, 4 Z), `POWER="t:id:dur"`, `FORM="t:form"`, `HURT="t,t,..."`, `WAV=file`, `EVERY=n`, `GF=1`.
- `clip_dump ROM out warm rec stick_y`: records a geometry clip (used for the character-wheel card). Env BALLAT.
- `capture_probe`, `frame_dump`, `hang_probe`: debugging (frame pictures, stack sampling of a hung thread).

## Debug environment variables

G64_TRACE (thread scheduling), G64_MTXLOG (capture), G64_SNDLOG (sounds), G64_MUTEFX, G64_KEEPBALL, G64_LOCKLOG,
G64_HURTLOG, G64_EMPTYLOG (kept poses), LATECOL.

## Example host

The Banjo-Tooie host is `src/jim/glover_player.cpp` in the TestReTooie tree. It does the following:

- Runs Glover at 20 Hz and draws him between his last two ticks.
- Scales him by 5.
- Answers collision with Tooie's own floor and wall casts.
- Plays his sound through SDL.
- Uses keys 1-7 and D-pad Up to change the ball's form.
- Lets his ball hurt Tooie enemies.
- Turns Tooie damage into glover64_hurt.

## Limits

- One Glover per process (the game has one player).
- No HUD, menus or 2D text are drawn (2D texture rectangles are not interpreted). Only Glover and his ball are
  captured.
- The game's own level is still loaded underneath (the hub). The host's collision replaces it, but hub objects can
  still play sounds; these are filtered out by distance.
- Windows only (the thread runtime uses fibers).

## Status

See PROGRESS.md.

## Not in this repository

No game data is included. `tools/setup.py` makes the generated code from your own ROM; the ROM and builds are never
committed.

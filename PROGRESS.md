# libglover64 progress

Last updated 2026-11-30.

## Working (tested in the Banjo-Tooie host and with build/play_probe.exe)

- Boot: the game boots from the ROM into its hub in about 0.35 s with a scripted pad. No menus are shown.
- Movement:
  - Walk, run, jump, double jump, cartwheel and wall bumps work.
  - Grab, throw (A), dribble (B) and let go (Z) work.
  - Each tick is one game update (3 retraces, 20 Hz).
- Ball: all seven forms (rubber, bowling, power, bearing, beach, snow, crystal) via glover64_set_ball_form. The
  potion power-ups work via glover64_powerup.
- Rendering: Glover (about 429 triangles) and the ball (180) are captured textured from the game's own display
  lists into a 1024x1024 atlas.
  - The game's distance culling is bypassed for both.
  - When the game skips or reuses a frame's display list, the last pose is kept, so Glover no longer vanishes
    for a frame. This was found and fixed on 2026-11-30.
- Collision: the host's floors, ceilings, walls and water through callbacks. The hub's own collision is not used
  after boot.
- Damage: glover64_hurt runs the game's hurt routine. It plays the hurt animation and sound, makes Glover blink,
  takes one hit point and honours the invulnerability time.
  - Tested: hp 3 → 2, a second hit during invulnerability is ignored, then 2 → 1.
- Audio: the game's sound engine on the recompiled RSP audio microcode. Only sounds near Glover and the ball are
  kept. Music volume defaults to 0.

## Tooie host (TestReTooie, src/jim/glover_player.cpp)

- Character wheel: slot 4 "Glover", with a wheel card.
- Size: scale 5, about Young Link's size.
- Each honeycomb lost in Tooie becomes glover64_hurt(1). Glover is kept at one hit point at least, because Tooie
  decides when the body dies.
  - Test hook: TOOIE_GLOVER_TEST_HURT / _EVERY.
- The ball hurts Tooie enemies when it is moving faster than 2.5 units per update.
- Keys 1-7 and D-pad Up change the ball's form.
- Logs: TOOIE_GLOVER_LOG, TOOIE_GLOVER_DRAWLOG.
- Healing: each honeycomb gained in Tooie gives back one hit point (glover64_set_health), up to 3.

## Not done / known limits

- Glover's game lives are not used.
- HUD, menus and 2D text are not drawn (texture rectangles are not interpreted).
- Hub objects in Glover's own game still exist underneath. Their sounds are filtered by distance, but a hub object
  could in principle still touch Glover through the game's object collision.
- Windows only (fiber threads).

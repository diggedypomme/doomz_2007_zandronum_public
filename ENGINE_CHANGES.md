# Engine changes

Everything after the imported Zandronum source, oldest first. `6bafa52` is the last commit of the earlier DoomZ engine experiments; the four after it (up to `e41947e`) bring the separate experiment engines into one.

- `615448b` 2026-08-07: Backport static UDMF multiple sector IDs
- `6a052ec` 2026-08-07: Slopes at runtime: new line special `Sector_SetVertexSlope` (155) tilts a triangular sector from three corner heights; the OpenGL renderer may draw sloped translucent floors.
- `64ec6d4` 2026-08-07: Buoyancy and render diagnostics: `+BUOYANT` actors float in swimmable 3D floors (`Buoyancy` property), `slopecapture` console command, `stat bspdiagnostics`, small renderer changes.
- `7ba7934` 2026-12-14: Preserve experimental visibility, actor culling and gameplay diagnostics with build helpers
- `864646f` 2026-12-14: Add opt-in World01 camera-relative geometry tiers and per-view diagnostics
- `ab580c1` 2026-12-14: Submit reserved terrain actors once per view independent of anchor sector traversal
- `ef3ef1d` 2026-12-14: Opt into widened BSP point tests for map spawns and sector lookup on large maps
- `6411e9a` 2026-12-14: Test doorway furniture LOD and opt-in single-player forestry
- `866439b` 2026-12-15: Vehicle-bound sky viewpoints, owner exclusion, yaw and net smoothing (experimental)
- `195d17f` 2026-12-15: Add cl_dz_tickpackets: parse server packets only at the start of a tic
- `6bafa52` 2026-12-17: Add cockpit tilt and height-limited two-sided blocking lines
- `1889512` 2026-12-21: DrawDist01: sprite draw distance (vis_spritedist) and edge fade in gl_sprite.cpp
- `f51340d` 2026-12-21: BotAI01: ListActors ACS functions (ACSF 700, 701)
- `96827e6` 2026-12-21: DirectHop01: move players between zone servers (dz_hop, DzHop command)
- `e41947e` 2026-12-21: Items01: GetPickupTID ACS function (ACSF 720), so a dropped gun keeps its rounds
- 2026-12-21: Windows can be built without sound (`NO_SOUND` option in `engine/src/CMakeLists.txt`), so FMOD is not needed.
- 2026-12-31: Shader sky, weather and rain (`gl_dzsky.h`, `gl_rain.h`) and a scope lens.
- 2026-12-31: Review fixes:
  - `Sector_SetVertexSlope` (155) and the `slopecapture` command from the entries above are **removed**.
  - Fixes to the server hop (slow loads, reused tickets, player identity, disconnecting) and to map scripts running blocked console commands.
  - `DZ_NETVERSION` (`src/version.h`): builds from before this change and after it refuse to connect. Raise it whenever network code changes.
  - `dz_widepoint` and `vis_widen_game` are on by default and set by the server.
  - New CMake option `DZ_TESTTOOLS` (on by default): development tests and timed screenshots. The hosted builds turn it off.
- 2026-12-31: Bots on maps too large for the pathfinding grid no longer crash the game (`astar.cpp`). They get no engine pathfinding there, so stock bots stand still; bots with their own movement script work. Also fixes a crash with `botdebug_showcosts` after the last bot leaves.
- 2027-01-01: Reeds (`DZReed...` actors, `gl_sprite.cpp`) are drawn as flat pictures beyond `dz_reedcard` (2048) units and not at all beyond `dz_reedreach` (14000), so reed beds no longer slow the game down. Needs `dz_worldlod` and a pack with the reed pictures.

From now on: one commit per feature, under `engine/`, with a message that says what it does, and a line added here.

# Changelog

Main changes per release. The [development guide](docs/DEVELOPMENT.md)
documents each ported routine, its original address and its current limits.

## Unreleased

### Random maps

- **Fortress** no longer fails to start: its `create_object WALL` request
  (9999 walls per player) was stacked at one point and exhausted the object
  pool. Walls now form one ring per player, one wall per free land tile at the
  middle of the script's distance range. This is an approximation; the
  original RMS object placer is not ported yet.
- Skirmish AI players now run the `randomgame` E[4] script instead of
  `ai_petersen_rules`, and starting housing comes from the native population
  storages (Town Center and houses) rather than a fixed headroom of 5.

### Gameplay

- **Input/video:** keyboard, mouse and controller detection now scans all four
  Maple ports. Relative mouse deltas and button edges continue to be accumulated
  across frames. The startup log reports whether progressive 640x480 output
  (480p) is active; a VGA cable is required.
- **Display/performance:** a bootstrap-style startup menu now selects 4:3 or
  letterboxed 16:9 after language selection. The live renderer is compiled at
  `-O3`; live autotest output reports its measured average FPS.
- Fatal render screens now show the first renderer diagnostic, world time,
  tick, camera and player. Missing dialog artwork identifies its SLP/frame,
  instead of showing only "live frame rendering failed".
- **Campaign research triggers:** conditions 9 (technology researched) and
  17 (research in progress) now query each player's native research manager,
  matching the original completed/in-progress states rather than remaining
  permanently false. Effect 2 now grants research through the same player's
  native technology manager. Tests exercise both conditions through queued
  Loom research and the effect through a real player-2 grant.
- **Path chain leak:** `owner_path_2F4`, `owner_path_288` and the temporary
  recovery path reset a chain with `1FCD90` and dropped the pointer, so the
  960-chain pool ran out after about ten minutes and gatherers stopped
  depositing. They now release it with `1FC610`, as the original does.
- **Civilian population:** retiring a unit of type 70 or higher now calls
  `272A90(-1)`, as the original destructor `272DD0` does, so dead villagers
  free their population slot and the AI keeps training.
- **AI research:** AI players can queue research (the queue paths refused any
  player with an AI), and the AI's `can-research`, `research` and
  `current-age` read the native technology states. The skirmish AI now
  reaches the Feudal Age.
- **AI economy (interpreter heuristics, not original code):** idle and stuck
  villagers are retasked, food gatherers also use the player's own farms,
  only one pending foundation per building type is placed at a time, and
  build-site search checks every player's objects so buildings no longer
  overlap.
- **AI mining:** Gaia's gold and stone mines have zero master hitpoints and
  enter state 3 on their first update while retaining their resource stock.
  The interpreter now considers these mines when assigning idle villagers;
  the native gather action can still collect from them. Focused RMS tests
  confirm both gold and stone are deposited.

## 0.1.1 (beta)

Experimental pre-release. Discs generated with the 0.1.1 Builder boot and play
on real Dreamcast hardware as well as in Flycast. Requires the PAL PS2 disc
SLES-50282 (`VER = 2.00`) as `.iso` or raw `.bin`.

### Builder

- New **Linux (x86-64)** standalone Builder, `AoE2DC-Builder-Linux-x86_64.tar.gz`,
  built on Ubuntu 22.04 (glibc 2.35 or newer), alongside Windows and macOS.
- The Linux Builder is also published as the container image
  `ghcr.io/javierbule/aoe2dc-builder` (command-line mode, no game data).
- The disc now includes all five localized executables (`LANG/BOOT,EN,FR,GR,IT,SP`)
  so the original language selector and localized UI text are available.
- Boot credit updated to "Beta 0.1.1".

### Startup, menus and profiles

- Clicking a mission or campaign name now starts it, as clicking its flag or
  portrait already did (before, only Enter/A worked there).
- Mouse motion and button edges are accumulated across 60 Hz Maple polls, so
  quick clicks are no longer lost and movement is not dropped or repeated
  when the frame rate drops.
- Original five-language startup selector, following the Dreamcast BIOS language.
- Original intro sequence, static Konami screen with its fades and bootstrap
  title screen.
- Player profiles with the original virtual keyboard and name rules, stored on
  the VMU (explicit adaptation, not PS2 memory-card compatibility), with
  deletion confirmation and card insertion/removal detection.
- Control Instructions pages redrawn for the Dreamcast controller and mouse in
  the five languages.
- Localized scenario, trigger and campaign texts resolved from original string IDs.

### Gameplay

- Original HUD: object panel, statistics rows, production queue and command
  buttons, building-count toggle, attack alerts, control groups and the
  shortcut dialog.
- Signal Allies, minimap markers and the native command buffer.
- Games with **more than two players**: original slot preparation and player
  numbering for skirmish, tutorial and campaign scenarios, and
  campaign AI script selection from the scenario.
- Construction sites can be resumed and selected again after being left
  unfinished; buildings, units and technologies follow the original age and
  availability rules.
- Native research, training, garrison/ungarrison and unit
  spawning paths; AI STOP orders after training/research and the UnitAI order
  drain.
- End of game: original score, achievements history and graph, epilogues and
  credits.
- Partial original save-state blocks (terrain, visibility, AI, triggers and
  others). Full game saving is not yet available.

### Stability

- Fixed several causes of games returning to the main menu on their own,
  including campaign aborts and projectile/object leaks.
- Unported original paths now stop with a visible, explicit error instead of
  silently continuing with invented behavior.

### Known limitations

- Skirmishes allow 2–4 players in total, the PS2 limit; change it in the lobby's
  Settings → Other Players.
- The game is not complete: network play, the full command manager, tactical AI
  accounting and other original paths are still unported.
- The applications are unsigned; Windows and macOS may warn on first launch.
- Never share the generated `disc.cdi`: it contains the game's copyrighted data.

## 0.1.0 (beta)

First public pre-release: Dreamcast engine port, Windows and macOS Builders,
menus, campaign flow and the William Wallace tutorial in Flycast.

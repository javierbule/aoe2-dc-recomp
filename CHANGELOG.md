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

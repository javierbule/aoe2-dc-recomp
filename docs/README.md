# Documentation

## Current guides

- [Project overview and player instructions](../README.md).
- [Development](DEVELOPMENT.md): directory policy, prerequisites, build steps,
  tests, tools and generated files. Use this for current commands and paths.
- [Builder](../builder/README.md): Python environment, GUI/CLI, tests and
  standalone application packaging for macOS, Windows and Linux.
- [Changelog](../CHANGELOG.md): main changes per release.

## Code map

The source filenames are kept stable so existing engine interfaces and the
host tests do not need a mass rename.

| Area | Entry points |
| --- | --- |
| Startup and PS2 global storage | [main.c](../src/main.c), [elf_globals.h](../src/elf_globals.h), [extract_elf_globals.py](../tools/extract_elf_globals.py) |
| Dreamcast HAL and menus | [dc_kcet_hal.h](../src/dc_kcet_hal.h), [dc_kcet_hal.c](../src/dc_kcet_hal.c), [menu_layout.c](../src/menu_layout.c) |
| Interactive game and camera/input | [dc_live_play.c](../src/dc_live_play.c), [ps2_live_world.c](../src/ps2_live_world.c) |
| Objects, orders and movement | [ps2_object.c](../src/ps2_object.c), [ps2_action.c](../src/ps2_action.c), [ps2_path.c](../src/ps2_path.c), [ps2_spatial.c](../src/ps2_spatial.c) |
| Campaigns, scenarios and progress | [ps2_campaign.c](../src/ps2_campaign.c), [ps2_scenario.c](../src/ps2_scenario.c), [ps2_campaign_progress.c](../src/ps2_campaign_progress.c) |
| Simulation | [ps2_tribe.c](../src/ps2_tribe.c), [ps2_technology.c](../src/ps2_technology.c), [ps2_combat.c](../src/ps2_combat.c), [ps2_ai.c](../src/ps2_ai.c), [ps2_triggers.c](../src/ps2_triggers.c) |
| Data and graphics | [genie_data.c](../src/genie_data.c), [drs.c](../src/drs.c), [ps2_sprite.c](../src/ps2_sprite.c), [ps2_terrain.c](../src/ps2_terrain.c), [ps2_visibility.c](../src/ps2_visibility.c) |
| Movies and audio | [player.c](../src/player.c), [media.c](../src/media.c), [ps2_audio.c](../src/ps2_audio.c), [aica_fw.c](../src/aica_fw.c) |
| ABI and external source selection | [ps2_abi_bridge.cpp](../src/ps2_abi_bridge.cpp), [decomp_units.mk](../mk/decomp_units.mk), [decomp_manifest_info.h](../src/decomp_manifest_info.h) |
| Builder | [GUI](../builder/aoe2dc_builder/gui.py), [pipeline](../builder/aoe2dc_builder/pipeline.py), [disc reader](../builder/aoe2dc_builder/ps2disc.py), [CDI writer](../builder/aoe2dc_builder/cdi.py) |

## Historical research

- [Technical notes, Spanish](history/TECHNICAL-NOTES.es.md).
- [Architecture and porting evidence, Spanish](history/architecture-ps2-to-dc.md).

These are preserved investigation records, not a second setup guide. They
contain earlier directory names, experiments and limitations from different
stages of development. Old commands such as a root-level `aoe2dc.elf` refer
to the previous layout; use the development guide for the current layout.

Local Ghidra scripts, private investigation notes and obsolete prototypes
are kept outside the published source tree in the ignored `.local/`
directory, when present.

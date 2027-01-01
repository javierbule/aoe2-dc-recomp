# Development

All commands below start at the repository root unless stated otherwise.
The Dreamcast and C/C++ host workflow is a POSIX maintainer workflow, verified
on macOS. The [Builder guide](../builder/README.md) covers Windows and Linux as well.

## Directory policy

```text
Makefile             Dreamcast build and main command entry point
build.sh             Verify/extract a local ISO, compile, run the Python Builder
config/ip.txt        Dreamcast IP.BIN metadata
mk/
  tests.mk           C/C++ host test rules
src/                 Port sources and headers; no compiler products
tests/               Host regressions
tools/               Build-time converters and source/data inspection tools
scripts/             Local disc preparation and packaging entry points
builder/             Self-contained Python Builder and packaging spec
third_party/         Vendored dependencies and provenance records
docs/                Current guides
  history/           Historical research, not current build instructions
```

Local-only directories are intentionally separate:

| Path | Purpose |
| --- | --- |
| `PS2/` | Your original PS2 disc images; never tracked |
| `assets/` | Optional local boot credit image; never tracked |
| `build/disc/` | Verified/extracted game files and converted media |
| `build/obj/` | Dreamcast port object files and dependency files |
| `build/generated/` | Generated AICA firmware header |
| `build/host/`, `build/host_san/` | HAL host objects, normal and sanitized |
| `build/engine/`, `build/engine_san/` | Shared host simulation-test objects |
| `build/tests/`, `build/tools/` | Host test executables and the PSS audio extraction helper |
| `build/logs/` | Local build/test logs |
| `build/source-media/`, `build/cd_root/` | Movie conversion scratch files and Dreamcast disc staging |
| `builder/.venv/`, `builder/build/`, `builder/dist/`, `builder/payload/` | Builder environment, packaging outputs and local runtime payload |
| `.local/` | Local research, obsolete prototypes and reversible archives |

Do not move a Python virtual environment: its launchers can contain absolute
paths. Keep disc images and the optional credit image in the locations above so the existing default commands keep working.

## Prerequisites

- KallistiOS and its SH-4 toolchain, normally under `~/dctools`, with
  `kos-cc`, `kos-c++` and `sh-elf-ar` available after sourcing its environment.
- Python 3 for the standard-library build tools.
- A host C/C++ compiler and `xxd`.
- For `build.sh`: `7z`, `shasum` and the Builder environment below.
- Only for the legacy `make disc` path: `ffmpeg`, `ffprobe`,
  `mkisofs` (or `genisoimage`) and `cdi4dc`.
- For `make builder-payload`: the KOS `scramble` and `makeip` tools,
  `shasum` and `zip`.
- For the Python Builder: its own requirements and a Tk-enabled Python;
  see the [Builder guide](../builder/README.md).

No external engine source is needed. Up to 0.1.3 the executables also carried part of
[age-of-empires-2-decomp](https://github.com/samuelcaldas/age-of-empires-2-decomp), at
revision `505de76dfcb1f3a2eab081a4370d517cb16025ee` with small local changes to three files;
those versions still need that checkout to be built from their tags. Since 1.0 nothing of it
is compiled, read or included. It states no licence: do not copy anything from it.

## First local disc build

Only the PAL SLES-50282 disc is currently supported. The engine still uses
the English executable layout; text lookup supports its five Western languages.
Use your own original disc dump.
Set up `builder/.venv/` using the [Builder guide](../builder/README.md) first.
An alternative interpreter can be selected with an absolute `PYTHON` path.

```sh
source ~/dctools/kos/environ.sh
bash build.sh "/absolute/path/to/your/PS2.iso"
```

Without an argument, the script looks for
`PS2/SLES_502.82.Age of Empires II.iso`.

The script runs the following stages in order:

1. [prepare-disc.sh](../scripts/prepare-disc.sh) verifies the SHA-1 hashes and
   extracts `AGE2.ELF`, `ALL_DATA.BIN`, `DATA.CAT` and the original bootstrap
   and localized executables under `build/disc/LANG/`.
2. `make all builder-payload` compiles the port and external engine source
   selection and prepares the scrambled executable, bootstrap and notices.
3. The Python Builder verifies the source again, extracts the data and UI,
   converts the intros and writes `build/disc.cdi`.

The shell workflow expects an ISO; the Python Builder also accepts the
supported raw BIN sector layout. These are different entry points.

## Normal iteration

Fatal frame-render failures retain the first renderer diagnostic for the
on-screen error notice as well as stderr. The expanded notice includes
SLP/frame or object identifiers where available (including the missing SLP
and frame for dialog artwork), simulation time/tick, camera coordinates and
active player. Capture this screen before pressing
OK when reporting a failure; the diagnostic resets before each composed
frame so an earlier failure cannot replace the current one. This is a port
diagnostic, not original PS2 interface behavior.

Once `build/disc/` exists:

```sh
source ~/dctools/kos/environ.sh
make -j4
make builder-payload
cd builder
.venv/bin/python -m aoe2dc_builder --cli "/absolute/path/to/your/PS2.iso" -o ../build/disc.cdi
```

| Output | Meaning |
| --- | --- |
| `build/aoe2dc.elf` | Linked, unscrambled SH-4 executable |
| `builder/payload/1ST_READ.BIN` | Scrambled Dreamcast executable |
| `builder/payload/IP.BIN` | Bootstrap built from `config/ip.txt` |
| `build/disc.cdi` | Playable disc image written by the Builder |

Use the packaged Builder for release acceptance, not only the source CLI.
The legacy `make disc` target remains for diagnostics/comparison and writes
`build/aoe2dc.bin`, `build/IP.BIN`, `build/aoe2dc.iso` and `build/disc.cdi`.
Both project build paths replace that same CDI; after a successful build, only
the newest project-generated CDI remains in `build/`. This is not evidence
that the standalone application works.

`make` requires the extracted data even for a code build: the global-storage
generator reads the local `AGE2.ELF` layout. It emits storage declarations and
runtime loading metadata; the data is filled from `/cd/AGE2.ELF` at runtime.

### Original language selection

Source builds first show the bootstrap's language selector, then the Dreamcast
aspect selector before the three intros. The aspect menu uses the selected
language and the language selector's stone frame; 4:3 preserves the existing
640x448 view. In 16:9 mode, the 640x448 image is fitted without stretching
inside a centered 640x360 widescreen area (514x360 image with side bars).
The Dreamcast signal remains 640x480; the console cannot set a widescreen flag
on the connected display, so a TV or emulator may need its aspect configured
to display the 16:9 area as intended. The game image retains its original
composition; this does not expand the field of view. The choice is session-local
and defaults to 4:3 on each boot.
The initial language follows the Dreamcast BIOS setting (English for unsupported
languages); the original order is English, French, German, Italian, Spanish.
The labels remain in that initial language while focus moves. Up/down wrap,
left/right do nothing, Cancel is ignored, and confirmation loads the selected
text table. Controller/keyboard and mouse use the existing input path.
Controller, keyboard and mouse devices are scanned across all four Maple
ports. Relative mouse deltas and button edges accumulate in the Maple interrupt
until the frame loop reads them, preventing slow frames from dropping or
repeating motion. KallistiOS' generic 640x480 mode selects progressive 480p
when a VGA cable is detected; composite/RGB output is interlaced because those
cables cannot carry 480p.
Autotest builds retain their direct-entry English behavior.

The selector reads labels from the user's `LANG/BOOT.ELF` (bootstrap
`148C50`/`148D60`), uses original bitmap font entry 5 and the stone/frame
artwork from `ALL_DATA.BIN` resources 102/106. Focus/confirm use cues
`0x40FE`/`0x4015`; menu music does not start until after the intros.
After the aspect the card is looked at (BOOT `142020`, `142580`, `142A90`, `142EE0`),
as `src/dc_boot_card.c` explains. A question appears only without a VMU, or when there is
no room for what is still missing: the players (both copies of `AOE2DCPROF`) or a saved
game (70 blocks, the largest measured; the original counts 85 KB and 585 KB). "Yes" goes
on, "No" asks for a VMU and looks again. A VMU put in or taken out is noticed at once.
START ends all the intros (`140DF0`, mask 0x800); A, B, a key or a click end one
(`140CE0`, mask 0x860): `movie_skip`.
The temporary artwork and menu instance are released before movie playback.
The movie sequence is now MSLOGO, ESLOGO, the original static Konami screen,
then AGE2. Bootstrap `140910`/`144030`/`144370` supplies this ordering and the
Konami image (raw resource 197, shared CLUT 193, UV y=16..464). The logo fades
from/to black in 32 steps of 4/128 and holds for 181 ticks, matching the
original counter's `> 0xB4` condition; PAL ticks are scheduled at 20 ms.
A or B skip it through the fade-out, and START also skips the AGE2 movie. No cursor, text or menu BGM
is added. Its menu instance is released before the AGE2 movie.
After the intros, normal builds now stop at the original bootstrap title
(`1439A0`/`143D00`) instead of jumping directly to `main1`. Its Age II logo and
copyright notices come from raw resources 187/190 (640x512 indexed image,
original CLUT and UV crop y=16..464), not recreated artwork. The cyan start
label is bootstrap ID 60000 in the selected language, including Spanish
"INICIAR JUEGO"; the engine's separate ID 60000 is not used. Mouse activation
keeps the original inclusive (260,360)..(400,380) hotspot, controller A/Start
confirms and Cancel is ignored. Confirmation uses cue `0x4015`, fades to black
in 32 steps and enters the original player selector; menu BGM starts there, not
over the title. The title also fades in over 32 steps. Returning from a
scenario does not repeat the title. Bootstrap `1439A0` contains a `> 60`
counter branch returning 2, and `140480` routes that result back to the Age II
movie. Only resets and reads of that counter were found in the examined
bootstrap instructions, not its increment. No speculative 60-second timer
or automatic demo has been added; whether the counter is active remains
unverified.
Host renders have been inspected; exact PS2 GS scanout equivalence and
real-console behavior are not certified by these tests.

Visual reference: [Spanish PS2 gameplay recorded in PCSX2](https://www.youtube.com/watch?v=wKXe17YZEjI)
(approximately 2:30 title, 2:50 player selection, 3:10 main menu, 4:20
William Wallace campaign). The first-run player selector is now between
the title and `main1`; Cancel cannot skip it. It uses `scr_sl` (.sin 55110),
the original 56258/frame-1 list border, native `33DAF0`/`33EA30` widget
rectangles, and localized titles/help. `340490`/`341040` supply the New Player,
name-confirmation, Load/Save/Delete dialog flow and .sin 55105/SLP 56100.
Empty names are explicitly replaced by localized ID 50006 before confirmation.
Use the disc's resources and executable as the authority for exact behavior.

The virtual keyboard reads the original 15-by-5 key tables and raw pages
115 (lowercase), 114 (uppercase), 162 (symbols), and the original accent pages.
Its CLUT is raw resource **109**, uploaded by `21DD10` to slot `0x1E0`:
eight RGBA entries at offset zero, another eight at offset `0x80`. The font
palette at `392F50` is not this palette; using it produces cyan noise.
Name entry retains the original eight-byte virtual-keyboard limit and the
twelve-byte physical-field limit. A activates the focused key, B backspaces
(or returns from symbols/accents), Start finishes input, and X/Exit closes
the keyboard without creating a player. Physical ISO-8859-1 keyboard events
are separate from the Z/X/Space/Backspace controller aliases.
Leaving the name field resynchronizes held input so the same physical Enter
cannot both open and accept the name-confirmation dialog.

Creating or renaming a player updates RAM only, not the VMU. The main Player
list now exposes Save, Load/New, Delete, Change Name and Cancel. Progress and
native attenuation/scroll-delay preferences belong to the selected player;
new profiles reset the first mission to native status 2. Attenuation zero
maps to live volume 50, while the original Options slider displays/clamps
to its maximum position 49. A profile never saved stays RAM-only after a win;
an already-saved profile's victory update uses the verified profile writer.
The main menu shows the selected player's name in `(382,38,193,24)`.

Options starts with the original SMENU `1DA0230` row Instructions (9543).
It opens the Control Instructions menu `1DA4F40` (.sin 55210) and its five
pages: mouse `1DA1F30` (55208), controller `1DA2FF0` (55209) and the
Command/System/Drag pages `1DA5AD0` (55211 over the game screen). Backs
return to the page's row. Backgrounds, titles (55000..55005), layout,
yellow focus and the 500 ms highlight blink are original. Only the DualShock
parts are adapted for Dreamcast:
- a generated Dreamcast pad, `tools/gen_dc_pad_art.py` -> `src/dc_pad_art.h`
  (ARGB4444 body plus one outline per control);
- button names/descriptions and the Options help in five languages,
  `tools/gen_dc_instructions_text.py` -> `src/dc_instructions_text.h`
  (Latin-1 like the original string tables), following the controls in
  `dc_live_play.c`.
The mouse page covers the DualShock of 56268 with the same area of 56271.

The Command, System and Drag pages are tried, not only read, as in the original
(`1DA7A10`, `1DA7670`, `1DA71E0`, `1DA7DB0`): the button of the pad or a press on the icon
that blinks opens the panel or the menu for five seconds, and units are chosen by dragging
over a piece of map. `dc_instructions_demo_update` has their steps and `test-campaign`
checks them. Their texts are strings 55032 to 55037, with the buttons renamed as they are drawn.

`1A6B20` asks for the difficulty before each mission of a campaign, not before those of
William Wallace: `hal_compose_level`. It starts at what was chosen last,
there or in Game Settings (`386350`), and the first time at Easy (application+105C). Until
1.0 every mission was Moderate. A saved game keeps its own.
The menu blob cache now holds 80 entries (about 6.5 MB resident in the
host verification) so the new pages also stay resident.

VMU adaptation is explicit, not binary compatibility with a PS2 memory card:
the first connected VMU holds up to 100 profile records in `AOE2DCPROF0` and
`AOE2DCPROF1`, with versioned payloads, generation, CRC-32, alternating writes
and exact read-back verification. Low-level `vmufs_read` distinguishes an
absent file from device/read failure; `vmu_pkg_build` retains the exact payload
length instead of filesystem block padding. Recovery and failures are
diagnosed and shown with original localized messages prefixed by VMU.
Deletion requires confirmation and commits a new profile list; it does not
unlink the older campaign saves `AOE2DCSAVE0/1` or invent a migration identity.
Card insertion/removal is detected while the selector is idle, and
`vmufs_free_blocks` supplies actual free space in whole KB. A failed space
query is diagnosed and explicitly displayed as unknown.
The profile-table file size shown during deletion is shared-table space,
not the size of a separate PS2 player file. The native free-space label's
line breaks are flattened to fit the one-line VMU status field.

Host ASan/UBSan checks cover five-language title-to-player routing, keyboard
palette and navigation, accent insertion, input limits, cancellation, RAM-only
creation, save failure, independent progress, load, rename and confirmed
deletion using isolated memory storage. These checks do not certify Maple
hot-plug behavior, physical VMU persistence or pixel-exact PS2 GS scanout.

`LANG/{EN,FR,GR,IT,SP}.ELF` supply only string IDs and pointers, never executable
code, layout, LOS tables or overlays. The canonical English fonts are reusable:
all five Western font entries' complete glyph, metric, offset and range buffers
match across these executables and the bootstrap. Original single-byte encoding
is preserved, including accents. Failed language loads report an error and
preserve the previous table; missing IDs remain empty, not silently English.
The original unsorted French entry (ID 5142) duplicates an earlier entry
with the same text; the existing lookup finds the earlier entry without
reordering the original table. Campaign scenario loading now supplies the
selected text lookup to `314710`/`239410`: original
scenario message IDs and player-name IDs override embedded text when present,
as on the PS2. Wallace's first scenario has message ID 47022; all five
original translations are verified when loading the campaign. The embedded
scenario `instructions` field contains a `.scn` name in Wallace's first
scenario, not its translated objectives. The unused `objective_text` copy of
that filename (and its fabricated Spanish fallback) has been removed; the
objectives panel still shows the current trigger instruction rather than
assigning a scenario message without original evidence. The trigger's
Display Instructions and Send Chat effects also carry an original string ID in parameter 10
(Wallace's first effect: 44002). The live-world path now resolves that ID
before using the embedded effect text if the ID is absent. It keeps Western
accent bytes, and its 4096-byte banner buffer fits the original string
lookup limit rather than truncating longer translations at 255 bytes. Original
line and paragraph breaks are retained (CRLF normalized to LF) through the
trigger and text-box renderer; campaign string 44403 exercises the double
break. Original `222500` text parsing toggles its high glyph page at
byte `0x11`: the Wallace string 44019 encodes the controller symbol as
`0x11 0x03 0x11`, selecting glyph `0x103` from the ELF font table. The
trigger retains those bytes and the text renderer now measures, wraps and
draws that original glyph rather than dropping the icon. Other control
sequences and exact PS2 GS font blending are not certified.
Trigger text now also keeps consecutive and trailing spaces instead of
collapsing or trimming bytes the original text object copies unchanged.
`301A90` only sends trigger chat to the currently controlled player; the
live-world Send Chat path now applies that recipient gate before displaying
or recording a message. Display Instructions remains a separate effect.
The original `301A90` -> `245F90` Display Instructions effect writes one of
three independent UI text slots selected by parameter 22; parameter 12
is how many seconds it is shown (`212770` ends it), and 0 leaves it until
something clears it. The Wallace missions give 0, 15, 20 or 30 and the others
mostly 10. Each slot also goes with Clear Instructions (effect 21, `246090`) or an
empty replacement, and stays readable in Objectives after its time. The times are
not in the saved games: a text on screen gets its time again after loading.
Where they are drawn is under "Texts on the screen". The original also clears
these slots when leaving gameplay. Send Chat retains its transient HUD
text separately, so a chat message or its timeout cannot erase the persistent
instruction. The `301A90` dispatcher clamps out-of-range slot
parameters to slot 0 for both display and clear effects, as the live path
now does; `245F90`/`246090` themselves would reject invalid slots.
The object panel and command buttons follow the narrow (state 2) original.
`2E7800` draws each 40 x 40 command button with `0xC63F` frame `0x24`
(frame `0x25` while held under the pointer or after the Y pad shortcut) and
the picture at +2 (+3 held); there is no focus outline or yellow name/cost
text. `2E9630` at `(0xE3, 0x133)` draws the portrait (`0xC62A` units,
`0xC612` frame `icon + master+0x170` buildings, black fill) under the
`0xCF0B` frame, the red `0x24`/green `0xF1` hit point bar, the black font 1
name and black font 3 `%d/%d`. `2ECC90` draws an own building's training
queue: the `0xC63F` frame `0x25` cell with the queued unit icon at
`+0x89,+0x19`, right-aligned `%d%%` (`0x5050FF` at 100 % or when `+0x154`
is set, white otherwise) and black `x%d`. The `2EB630` stat rows use the
genie displayed attack/armour/range (`+0x11C..+0x145`) with the `0xC62B`
icons: garrison, attack `%d+%d`, melee/pierce armour, range with the
`270E70` arrow count, carried resource, farm food, trade value (`2E55B0`)
and class `0x28` stock. Several selected objects show only the `2ECFC0`
grid (`2EEDE0` cells, `0xF1` hit point line, compressed spacing past
3 rows). Own unfinished buildings show the `2EC0D0`/`2EBC20` construction
variant (picture and `%d%%`, or a cell, the `0xC64C` bar and
"Constructing - n%" when wide). The `0xAD` HUD button toggles the wide
(state 0) panel at `0x10` (`0x182` wide, bottom art shifted by `0xD3`,
commands off screen) with the `2EC320` queue, the `2ED470` garrison grid
and the owner block (player name, civilization, Ally/Neutral/Enemy).
`2EF250` hit-tests the multiple-selection grid in reverse cell order so
overlapping cells select the topmost object; mouse/pad activation selects it
without changing the selection on an empty part of the panel. Held cells
draw the `0xC63F` frame `0x25` with their picture shifted one pixel, as in
`2EEDE0`. The red blocked-queue message now wraps to its text box.
Attack alerts follow the TRIBE player notification `2E2050`: a `0x212`
(damage, `195F40`) or `0x201` notice for the active player whose attacker's
behavior target (`vt+0x164` -> `1471C0`) is the victim creates a player
`+0x1B60` node unless the attacker is class `0x12` or master `0x30`. Flags are
1 for victim classes `0x15/4/0x34/0x1B/3`, 2 otherwise and 8 for a class
`0x0A` attacker, plus 4 while pending; a node within 10 tiles from the same
attacker player only renews its 15 s lifetime (escalating 2 to 5 for a town
victim). The `2DD3F0` second plays `0x404A`/`0x40FD`/`0x4006`, records the
victim in the last-event ring (`3074B0`) and asks `252D40` for the `0xDBA6`
attack picture (frame 0 tinted by the attacker, frame 5 untinted for
predators). The port keeps at most 64 nodes instead of an unbounded list.
The `2F57F0` window at `(0x1B3, 0x0C)` shows five `0x1D` cells every `0x1E`
pixels (`2F5F60` inserts first and shifts right, `2F60F0` removes them after
40 s of real time, `2F5E10` draws). Its vtable overrides only drawing and
destruction, so the window takes no input. The `0xAF` HUD button runs
`307A00`: it centres the view, clamped by `204920`, on the ring cursor and
steps it back through the five entries. Sheep conversion (`351C90`) now uses
the same ring and window. The grouping button (`0xB1`, `1D98D10`) now opens
the original `D7A0`/`56240` dialog with its numeric keypad, `DBB3` help picture,
localized labels and directional focus links. Create replaces a numbered
group, Add selects its existing members before assigning the combined selection,
Select replaces the selection, Move selects then follows its last member
(`24CCD0/24DAA0`), and Delete clears selected memberships (`206B6C`).
These are object `+0x37` control groups, not movement formations. The default
mode is Create when no numbered groups exist, otherwise Center; Cancel returns
directly to the game without executing a command. Both controller and mouse
dispatch the same world operations. Full-game persistence is still unavailable.
The shortcut dialog (`0xB0`, SMENU `1D9BB00`) now uses its original `C35F` /
`56232` background, `DBC5` kind-1 SLP, 23-button grid, localized help and directional
focus links. The MIPS copy at `1D9BDAC` resolves the six last frames from
SMENU `1DAE2C0`: `36,46,44,38,40,42`; the decompiler lost this initialization.
Buttons 0..13 dispatch the verified `1D9CC70` -> `2460D0` -> `24D260`
building navigation actions; 14 centres on the primary selected object's
integer coordinates. `2DE630` starts with state-2 objects, cycles through
state < 3 after the current object, and wraps to the first state-2 match.
Town Center navigation retains the original master-444 fallback. The enable
check, however, still requires master 109 as in `1D9D000`.
Button 18 now follows `2539D0` to show/hide the original `DAC3` building-count
label. `2444E0` caps `207DB0`'s five building-class counts at 200, master-109
count (`207DE0`) at 5, and class-39 gate count (`207E40`) at 10. The
single-player `253A40` anchor and `219040` alignment give `(24,0,250,24)`,
font 0, top/left alignment. Application font table entry 2 maps to font 0;
the `223000/223040` bytes are glyph width/height, not text colours. Native
text modulation remains white (`215EE0` default `+0x15C`). The toggle survives
opening other dialogs; a new game starts hidden.
The Signal Allies command receiver (`2CC910`, opcode `0x73` -> `2D0260`)
now creates the actual master-274 flare for each flagged non-Gaia recipient,
through the live object factory. A surviving context object supplies its
position; a stale context falls back to the command coordinates. Only a local,
unmuted recipient gets the `0x4069` cue and `3074B0` last-event entry; muting
does not prevent flare creation. This is the receiver, not a complete UI port.
Dynamic objects retain their master's original hitpoints (`263A30`, signed
master `+0x3E` converted to float at object `+0x30`), including zero. The former
minimum-one override made flares immortal. Master274 has zero hitpoints,
resource12 amount10 and decay rate1 (`+0x6C`). `2660C0` therefore enters
state3 on its first update, then consumes the original resource at eight times
the world step for non-Gaia recipients. Depletion proceeds through states7/8;
there is no added TTL or simulated clock. Sanitized live-world tests verify
the last positive amount, depletion and both terminal transitions using real
16ms ticks in Wallace and Joan. Following `1EBFD0`'s nonzero update result,
the next tick removes the finished base object from its player and registry
and releases its pooled sprite nodes and object slot. This uses the existing
projectile retirement binding, extended to base objects rather than leaving
expired flares occupying the pool indefinitely.
The dynamic factory also uses the existing `332EA0` registry allocator, not
a separate monotonically increasing counter. All object factories now share
the native cursor, including ID0 and wrap to the first free slot. A failed
pool reservation does not consume a registry ID. Live tests force the cursor
past the registry end after flare retirement and verify the next flare reuses
the native free ID. They also exercise forced IDs, the native type10-to-normal
pool fallback, full-pool failure and normal-slot reclamation. Typed retirement
shares `367470`'s validated pool bookkeeping after destruction, so fallback
slots restore the normal pool's recycled/remaining counts without destroying
the object twice.
Retirement now covers every pool type that reaches state8, not just flares and
projectiles: any nonzero `1EBFD0` result goes to `367470`, which recycles or
destroys the object. Before releasing the slot, the port frees the object's
action lists the way the original does. `139B20` returns `fCC` through `3669F0`
plus vt+0x2C and releases the `fC8` behaviour (`2C2DC0`). For buildings,
`26B710` unlinks annexes and the parent, removes the footprint (`1ECD00`), and
returns `f128`/`f12C`/`f14C` and `f150` the same way. Without this, corpses and
dead buildings stayed in their lists, tiles and the pool indefinitely, and long
games eventually aborted with an exhausted action-list pool.
Dead-unit creation (`266780`) now goes through `208260`. A non-gaia player
(`player+0xBA0 != 0`) stops at 50 live reservations (`player+0x1B2E`). A
created object is marked at `+0x62` (`f62`), and `2637C0` releases its
reservation through `2082A0`. A failed creation releases the reservation
immediately. The port used to write the mark to `f60`, which is the cost-cache
index, and it skipped the limit. As a result, the master-677 corpse in
campaign 1, scenario 5 kept creating unlimited copies of master 0 until the
pools ran out.
The port's AI attack (`ai_launch_attack`) and the automatic combat scan only
give orders to units of type 70 and only target types 70/80. Previously,
type-60 projectiles also received orders: the default order cleared their
missile action, and they stayed frozen with 1 hp until the projectile pool was
full.
The automatic scan (`ai_auto_combat_scan`, every 500 ms) ports the target
choice of `148050`/`149000`/`149460`/`149670` for behaviour kinds 6 (siege), 7
(military) and 8 (shooting building). Differences from the original: it walks
the registry instead of the `327A30` visibility lists, tests reachability with
the obstruction grid instead of the `1DDBE0` route, keeps no list of recent
attackers and uses the current position as guard position. Monks still take the
nearest enemy. Buildings with attacks and range now get a behaviour slot
(`276D50`); walls and houses do not, to save pool memory.
Attacked units (event 500 of `2C4A80`): a villager of a human player saves its
order (`14C6B0` record), runs to a free point away from its attackers (`14B320`,
points tried by `14AB30`) and resumes the order when nobody is left in the list
that `1471F0` prunes. Against Gaia it fights. Units of the other kinds that have
no target do the same. The attacker storage (`1460C0`) is now set up on first
use. Orders the port cannot run still stop with a diagnostic (`14CAC0`). Not
ported: the computer's own answer (`2B66B0`, sheltering and defence), the call
for help of sieged buildings and nearby allies joining in (`14C480`).
Garrison: action 3 (`34AF70`) enters through vt+E4 `276010`, which leaves the
map and calls vt+EC/F0 (`278D50`/`26F430`, `278E20`/`26F4E0`) for arrows and
population counts; `26F590` and `271B40` find the exit. Transports use action
0xC with `197810`. `274FD0` fires one volley per arrow of `f120`. Scenario units
with a positive garrison id enter their host after all objects exist (`332450`
and `266840`, vt+E4 mode 1).
Gates: `271640` opens (master `f1A2`) when an ally of the owner stands between
the posts and closes after 0.5 s; flag 0x2000 is the lock (`2D0160`).
Gaia objects of type 70/80, except classes 1, 9-11, 14, 38, 40-42 and 58, get
flag 0x80 at creation (`272E80`). `196610` hands them to the first human player
who sees them. That code used to clear the flag on the first visibility change
of any player, so only objects seen at the start could be claimed. vt+58 is now
`274970` for units and `26DE90` for buildings, also for trigger effect 18
(`301A90`). Not ported there: the stacked building of master+172, which only
foundations of gates and towers name; the port prints a diagnostic.
`player+0` is 1 for computers and 0 for people and Gaia (`2DC480`). The port left
0 everywhere, which hid the computer branches of production, research, gather,
path budget and target choice.
The tile search `1FF060` reads three terrain overrides that `1FEE40` sets to -1
(+CE83C). They were 0 in the port, so every blocked tile that anchors no object
counted as free whenever the search fell back to tiles.
A search by `1FF060` for a person looks at up to `4E2DC0` / 100 tiles for each one
of distance. `2FC510` sets it to 7500 with the finding of paths (+1060) that
`184340` leaves at 2; the port had 2000. For a computer it is always 2500.
Research by a computer (`363680`) needs the difficulty selector `332DA0`; it was
bound for construction only, and with `player+0` set the first AI research to
finish ended the game after about 14 minutes. The RMS suite now plays 20 minutes.
`25E640`/`25EB10` ignore a frame index past the bitmap's count. Graphic 3378
(arrows, SLP 3799) declares 17 stored directions of 11 frames and ships 176.
Whoever has a container (`+1C`) stands on no tile. The original draws and picks
through the tiles; the port walks the registry and skips those objects.
Area damage: vt+32C is `2777A0` and vt+338 is `275700`. Both were empty bodies in
the port, and `195DD0` hands every attack of a master with blast (+FC) to vt+32C,
so masters 36, 280, 422, 527, 528, 548, 550, 558, 588, 706 and 748 did no damage.
Hand-to-hand attackers with blast (range below 0.99) hit the one in front in full
and the area apart; missiles lose strength with the distance to the centre.
`274D20` and `1958C0` (vt+334) shoot at a point. Event 0x20F of `1958C0`, which
tells the units there, is not sent.
Orders: patrol is `19D6C0` (order 0x2C7, path node +18 bits 1 patrol, 2 back and
forth, 4 direction). The route waits in behaviour +164/+168 while the unit fights
(`151230`) and goes on afterwards (`1512B0`). The port gives the kept route to
vt+2F4 directly instead of through the points of the object (+88), and any new
order clears it; the original leaves the old route in the behaviour. Trigger
effect 19 uses the same function. Attack ground is `2CE7A0` and `196E50`. The town
bell is `2E4640`/`2E4A90` with `279B80` and `279C80`; `2E4E30` sends only the
villagers back to work. A saved game holds patrols after its last
section, marked 0xA6 instead of 0xA5.
Effect 23 shows the order buttons that `252D20` hides from a new player; the port
always shows them, so it does nothing.
Victories: `310960` picks world+9DA0 (0 standard, 1 conquest, 2 time, 3 score, 4
the mission's own triggers) and counts the relics; `3132A0` runs the time limit and
the relics before `3319E0`. Both clocks lose two units a second and show a tenth.
The wonder is its own action, kind 0x78, that `26B130` gives to master 276 only:
`3662D0`, `366300`, `366510` and `366090`. Its count is the float at +2C; +64 keeps
the total. `2F9F30` gives the notices, `249140`/`2F0360` the clocks, and `204D30`
with `316D70` the score. Object 201 of every player shows the monasteries. The
notices for the computer players (vt+118) have no receiver, the minimap marks of
`3088A0` are not drawn, and ruins (world+9DA8) are left out. The only condition in
the missions' own tables (`3054F0`, Joan of Arc 3) is for a player that is not
there. A save adds section 0xA7 before the patrols when there is a clock to keep.
Relics use the ungrouped branch of `22D930` when `spread_relics` is set. It is 0 in
saves made before, whose map must come out the same. See "Random maps" below for the
whole placer.
What an object leaves when it goes (`266780`) is master +3C. The port read +B4, the
trail of missiles.
Unit orders of panel `24E270`: stop is `19B510` (`1950D0`), a stance `19D270` and
`14C7F0`, guard `19D410` (order 0x2BD, state 0x259, `14B9F0`, range 2.5), follow
`19D560` (order 0x2C8, state 0x264, `14B900`, half the line of sight) and kill
`24C170` with vt+358, after the page of `250940`. `14F7D0` runs at every UnitAI
update: it keeps the guard near, repeats the walk of the follower and holds
units that fight on their own (`f44[0]` = -1) within 5 tiles (stance 1) or 0.5
(stance 2) of their place `f154/f158`, or of their patrol (`1FD910`). `1471F0`
moves that place along with any explicit order and `2C93E0` sends idle units
back (`14C880`). In the original, following ends when the unit catches up
(`151120` drops state 0x262 and with it the target), and so it does here. A unit
that fights on its own changes to a better target within 8 tiles (`14F7D0`).

Groups of units (`ps2_group_order.c`, `ps2_group_move.c`, `ps2_formation.c`): an
order to several units (`19AD30`) splits them with `1A0660` into groups of up to
50 that are close to each other, soldiers and villagers apart, and units that go
alone, which keep the distance between them when they are within 8 tiles and may
cross each other (`26A300`). A group (`333B90`, vtable 4D8E50) finds one route for
all (`1D9430`), and each unit walks to its place in it: a column by default, or
the line, box, staggered or flank formation of the buttons (`1B9890`: types 2, 4, 7
and 8; button command `19DE00`). `1B7950` is its turn, before that of its units.
At an enemy, `1A18C0` shares out the places around it, and near it every unit goes
on by itself. A group ends with its order, so units have no lasting formation. The
formation can end up turned when the last leg of its route is diagonal, as in the
original. Permanent groups (+EC) and the branches for them are left out: nothing in
the game makes one. All groups move before all units; in the original that is
player by player. The button of the formation in use is not highlighted (`24FC30`).
A player may look for 6 routes per turn (`201900`, `2042D0`); a unit left out tries
again and goes first after 10 turns. These rules apply to games started with
`PS2_RULES_GROUPS`; older saves go on without groups. A save has section 0xA9
before 0xA8 when there are groups or units that may cross each other. It does not
keep the path already walked by a column, which starts again.

Market: `2E5A60` prices, `2E5720` sells, `2E5830` buys; base price 1 (stone 1.3)
per unit, 0.03 per trade between 0.2 and 99.99, fee in resource 78. A computer
trades with `sell-commodity` and `buy-commodity`, in games started with
`PS2_RULES_MARKET` (their extra rules would not match older saves). As in
`2D2750`, the gold of its trade uses the fee of the player at the screen.
A save has section 0xA8 before 0xA7 with the prices; in saves without it every
unit holds the place where it is.

Diplomacy panel: `1DA9510`, `1DAC350` and the list of stances `1DAD990` of SMENU.
Its orders go out with OK: allied victory (`205900`), stance (`2CE430`, `205930`,
`278590`, `26F910`, then `3330A0`) and tribute (`2CE8A0`, fee in resource 46,
totals in 53, 175, 102-109, 171 and 156-163), with the messages of `2F9F30`
cases 7 and 8. `3330A0` also runs at the start of games with `PS2_RULES_MARKET`,
as `2FC950` does, so allies do not share their sight before Cartography.
Trigger effect 1 uses the same function. `314A10` numbers the teams of the
statistics. The notices to computer players (0x20A) are not ported.

Known gaps in this area: starting-resource doubling at hardest (`310960`),
garrison count in the panel, formations, packing
trebuchets and treason.
`2D2420`'s 32-byte packet builder now uses an explicit view of the native
`188870` slot mapping and `189190` recipient settings. It preserves repeated
and permuted slots, nonzero recipient flags, all field offsets and reserved
zero bytes. The packet receiver uses `1891D0`'s mute slot. MIPS verifies that
`188DF0` initially disables recipients; single-player `2FD5C0` enables the local
mapped slots without resetting previous recipient/mute settings. `1890E0`
clears messages only. These adapters do not fabricate an identity mapping,
enable all allies, bind persistent app/chat state or replace `19E680`'s queue.
`2FC950`'s slot-mapping section is now ported independently. It takes actual
`190EB0` comms states/count and `2FEC70` order bytes. State2 humans sharing an
order share a world-player number; state4 AI takes the first free order not
reserved by any human slot, including humans beyond the configured loop bound.
The native human order table has nine positions; AI searches only the first
eight. Human order9 and duplicates of it are retained, not rejected as a
player-number9 mapping.
Players are numbered by first slot encountered, not sorted by order. The
`188880` reset clears mappings only, leaving recipient/mute preferences
untouched; AI assignments update the original order bytes. Comms slots beyond
`+12DC` are treated exactly as the native getter's zero result. Unsafe active
human orders fail before any output mutation. This is not the rest of the
application constructor and does not invent its configured states.
The native `197FF0`/`1983D0` command buffer is now a separate typed backend:
500 cyclic records, the extra constructor/destructor record, and an explicitly
borrowed shared 60000-byte arena. Allocation advances by `(size+4)&~3` and
wraps when the resulting cursor exceeds 59999; records retain borrowed views
that later writes can overwrite, rather than per-packet allocations.
MIPS of `18A840` verifies that `198790` receives the current comms turn
(`+10C8`), while delivery metadata receives current turn plus the byte at
`+1E6C`. The origin at `+10E0`, not a millisecond timestamp, supplies the
wrapping 32-bit `origin*1000+low8(sequence)` key. `198620` scans by slot for
the offline `18A780` branch; `1986A0` selects the smallest nonzero unsigned
key for an exact turn, breaking ties by first slot. Its incoming zero size
remains zero even on a match. Both acknowledge the selected entry.
`198790` uses `LBU`, so sequence128..254 stays unsigned; the stored255
returns zero, then byte wrap returns zero again. A fresh buffer's first
turn-zero request returns2, not1. Acknowledgment filters preserve unsigned
turn ranges, origin matching, and `198270`'s count of empty matching slots.
The offline `18A9C0` processing result is zero only while comms is paused
(state4), otherwise -1; neither result advances the turn. Its network path
is still unported and fails explicitly. `190B90/190BB0` set running/paused
state5/4 and publish category `0x400`, subtype `0x17A3/0x17A2` with the
supplied peer origin. The offline `190D30/190CB0` entry points use the
comms peer origin for those transitions; network pause/resume fails explicitly.
These typed callbacks do not yet bind a persistent
application event client. The comms field-view initializer now uses the
supported `18A010` constructor values (state3, turn4, delay2, origin0),
the configuration's low-byte slot count and empty slot states. It does not
reconstruct the application or insert human/AI defaults.
The shared network-session presence is supplied by the caller, not
silently reset as though it belonged to the new comms object.
The actual `21BDF0` bootstrap initializes configuration `C5E300+38` to8;
`185660` passes that byte to the comms constructor. Nine-slot tests cover
the field-view bounds, not the released game's default configuration.
The setup dialog's `37D040` path is now ported as a slot initializer, not
the constructor's defaults: when application flag `1880D0` is set, it marks
slot 1 human (state 2), slots 2..8 AI (state 4) and slot 9 unused (state 0),
subject to `190EF0`'s comms slot-count guard. If `188070` is zero it first
assigns order 1..8 to application indices 0..7. The MIPS delay slot at
`37D0D0` passes zero for slot 9; Ghidra omits that argument. Offline `190EF0`
includes `1920C0`'s readiness/peer updates, ordered `17AC/17AE` notifications
and the host/state3 dirty flag. Human states with a nonzero network peer and
active network sessions fail before mutation; DirectPlay lookup and unknown
state labels are not ported. Tests run this setup through the original slot
mapping and local-recipient marking, including human order9 and truncated
comms slot counts. The live application must still select this scenario
path from its configuration; it is not the tutorial's `255BF0` preparation
and is not applied to every campaign by default.
`189B40/189BC0` now acknowledge both resident buffers through the original
`198260` wrapper (`198270(0,0)`), set the current turn to zero and clear
the pending synchronization flag. Neither buffer headers, histories,
sequence counters nor shared arena storage are reinitialized. Tests exercise
two successive session exits followed by new submissions, distinguishing
this reset from a fresh constructor. A pending synchronization resource that
needs the unported `1A9BF0` release is rejected before any mutation.
The tutorial's `255BF0` slot-preparation section is ported separately:
it scans the scenario's first nine `19B0` active flags, preserves their
source indices, records orders as source+1 and enables each packed slot.
The first active player whose `1930` flag equals1 is swapped to the front;
other human-like values do not qualify. The application player count is
the number of active header entries, independently of the comms limit.
Slot1 is marked human, subsequent active slots AI and the remaining
comms slots unused through `190EF0`; an empty header leaves setup untouched.
Tests cover sparse and nine-player headers, multiple/no human flags,
preserved unused configuration entries and unsupported-peer failure.
This is not the rest of `255BF0`, campaign world remapping or a complete
application constructor, and is not yet bound to the frontend.
The release linker removes these unreferenced comms entry points; passing
host tests and rebuilding a CDI do not make the Signal Allies UI available.
The campaign resource loader now accepts an explicit Gaia-preserving
permutation through `ps2_campaign_session_load_mapped`. It passes the actual
target-to-source table to `314710/332450`, and chooses each target player's
active flag and civilization from the corresponding source scenario slot.
The existing loader delegates to the same implementation with identity
mapping, preserving current frontend behavior. Sanitized campaign tests
swap players1/2 in Wallace and Joan and compare all unit records, metadata,
diplomacy/stance remapping and civilization bindings against the original
source players across all five campaigns' first scenarios. Duplicate,
missing, out-of-range and moved-Gaia mappings
fail explicitly before scenario selection. Compact maps, application-driven
mapping selection and trigger/gameplay setup remain outside this loader API.
Non-identity resource sessions are marked as having pending player setup;
the live-world constructor explicitly rejects them until the application,
AI and trigger routing are ported, rather than launching an incorrectly
mapped game. Current frontend/RMS sessions retain their existing behavior.
Campaign AI script selection now uses the source scenario's personality
name (`23A280`, header+139C), assigned by `332450` to the player at
`player_map[source]`, rather than inferring a filename from campaign and
target player numbers. The archive lookup lowercases names as `21A3F0`
does; an empty personality name deliberately leaves that player without
an AI script. Missing sources, overlong names and missing named scripts
are diagnosed instead of substituting another script. Tests compile the
real mixed-case Wallace7 name, a different explicitly named archive
script and source2's script at target3, alongside existing AI state
save/restore and live execution checks. Skirmish uses the `randomgame` script.
Scripts and scenarios talk through two arrays shared by all players: effect 10
(`2E1700`/`290270`) sets `D8F160`, read by `event-detected` (`289C50`), and
`set-signal` (`282AF0`) sets `D8ED60`, read by trigger condition 12
(`290250`). Neither is written by `ps2_live_ai_save` yet. `attack-now`
(`2BFA60`) sends `ceil(free soldiers * sn-percent-attack-soldiers / 100)`;
soldier classes come from `2B0D70` and the default 75 from `2A6BB0`. `2B6220`
scales that number by the difficulty selector: 1, 1, 0.75, 0.5 and 0.25, never
below 1. The delays that `2A5170` stores at MainAI+0x1F358 are read nowhere, and
the shipped scripts do not use the attack groups that number 0x68 delays, so the
original has no other wait by difficulty.
`train` and `research` take the building from `2A6540`: one that does neither,
the next after the last that trained (`2A6840`). `2CCF20` refuses research in a
busy building; the port let the order through and `26FC20` restarted it, so a
script that repeats its rule never finished an age. Unknown actions do nothing.
From `PS2_RULES_AI_UNITS` on, `src/ps2_ai_units.c` ports the part of the
tactical loop `2B0230` that moves units: explorers (`2BEA80`, `295440`,
`2A0E40`; villagers `2B1C60`/`2B1EB0`), fishing ships (`2B4F80`), trade
(`2B4DC0`, partner `29B490`), attack groups (`2BFA60`, `1A0F50`, `2A2360`,
`2B3C60`, `2B4580`) that walk with the group code of the human player, and docks
(`284C30`, `296540`). As in the original one ship always explores, so the first
one does not fish until there is another. Its strategic numbers are in
`ai->sn[64..83]`. In older games a soldier with an order counts as grouped, and
all walk to the first enemy object. Kings, wonders and castles are worth more
as targets (`2A17D0`). Not ported: groups `0x6C` and the automatic groups of
`sn-number-attack-groups` (always 0 in the shipped scripts). A dock needs a beach (terrain 2) beside it. The random maps
from before `PS2_RULES_BEACHES` have none: on those every shore will do.
From `PS2_RULES_TRANSPORTS` on, `src/ps2_ai_transport.c` ports the groups that cross
the water. Each transport is a group `0x68` (`2BCA20`). With one free, an attack
group may choose a target across (`2A2360`, `2B4580`); if so it takes the ship and
boards (state `0xB`, `2B3180`), waits for the last ones (`0xD`, `2B33C0`; those that
do not fit make another group, `2AC0A0`), and lands and attacks (`0xE`, `2B3750`)
while the ship goes home. `sn-number-forward-builders` does the same with villagers
(group `0x6B`, `2B25D0`). They land on a beach near the target (`29E360`), and since
`PS2_RULES_MINDS` away from the enemies remembered there and from the last fights
(`29E8C0`, `29EA50`; the original reads both maps out of bounds, here they are around
the target). "Across" is
a union of the zones of the unit joined by water instead of the path of `1DE0C0`.
Exploring groups never sail, in the original either. Boarding meets the ship at a
beach (`34B350`), so on the random maps of the port, which have none, nobody boards.
A save has section 0xAD, with the ship of each group, when some group has one.
Trade itself, for all players, is the action `0x6F` (`363C90`, `271A30`); under
older rules a trader still stops at the first market.
Names and line members (`298880`, `298100`) are in `src/ps2_ai_symbols.h`, taken
from the ELF. `#load-if` symbols follow `28BD90` only with
`rules >= PS2_RULES_START`: a saved game checks the number of rules, so older
ones must load the same script. `check-multi` (`28BD80`) is false.
With `rules >= PS2_RULES_SCRIPTS` each computer has a `ps2_ai_script_t`
(`src/ps2_ai_script.c`) with what the shipped scripts order and ask beyond that:
escrow, tributes, taunts, chat, stances, spies, doctrine, walls, gates, forward
buildings and resigning. In older games those facts stay false or zero and the
actions do nothing, because a save checks the compiled script. Not ported, and
used by no shipped script: `enable-rule`, `disable-rule`, `chat-to-all`,
`set-author-*`, `trace-fact` and the wall and gate facts without escrow.
`set-difficulty-parameter` says how often units keep their distance from who
cannot shoot and step out of the way of missiles (event 0x20F).
`src/ps2_ai_walls.c` finds two perimeters for each computer when a game starts
(`28FE30`, `1D4E70`): four paths of least cost around the town centre, over water
and cliffs where it can, cut into straight pieces. A piece must have been seen
whole before it is built, one site for each tile (`2CDA10`); a gate replaces the
walls under it (`2CD150`, `30FF80`). `src/ps2_ai_defence.c` is the answer to an
attack (`2B66B0`): villagers fight or run by the odds (`2BFE30`), those next to
the town centre go in (`2C22E0`), free soldiers go for the attacker and allied
computers turn against it (`2BF1E0`). Before that, the nearest attack group that
stands together with nothing to do goes for it whole (`2BE250`); explorers, and
groups under way when `sn-ignore-attack-group-under-attack` is set, do not
answer. Soldiers that already fight are left alone. An attack is written down when it
happens and answered in the computer's part of the same step.
`make test-ai-script` runs all this in small games.
`players-building-type-count` counts a rival's buildings on explored tiles
instead of the computer's memory (`2A0950`).
Villagers follow `2B9140`, `2B9B30` and `2BAA20`: the four percentages give how
many each resource should have, and one that carries nothing leaves where there
are too many for the resource that lacks the most. `ai_find_resource` is the
cost of `295A40` without zones, waiting times or the limits per kind from the
script. `ai_task_builders` ports the choice of `2B8E30`. Known differences:
under rules before `PS2_RULES_AI_UNITS` the computers do not explore, so they
know every resource from the start; there is no hunting by group or minimum time on a task (`+AA8`/`+AAC`).
From `PS2_RULES_MINDS` on (`make test-live-minds`):

- Wolves go for the villager they see, or for anyone very close (`2C43E0`, `2C4290`);
  deer run from people and wander near their place (`2C3B90`). Gaia starts as an enemy of
  everybody (`201FC0`), and as the port keeps no map of what it sees, its animals go by
  their radius only.
- The idle carts, cogs and fishing boats of a computer keep away from enemies (`2C79B0`,
  `2C8460`), its king hides, and its villagers run into a town centre, castle or tower
  (`2C5D40`, without the mark `+118`).
- `2B9140`, `2B9B30` and `2BAA20` have the second share-out, the limits per resource
  (`9C`-`9F`) and the cap `05`. The port makes at most eight searches in a turn for each
  computer. `ps2_ai_new_store` is `2C16F0`: a new mill or camp calls those that work for
  it, but not those that fight, build or repair (`2C17D0`). It runs from inside the action
  of the builder, which an order would free: that stopped a game with "invalid
  func_138D10 action list". Boars are hunted by as many as number `CC` says (`2BF550`).
- Resources are compared by zones, and one without a free side is left out instead of
  being marked (`29F9F0`).
- In the scripts `civ-selected` (`289370`) compares the civilization, the random number is
  one for all (`28B330`), what can be trained or researched needs a building that is free
  (`296490`, `2964E0`) and the warships that attack do not defend (`2898E0`).
- A computer remembers what it saw of the others (`297000`: 500 things, the oldest goes
  first): a building on a tile that it explored but does not see is unknown until somebody
  sees it, for the sites, the targets, the trade and `players-building-type-count`. What
  falls out of sight goes on counting until the next count, every five minutes, and what
  nobody has seen for twenty stops counting (`2A07D0`). Each unit of the original tells
  what it sees every four or five seconds (`14BF10`, message `0x20D`); here
  `ps2_ai_units_watch` looks for all of them once a turn. Twelve bytes each, saved.
- `2BE6A0`, room for the meeting places of the groups, never runs: `29B680` calls it for
  the kind of building 0 and `29D8D0` only gives from 1 to 12. The computer does nothing
  with the messages `0x210` and `0x211` either (`2E2510`).

- What a computer notes is only of the classes of `297930`, and it starts a war only
  against somebody whose things it has seen (`2A0A20`). When less than five per cent of
  the map is left to explore, every two minutes what is not in sight is to be explored
  again (`294150`, `295320`).
- It also remembers for a quarter of an hour the buildings that killed something of its own
  (`2A37A0`, called from `195F40` by the player's `vt+11C`), one entry for each building. An
  attack looks for a way around squares as wide as their range (`2A2360`, `1D2DE0`) and
  the group gets it as points on the way (`19CE60`, order `0x1F`); with no such way it
  goes straight, as there (`1DDE40`). The navigation grid closes whole pieces, of up to
  eight tiles (`1D3440`), so what is near the square may be closed too.
- Where to land counts what the owner of the target has around (`29E8C0`) and the last
  fights (`29EA50`). The original puts the corner of those maps on the target and reads
  outside them for the places to one side; the port puts them around it.
- A group of ships that lost one takes the nearest free one (`2BD3E0`), and anything of a
  computer that is hit hurries its first attack, not only the villagers (`2B66B0`).
- The units of a player who loses stay on the map without orders in a game with other
  people or after the first minute (`202830`).
- Whether a unit can walk to a place starts from its edge (`1FE340`, `269190`). Villagers
  and carts that were told to stand do not go back to their place (`2C5F80`, `2C7210`).
- The numbers that no script sets depend on the level and on the kind of map (`2A9950`,
  `2A6FD0`, `2B6220`), `can-sell-commodity` and `can-buy-commodity` leave out what is set
  aside (`2E5980`, `2E59E0`) and the scripts know when more people play (`28BD80`).

From `PS2_RULES_SITES` on, `src/ps2_ai_site.c` chooses where computers build, as
`298900` and `29B680` do: each tile around has points from the ground, the resources
known, the buildings, the last fights and the walls, a place is worth the sum under the
building, and the best one that a villager can reach wins. The original spreads this over
several turns and asks of every place whether the building fits; the port does it at once
and asks only of the best, then of the next. The number of attempts of each item of the
plan (`283A10`, `2848C0`) is not ported: the script asks again. Under the same rules
nobody, the player included, builds on ground too steep for the building or where no tile
of it has been explored (`1C7860`).
`src/ps2_ai_town.c` is what `2B0230` does around the town centre: loads (`2B5A40`), who
is inside (`2C2590`), repairs (`144FE0`), what others build in the town (`2C0BF0`,
`2C19A0`) and where idle soldiers wait (`2C0850`). A villager that runs gives up the
foundation it was at, and for a minute nobody gathers within six tiles (`2A0420`).
Where a unit is in the way the original moves it aside (`284410`, `2B0AF0`); the port
chooses another place.
A save has section 0xAF with the places, the fights and those warnings.
This binds script ownership only; application setup, player references
inside AI rules and trigger routing still require verification before
non-identity gameplay can be enabled.
Its interpreter may assign Gaia gold/stone mines in state 3 while they still
have stock: the native type-10 update transitions their zero-hitpoint masters
from state 2 on the first tick, but kind-5 gather actions can mine them, and
the same holds for berry bushes.
The live trigger evaluator's `300E50` condition13 now checks the original
player+BA6 defeat state2 instead of assuming an empty object list means
defeat. Focused tests cover live players with retained objects, exact
defeat-state matching and diagnosed invalid-player recovery without
executing the trigger's effects. Conditions9 and17 now query the production
player's native research view through `2D33E0`. The original `300E50` jump
table routes them to `3011B0`/`3013F4`, which load the signed low16 research
ID at condition+24 and compare status3/2, respectively. Invalid players or
missing bindings fail diagnostically without consuming the trigger; valid
out-of-range research IDs retain the native status-1 miss. Tests cover
exact status matching, player ownership, signed low16 IDs and binding
recovery. A real queued Loom regression observes the started trigger during
research and the completed trigger only after the native action finishes;
the other player's completed trigger remains pending. Effect 2 follows
`301A90` -> `2D34A0`, reading the technology's signed low16 ID from
effect+`0x30` (`param[9]`) and the target player resolved from `param[7]`.
The grant uses that player's existing native manager, and binding failures
propagate as trigger errors. RMS tests verify the effect changes only the
selected player's real Loom state and master effects, while a distinct invalid
`param[6]` confirms the ID is not read from there. The real Wallace7 AI
simulation and Wallace1/Joan1 live regressions pass with these paths enabled.
The research field adapter now includes the original `2D3310` constructor
and `2D33E0` status query. The constructor copies the definition count into
distinct caller-owned storage, binds the table/player and clears the entire
0x1AC0-byte (428-record) inline state backing whenever count is positive;
count0 preserves it. A nonzero initialization flag invokes the existing
`2D42A0` after construction, including its original mutations and failures.
The MIPS delay slot at `2DC7D8` passes a3=0 from the player constructor;
that caller recalculates later. Tests distinguish the full backing clear
from clearing only count records, preserve a trailing canary, verify that
the copied count does not track subsequent table-count changes, and cover
optional recalculation and status bounds. These borrowed field helpers do
not themselves allocate the live research manager; its native integration
and queued controller/pointer UI are described below.
`2D3150` now decodes the original saved research block with an explicit
saved-game version and consumed byte count. Records contain float progress
and signed status, adding three signed cost deltas at version10.09 and a
signed time delta at version10.45. Older formats retain zero deltas from
the full backing clear. The saved count is independent of the definition
count; subsequent blocks remain unread. Optional reapplication changes each
completed state3 to1, calls the real `2D34A0` and then `2D42A0`, retaining
original engine mutations if a service fails. Count0 skips both clearing
and recalculation, unlike `2D3310`'s optional initialization. Tests cover
all three layouts, two-record ordering, truncation without mutation,
completed effects applied only when requested and the count0 distinction.
This is a research block loader, not complete game/VMU save support.
Its original `2D4540` writer now produces exactly the signed count followed
by 14-byte current-version records, omitting the in-memory reserved word.
It does not down-convert older layouts or write an enclosing save header.
Caller-owned output is preflighted before writes. Tests compare every
serialized byte against the native layout, round-trip two records through
`2D3150`, verify omitted padding and preserve output on insufficient space.
Both codec helpers are also unreferenced and removed from the release;
this verified block codec does not make in-game saving available.
The native `2D4630` percentage query is also ported: status2 divides
progress*100 by definition time plus the saved time delta when positive,
using `123350` and sign-extending its low16 result without clamping to100.
Status3 returns100 without requiring definition storage; other states and
out-of-range IDs return0. Missing required bindings fail diagnostically
without writing the result. Tests cover time adjustments, truncation,
over100/negative progress, nonpositive duration and the completed-state lookup gate.
The queued live research HUD uses this query through `3638E0`.
The original `2D47E0` prerequisite-grant traversal now visits all six
definition prerequisites in source order, recurses only through states0..2
and invokes the actual `2D34A0` after each subtree. Completed or disabled
prerequisites are skipped; the root grant retains the original admission
bypass. Shared prerequisites are applied once after their state becomes3.
Bindings are reloaded between subtrees, and invalid cyclic graphs are
diagnosed rather than overflowing the stack. Tests verify real effect
dispatch order, repeated/disabled prerequisites and cycle rejection.
Missing original effect services still fail with preceding mutations intact;
this traversal does not substitute the live upgrade/queued research backend.
`2D48B0` now grants the requested research, scans each definition's six
direct prerequisites in source order and applies `2D47E0` to matching
dependents, except research408. This is one direct-dependency pass, not a
transitive fixed-point unlock. Tests verify real target/dependent effect
order, repeated prerequisites without repeated effects, an indirect
dependent that becomes available but is not granted, and the408 exclusion.
The first native call retains a0/a1 for `2D34A0`, confirmed in MIPS.
Native combat master copy `1C3220` allocates independent attack/armour
arrays using the full signed16 counts at master+F4/+EA. Genie definitions
now retain complete borrowed four-byte little-endian attribute spans and
their source counts, separately from the existing four-entry summaries.
They also retain displayed reload at master+124, formerly skipped during
archive parsing. These spans share the civilization's owned `unit_data`
lifetime; they are not mutable player copies. Sanitized parser tests extend
a real archive unit to six attack and six armour records, verify the signed
tail records and unchanged summaries, and reject a truncated record.
Only Gaia shares civilization masters. Every non-Gaia player now owns a
master table constructed through the original type10/20/25/30/40/50/60/70/80
initializer chain, including independent damage, attack and armour records.
Loaded graphic/sound references and class capabilities remain bound.
The base `1C5B50` initializer now copies the original scalar/reference
members into a distinct master and fresh caller-owned damage entries.
Unlike upgrade data copy `1C6C20`, it resets base/upgrade IDs to the source
ID, does not mutate the source, and leaves destination class capabilities
and padding untouched. Shared base field copying preserves float bits;
independent entries retain their own padding and loaded-reference keys.
Missing/overlapping storage fails before mutation; zero damage requires no
storage. Caller-owned C storage replaces the `36C8D0` allocator; the derived
initializers and live per-player clone/class installation now call this
adapter. Motion initialization preserves `1C5700`/`1C57C0`, including exact
float bits, zero-period handling and the loaded walking graphic's angles.
Native player upgrade `2E4140` is connected through player vtable+A0.
Its `2056E0` step changes matching objects in main/flag1 lists, preserves
the source master identity, and removes/restores the original counts around
the derived data copy. Cargo accounting brackets that step using the same
main-list snapshot; field views are refreshed after attribute reallocation.
Upgraded arrays have separate ownership from the table's initial slabs.
Combat and HUD use the active master's complete mutable attributes; the
old Genie-summary route remains only for fixtures without native binding.
ASan/UBSan tests cover six-record damage, main/flag1 versus flag4, count
bookkeeping, repeated world creation and real player-vtable upgrades in
Wallace/Juana sessions with proportional HP and player/civilization isolation.
Dreamcast release linkage retains `1C5B50`, `2056E0` and `2E4140`.
The live world now loads and owns the original E[165] definitions and E[166]
effect commands/programs and calls `2D3310` with `initialize=0` for each
player, giving every player independent 428-slot native research state.
The original subsequent `1AEE80` civilization tree is now applied to each
non-Gaia player's native state after construction. Its `e`/`g`/`f` commands
use the original `2D3D80`/`2D3E30` cost/time adjustments and research
disabling. The application+11FD all-technologies option propagates from RMS
settings into the session and skips the tree; new-game game+51E0 starts at
zero as in `304340`. Sanitized Wallace/Juana tests verify 426 definitions,
438 effect programs, 25/28 modified records from the actual civilization
trees, ownership/isolation and clean recreation. RMS tests check both the
all-technologies bypass and restrictions with that option off.
Runtime effect dispatch now borrows each player's actual master table.
Scalar, combat, cost and cargo field views are constructed at the call site;
identity, arrays, counts and capacities are checked again after upgrades,
so no cached view refers to freed combat storage. Availability changes use
the original master+42/+43 lock gate, and opcode3 calls the real `2E4140`
upgrade. Native master set/add/multiply associations at vtable+20/+24/+28
were checked against the original ELF for all nine supported master types;
the base, TRIBE and building object entries were also checked.
Sanitized live tests apply the real Loom22 program to private masters/live
HP without granting research, then apply an attack change after an upgrade
has reallocated the source's combat records, preserving player/civ isolation.
The live player resource slot now calls `2E2A00`, with borrowed per-player
shared-LOS, diplomacy and indirect-mask fields. Effect resource setters use
`2E2950`; additions use `2E2A00`, including income166..169 bookkeeping and
`3330A0` mask recomputation. The live renderer has no original game panel.
Application getters therefore expose absent panels; resource notifications
128/139 follow the verified `2F9F30` app+1468 NULL-panel early return.
A present but unported panel notification is diagnosed, not ignored.
Tests cover add/set effects, shared vision, income, retained mutations on
unsupported panel notification, and private availability/lock behavior.
After all player states and civilization trees are constructed, non-Gaia
players now run the original `2D42A0` recalculation before scenario objects
spawn. Player civilization/state/resources, world/allies, score-event storage
and application flags are bound to their live owners. Application+1209/+120A
retain the original new-application zero defaults; no mapping to the RMS
reveal-map setting is claimed. Native automatic grants and their effects
run in the original recursive order. Wallace/Juana tests verify the initial
Dark Age grant and preservation of tree cost/time/disables. RMS tests check
initial grants/availability and actual tree-disabled technologies bypassed
by all-technologies, not merely an empty initial state.
Kind67 now has a separate live service view, leaving conversion/heal
bindings unchanged. Its original `363670` setter only stores the low8 state;
live update/cancel methods call real
`2D3790`/`2D4110` against the owning player's research state. `2E1980` is the
verified empty cancellation callback. Completion follows `2E1990`'s
absent-AI skip; for scripted AI it follows the `2A6070` chain described
under player168 and queues the AI STOP for the researching building. Application message100 follows its original NULL-panel guards;
message101 has no case in `2F9F30` and takes the original default return.
Present unported panels and a required unbound `332DA0` selector fail
explicitly. The new `make test-rms-sanitize` target checks real Loom
admission/payment, partial timed work, cancellation/refund and completion
through the live action methods, including actual private-master effects
and unsupported-service guards.
The original `363410` constructor now calls `13B740`, creating the real
pooled child list without replacing the slot's bound methods, then stores
kind67, the research ID and notification word. Live begin uses `363590`:
mode0 and a negative research ID leave state/payment untouched; successful
`2D3EA0` admission enters state6, while refusal calls the original player
and owner notifications before state1. An unwritten native failure-stack
word on a location mismatch is initialized only for C safety; its original
`2E1980` recipient is empty. The RMS fixture now uses this constructor and
begin path rather than fabricating an active action or charging manually;
it also checks refusal after completion. Concrete kind67 dispatch
slots are installed after generic initialization so they are not overwritten.
Original `363460` active cleanup is now bound too. MIPS confirms that its
`2D4110` refund argument is1. In a normal world (world+31=0), it cancels the
research and notifies game/player/owner before `13B820` releases references
and the child list; it does not set the action state to1. For a completed
action or a nonzero world+31, it only performs base cleanup. The live world
mirrors the native lifecycle value2 during construction/reset (`32FC40`),
zero after successful setup (`330950`), and2 before release. Pending pooled
research actions are cleaned before their borrowed research/owner storage
is freed, without refunds or notifications during teardown. Sanitized RMS
tests cover active refund, unchanged action state, teardown suppression,
completed cleanup and a live pooled action left for world release.
The original `26FC20` entry now allocates and constructs kind67 before
clearing and submitting to the building's `f12C` list; pool exhaustion
preserves the existing list. The public research API uses native admission
without charging, then submits through this entry: success means queued,
not completed. Required unported world/panel/AI/selector branches are gated
before submission. `26D010` advances the list through the existing live
tick, independently of the training list `f14C`; no second research timer
is added. The new progress query reads its kind67 head and calls `2D4630`,
retaining the native signed16 percentage without artificial clamping.
An empty/non-research list returns0 without changing outputs; missing
list/action bindings are diagnosed. A fresh RMS world checks real queued
payment, duplicate refusal, replacement/refund, pool exhaustion and
completion cleanup. Using supported 100ms ticks, Loom remains pending at
24.9s and completes at25s, changing only the owner's private masters.
The old instant-complete public transaction is removed. Its separate legacy
catalog remains unpopulated, so AI/UI cannot use it. The live controller and
pointer now submit native research through this queue; the full original
application-panel/AI/selector services remain separately gated.
Building availability now uses each player's private master `f42`, just as
training and the scripted AI's `can-build` query do. The villager catalogue
enumerates native building masters with location118, enabled/unlocked bytes,
valid button ids and construction-menu classes. Direct placement uses the
same eligibility before charging or spawning, including `2DEB80`'s master621
town-centre reconstruction exception. Age advancement and civilization/technology
effects update these private bytes through `204290`, so an actual Feudal Age
grant unlocks the Tower (79) and Archer (4) only for the advancing player;
the Archery Range (87) remains unavailable until its other prerequisites
are met. In the seeded RMS fixture, granting Castle Age enables four more
building masters and nine unit masters; Imperial enables two more buildings
without unlocking a new unit directly. Other prerequisites continue to
control the rest. Sanitized tests also disable and re-enable a House through `204290`
and verify both the menu and placement/resource effects.

The command catalogue is now paginated instead of truncated at six choices.
`2DEB80` supplies all eligible masters; `2DE8F0` supplies native state1
technologies with the selected building's research location. Icon/name/button
metadata comes from the original records and effective costs from `2D3880`,
not a second technology catalogue. Research is offered only on idle completed
buildings, and its public API also refuses foundations. An active research
head suppresses production choices; an existing training queue suppresses
new research choices without changing the low-level replacement/refund API.
The six-cell Dreamcast layout uses Y to traverse all pages and X to execute;
the pointer uses the command cells and previous/next arrows. Selection changes
reset navigation, and shrinking catalogues clamp stale pages/cursors. The arrows
and page counter adapt navigation to the existing Dreamcast HUD: this does not
claim to reproduce every PS2 menu layout or its application command pump.
Original `0xC629` research icons and native progress appear in the narrow and
wide object panels. Both devices and host tests use the same list, hit,
navigation and execution helpers.

Building completion now grants native master+176 through `2D34A0`, including
the auto-technologies required by later ages. Completed scenario/runtime
buildings also grant their native prerequisite. Removing the last matching
building in native states1..2 revokes it through `2D3430` and recalculates
admission; another matching building keeps it available. Completed derived
prerequisites are not undone by native recalculation. This enables the Farm, so its
construction stages also bind `270A20` to the live terrain services rather
than failing an otherwise valid world tick. Per-object deferred terrain is
retained while unseen and flushed by `270E30` on visible sprite submission.
The owned, initially empty native overlay sidecar supports priority/dirty
updates without installing fictitious overlay objects. Completion paints
master+174 before granting master+176.
Sanitized RMS tests reach all eight Dark Age buildings in the seeded fixture
exactly once, render different real pages, clamp removed options, and reset
selection. Pointer and Y/X research test insufficient funds, foundations,
location, duplicate refusal, cancellation/refund and original progress panels.
Loom stays pending at24.9s and completes at25s; completing Mill and Lumber Camp
unlocks Feudal admission, which remains pending at129.8s and reaches the native
130s threshold within one100ms tick of floating-point accumulation,
unlocking Tower/Archer only for its owner. Farm painting checks native
construction terrains29/30/31 and the master's actual completed terrain7.

The frame of the view on the minimap (`1A4C00`, `lp_minimap_view`) is a rectangle of the
tiles that fit on the screen by the mean scale of the rows, cut row by row by the diamond.

The public progress wrapper uses
original `3638E0`, including state1's100 result even before a cancelled head
is removed. The original work-query hierarchy is bound: building `26EC90`
checks `f12C` first, then `270900`/`f14C`/`f150` only for a nonzero player
first word, otherwise falls through to `2794A0`/`fCC`. Only the production
branch clears the optional flag. Type70 units also use `2794A0`.
`347880` delegates research/training percentages; `347810` delegates the
three transform kinds. Training state10 also reports100. Native short
wrapping and percentages above100 are retained, not clamped. Missing
bindings are diagnosed at their call positions. Original ELF entries at
building4DC2D0 and TRIBE4DC670 confirm work-query and `1392B0` behavior
getters: the building no longer forces a present `fC8` slot toNULL.
Its reservation prerequisites `2E4240`/`2E44A0`/`2E4580` are now ported.
The collector retains existing signed16 totals and sums private type70/80
master costs (including unpaid slots), or calls native `2D3880` for research
costs and civilization/resource modifiers. Unsupported currencies are skipped.
The four reservation floats at player+3C..48 are separate from the wallet;
`201FC0` initializes them to zero. MIPS verifies the wrapper's four zeroed
stack shorts, signed loads and float32 add/subtract: Ghidra's apparent0.0
operations are not the actual behavior. Every live player borrows its own
native research view. Tests cover duplicate currencies, signed wrapping and
aliased totals, effective research costs, negative unmatched release and
errors without wallet/payment mutations. Real RMS Loom checks that its
reservation matches the later queued charge without starting research.
Original actor sender `2D0FB0` now constructs the zero-padded16-byte command101
packet, sign-extending the native short object ID, storing owner/tech and
notification-1. It calls `19E680` before reserving costs and marking1000.
Explicit sender `2D1070` shares the packet encoder but preserves the full
object/notification words and the supplied player. Negative objects are an
original no-op even without bindings; absent positive objects still submit
and reserve, with lookup/optional flag only after reservation. Tests verify
full-width ID/notification bytes, missing-object refusal without payment,
negative object no-op, invalid bindings without submission, and present-object
admission with full notification in the action but signed16 feedback in `fC8`.
Player caller `2DF460` now reads the actual borrowed `selection.primary`
(`CA8`) and delegates only for type80. Empty or non-building primary returns0;
it does not search the item list for a substitute. Its1 means the selection
was handled, not that the receiver admitted research. RMS tests send through
this caller and verify the later state refusal releases its reservation/flag.
Receiver `2CCF20` releases reservations before object lookup and flag clear,
then checks building type/state2, native research state1/location and work
kinds67/66/7B/7C/7D before `26FC20`. Successful submission updates the actual
optional behavior slot through `1471B0`/`14BD90`; refusal uses the real
player170 callback. Unsupported world/panel/AI/selector services remain
explicitly gated before action submission. The low-level queue API is not
a substitute for this receiver.
Sanitized RMS tests exercise actual sender/buffer/comms/poll/receiver bytes,
short packet rejection without mutations, state/location/busy refusals,
pool exhaustion, present-slot feedback, timed completion and completed-tech
refusal. Repeated101 packets are NOT duplicate-filtered (`19E680` filters
only0..3): each reserves pending costs, the first begins research, and the
second refuses while releasing its own reservation without double payment.
Work-query tests cover native priorities, optional-flag behavior, completed
states, over100 and signed16 wrapping; the real Loom head reports0/99.
The sender/receiver still have no controller command-pump caller and may be
garbage-collected from release. The live research UI submits locally through
native admission and `26FC20`; it does not complete the original
application/comms lifecycle.
Training prerequisites now include original `2E01E0` affordability and
`2E03F0` payment. The former checks all three cost slots regardless of paid
flag, uses the optional building `f1A0` master for the check, and calculates
population from resources11/4/32/80. Optional flags subtract the separate
3C/4C pending banks for currencies0..3; the failure word starts atFFFF.
The latter's MIPS explicitly forwards NULL/skip-population/0/0 to that check,
then directly debits the ORIGINAL master's paid slots without204160
bookkeeping. Repeated currencies are checked per-slot, not aggregated;
an alternate master or repeated costs may therefore allow a negative wallet,
as in the original. Focused tests cover population thresholds/failure codes,
pending banks, paid versus checked slots, alternate masters and direct debit.
The actual kind66 non-prepaid callback `live_func_2E03F0` now uses that
payment leaf, rather than the former check-only substitute. RMS tests verify
its real private villager cost is debited without4C bookkeeping and restored
by the native refund. Legacy frontend training/construction keep a separately
named read-only check until their migration, avoiding an unintended double
charge at their existing manual payment sites.
Original queue submission `26FCC0` now caps total15, reduces an unaffordable
request until it can pay, reserves `quantity*-storage4` in resource80 through
owner7C(mode0), grows the array by15 and merges only the last matching entry.
Tests cover partial payment, cap/full notification, zero-quantity array growth,
full-word65537 payment/reservation with native short/byte count1, and retained
payment on a later binding error. Its shared production view is used only for
the full-queue game84 notification; no default or fake handler is installed.
Command100 now has the explicit sender `2D0EC0` and receiver `2CCCE0`.
Its16-byte transport shares the research packet encoder but reserves/releases
unit costs in mode0. The receiver clears1000, looks up the real owner's private
master, checks type80/state2/availability/training location and the original
work kinds, then calls `26FCC0` and optional behavior feedback620.
Both TRIBE tables `4DDE20` and `4DDC90` resolve player164 to `2E1920`;
the ELF body is exactly `jr ra / nop`. That genuine empty refusal method is
now bound for command100 and kind66, not replaced by a synthetic notification.
The receiver deliberately returns1 for original gate admission even when
payment is refused or the queue is full; callers must not interpret it as an
enqueue guarantee. RMS tests cover transport, reservation release, missing
objects, state/availability/location/research-work refusals, repeated commands,
private debit/merge/population80, signed16 feedback and this admission distinction.
The receiver's native game84 path follows MIPS `2F9F30:2FBE98` through its
vtable48 `2FC2D0`: text3088 is skipped for a non-current native world98 player
or an absent app1468 panel, before any sound/text access. A present active-player
panel fails explicitly until those services are ported. A caller-supplied
production view must provide its real game84 callback; neither path uses the
legacy no-op. Tests distinguish missing callbacks, absent/present panels and
the native current-player guard. Native AI training lifecycle, game-panel integration,
the selection caller and original building/UnitAI work coherence still need
integration. A human `f14C` producer must not simply be moved to `fCC`: existing
`270660` can create/update `f14C` for either player type, while its work-query
gate treats a human `fCC` kind66 specially. The menu/pump remains unbound.
The native AI acceptance leaves `2A6750`/`2A6840` now use actual ten-entry
`1F380..1F3A4` storage on each AI player. The original constructor initializes
all entries to-1; the classifier has nine explicit master categories and a
shared category0 for everything else. Acceptance records the signed low16
building object ID in each32-bit cache word, preserving negative IDs.
No production or tactical service is started by this writer, and incomplete
AI training/completion remains gated at the live receiver.
The type70 master placement override `2D7F90` is now ported separately
from base `1C7860`, including its second tile-object pass, class filter,
and mode7 collision result9 via the original `278990` callback contract.
Mode7 uses the editor's selected master at game40C, not a diplomatic
player selector. The garrison query `278990` and its private-master task
scan `314550` are ported: MIPS queries task(3,20) for class20 and task(3,3)
for ordinary buildings, with the original health threshold, redirected
building/class mask and low-byte vtE0 result. Tests distinguish the two
task pairs, strict20% threshold and vtE0 result0x101 versus0x102.
The live producer now calls original `271B40` with mutable owner-private
master metadata, actual world68 costs and the real map/object plane.
Its eight-direction approximation and unconditional spare exit are gone.
RMS tests check a real exit, an all-blocked cost row returning0 without
changing outputs, renamed private-master identity and rejection of a
foreign copied master. Unsafe native geometry fails before the scan.
Human/headless training completion is now exercised through the real
`270660` producer and world tick: no birth before the25s threshold,
then a registered live unit using the owner's private83/293 master
selected by original `35E220` RNG. Tests verify the real exit, queue
cleanup and release of the active population reservation. An all-blocked
exit enters retry state0xA, reaches player118 through game44 0x68 and
gives birth on a later retry once the exit is free. The active-panel and
AI completion branches remain uncovered.
The editor selector and garrison-capacity vtE0 remain unbound; mode7
collisions requiring them still fail explicitly. Player168 is verified as
`2E1930` in both TRIBE tables: absent player1B6C really skips completion
work, whereas an AI dispatches `2A6070`/`2B6180`. The live binding
preserves the absent-AI branch. The AI branch was resolved from
`build/disc/AGE2.ELF` (the boot ELF lacks these tables):
`2A6070(ai, building)` calls `2B6180(ai+0x1E374)`, which returns via the
empty `1454C0` for object-1 and otherwise runs the `2BBCD0` TacAI
bookkeeping and `2B9770(tacai, object, 100)`. That calls player vt+0x38,
which is `202D00` in both `4DDE20` and `4DDC90`; it queues a `19EF50`
opcode-0x0A AI order (player BA0, object, order0x2C2, target-1, 0xFF,
priority100, immediate) into the world70 command manager. The object is
the *producing building* (`35DDD0` passes owner+0x24 as a2), so the AI
stops its own trainer/researcher. The port queues that STOP in
`w->ai_stop_objects` (capacity 64, overflow is a `live_error`) and
`ps2_live_world_flush_ai_orders` executes it right after the object
update registry tick, before autocombat, triggers and the AI tick,
standing in for the command turn. Execution follows `19C590`
(`26A420(obj)`, owner check obj+8 BA0 == player BA0) and `202D60`, which
calls behavior vt1C as `147A50(state, number, 0x2C2, -1, immediate1,
save0, word100, {-1×4})`. `147A50` (owner state>=3 → 0; immediate0 →
`150920` push with front=save) ends in `14CAC0(f3C, 0)`, whose 0x491100
jump table is ported for 0x2C2 (STOP → vt5C) and 0x2D8; empty table
entries return 0 and other orders fail with a "subtype vt not ported"
diagnostic. Behavior vt5C is now the real `149E30`, which calls object
vt1AC: `13B640` (master type <70 → 0) or `197A90` (`138D10` clears the
fCC action queue and state2 restores the standing graphic). The
`2BBCD0` TacAI bookkeeping is not modelled. `1471F0` now drains pending
f3C orders through vtD8 (`14CAC0`) after its event queue when vt+1D8
reports no active action, f44[2] is -1 and the last event result is not
0xD. The original vt+1D8 checks fCC for units and fCC/f14C for buildings;
unsupported queued orders fail explicitly rather than disappearing.
Its remaining pre/post task bookkeeping is not ported. Behavior vt1C
(k7C 0x2BC, core_b 0x2BD with immediate0) still uses `147BD0`:
switching those callers to `147A50` would now drain 0x2BC/0x2BD through
`14CAC0`, whose subtype handlers remain unported.
`149EE0` (behavior vt68, called by `2C4A80` with a1=1) follows the
original and reaches object vt+0x180 `276120`, ported with its retarget
and `13AE00` creation paths. Before the AI branch was handled, every
AI-trained unit or AI research completion aborted the world tick, which
returned campaign/RMS games to the main menu. RMS regressions train an AI
villager to birth and check that a queued STOP clears a moving AI
villager's actions and f44 targets.
The single-player lobby's Other Players setting supports two or three AI
opponents (three or four total players), each with its own civilization,
technology states and compiled script state. This is not network or multiple
human-player support. RMS startup now rejects out-of-range player counts
instead of silently substituting two, and aborts with a diagnostic if any
initial object or required AI fails to load; campaign optional-AI behavior
is unchanged. Regressions exercise three and four players in Random Map,
Regicide and Death Match for 60 simulated seconds, observe a trained villager
born for every AI, check independent AI state and score slots, and verify that
conquest does not finish until the last opposing player is defeated. The
frontend test configures the fourth civilization and checks four-player
launch/restart. Missing or malformed E[4] and invalid initial-object data are
tested as startup failures. The player count is changed in the Settings
dialog's Other Players row (values 1–3 other players, as in the original `385710`
list); lobby rows above that count stay Closed. Team and color settings retain
their existing limitations.
The producer's game44 callback now follows the verified `2F9F30` dispatch:
event103 has no case, and event102 skips before lookup/effects for a
non-current world98 player or absent app1468 panel. An active panel is
diagnosed until its notification services are ported. Event104 now
follows case0x68: `332E60(t0 producer id)` precedes the world98/app1468 gate, an
active current-player panel (sound/248840/3074B0) is diagnosed, and the
owner's player118 `2E2050` call is unconditional with
`(num,num,0x68,(short)id,0,0)`; a missing object is diagnosed. `2E2050`
now emits game vt48 `2FC2D0` texts0xBC0/0xBBF/0xBC3 for events
0x206/0x207/0x20C(0x267), keeps the0x212/0x201 alert list, and runs the
common tail for every event: `1AAB30` seed, `1E9130` clearing the
`A801D0` controller bounds, vt184 `2E2510` only with player1B6C, then
`1AAB70(seed)`. Game vt48 is bound to the same `2FC2D0` gate (skip for
a non-current player or absent panel, diagnose an active panel) instead
of a no-op. `2E2510`'s filter (listed events or a sender with vt164
behavior) is ported; its tactical-AI receivers are not, so effect events
for AI players are counted in `unported_ai_notifications` instead of
aborting the world update. RMS tests cover the RNG restore, cleared
bounds, human/AI owners, missing objects and panel diagnostics.
The remaining panel/AI services, human/UnitAI work coherence and
frontend training caller are not enabled by this search.
Live play binds the kind0x78 factory's `2FEAA0` to game+0x119C as set by
TRIBE world vt+0x44 `3145E0` after the scenario load: map width
0xFF/0xF0->5, 0xDC->4, 200->3, 0xA8->2, 0x90->1, 0x78->0, otherwise3.
`365FA0` previously failed on campaigns that create that action at load.
Live object registration now follows `263A30`: a pool-type10 object with
hitpoints >0 sets flag1 and a type25 master sets flag4 before player vt110,
selecting the player+0x80/+0x8C lists. The capacities follow `202770`:
gaia 1000/4000/10 and other players 800/10/200 for main/flag1/flag4.
`1EBAA0` returns-1 for a full list without diagnostics; `2077B0` still
performs the registry add, and `263A30`/`2E14C0` keep the-1 index and
continue. `ps2_object_player_add_skipped` distinguishes that original skip
from errors at each caller. Previously every gaia tree used the main list,
which overflowed on large campaign maps and aborted spawns. The scripted-AI
villager tasking now scans gaia main and flag1 lists. Type25 pool slots carry
the live unit class at pool reset, since `1C48C0` dispatches vt+2DC on the
reserved slot without constructing it.
The lookup leaf `2A6890` uses that same storage and the real `332E60` registry
query. MIPS explicitly returns NULL before owner/world access for a-1 cache;
negative IDs retain the underlying lookup's NULL result. Tests also cover
real object lookup, stale IDs and diagnosed invalid categories/registries.
The internal `A2AI` section now writes version2 with those ten32-bit values;
version1 remains readable with its absent cache reset to the original
constructor state. Both versions validate the whole section before mutation.
Tests cover actual category writes/overwrites, signed16 ID storage, invalid
bindings, cache persistence, legacy version1 restoration and atomic rejection
of an out-of-range cached ID even with a valid CRC. This internal section is
still not a playable PS2 save or VMU integration.
The 16 MiB budget is described under [Dreamcast memory](#dreamcast-memory).
Tests exercise both selection routes, replacement, boundary/full-size arena
wrap, contributor history and a queued original Signal packet reaching the
live receiver without effects during insertion. The explicit comms field
adapter now ports offline `18A840` submission and `18A780` polling. MIPS of
`18A810` moves its fourth argument into the contributor register and passes
zero for the route/context word; this still updates contributor history.
Polling uses slot order for state3 or offline, exact-turn order otherwise,
and saves the supplied world timestamp even when there is no packet. MIPS
verifies that its own size temporary starts at1, unlike a direct `1986A0`
call whose zero incoming size is preserved.
Unsigned delivery-turn wrap is preserved without signed C overflow.
The `18F910`/`1898B0` network send branch is not ported and fails explicitly;
it never silently falls back to offline submission.
`19E680` now has a separate explicit command-manager view with native
last-packet ownership and the real `2261C0` clock callback. It flushes
`19EF50`'s 200-entry construction list through `19EFF0` before submission.
Adjacent matching records form a run; the last record supplies the 40-byte
header, while runs larger than one append all original object IDs in order.
The comparison deliberately ignores the sender byte and object ID, compares
float values (signed zeros match, NaNs do not), and preserves untouched
padding. Master700/729 forces the fourth float to zero. The shared native
flush guard prevents recursive flushing without discarding pending records.
`19E5F0`/`19E540` filter only opcodes0..3 under the signed, wrapping
elapsed-time `<500` gate. Stop compares its ordered object IDs; the other
three compare target, count, coordinates converted by existing `123350`
and narrowed to native shorts, and ordered IDs. Duplicate packets still
replace/free the previous owned packet and refresh its clock. Signal73 is
always queued. Bad lengths, missing bindings, allocation and network failures
are diagnosed; ownership remains with the caller on failure. If a flush fails
after committing a run, only its uncommitted suffix remains for retry.
Sanitized tests verify the original bytes/grouping, all 200 pending slots,
duplicate threshold and clock wrap, ownership, failed-prefix recovery, and
`19E680 -> 18A810 -> 18A780` delivering a Signal packet to the live receiver.
These primitives still do not bind the application's actual comms scheduler
and chat state or enable the Signal UI. Host fixtures exercise them explicitly;
the release linker strips unreferenced helpers until the real app calls are
connected.
The sender's live app/chat binding, mode-`0x88` cursor,
and targeting remain unconnected. The `32E6B0` / `32E820` command-marker ring
now emits the actual `B91` / `B92` graphics through the existing `260AB0`
factory and `260E50`'s table guards. It retains ten entries, wraps and clears
only active slots whose current graphic ID still matches the stored ID.
The native graphic view now retains `261920`'s serialized ID at `+0x34`,
not an inferred pointer identity or table index.
`B91` uses SLP 3405, kind 4, rather than a self-contained kind-3 sprite.
The renderer now follows `223FF0`'s resource-195 upload: a 1024-wide packed
4-bit atlas with per-frame LUTs. `31E110` preserves the first eight LUT colours,
remaps team colours only in entries 8..13, and makes entries 14/15 transparent.
The atlas is read in bands of 32 rows (16 KB) that the live renderer keeps in its
least-recently-used cache; malformed rectangles,
LUTs and truncated atlas data fail explicitly.
Flags are `0x22` (`B91`) or `0x23` (`B92`), ORed with the low byte of
caller flags. The real clock is already supplied by the Dreamcast front end;
the adapter does not install a fallback. Tests exercise original `B91` pixels
and clock-based expiry, wrap, recycled slots and native coordinate clamping.
The separate `32E640` timer-2 refresh and complete signal targeting remain
pending; this backend alone does not enable shortcut 19.
`2E2EF0` returns cursor frame 10
for mode `0x88`; its other output is string ID `E85` (plus 200 for the
alternate controller layout), not a pointer into player data.
The `307640` event pulse now follows the original six radius/palette phases
and expires at 2400 real-time milliseconds. It draws the double outline with
the native panel-edge clipping, between Gaia and player markers. `3074B0`
records and refreshes its timestamp from the front end's unscaled panel clock,
not the simulated game clock. Tests compare every pulse pixel at all phase
boundaries, a clipped corner, refresh and unsigned clock wrap. The complete mode filters still need their own port; this does not make
Signal Allies a complete enabled command.
The native `1A2DC0` / `1A2EF0` 99-row matrix and `1A4960` / `1A5010`
projection/picking are now implemented separately. MIPS verifies that
`+0x164` is a float stride (`SWC1`), not Ghidra's integer cast. Selected
diagonals retain native accumulation, missing diagonals copy their predecessor,
and repeated diagonals overwrite the earlier row. Picking returns sampled tile
centres, not normalized coordinates. The live minimap now uses that matrix
for terrain, object/event markers and picking together. Terrain rasterization
uses `1A3CC0`'s selected diagonals and fractional-cell gate, not the inverse
mouse sampler; cell extents use the native ceiling widths/heights. Geometry is
cached per minimap dimensions rather than rebuilt per object. The old normalized
projection is removed. Tests verify every scanline pixel of the native diamond
and preserve the viewport overlay. The terrain colour table, full mode filters,
and complete original viewport-box logic still remain to be ported.
An out-of-map sample from the native rectangular-map algorithm is diagnosed
instead of allowing an unsafe subsequent map access.
Handlers 15..17 are under "Help, statistics and old messages". The game-screen hotkey dispatcher
(`2460D0`) is under "Keyboard". The 2E2050 codes
`0x206/0x207/0x20C` and its AI forwarding are not ported either.
`2E7650` is a command button state/hover handler, not a cost-hover renderer.
The `2091A0` call on the panel toggle changes the `0xAD` button from atlas
frame 2 to frame 0 and back; it does not operate on the minimap.
The sixth argument `-16` of the HP text call `225980` reaches `22500` as
an unsigned `0xFFFFFF00` width threshold, larger than its 16-bit measured
line width, so it does not wrap the HP label.
Not ported: command cost hover, the
conversion/repair row, the `2EB3A0` mode, garrison/queue cell actions and
their pressed/hovered artwork, and the debug stat dump. Research commands and
progress now use the native queued backend described above; complete game/VMU
save support remains separate.
The original `211E90` UI text object clears 512 bytes and copies at most
511 source bytes for Display Instructions; its live slot now applies that
limit before normalizing line breaks. Chat history remains independent and
is not subject to this instruction-widget limit. The regression checks a
511-byte boundary with a trailing carriage return.
Trigger effect 5 now follows `301A90` -> `2E5B30` for its resource transfer:
parameter 1 is the amount and parameter 2 the resource (not 0 and 1);
the donor's available balance caps the transfer. With the original zero-tax
argument, the live player resource service also updates the donor/recipient
tribute counters (`0x35`, `0xAF`, `0xAB` and the player-specific slots).
The original notification/network callbacks after those counters remain
unported. Lock/Unlock Gate still requires the gate object's virtual method.
The native effect executor `301A90` resolves targets through `302350`, then
dispatches both effects through object vtable slot `+0x390`: Unlock Gate calls
the slot with the object, while Lock Gate also passes `1`. The native gate
interaction path `2D0160` reads slot `+0x38C` and writes the inverse value
through `+0x390`. The live object vtables do not yet bind these gate-specific
methods, so the effects remain unimplemented rather than mutating guessed
object fields.
Trigger condition 2 (Bring Object to Object) now follows original evaluator
`300E50`: it truncates each coordinate difference toward zero and checks
both axes against the sum of the two objects' master `size_x` values,
truncated toward zero, plus two. It is a square proximity test, not the
previous fixed-radius Euclidean test. The regression uses two scenario-ID
objects from Wallace's first scenario and checks both the diagonal inside
and an x-coordinate outside that boundary. Neither proximity condition
adds a state gate when an object still resolves in the scenario registry.
Condition 1 (Bring Object to Area) now also follows `300E50` for rectangle
coordinates: each object coordinate is truncated toward zero and compared
against the four supplied boundaries in their original order. Negative or
reversed boundaries are not silently treated as an unlimited/normalized
rectangle; a still-registered object's state does not add a separate gate.
These cases are exercised by the Wallace object regression. Object-count
areas use a separate search routine described below.
Conditions 3/4/5 also compare their original count threshold directly,
including zero and negative values. The previous positive-count default and
zero floor changed the meaning of empty-object checks; the regression checks
zero targets against zero and negative thresholds.
Original object search `1EC7B0` counts state-2 objects in both player lists
`+0x74` and `+0x80`; its area gate is enabled by the first x bound, truncates
object coordinates toward zero and does not reorder the bounds. The trigger
counter now follows those rules; the isolated regression covers the
secondary list, a non-active state and
a fractional negative coordinate. With no unit-ID or class filter, the
native search also includes state-2 eyecandy instead of imposing an
unrequested type floor. The remaining native category filter has not been
claimed equivalent to the port's unit-type filter.
Automatic effect target resolution (`302350`) also searches both state-2
lists with that rectangle rule. It uses effect parameter 6 as master ID and
parameter 20 as class, without applying the old parameter-21 unit-type
filter when either is specified. The effect regression covers the secondary
list, a fractional negative coordinate, class precedence and reversed
bounds. Explicit scenario-ID target selection remains a separate path;
the category-only fallback is not yet certified equivalent to `1EC7B0`.
The original `303240` Activate/Deactivate Trigger changes state without
clearing the trigger's elapsed timer (`302E00`); the live timer now pauses
while disabled, resumes on reactivation and ignores repeated activations.
It resets after firing, as in the original. A focused regression checks
one second accrued before a long pause and another after reactivation.
Effects execute before a one-shot trigger is completed/reset, so an effect
trying to activate its own already-active trigger cannot accidentally
re-enable it. The regression also checks that a looping trigger which
deactivates itself starts a fresh timer when another trigger reactivates it.

The original trigger save block is now readable and writable through
`ps2_scn_triggers_decode`/`ps2_scn_triggers_encode` in
`src/ps2_trigger_save.c`: system `303640`, trigger `302BE0`, effect
`301970` and condition `300DE0`. Serialization is explicit little endian,
never a dump of host structs or pointers. It includes version/flags,
descriptions, names, conditions, all 16/23 parameters, effects, selected
scenario IDs, sound/text strings and all three order arrays. NULL strings
remain distinct from empty strings. The bounded decoder checks lengths,
available bytes and order permutations, releases partial allocations and
leaves an existing destination unchanged on failure. Short parameter arrays
retain the original -1 defaults; extra parameters are skipped as before.
Scenario loading uses this same decoder, rather than a second unbounded
trigger parser. An invalid trigger block now fails the load and releases
the partially built scenario world.

`ps2_triggers_save` captures the live states and elapsed seconds without
changing the borrowed scenario template. `ps2_triggers_restore` requires
identical trigger definitions, rejects trailing data, invalid states and
negative elapsed seconds, and atomically replaces only trigger runtime
buffers. States are the original 0 disabled, 1 active, 2 completed and
3 error: only state 1 evaluates. Initialization also honors the original
saved `f38` seconds. These seconds remain separate from the millisecond
clock, so the full nonnegative int32-second range does not overflow a
32-bit millisecond conversion. Saving uses whole seconds and restoring
resets the evaluation fraction, as the original block has no fractional
time field. The port's existing 250-ms evaluator is otherwise unchanged.
Activating a completed/error trigger explicitly can enable it again;
loading it does not silently convert either state to active.

Tests compare encoded blocks byte for byte with the original tails of
all 31 campaign scenarios, not only against the new decoder. A hand-built
binary fixture covers layout, strings, signed values and selected IDs.
Corruption/truncation tests preserve existing destinations. The live-world
test writes a temporary file, releases the runtime, reads/restores it at
a different world-clock time and checks active/paused timers, completed
and error states, incompatible definitions, int32-second limits and
world-clock wrap. This is a **trigger subsystem save**, not a playable
save-game implementation: objects, actions, player state/resources, map,
RNG, AI and UI restoration are still missing. Full save/load/delete
actions in the Memory menu remain blocked. VMU persistence still stores
campaign progress only; no trigger-only file is offered as a full game save.

The next independent section, `ps2_live_economy_save`/
`ps2_live_economy_restore` in `src/ps2_live_economy.c`, stores all 256
binary32 player resource balances for every live player, in a small,
explicitly little-endian DC format (`A2ER` v1). It records the campaign
resource, scenario index, map dimensions, player count and CRC-32. The
reader rejects incompatible sessions, changed length/checksum and
non-finite balances before writing any live balance; the original
scenario template is not modified. A temporary-file test saves both
Wallace's and Joan's actual nine-player economy, changes live balances,
loads them again and verifies corruption and incompatibility leave the
running economy intact. This is **not** the PS2 whole-game save format,
and is deliberately not exposed on the Memory menu or stored on VMU.
Live-world construction now allocates its own copy of the scenario map's
tiles (up to 200x200 x 28 bytes) and releases them with the world. This
prevents terrain changes and occupancy metadata from contaminating the
source scenario, particularly between attempts or restarts. Allocation
failure is reported; the extra Dreamcast heap requirement remains
unmeasured on real hardware. `ps2_live_terrain_save`/
`ps2_live_terrain_restore` in `src/ps2_live_terrain_save.c` preserve the
mutable terrain-type plane in a separate `A2TM` v1 section, tied to the
campaign resource, scenario index and map dimensions and protected by
CRC-32. Restore rejects unknown terrain IDs before mutation, preserves
obstruction occupancy while refreshing terrain classes, rebuilds
navigation caches, invalidates the regional connectivity cache and
resets every live object's regional lookup index before marking the map
dirty. Regional queries regenerate their real cost-profile records on
the next access instead of retaining pre-load connectivity. A cache-refresh error is
reported and attempts to roll back the terrain and caches; a second
failure during rollback is also reported. File roundtrips and rejected
corrupt/incompatible saves are exercised in real Wallace and Joan worlds.
Elevation, footprint/occupancy fields, player visibility/exploration and
terrain-population side effects on objects are **not** saved by this
section. Visibility counts and the shared fog plane depend on the
current objects; restoring them before objects and their queues/indices
are rebuilt could create incoherent line of sight. Objects, behavior/
action queues, technology, AI and world-clock-derived services still
have interlinked ownership. Rebuilding their serialized state and
derived indices must precede enabling Save/Load/Delete Game; these
sections remain internal and are not written to VMU as a playable save.
`ps2_live_object_manifest_save`/`ps2_live_object_manifest_verify` add a
DC-only `A2OM` v2 guard for later object-dependent sections: ordered registry
slots through the highest occupied ID (including holes), IDs, player/master
identity, type, state, heading, flags, position,
health and angle are compared against the still-live world, with scenario,
map, player count and CRC checks. Verification is read-only and refuses
changed objects or malformed input; it does **not** serialize object actions,
rebuild objects, save visibility or enable loading games. Before restoring
fog in a different world, the objects and their dependencies must be fully
restored and this guard must pass. The manifest is not a VMU save format.
An internal `A2VS` v1 section in `ps2_live_visibility_save.c` now roundtrips
the shared fog-word plane, each player's active count buffer, explored total,
fog masks, and both pending exploration queues. It embeds the object manifest
and requires identical object state and diplomacy/relations before changing
the destination. Length, CRC, queue bounds, per-player fog-count/plane
coherence (unexplored, explored-only and visible), explored totals and
allocation are checked before any writes. Serialization refuses inconsistent
fog state as well. Worlds with a separate AI exploration grid are rejected rather
than silently dropping that grid. This section is intentionally not exposed
as a game save: it still cannot recreate missing units, action queues, AI
state, explored-object indices or other object-dependent services. It can be
larger than a VMU save and is not written to VMU.
The optional `A2VZ` v1 wrapper uses bounded byte-run encoding of the complete
`A2VS` section; decoding checks its outer checksum, declared lengths and
maximum possible map/player size before passing it through the same inner
validation and restore. Actual live tests measure Wallace scenario 1 at
247,512 bytes raw / 64,773 bytes packed, and Joan scenario 1 at 477,416 raw /
254,853 packed after building LOS and annex initialization were corrected.
Thus compression does **not** make a complete game save fit
on a single VMU, especially with other sections and objects still missing.
No VMU write is attempted.
The internal `A2CK` v1 section in `ps2_live_clock_save.c` preserves the
world clock, tick count, trigger and auto-combat accumulators, instruction
timer, AI rotation/time counters, last step, sound random word and the
original shared libc RNG state. Restore validates the scenario/map and CRC
before changing anything, then synchronizes the registry, motion, effects
and sound-emission timestamps/random views with the restored clock. It
does not save per-AI script timers, object/action timers, effects themselves
or a complete playable world. Trigger time offsets must be restored against
the saved world clock; the trigger loader currently resets its accumulator,
so a future whole-world loader must order/reapply these sections explicitly.
This section is not written to VMU.
The internal `A2AI` v1 section in `ps2_live_ai_save.c` preserves per-player
compiled AI mutable state (disabled rules, goals, strategic numbers, timer
enables/deadlines, last random result and economy accumulator). It includes
and verifies the complete immutable rule/node/action program and script name
before applying any runtime state; incompatible or corrupt programs are
rejected atomically. The real Wallace scenario 7 AI and a separate compiled
skirmish script are covered by the AI tests. AI state is still only one
subsystem of a future whole-world loader and is not exposed as a VMU save.
The internal `A2UI` v1 section in `ps2_live_ui_save.c` preserves the three
instruction slots, transient chat text, outcome/camera request and the
51-entry message history in chronological order. Restore validates bounded
terminated strings, scenario identity, checksum and all allocations before
replacing any live text or message, and re-canonicalizes the circular history
to start at zero. Its chat expiry timer lives in the separate clock section;
audio notifications, selection and the menu/dialog frontend are not saved.
This is not a complete or VMU-exposed game save.
The internal `A2HP` v2 section in `ps2_live_vitals_save.c` is the first
limited object-state restore: it records health and building construction
alongside the complete object manifest, through the highest occupied ID
rather than stopping at the live object count. Both v2 formats reject the
older incomplete snapshots. Before changing any object it
requires the same registry slots, identities, positions, types, states,
angles and flags; changed health is refused on objects with damage-graphic
transitions, and changed construction is accepted only for an unfinished
building that stays in state 0. This preserves current spatial, damage
graphics and lifecycle services rather than silently rebuilding them.
Unchanged zero-hitpoint native objects are valid snapshots; lowering a live
object's health below one is still refused because it changes its lifecycle.
It cannot bring back destroyed units, create newly spawned units, alter
ownership, move objects or restore actions/production; the menu remains
blocked. Tests restore valid health/progress and reject changed roster,
corruption and unsafe visual damage transitions.
The internal `A2IX` v1 section in `ps2_live_index_save.c` preserves the
per-player explored-object index: category gates, ordered IDs and packed tile/
query data, including duplicate or stale-but-in-range entries. It embeds the
object manifest and verifies registry identity, capacities, counts, record IDs,
length and checksum before allocating any missing category backing and
committing all players. The real Wallace and Joan worlds test file roundtrips
and rejection of corrupt or incompatible records without partial changes.
It cannot reconstruct objects, fix their actions or make a VMU game save.
The internal `A2PL` v1 section in `ps2_live_player_lists_save.c` preserves
the order, category and frozen gate of all three object lists per player,
using registry IDs rather than pointers. It embeds the complete object
manifest and checks every listed ID, owner, flag-selected list, uniqueness,
capacity and full roster coverage before changing any list or object's
`player_index`. The restored destination must already contain the identical
objects; this does not restore object memory, list-related player counts or
action state and is not exposed as a VMU game save.
The internal `A2RP` v1 section in `ps2_live_rally_save.c` preserves building
rally enable flags, coordinates, target IDs and target master IDs for the
same live object roster. It validates all records and the embedded object
manifest before applying any settings; corruption, nonfinite coordinates and
missing/moved objects are rejected. It does not rebuild production queues,
targets, object actions or a playable game save.
The internal `A2SL` v1 section in `ps2_live_selection_save.c` preserves the
Dreamcast HUD's active/native player, ordered selected object IDs and last-order
coordinates. It checks the complete object manifest, selected-ID membership
and uniqueness, bounds and finite coordinates before applying the selection.
The separate native player selection arrays, audio cues, action queues and
front-end camera remain outside its scope; it is not a playable VMU save.
The native full-save entry `30F360` calls world writer `331CA0`, which
writes map `1CDA40`, effect manager `261320`, each player's serialization
virtuals `+84/+88` and then `+8C` in a separate pass, before scenario
state and the remaining world services. The live player vtable has no
such save/load capabilities yet, and action storage explicitly models
only the payload consumed by ported actions. Calling the trigger writer
or inventing empty sections at these positions cannot produce a
compatible original full save. This missing polymorphic object/player/
action reconstruction is the remaining core work, not a VMU menu flag.
The original TRIBE player table at `4DDE20` resolves those virtuals to
`2DCE70`, `204760` and `2048F0`. The first delegates to base-player
writer `204370` and then writes TRIBE/technology/AI state not currently
represented by the live player. `204760` writes master definitions,
visibility (`137810`), explored-object indices (`328020`) and all three
object lists (`1EBE80`). Resource and terrain sections do not replace
these original records or their pointer/ID reconstruction passes.

Other conditions remain incomplete: condition 14 uses an object virtual
target getter rather than the port's action-head proxy. Conditions 15/16
query a separate original indexed object-status service (`324910` ->
`3270E0`, including its entry flag), not just player fog; the current
fog-based check is not an exact replacement. No replacement status/index
service is invented here.
Conditions 6/7 follow the same evaluator's registry/owner check: Destroy
Object is true when the scenario ID no longer resolves to an object, not
merely when an object still in the registry has a destroyed state; Capture
Object compares its owner's identity without an extra state restriction.
The regression uses a real Wallace scenario object temporarily marked
destroyed while still registered.
The original `23A080` getter returns scenario message 0; the game-start
path at `2FD5C0` checks that this message is nonempty before opening its
introductory overlay. This does not establish that Wallace's translated
message 1 belongs in the objectives panel. Parsed scenario messages are not
yet all displayed by the port.

The five executables also share the sound-cue table and explicitly initialize
audio country 1 (`0x220F14`/`0x220F18`); this change does not invent a
language-to-audio-country mapping. Only existing ID-based UI/campaign titles
are localized. ID-backed scenario messages/player names are also resolved at
load time; ID-backed trigger messages also localize at execution. Raw
scenario text without an ID, unported overlays and
unported screens are not made multilingual by substituting the UI table.
These changes are part of the 0.1.1 Builder payload.

Both Builder packaging and the legacy disc script include all six `LANG/`
files. Re-run disc preparation for an older extracted tree. To exercise
all five loaders, selector navigation, accents and failed-load rollback:

```sh
make test-campaign
make test-hal test-hal-sanitize
```

`make AUTOTEST=1`, `make LIVE_AUTOTEST=1` and `make AUDIO_TRACE=1` retain
their existing debugging roles. Run `make clean` before switching these
compiler flags: Make does not otherwise track command-line flag changes.
The live renderer is built with `-O3`; `LIVE_AUTOTEST=1` prints its average FPS
after 240 rendered frames so performance can be measured on Flycast or hardware.
`make clean` removes Dreamcast compiler products and generated source files,
not the original images, extracted data, CDI/ISO outputs, Builder environment,
host-test products or `.local/` archive. It does not recursively delete
directories. Never substitute `git clean -fdx`: it would include your
ignored disc images and research.

## Dreamcast memory

About 14.9 MB of the 16 MB are left for the heap. A scenario first loads into a
campaign session, then `ps2_live_world_create_consuming` turns it into the live
world. Unlike `ps2_live_world_create`, it takes the session's map tiles and
frees definitions once they are copied, so the session is only good for its
release afterwards; a restart loads the scenario again.

- `world.player_count` is Gaia plus the scenario's active players, so tables
  indexed by player are NULL from that count on. Loop to
  `registry.player_count`, not to `PS2_SCN_MAX_PLAYERS`, before using them.
- `ps2_object_pool` keeps the original limits (3800 general and 3000 type10
  objects) and allocates blocks of 32 as they fill. Use
  `ps2_object_pool_normal_slot` and `ps2_object_pool_type10_slot`, and release
  the blocks with `ps2_object_pool_release`.
- Each obstruction cell owns a growing list. The original gives each cell 192
  entries and a fuller cell writes over the next one; this port does not
  reproduce that. The record pool must be created at its full capacity,
  because `1F21E0` clears live records when it adds a chunk.
- `ps2_ui` does not keep the Shift-JIS glyphs (`3A9F40`..`47BDE0`), which no
  font of the five languages selects. `ps2_ui_ptr` reports any access to them.
- The renderer keeps raw SLPs, decoded frames and terrain in one
  least-recently-used cache. It evicts before large loads and before each tick
  if less than 384 KB is free. `ps2_memory_calloc` also evicts and retries.
- A decoded sprite does not need its SLP: `graphic_frame` looks for the sprite
  first, so raw files are the first to be evicted. The table of files has 48
  places, fewer than the graphics of a crowded town, and looking for the file
  first read them all again in every frame.
- When a file of 64 KB or more does not fit beside the rest,
  `drs_read_frame` reads only the frame that is drawn, and if that does not fit
  either (a wonder takes 110 KB), `drs_read_frame_part` reads 32 rows at a time,
  17 KB at most. `make test-drs` compares every frame of the disc read the
  three ways.
- After an hour of play the heap may have 2.5 MB free and no block of 180 KB. A
  sprite is therefore decoded and kept in blocks of 32 rows (`LP_STRIP_ROWS`,
  `drs_decode_sprite_rows`, `lp_row`): whole, the largest take up to 400 KB. What
  still finds no block is not drawn that time (`lp_no_room`) and does not end the
  game. In the same way, a sound that finds no block in the sound memory takes
  the place of older ones, and is not heard if that is not enough.
- `lp_make_room` keeps what the last frame drew while 384 KB stay free. If the
  view itself does not fit, the tiles mixed with their neighbours or lit go
  first, as they are worked out again without the disc and are only kept when
  there is room to spare (`lp_make_spare_room`). Then goes the last sprite
  used: a view is drawn in the same order every time, so the least recently
  used one is the next to be drawn.
- KallistiOS writes a line to the serial port when `sbrk` fails, about 7 ms
  with or without a cable, so `lp_block_fits` turns the debug output off while
  it asks.
- The tables of the light on the slopes are kept folded (`lp_fold`): their
  repeated blocks are stored once, 350 KB instead of 616.
- `lp_block_fits` tests for a free block with a `volatile` pointer. Without it
  GCC removes the `malloc`/`free` pair and assumes that it succeeded.
- `live_index_explored` also empties the allied batch of explored tiles, which
  the original clears after drawing the minimap (`1A3640`).
- Small allocations that outlive a game split the heap for the next one. The
  live-world test plays and releases several games and fails on any growth.

Per-player master tables hold only the present entries (574 instead of 750 of
576 bytes for most civilizations): `ps2_object_master_table_entry` finds one by
unit id. Terrain tiles take `w * h` pixels, mixed tiles are kept without their
empty corners (`lp_mix_pack`) and sprites take less, with one cell for
each run of transparent pixels (`lp_encode_sprite`), and the live
frame is 640 pixels wide; `lp_upload_frame` copies it row by row into the
1024-wide texture.

## Saved games

The PS2 writes its whole world to an 8 MB card. This port has its own format
(`src/ps2_live_save.c`): it rebuilds the mission or random map from the disc
and stores the differences from that start, compressed with an adaptive range
coder. `ps2_live_save_info_t` identifies the mission (campaign, resource,
scenario) or the random map settings and seed, and the format version.

- `ps2_live_save_write` does not change the world. `ps2_live_save_load` needs a
  world just created from the same source, and leaves it unusable on failure:
  the menu loop in `dc_menu_play_scenario` keeps a save of the game in play
  and returns to it.
- `ps2_live_save_check` verifies version, lengths, two CRCs and every decoded
  value before anything is created. A new field in the world needs a new
  entry in the format and a new format version.
- What the computers' scripts remember (`S_SCRIPT`, end mark `0xAB`) is there
  only in games with `PS2_RULES_SCRIPTS`; older saves have no such part.
- Not saved: routes (computed again), projectiles, sounds and effects. Two runs
  that differ only in these may drift apart later.
- `src/dc_saves.c` holds the screens and the card. Files are called
  `AOE2SAVE_nn` with application id `AOE2DC`. A new file is written and compared
  with a second read before the replaced one is deleted.
- The menu releases the scenario read buffer when a game starts.
  `ps2_campaign_acquire_staging` takes it back while a mission is read again
  for a restart or a load.

`make test-live-save` compares saved and unsaved games over simulated minutes,
damages saves and simulates a card that is full, absent or removed at every
operation. `test-live-save-sanitize` repeats it with the sanitizers.
`make test-live-group` marches, attacks, patrols, saves and gives random orders to
groups in every formation; `test-live-group-sanitize` adds the sanitizers.

## Monks and repairs

Convert is action 0x68 (`354D20`, `355540`), heal 0x69 (`359760`, `3597F0`) and
repair 0x6A (`3602D0`, `360320`), in `ps2_action_core_b.c`.

- A finished action tells its unit: `2C6CE0` for monks (behaviour kind 5) and
  `2C4A80` for villagers drop the order. A computer player's monk goes on with
  the next enemy that `2C6AE0` finds.
- `2C6F60` is the turn of a monk with nothing to do. `2C67A0` picks whom to heal,
  its own side before allies, up to 5 tiles away for a person. For a computer
  player `148050` looks first for somebody to convert, less far when the game is
  easy (`149A00`), and then the monk keeps out of sight of the nearest enemy.
- `2C6330` decides what can be converted. Monks appear with 100 of faith. Those of
  the start of a mission do since `PS2_RULES_MONKS`: a save needs the same start.
- A villager who runs out of resources says so and keeps the order, standing.
- Not ported: game message 0x88, the search among attackers of `148050` and the
  queue of later orders. Lists of visible units come from the whole registry.

`make test-live-farm` plays all this by pressing on the screen: a farm chosen, worked at again
after a walk and by another villager, spent and laid again; gold, stone, berries and a tree
chosen before and during the work; and the button of the next age, off without its two
buildings (`250A20`), with its text in the five languages, and lit once they stand. The text of a
button that waits is ours: the first line and the last sentence of the long help of the
original (`ps2_live_help_age_waits`), and pressing it gives the original warning 3062.

`make test-live-monk` checks who converts, heals and mends, what it costs and the
saves in the middle of it; `test-live-monk-sanitize` adds the sanitizers.

## Trebuchets

Class `0x33` is a folded trebuchet, a unit, and `0x36` one ready to fire, a building.
Action `0x7C` folds (`35FAC0`) and `0x7D` unfolds (`364E20`); the object changes its
master at the end.

- `2790F0`: whoever is folding or unfolding takes no other order. Those of the computer
  players fold when the target is out of range and unfold when it is in it. A person's
  do not fold by themselves to move: there is a button, as in the original.
- They take orders since `PS2_RULES_SIEGE`: a game saved before goes on as it was.
- One that is ready marks the ground it stands on (`26F9E0`), with a shape to see from
  (`1CA7F0`). Saved games keep those shapes, behind the mark `0xAA`, only if there are any.

`make test-live-siege` checks both ways, a group, a computer player, saves and orders at
random; `test-live-siege-sanitize` adds the sanitizers.

The trebuchet (331) is a master of type 80, a building that is trained. `2D6290`
hands its place to `2D7F90`, so training, gathering at a point and the population
count take types from 70 up and not only 70.

## Whom a soldier attacks

Since `PS2_RULES_MINDS`; a game saved before goes on with the search it had.

- `148050` picks the target: by classes, with the distance from the post or the patrol and
  not from the soldier, the nearest one when there are more than five, and only if there is
  a way to it (`1DDBE0`). What cannot be reached is left alone for a while (`150770`).
- It looks as far as its search radius (master +D0) or one tile more than its sight, up to
  15 (`147D80`); who guards looks around what it guards. Earlier rules took the size of the
  unit for its sight and looked one tile less.
- Each one looks on its own clock (`1471F0`): a soldier every 1.1 to 1.9 seconds, a siege
  engine every 0.75 to 1.25, one on patrol every 2.
- Who is hit (`14D2A0`) turns on the attacker even if it is not seen, and calls the idle
  ones of its side and its allies within three tiles (`14C480`). Stances still hold.
- A building that is hit calls for help too (`2CAC20`) and tells the owners of those inside.
  In the original each building has a behaviour of its own; here the world keeps a table of
  the last 64 pairs of building and attacker, and one of 32 targets out of reach. Both are
  in the saved game, because two consoles have to agree.
- After a kill that was an order the next target comes at once.
- The soldiers of a person leave wild animals alone. An idle computer soldier steps away
  from the others (`2C93E0`) only in games between people, as in the original.

No order ends a patrol that a unit left to fight: only `34FDC0` and `2C93E0` call `151450`,
so it goes back there once it has nothing to do (`2C93E0`: soldiers of a person in no group
and not passive) or, in the defensive and stand ground stances, as soon as it is over 5 or
half a tile away (`14F7D0`), dropping the order it had. A patrol that is under way ends with
any order. One thing is not as in the original: a new patrol replaces the kept one. There
`1DF530` would take the point of the old one and leave the last new point out, and with one
point only the route is empty and leads to the corner of the map (read, not seen running).

Of the best three targets the one with a clear straight line goes first (`1DDCC0`). It only
tries that line, with no way around, and leaves out of the obstacles the target and, because
its second place is never written, object 0 instead of the unit itself, as in the original.

Under the same rules:

- Telling one of a group to guard or follow undoes the whole group (`19D410`, `19D560`,
  `333C80`), not only for that unit.
- The odds of a computer (`1A2880`, `ps2_func_1A2880`) count the slopes, and a monk with all
  its faith for a tenth of the life of whom it can convert.
- A trebuchet that folds or unfolds does not start an attack of its own, and that of a
  computer folds or unfolds first (`279D60`). Read and ported, without a test of its own.
- One of a group goes after nobody while the group has something to do (`14C9A0`), and the
  width of a loose group is measured as in the original, quirk included (`19AD30`).
- Before each blow or shot the unit turns to its target (`3499D0`), and does not begin if the
  target is under the fog. What the check answers decides how the action starts (`348300`):
  who cannot attack from where it stands and cannot walk ends, instead of trying for ever.
- Archers and siege engines of the computer that have the target too close step back
  (`2790F0`).
- Who carries something goes to the nearest drop-off that is finished, of its own region and
  with a way to it (`1EC080`, `34C180`), not to one on the next island.
- The free tile to step to is chosen by the distance from the edge of the footprint
  (`1E3900`, `269190`).
- The task of a unit is found by its kind, from the last to the first (`13C0D0`).
- What a farm or a bridge leaves behind is bare ground or water (`26B710`, `26C600`).
- The score counts the worth of what is born, lost and razed (`272E80`, `273970`, `26C600`),
  the relic of a dead monk is left on the ground, and the time line at the end has its battles
  (`27AC90`), castles and wonders.

`make test-live-minds` checks help, stances, buildings and saves;
`test-live-minds-sanitize` adds the sanitizers.

## How a mission starts

`305CB0` runs for every player of a mission, after its civilization (`1AEE80`) and
before the first `2D42A0`: the technologies its scenario forbids (`2E05F0`), the units and
buildings it forbids (master `f43` = 1, `f42` = 0), and the starting age (`2E0630`).
Resource 48 is 1 when the town centre is forbidden. It runs once all players exist, since
an age may share what allies see. `PS2_RULES_MISSIONS` (12) keeps older saves as they were.
`make test-live-mission` starts the 31 missions.

## Allies inside a building

`278EE0` and `278FA0` recount the attack of a building around every change of its
attributes. They read the master of each unit inside from the unit, which belongs to its
own player: an ally's is not in the table of the building's owner.

## Command buttons, relics and minimap

- The 15 places of `24E270`, five in a row, are `ps2_live_world_command_grid`: each button
  has its own, and some stay empty. Buildings are in two panels, economic (`250290`) and
  military (`250540`), and docks and markets have a second one (`250A20`). The pages open
  and close with buttons of the same grid; Cancel is alone while an order waits for its
  target (`2526F0`), and after a building the first panel comes back (`248120`).
- A button is not dimmed for lack of resources: it says what is missing when pressed.
- `24FC30` keeps lit the button of the formation in use.
- Set gather point (0x33, icon 0x2D) waits for a place, on the view or the minimap,
  and the same button takes the point away. Heal, Convert, Drop Relic and the signal
  to allies wait for a target in the same way. The signal only reaches the local
  player when nobody else is a person (`189160`).
- Training several units is command 0x71: Y held with A orders five. B on a unit
  button takes one out of the queue.
- Monks pick up a relic with action 0x84 and leave it in a monastery with 0x88
  (`src/ps2_action_k7C.c`). They were ported but nothing called them.
- `307B80` draws the minimap: `308A70`, `309330` and `309500` choose what each mode
  shows and `1A3C60` the colour. There is no picture for relics or wonders: a relic
  is a white cross and a wonder one more building of its owner.

`make test-live-panel` checks all this and the options below, and
`test-live-panel-sanitize` adds the sanitizers.

## Technology tree

The original is the class `1F68080` of the overlay THELP, and only Civilization
Setting (`381280`) opens it: no button does during a game. `src/ps2_tech_tree.c`
has the nodes, their places and the lines, without drawing; `src/dc_tech_tree.c` the
screen, and `dc_kcet_hal.c` opens it.

- The nodes come from entry 164 of `ALL_DATA.BIN`; 165 and 166 are the technologies
  and their effects, and 172 + civilization its units. A node is red, green or blue
  by its kind and dark when the civilization does not have it.
- The analog stick or the mouse move the pointer, and the edges and the directional
  buttons scroll. Half a second on a node lights the way to it, until the pointer
  moves (`1F69AA0`, `1F69900`). A opens its help, with what it requires, or the text of
  the civilization beside the pointer when there is no node (`1F75420`); they stay, and
  nothing scrolls, until any press. A on the name of the civilization opens the list.
- The place for the civilization is 8 wider than the original's second one, the
  windows of help grow to hold the pictures of what is needed, and the lines of a name
  are 12 apart.
- Not ported: the state of technology 408 (Spies), which depends on the options of a
  game (`+1209`).

It takes about 1.2 MB while it is open, and the pictures of the menu leave first.
`make test-tech-tree` checks the 13 civilizations and every text of the screen in the
five languages; `test-tech-tree-sanitize` adds the sanitizers.

## History

The original is the overlay `HIST_CD.BIN` (`1D98820`), which the main menu loads
(`257E40`, choice 3). `src/ps2_history.c` reads its data, `src/dc_history.c` has the
screen without files, and `dc_kcet_hal.c` opens it.

- The texts are in the overlay of each language, `LANG/XX-HIST.BIN` in this disc: a
  table at `1D99580` (size and place of 51 rows) and the texts at `1D99720`. The names
  of the rows are the strings 20311 to 20361; rows 13 and 32 only separate.
- The drawings are frame = row of the pictures 56279 and 56280, 2.4 MB together: only
  the frame of the open row is read, with its text.
- Up and down move along the list or the text, left and right change between the list,
  the button and the text, and the triggers are the page keys. The stick or the mouse
  move the pointer, A is its button and B goes back.
- The titles have 24 more points on each side than in the original, where the longest
  ones go out of their place. There is no music or voice of its own.
- With a disc without those files the menu stays as it was, with a line in the log.

It takes at most 71 KB for a row and 30 KB of pictures, after the pictures of the
menu leave. `make test-history` reads every line of the five languages, the keys, the
bars and a damaged file; `test-history-sanitize` adds the sanitizers, and `test-hal`
opens each row as the menu does.

## Credits of the port

The last row of the main menu, below the six of the original and in the place that a
seventh would have, opens `src/dc_credits.c`: who made the port, its version, the notice
not to share the CDI and what changed in each version. It is not the original's credits
(`23F410`, after the last campaign), which stay as they are. The parchment, the scroll
bar and the fonts are those of the original disc; nothing is stored for it. The state is
allocated when the screen opens and freed when it closes.

The disc has the pictures of `ò` and `ó` exchanged in the fonts 0 and 2, and `Ü` with a
tilde in the small ones. `ps2_ui_load`, the only place that reads the fonts, puts both
right in memory with pictures of the disc (`fix_accents`), so every text shows them well.

The texts of the five languages and the version history are in
`tools/gen_dc_credits_text.py`, which writes `src/dc_credits_text.h`. Add an entry there
for each release, and put the date of the one that was published.
`src/dc_credits_qr.h` is written by `tools/make_credits_qr.swift` (macOS).

The version is written once, in `builder/aoe2dc_builder/__init__.py`.
`tools/gen_version.py` makes `build/generated/dc_version.h` from it for the game.
`make test-version` fails if the Builder, that header or the first entry of the history
differ, and `make builder-payload` refuses a program built with another version.
`make test-credits` checks each text and each height of the scroll; `test-credits-sanitize`
adds the sanitizers, and `test-hal` opens and closes the screen.

### The notice of each start

`hal_notice_open`, when the aspect and the card are settled: in the language just chosen, over the
same parchment and with the pieces of the credits (`dc_notice_open`, `dc_notice_draw`). It takes
one picture more of the menu that is already open, and all is freed before the movies. It stays
`DC_NOTICE_MS`; after `DC_NOTICE_BUTTONS_MS` it says so and any button ends it. If it cannot be
loaded the game goes on without it. Both tests above check it.

## Instructions during a game

Row 0 of the options (`1DA1350`) opens the same pages as the main menu (`1DA4F40`).
`src/dc_instructions.c` draws them for both. The game reads each background to video
memory (560 KB, given back at the end) and needs up to 128 KB of its cache.

## Keyboard

`src/ps2_hotkeys.c` has the 113 hotkeys of `27BC50` in 14 groups, their conflicts
(`27E110`), and the USB keyboard layer of the PS2 (`36E010`..`36E510`), which here gets
the packets of the Maple one. A key is its place on the keyboard (its HID usage, as in
`36E010`), whatever the country of the keyboard. KallistiOS starts with Num Lock off, so
the digits of the keypad move until it is pressed. Without a keyboard every key is up,
as in `36E5E0`, and nothing changes for the pad and the mouse.

The wheel of the mouse is two keys more, `FF` up and `FE` down (`2456A0`), and its side button
`FC` (`245590`), pressed and let go at once (`mouse_keys`). None is a default key: the Hotkeys
screen takes them. As a scroll key each notch moves the view one tile, two up or down (`30E4C0`).
The Dreamcast reports one side button, so `FB`, the second of the original, never comes.

`src/dc_hotkeys.c` is the Hotkeys screen (`25A9E0`), row 1 of the options of the main
menu and of a game. Without a keyboard it only shows string 3110 (`1DA1350`). The keys
that are not the default ones are saved with the player: version 4 is version
3 with four bytes for each of them after all the players, and is only used when a key
has changed. Versions 1, 2 and 3 load with the default keys.
Reset puts the default key back with the Ctrl, Alt and Shift it had, as `25B8B0`.

`src/dc_live_keys.c` is `2460D0`: the keys of the buttons on the screen first, then those
of the game. It does what only needs the world and returns the rest (`dc_live_key_t`) to
`lp_play_keys`. B and V open the two panels of buildings, and only then the letters are
buildings, until Escape or another selection. With Ctrl and Shift over a
unit inside a building, `ps2_live_world_unload_like` has modes 4, 5 and 6 of `2CFC20`;
over a selected one, `ps2_live_world_select_filter` (`2EEA30`). Shift does what Y does on
the pad, and F1 held shows the whole help. Plus and minus
change the Game Speed option, once a second, but not while it is locked (`188510`).

With Shift (or Y) each click of a patrol is one point more, nine at most, marked with
graphic 0xB92, and the click without it is the last one and gives the order (`30A310`,
`30A370`, `19D6C0`): `dc_live_play_patrol` and `ps2_live_world_patrol_points`. A single
unit gets the points as the patrol that it already keeps to come back to after a fight.

A press finds what is within 15 pixels (`322910`, `30DDB0`; farms `30DA90`, `30D990`): see "What the pointer means".
The same place pressed again gives the next one below (`32AAD0`). Shift with the right
button on the minimap keeps a point (`328D50`), and the gather point of a building set
there sounds 4073 (`309B40`).

With Shift and the right button units go through points (`207140`, `19CAA0`, `1BB940`):
nobody moves until the next order without Shift, and then the way passes by all of them.
A group keeps its own and a unit alone has them in +88 (`1DEB80`), 100 at most here. They
are in saved games, also those still ahead of a unit on its way (mark `0xA4`), and between
two consoles they are order `PS2_NET_WAYPOINT`, so the protocol is number 4.

The cells of the wide panel are buttons (`2EEDE0`, `2EEA30`, kept in `panel_cell`): one of the
queue takes that unit out (`2701D0`, order `PS2_NET_UNQUEUE`), the research stops (`270EF0`,
value -1) and the foundation is destroyed (`24C170`). The help over each is 42100 to 42135.
Every frame `ps2_live_world_let_go_unseen` lets go what another player has when it cannot be
seen any more (`2EDA60`); docks and markets stay, to trade with them.

`src/dc_live_pad.c` is the pad (`21F8F0`, `21F280`, `244F20`). The DualShock has more
buttons, so X held does what two of them did:

| PlayStation 2 | Here |
| --- | --- |
| Cross, circle | A, B: left and right button |
| R1 (Shift), triangle (long help) | Y held; pressed alone, the next button |
| Square with the cross or the stick, L1 (Ctrl) | X held: the view moves, and Ctrl; pressed alone, the button of the panel |
| L2: wide or narrow panel | L |
| R2: what the cross is for, the pointer or the buttons | R |
| START, SELECT | START; X and START is the pause |
| L3, R3 (option of string 9530) | L and R are the buttons of the mouse; then X and L is the panel, X and R the cross |

With the cross on the buttons it jumps from one to the next (`252D80`, `2532E0`, `252FC0`),
again every 300 ms while it is held: `dc_live_play_jump`. The list of `2EF860` is not a
target. Two presses are a double one within 250 ms.

The stick moves the pointer at 100, 300 or 600 pixels a second (`21EAF0`: 2, 6 or 12 each
time that the pad is read, 50 a second; table `392BE0`, dead zone 0x25). On a controller
without a stick the cross is the pointer at 300 (`21F090`), and Y with the cross moves the
view, which the square did. Neither has been tried with a real controller.

`make test-hotkeys` checks the table, the screen and the profiles, and `make
test-live-keys` presses every hotkey in a running game.

## Speed and place of the screen

Game Speed is slow, normal or fast: 1.5, 2 and 3 times the real time (`331270`,
preference `+BCC`, 2 by default in `344120`), the same in the campaigns, the random
games and the scenarios. Until 0.1.3 this port ran them at 0.75, 1 and 1.5.
`dc_live_play_step_ms` works it out, and keeps what does not make a whole ms.

- A frame is one step of the world, never several. A frame of more than 100 real ms
  counts as 100, so the world slows down with the picture instead of falling behind.
- There is no step before 50 real ms (`dc_live_play_due_ms`), so never more than 20 in a
  second, as in the original. Most of the world goes by time, but not all: the units of
  one player think in each step (world+9D04) and `1471F0` drops one attacker in each.
- Units that cannot reach their target look for a way again and again, and that was most
  of the time of a step. `1FF060` keeps how such a search ended with all it read from the
  map, and answers with that while none of it changes (`ps2_path_tile_memo_create`).
- Its clock counts 16 lines of the picture as a ms (`2261C0`, `RCNT1_MODE` 0x283): 976
  in a second at 50 Hz and 983 at 60. The port uses real ms, 2 % faster.
- Years, relics, wonders, triggers, the computers, the work and the animations follow
  the world. The messages (`253F20`, 10 s) and the instructions of a mission
  (`212770`) follow the real clock: `ps2_live_world_age_texts`.
- The campaign of William Wallace always goes at normal speed (`2FC950`) and its list
  is grey in the options (`1DA0870`, lock `188510`).
- A saved game does not keep the speed. The ones of before go on at the new one.

Keys 0x14 and 0x15 (`24C5A0`) need a keyboard.

Adjust Screen (`1D9EEC0`) moves the picture up to 32 points each way with the video
chip (`223FD0`); `dc_video_position` writes `PVR_BITMAP_X` and `PVR_BITMAP_Y`, and does it
again each time the output is set.
It has not been seen on a console. Both options go with the player: their file is
now version 2, and version 1 loads with normal speed and the picture in its place.

The Options of the main menu have the rows of `1DA0230` in its order, then the port's own
(taunts and resolution), and open the same window, without a game behind it: `hal_place_*`
in `src/dc_kcet_hal.c` (`1D9EEC0`, `1D9FA80`), with the arrows of SLP 53009.

### Resolution

`src/dc_video.c` is the only place that sets the output. The original has one, 640x512
interlaced at 50 Hz (`221110`, `221630`), with a picture of 448 lines stretched by 8/7, and
no option for it. The port always composes 640x448 and the PVR shows it as one textured
quad, so a mode changes neither what is seen of the map, nor the work of the SH-4, nor
anything of the world or the net: two consoles can use different ones.

| Mode | Output | Picture | Cables |
|---|---|---|---|
| Normal | 640x480, 60 Hz (p in VGA, i in the others) | 640x448, black above and below | all |
| Full screen | 640x480, 60 Hz | 640x480 | all |
| Sharp | 640x480i, 60 Hz | 640x448, without the filter against flicker | not VGA |
| PAL | 640x512i, 50 Hz | 640x512 | not VGA |

- `dc_video_pvr_init` makes the frames of a television with 512 lines, about 100 KB of
  video memory, so a change neither allocates nor frees. Main memory does not change.
- `dc_video_smooth`: a scaled picture is bilinear, but never in the normal mode, which is point by
  point what it was before, also in 16:9. `dc_display_viewport`
  has the rectangle of each mode, and the pointer goes by it.
- The row says the name, the lines and the frequency for the cable: `dc_video_size`.
- `dc_video_backdrop` paints the 512 lines black first: in Flycast the lines from 480 on
  kept the picture before in 16:9.
- The change is asked again for ten seconds (`dc_video_ask_t`): No, B or the time put back
  the one before. In the menu it is a row of Options, in a match of Adjust Screen.
- It belongs to the memory card and not to a player, because it is needed before one is
  chosen: a last record `{255, 0, mode, 0}` in the file of players, which is then version
  5. With the normal mode the file stays as it was. Earlier versions of the port do not
  read version 5.
- `dc_display_boot` reads it. A mode that the cable has not is the normal one, and X and Y
  held while the game starts leave the normal one too.

### Random maps

With `rules >= PS2_RULES_BEACHES` `src/ps2_rms_gen.c` draws them as `22F520` does:
script (`2324A0`), start positions (`230530`, `238A60`), lands (`22C6C0`), heights
(`22BA80`, `1CBFE0`), terrains (`237A20`), beaches (`237190`, `2353F0`), connections
(`227ED0`, `2356A0`), trees (`1CDF30`), objects (`22DCC0`, `22D930`, `22E030`, groups
`22E690` and `22E8F0`) and the walls of Fortress (`22EFE0`, with the planner `1D4E70` of
`ps2_ai_walls.c`). Its odd results are kept: lands count their first tiles under the zone,
hills clear a wrong rectangle, and only the attributes of a known object are read, so those
of `BOAR`, which the scripts of the disc never define, go to the deer.
A saved game draws its map again from its seed, so older rules keep the generator of
`ps2_rms.c` untouched, random numbers included. The work space (some 300 KB at 144) is
freed before the graphics are loaded; there is a tree on every forest tile, up to about
2000 objects in all. With `rules >= PS2_RULES_CLIFFS` the scripts that ask for cliffs get
them (`228AD0`): `228B60` lists the level blocks of 3x3 tiles away from water and starts,
`228F20` walks from one to the next, and `2D9B10` with the table of `2D9200` picks for each
block the piece (objects 264 to 273) that goes on from its neighbours. A cliff stands before
any tree. `check_cliffs` in the test checks that the pieces meet. `22F950` gives this stage
15 tiles around the start of every land, whatever the size of its base, which are 7 blocks
to each side; before `PS2_RULES_CLEARINGS` the port used the base, which left 3.

`2DCC30` gives an object of type below `0x1F` (trees, rocks, cliffs) the picture that comes in
place of its angle. Until 0.1.3 the port read it as an angle, and the woods and cliffs of the
missions showed other pictures than those the author chose.
`ps2_live_world_on_shore` is the terrain part of `2D7F90`: the middle of a dock on
terrain +48 or +4A and a beach at one of its four sides. `make test-rms-map` checks all
types and sizes, that nothing stands where it cannot, docks of people and computers, and
that the maps of old games have not changed.

### Counts, notices and the obstruction pool

`26EF50` takes the damage of buildings: a part passes it on to the whole, walls count for
nothing and trebuchets (types 80 here) count as units. `ps2_combat.c` keeps the counts of
`274320` and `26EF50` that the score reads. A dead sheep goes to Gaia before it counts.
`266D20` records no obstruction for what has no height, such as a flag. These, and training
without houses for a person (`24D550`; `270660` waits), start with `PS2_RULES_COUNTS`.

Obstruction records come in blocks: 4096 at first and 512 more when a path needs them, up
to the 20000 of the original. `live_done_notice` and `live_warn` in `ps2_live_world.c` are
the cases of `2F9F30`; `2F5F60` decides the sheet of each picture. Nothing is said while a
world is being made. `make test-live-count` checks all of it.

The options of a game (`1DA1350`) also have the button that garrisons (the right one alone
or with Alt) and the L3 and R3 of the table above. When something has changed, leaving them
asks whether to save it with the player (`1DA1AE0`); No keeps it for this game only.

## Texts on the screen

`2432C0` creates the texts of the game screen as children of the world view
(`0x1060`, at y `0x29`), so their places are counted from under the resource bar.

| Text | Original place | Here |
| --- | --- | --- |
| Instructions, three slots | (24, 20 + 80 slot) of the view, 420 x 100 | From the top of the view, each under the one before: long ones took each other's place |
| Notices and chat, `245C70` | 8 rows 20 apart, 10 seconds each, newest below; 4 in a mission | The same, under the instructions |
| Short help of what is under the pointer | Foot of the view, 432 wide | The same, up to 3 lines, or the notice that there is a long one |
| Long help | (240, 0) of the view, 400 wide, on wood | The same; the small letters if it does not fit |
| Statistics | Right side, from the foot up, 22 apart | The same, closer together if they do not fit; messages get less width meanwhile |
| Warnings and prompts | Centred in the first line of the view | The same |
| Building counts | (24, 0) of the view, 250 wide | 400 wide: no language fits in 250 |
| Name of the age | Centred at `0x1BC`; `252D40` hides it while there are alerts | The same |

Some translations are wider than the place the original gives them. They get the
room there is, a smaller font (`hal_fit`, `hal_fit_box`, `lp_panel_name`) or a
hyphen (`ps2_ui_hyphenate`). Font 5 has the letters of font 4 with lines 10
apart, so it is only good for one line. The text of a campaign is always open
here, where the original opens it with its help button and scrolls it: Y or a
click on it turns the page when there are more.

`src/dc_labels.h` changes what names the pad or the card of the PS2: a table of
strings by id, the circle and the cross of the fonts (B and A here), the letters of the
"L2" button, which only the pointer uses, and the "HELP" picture of three windows,
which no button opens. Without the uses of that file everything is as it was.

`make test-live-text` draws every window, object, button and mission text of a
game in the five languages, and `make test-hal` every menu. Both fail if a text
leaves the screen or its place, is cut, splits a word or touches another. They
listen to `ps2_ui_text_probe`, which only exists on the host. With
`AOE2DC_TEXT_SHOTS=folder` they also leave pictures there.

`24C290`: whoever is out of the game cannot open the messages (3070). When nothing more comes
from the other console "%s disconnected." (3012) is written before the window that ends the
match; whoever leaves resigns, and says so (`18C610`).

The set-up of a random game follows `3752D0`, `37D3F0`, `37BAE0`, `37ECC0` and `37C970`: two panes
that open their dialogs, with the focus frame of `208690`, and the settings beside their icons
(56015). For two (`37D3F0`, too) the first row is the kind of game; the row of the speed, which
this port changes during the game, has the difficulty. `384F60` and `384960` are the three
boxes of the dialog and its order. `385390` hides rows: a regicide has no resources, victory,
time or score, a death match no resources (`386350` sets them to standard, and the score to 8000 at
least, `ps2_rms_fix_mode`). From `PS2_RULES_REGICIDE` (30) on a regicide is played with
conquest (`310960`); games saved before keep the victory they had. `hal_describe_game` writes the text that
`310960` gives to the window of the objectives (`23AB50`): "Fixed Positions" is Team Together
and "Reveal Map" says yes for both kinds; it takes under 1 KB in each game.

From `PS2_RULES_GROUND` (33) on, everything that a game starts with stands on the ground
(`266D20`). A saved game holds only what differs from its start, so a game of older rules must
start exactly as it did, and `ps2_live_world_restore_heights` puts the heights right once it is
loaded. `make test-live-save` keeps the marks of five starts of 0.1.3: if one changes, the saves
of that version no longer load, and what changed the start needs a rule of its own. Saving takes
its memory in parts of 34 KB at most, because after a long game no larger piece may be free.
Of a picture of the interface only its frame is read, and the background of a dialog, up to
280 KB, goes to video memory when no piece of the main one is large enough (`lp_img_load`).
To check a game before loading it only the beginning of `ps2_live_world_t` is allocated, up to
`object_pool` (87 KB instead of 1.1 MB): what a saved game holds must stay above that field.

From `PS2_RULES_DELETES` (31) on, delete-building and delete-unit of the computer (`282530`,
`282650`) need a finished object of the kind asked for, and then take the first of its list,
which may be a foundation. From `PS2_RULES_REACHES` (32) on, a group of the computer looks for the
way before it leaves, and a target that it cannot reach (`1FE830`, `1DDE40`) is left at once for the
next one, walls first; before, it was after three tries. Before
`PS2_RULES_WAYS` (34) it was four of them at most, and with no way to any the group walked to
the first. From then on a group goes through all it knows, as in the original, with four searches
each turn and one group after another (`another_target`; what it has discarded is not
saved), and with no way to any it has no target. A target behind the walls of its owner alone counts as reached (`1DDE40`), and the
group attacks the first wall on the way. The original asks for the list of those walls, but
gives it no room (`200FF0`), and its group stays in front of them.

`PS2_RULES_EXITS` (35) corrects the original. `1EA7E0` looks for the ways out of the square that
a unit stands in, such as that of a sheep that it touches. It keeps each one in the slot of its
direction, but counts a slot only when its direction equals the count: without a way out to
the first side it says that there is none, and a slot that is counted late adds the new way
to the earlier one, so that the route crosses walls. Of the places at the edge of a sheep, 28 %
had no way out (`check_exit` in `tests/ps2_live_group_test.c`), and a villager with a full load stood
by the town center for ever. From these rules on, all the ways that were kept are looked at, and
each slot starts empty.

Also from `PS2_RULES_WAYS` on, the players take their turns one after another (`331270`): the
groups of one, then the objects of that one in the order of its list (`1EBFD0`), and the next;
the memories of all (+8C) go last. Before, all objects moved together by their ids. And a
building without a behaviour here (those that do not shoot, for memory) is marked as under
attack (flag 0x10, `2CAC20`) until nobody aims at it (`1471F0`); the blink on the map, letting
people out (`2C2590`), repairs (`144FE0`) and the state of the town read that mark. The 960 path chains (`A860E0`)
fill in a long game with 200 units for each of four players: as in the original, `1DF530` then
answers 0 and the unit stays.

Leaving the set-up of a random game asks first (3109, `377850`), and so do Game Settings and
Civilization Setting when something has changed (3111, `386EE0` and `383D60`). Start plays the
music of the chosen civilization, 300F if it is left to chance, and the match waits until it
ends (`377340`, `25D330`); the civilizations left to chance are all different. None of this
applies to the room of two consoles.

A computer of a random game goes by the name of someone of its civilization (`2FFAE0`:
strings 4400 + 20 for each civilization, the first one says how many), never two by the same.
`ps2_live_world_player_name` works it out from the seed of the map, without the random numbers
of the game, so old saves have them too. The person goes by the name of the profile (`2FC950`).

The keyboard of the screen (`339C90`, names and messages of two consoles) has the buttons of
the original: A types, B deletes or leaves the signs, X is Square (space), L and R are L1 and
R1 (capitals and accents) and Y is L2 (close). Start, which accepts, is of the port. The keys
of accents and capitals are dark while they are off (`33BAA0`) and a pressed key lights up
(`33AE40`; five frames, taken as 1/30 s each).

## Help, statistics and old messages

`ps2_live_help.c` has the rules and `dc_live_help.c` the waiting and the drawing.

- **Pointer.** `2E2EF0` and `2E2C90` choose the pointer and the text by the class of
  what is under it, whose it is and who is selected, with the tables of the
  executable (`0x487040`, `0x487A90`, `0x489980`), read from the player's disc.
  With nobody selected the text says who could use the thing.
- **When.** `24B800`: the text comes when the pointer has been 125 ms in one place, or
  at once when it comes from another text. A button chosen with the pad counts as
  pointed at. `24B2B0`: the long help is there while its button is held, Y here.
- **Long help.** The string of the unit, building or technology plus 20000, whose tags
  (`<cost>`, `<hp>`, `<attack>`...) `216C40` fills in. The rest of the screen has its
  own: panel, counters, minimap and round buttons.
- **Statistics.** Shortcut 17 (`24CAE0`). The mode of the minimap chooses: points
  (`249510`, own and average of the team, with marks for a wonder and relics), troops
  by class (`24A260`) or villagers by work (`249CF0`). Counted once a second.
- **Old messages.** Shortcuts 15 and 16 (`252980`) go four newer or older. A new
  message brings the live ones back.
- **Menu button.** `250030` blinks it each second after an objective changes, until the
  Objectives window is opened (`1D988E0`). Only then is a second change announced. A
  save keeps "changed but read" as mark `0xAE`; without it a changed objective is
  taken as not read, so older saves blink until it is opened.
- **On the ground.** An order to the ground, a place for a button or a new building
  leave the mark `0xB91` (`32E6B0`), one at a time. `248520` puts the flag `0xB92` on
  the gather point of the building selected. Neither is saved.

With nobody selected the pointer looks for what is under it only at rest and twice a
second: the picture of the pointer does not depend on it.

Differences: no button takes one unit out of a group, so its text only offers to
choose it; the short help is hidden only if a message reaches its place, not whenever
there is any; nothing of this is drawn under a window.

`make test-live-help` checks the rules, and `test-live-help-sanitize` adds the
sanitizers. `test-live-text` draws every text of it in the five languages.

## Performance

Measured in Flycast, whose timing is not that of a console.

- **Route grids.** `1EE5A0` reports a change for every tile that a walking unit
  rewrites, and the original then rebuilds the 8x8 blocks around it (`1D2320`)
  in every grid. A rebuild reads only the terrain and obstruction bit 4000, so
  `ps2_path_cache_changed` remembers both per tile and skips a rebuild that
  could not change a cell. `check_path_cache_skips` compares it with rebuilding
  always. Only cells off a map whose sides are not multiples of 8 differ, and
  nothing reads them.
- **Tile routes** (`1FF060`) check their backing once per search and keep the
  original order of expansion. The heap has 8192 records on Dreamcast.
- **Sprites** are kept as RGB565 screen pixels, five bits per channel as in the
  CLUTs of the original. Greens 1 and 3 are never written for a colour, so they
  mark transparent runs (with a bit when they are of the outline) and shadows
  with their length, and how many plain pixels follow, which are copied whole.
  The cache holds 256 frames, found by hash and replaced by last use.
- **Light of the sprites** (`31E110`): in the fog 58/80 from layer 6 up, and half
  below it, where the original paints a black chequer. Command `0B` leaves two
  fifths of the ground in layers 0 to 5 and is black above. What lies on level
  ground in layers 0 to 5 is cut by the tiles in sight, in the fog or unknown;
  on a slope the whole sprite takes the light of its own tile.
- **Outline of who is hidden** (`264450`, `31E110`): index `FE` of a frame with
  flag 8, in the colour of the player (`489BCC`), for masters with bit 0 of `+81`
  (or bit 2 while they are built), behind those with bit 1: buildings and trees.
  The PlayStation 2 does it with the depth buffer and the alpha of the screen.
  Here `lp_draw_outlines` goes over the list once the sprites are drawn: a pixel
  is painted when something later in the list hides it and nothing earlier
  covers it. A grid of 32 pixels says at once who has nothing in front.
- **Building to place** (`31B8E0`, `30C260`): at 58/80 when it fits; red, pulsing
  every 32 steps, when `vt+3C` refuses the site. The square is only for masters
  with bit 0 of `+92` (farms). A gate is drawn with its posts.
- **Number of the group** (`264AD0`): SLP 4686 beside each selected unit.
- **Minimap:** only the 99 tile diagonals that the original draws are visited.
  Their tiles and colours are kept in a table (up to 20 KB), and the objects to
  mark are noted while the visible ones are collected.
  An object is a square of 3 by 3 (`+76` of its master is 1) or a cross (2), in
  the colour of its player; who is attacked blinks (`307640`, `307B80`, `1A4960`).
- **What the pointer means** (`322910`, `30DDB0`; farms `30DA90`, `30D990`): everything drawn at 15 pixels or
  less, with points for its kind of object and for its level (`25E120`): on the
  drawing, in a hole or the outline of it, on its shadow or box, or beside it.
  `30DDB0` is of the view of the game (`4DE8B0`); `31CCB0`, of its parent class, is not
  used there. A farm is drawn on the ground, below the layers that are looked at, so
  `30DA90` finds it by the tile: ground 7, 8 or 29 to 31, and a farm (50) or a spent one
  (357) on it. That is why a spent farm lays ground 8 (`+174` of its master). It goes when
  work starts on the farm over it, which was not found in the original. `lp_pick_unit` is for the left button
  (`32D400`): the most points, whatever is below state 7 if there is something to take from
  it (`ps2_live_world_selectable`; gold, stone and berries are always in 3), and of the fog only docks and markets (`30DD40`).
  `lp_pick_order` is for the right one and for the pointer (`32DA90`): the points
  are added for each of the selection that has something to do with it. The box of
  the fish (`+2C` of a graphic, the same for the 14 that have one) counts too.
  With nobody to act on anything there the order goes to the ground, but for 300 ms and
  20 pixels after leaving a target it is still that one (`32CBA0`, `31EEC0`,
  `dc_live_play_keep_target`). A button that waits for a target takes only what the
  selection has its task for (`30A7F0`, `lp_pick_mode`); to follow, anything. A gather
  point looks for what the unit of that building would do there: a villager for the
  town centre, a militia for the barracks; an enemy that moves gives only its place.
- **Selection box** (`31C8D0`, `lp_select_box`): from 10 pixels on. It takes the
  player's units that are moved by hand (kind 4) with any part of the picture in it,
  up to 40, in the order in which they are drawn, layer by layer from the top. With
  nobody, one object near its middle: at most as far as its smaller side, and never
  more than 50 pixels; the player's own go first, but buildings and what is of others
  count. Without Shift or Ctrl the selection is gone as soon as the box begins
  (`323860`). With them it adds, and so does a click (`32AAD0`), which also takes out
  whom was selected; units and buildings, or what is of another, never mix.
- **Terrain tiles** are kept in screen format with the opaque run of each row,
  which is copied whole. The 61x31 frames share two outlines. For a sloped tile
  the texel of every pixel is worked out once per shape (heights of the corners,
  diagonal and outline); the last 64 shapes stay in the graphic cache, 2.5 to
  6 KB each, and leave first when memory is short. Without memory the tile is
  drawn directly.
- **Visibility** of the tiles is read from the plane of the player instead of
  asking `1378C0` for each.
- **Automatic targets.** Every idle monk looked at the 10,000 slots of the
  registry and every idle soldier at the lists of its enemies, objects scattered
  in memory. `live_places_ready` writes their tiles in one block (8 bytes each,
  freed after the scan) that only rules out those too far away; the original
  tests and their order stay. Nothing may move, appear or change hands during
  the scan.
- **Buildings report their tiles in every update.** `ps2_path.c` remembers which
  rectangles were current (8 KB) until `ps2_navigation_source_version` or the
  number of their part of the map, 16x16 tiles, changes. **Code that writes the
  terrain of a map tile or bit 4000 of the obstruction grid must raise one of
  them**, or routes will use old grids.
- **Slots of the registry.** `used` has a bit for each one with an object, and
  `ps2_object_registry_next` walks them. Only `332F60` and `333000` fill and
  empty slots; **a test that writes `objects` itself must set the bit too.**
- **What is on a place.** Each cell of the obstruction hierarchy keeps the tiles
  of its records beside their pointers (4 bytes each). A query goes only to the
  records that can be near; the original comparison decides.
- **Ground, letters and drawing order.** Short rows are copied by a loop in
  assembly and long ones by whole cache lines (`lp_copy_px`); tiles outside the
  screen are not visited; the draw list is ordered by one word for each item.

`test-live-speed` compares the target lists, the grids, the routes, the slots,
the places and the float conversion `123350` with the long way round, and
`test-live-draw-fast` the drawing order, the sprites and the minimap marks.

The optimised frames and simulation states were compared with the previous code
on several missions with units being trained and ordered; both were identical.

## Tests

Host-only targets and `make help` do not require a KallistiOS environment.

Small checks without game data:

```sh
make test-event test-campaign-progress test-movie-clock
```

Builder checks, using its own interpreter:

```sh
make test-builder PYTHON="$PWD/builder/.venv/bin/python"
```

Integration checks using the local `build/disc/` data:

```sh
make -j4 test-hal test-campaign test-live-world test-live-save
make -j4 test-hal-sanitize \
    test-campaign-sanitize test-live-world-sanitize test-live-save-sanitize
```

The live-world suite includes four synthetic 130-target scenario-effect
regressions: kill, remove, change ownership and explicit scenario-ID selection.
They check player/master/area/state filters and dense-list mutation. Effect
targets are snapshotted in their original order before execution rather than
silently truncated at 64; allocation failures propagate as trigger errors.

It also covers the villager gather/return loop against the original movement
pipeline: `check_diagonal_tree` makes a villager harvest a diagonal tree in a
crowded forest and deliver it, and `check_shallows_wake` requires a terrain
effect while walking through shallows. The live world wires the original
effect manager (`260950`/`2611E0`), reserves the collision query boundary
records, enables the per-polygon collision controller and fills the
obstruction-grid terrain classes with `1ED9B0` after map load (as `330524`
does). Without those classes every route tile looked like a temporary
obstruction and villagers stopped after their first trip. The obstruction-grid
collision gate uses an owned path-grid cache built once per distinct terrain
cost profile; obstruction changes rebuild affected hierarchy cells through
the grid callback. `1D7BB0`/`1D7BF0` select those cached grids, and the first
lookup of a profile builds its grid from the current obstructions. The cache
lifecycle and a route around a changing barrier are exercised by
`test-campaign`; the live-world test checks that the gate is active.
Terrain classes are not refreshed if terrain changes at runtime. The cache's
runtime cost has not been measured on a console.

The original effect visibility setter `261000` and per-tile drawing submission
`261040` are now ported in [ps2_sprite.c](../src/ps2_sprite.c). The latter
traverses `tile_next`, applies the original visibility and hidden flags, uses
unsigned elapsed-time division followed by signed frame comparisons/remainders,
and loops only with flag1. Flag20 requires an explicit real-clock backend.
Drawing callbacks preserve the `17DCA0(0x10)` call, shared screen-Y write and
`262570` arguments; the caller's extra word remains opaque, not an assumed
color or palette. Missing backends and invalid native chains are diagnosed.
`test-campaign` covers these submissions and failures. Thirteen original R5900
fixtures passed in Ghidra's emulator with clock/draw callees intercepted, using
the `VerifyEffectDrawPolicy.java` research script. That verified capture
predates the script's relocation to the local research folder; an organization
content-exclusion policy blocked the final script rerun from that folder.
The native test suite and SH-4 build passed after the final API changes.

`262570` is now ported and connected to the live framebuffer adapter for both
objects and terrain effects. Delta heading filters come from serialized byte12
(native record+2), headings are remapped per delta, and table order is retained
without adding an absent root. Six further R5900 emulator fixtures confirm the
ordered leaf calls and original return counts. The framebuffer adapter follows
`326B80`/`31FC94`: increasing screen-Y, regrouped stably by layer, with selection
at11 and health at30. Effects use the original tile anchor, elevation restore
and map scales30/15, rather than the movement projection's96/48. Flag20 uses
the same explicit real-clock callback for emission and rendering; the Dreamcast
loop installs its monotonic timer backend.

`test-live-world` renders real graphics3584/3585 and checks visible pixels,
hidden/finished frames, explicit looping, real-clock binding and playfield
clipping. The midpoint fixture changes31 pixels for each effect in the tested
data. The raw SLP cache retains its previous aggregate ceiling (48*192KiB), but
now evicts raw entries instead of rejecting a valid resource above192KiB.
Absent bitmap resources remain the original no-draw case and are diagnosed;
read, decode, frame-table and budget failures propagate rather than becoming
blank successful draws.

Static sprite drawing `183460`, animated drawing `183CC0` and list drawing
`1829F0` are now ported and connected. Twelve additional original R5900
fixtures verify calls to `262570`/`261ED0`, signed-low16 anchors/headings,
offset wrapping, owner-view gating, per-node frames and flag2 suppression of
subsequent equal-order nodes. The suppression applies even after a hidden
sprite, and skipped animated nodes retain their pending sound. Animation
drawing consumes `f19` once, including under fog or owner-view hiding; NULL
graphics leave it untouched. Tests also exercise actual sound interval
dispatch and explicit backend failures.

The live renderer now submits the object's actual sprite list. It no longer
selects walking/standing graphics from movement flags, normalizes every node
to the head's frame, or searches the graphic bank for a guessed building
composite. An existing but empty list paints nothing; the existing no-list
path uses only `object.graphic`, at frame0. This is an intentional removal of
approximations: missing building components must be supplied by the original
constructors/setters, not reconstructed by the renderer. The real-SLP host
fixture paints31 pixels, verifies sprite offsets against an equivalent world
translation, multiple node frames, order suppression, empty lists and clipping.
Rendering now consumes pending animation sounds even through the host API.
All six affected host/sanitizer suites and the SH-4/Builder-payload build pass
after these changes. No CDI or console validation was performed.

The manual live spawner now creates building annexes from `f178`, at the
original `f180/f190` offsets, and connects both directions of the parent/child
relationship. This supplies the Town Center's three native pieces
(618/619/620), rather than asking the renderer to invent a composite. State
retirement propagates to annexes; deletion detaches the borrowed links.
The real-SLP regression measures 13,444 additional playfield pixels from
these pieces and selects the parent by clicking the roof. Large building
sprites are no longer rejected just because both anchors lie beyond the
old 48-pixel screen margin.

Completed buildings now initialize circular vision, while ordinary foundations
retain their rectangular footprint; classes51/54 retain their original
initial circular mode. Completion removes the old footprint before revealing
the native LOS circle. The live removal adapter also mirrors the foundation's
rectangular reveal, so removal does not decrement unrelated vision outside
the footprint. Tests check external Town Center LOS and balanced
remove/reveal counts for both unfinished and completed houses.

Pointer selection, contextual orders and attack hover now hit-test the
submitted sprite pixels, not a terrain coordinate under the roof. The query
shares draw gates, ordering, frames, deltas, offsets, hotspots and mirroring
with rendering, ignores transparent/shadow pixels, and redirects annexes to
their parent. Its read-only sprite view preserves pending animation sounds.
Tests cover offsets, transparency, HUD exclusion, overlapping objects,
hidden sprites, sparse IDs and parent redirection.

Right click/controller B inside the minimap now sends a ground order to
the selected units, or sets a supported building's rally point, without
recentering the camera. Left click still recenters; build cancellation still
takes precedence. Both paths use the same host-tested inverse diamond;
edge coordinates stay strictly within the map, including rectangular maps.
The Joan regression issues a minimap order and verifies actual unit movement.
Minimap markers and world-space picking traverse occupied ID slots through
registry capacity, not the live object count.
These fixes pass `make test-live-world test-live-world-sanitize` and
`make test-campaign`; `make all builder-payload disc` regenerates the
Dreamcast executable, payload and CDI successfully. Hardware/emulator
interaction has not been verified.

`PS2_RULES_EVENTS` (26) changes these rules in new games; games saved before go on
with theirs:

- Triggers (`303720`, `302E00`): looked at once a second, when more than 1000 ms have
  gone by, counting whole seconds, and in the order in which they were made. They were
  looked at four times a second, in the order of the editor.
- A condition that lacks a parameter, or whose unit is gone, breaks its trigger for good,
  except the one that waits for that (`3014A0`, `3037D0`). An effect whose place or last
  unit is gone does nothing (`302350`).
- The five town centres, ten gates and 200 buildings (`207DF0`, `207E50`, `207DB0`) are
  also for the computers and for orders that come by the network (`2CD150`). A stretch
  that joins walls stops at 199 (`2CE130`).
- In the first three missions of William Wallace nobody goes into a town centre, a tower
  or a castle (`489AD0`).
- `2D7F90` asks `1C7860` only about the ground (`2D8000` passes 0 for the objects) and
  tells docks by their class.

End of game and Achievements. `ps2_score.c` ports the per-player score object
(`310960` builds the 56 original entries, `315F40` refreshes them, `318280`,
`318290`, `3182E0`, `3147C0` and `314880` query them). The live world now runs
the per-second player status pass: defeat when a player has no surviving
object that keeps it alive, conquest victory (`scenario+0x0008`, set by RMS
games) when no enemy remains, allied victory from `fC58`, and the trigger
effect 13 "Declare Victory". Effect 13 calls `204A90`: it only marks its
player as a winner if undecided, and the next `3319E0` pass defeats the
undecided players, so several effects can name several winners. `255BF0`,
`2FC950` and `30FBE0` size the player array from the active `f19B0` header
flags; `ps2_func_314710` does the same and reads the records of the other
slots into Gaia. A lost player's remaining objects die once total
world time exceeds 60 s, not 60 s after that player loses. When the active player wins or loses, live play pauses commands and the
world, shows 9004/9005 in the original message panel, plays cue `0x2008`
and stream `0x3201` (victory) or `0x3007` (defeat), and leaves after 5001 ms
(`2FC780`). Normal campaigns (1..4) and non-campaign games open the
Achievements screen (`.sin` 50061, `23ADC0/23C660/23E100`) with its five
tabs, player flags, winner/team markers, best-value stars, game time and
Quit button. Four player slots and left/right wrapping between tabs follow
`23ADC0` and `23E6D0`; up/down move focus to or from Quit. A selects a tab,
and Quit or B continues to the winning campaign's epilogue, the losing
campaign's mission menu, or the main menu for a non-campaign game.
Confirming the in-game Menu's Quit follows `246BE0` "QuitGameDialog": cue
`0x2008` then `2FC780` immediately, with no 9005 text, defeat state or 5 s
wait. Live play therefore captures the score summary for both game over and
Quit, in campaigns too, so the HAL's campaign-8 exception is the only bypass
of Achievements; the player's status stays 0, so its music is `0x3003`. A wonder or relic victory
(world+32 is 100 or 101) plays `0x3002` there.
Neither `2FC780`, the end-of-game path (`24C040/24DA30`) nor the status
setter `202830` reveals the map, so the port does not add a reveal.
Fatal live errors are separate from these legitimate results. Previously
`main.c` discarded the negative scenario return and silently reopened the
menu; a renderer failure could even lack a final diagnostic. Live play now
records the failing stage and simulated time/tick count, stops music/PVR and
shows an error notice before releasing the world. A held A/mouse button,
Back, or elapsed time cannot dismiss it: a fresh A press or an explicit click
on OK is required. The negative result remains an error, with no victory,
defeat or score snapshot. Restart/load failures use the same acknowledgment.
This port-only diagnostic uses the original fonts/OK label and cached cursor,
but deliberately needs no new artwork, sprite decoding or heap allocations
after a fatal failure. Tests reproduce a negative renderer with a missing
graphic binding, verify visible diagnostic/OK pixels and unchanged outcome,
and cover held-button and outside-click acknowledgment. This fixes silent
error exits; it does not identify every possible native failure in a user's
specific match or replace the original 5001-ms victory/defeat transition.
This remains a partial port of the
original screen, not the original PS2 UI code executing on Dreamcast.
The fifth tab now renders the `2Fxxxx` population history: civil/military
samples every 30 simulated seconds (`27AC90/27B4B0`), 120-sample capacity,
even-index compaction with doubled interval, event reindexing, original
normalization/minimum band heights, column interpolation, colours, legend,
background and age-event markers. Snapshot events do not retain pointers
into the released world and preserve the original head-linked event order.
The combined list follows sample/player/event order, including hidden events
in label parity and inserting the synthetic tick after player 1. Tick-label
placement follows `2F4790`: nominal font width, half string length, the
original offsets, x > 176, and even ordinal or >39-pixel distance from the
immediately preceding event. Only age-event production is connected:
battle analysis and the remaining event producers are not ported.
`185810`, `1FC1B0` and the `2F12B0` assembly establish font 4 for axes/legend,
but font 2 for player/civilization names. Black text uses the original
CLUT bank at `392F90`: `225820` selects CSA=1 for zero RGB, and `2201E0`
uploads the CLUT. Ink is opaque, edge alpha is 96/128 and the outline is
transparent; painting the outline black caused the earlier thick text.
Credits also use the original CLUT modulation for their script colours.
Other text still uses the existing two-colour renderer rather than complete
GS modulation. Logros starts cue `2008` and stream `3001` for the currently
supported victory types, or `3003` for defeat, instead of menu music `3004`.

Only William Wallace (campaign 8) bypasses Logros in original `2FC780`.
After Quit, winning campaigns run `MULTIMCD.BIN` through `2F8EA0`; losses
return without the epilogue. That overlay contains timed TEXT/PICT/SND/WND
scripts, not PSS scenario-ending videos. `ps2_multimedia.c` reads the original
localized overlay tables and scripts; all five overlays are extracted,
SHA-1 checked and included by both disc builders. The HAL uses the original
private campaign backgrounds, palettes and picture frames, draws pictures
before text, applies the stateful image fades from `1D988D0/1D98E20`, and
forces epilogue text to black as the MIPS renderer does. The 500 ms adjustment
is to TEXT/PICT duration, not start time. A advances to the earliest active
text end after one second; B skips. Narration uses a one-shot stream instead
of looping its PCM body.
After a non-final epilogue, the mission menu reopens with the completed mission
selected. A winning final mission (6 for campaigns 1..4, 7 for Wallace) opens
the `23F410` credits: `.sin` 50059, private text resource 6, five original
backgrounds, 24 centred font-2 rows and persistent `#R,G,B` colours. The
background changes every 12 seconds with one-second fades; after the last
text is read, the next zero-alpha boundary leaves the background black.
The PAL scroll is advanced in 20 ms steps, moving one pixel every second
step, recycling rows and stopping the final row at y=199. Stream `3006`
plays once; A/Start/B skips to campaign selection, also the destination
after automatic completion (`23FC40`). The completion wait uses the nominal
ADPCM music duration, not the original IOP stream-status RPC; physical playback
timing and stalls have not been verified on Dreamcast.
The result text is not yet rendered with the original PS2 panel widget.
Other differences: scores, history and status are not stored
in saves (type 3/4 maxima restart after loading), the Regicide treason
technology (`2E5030`) is not ported,
explored percentage ignores revealed-map mode, RMS players have no teams, and
the original victory-condition system is not fully ported.
`make test-live-world test-live-world-sanitize` covers scores, defeat,
conquest and allied victory; `make test-hal test-hal-sanitize` composes every
Achievements page, band pixels, missing event icons and navigation. The HAL
test also checks fixed original glyph pixels for black ink, edge coverage,
transparent outline and coloured CLUT modulation; all 155 localized epilogues
(31 missions x 5 languages), private frames/cues, fade pixels, text-advance
and deadline boundaries; and final-mission routing, all five credits
backgrounds, scrolling/recycling, final-row stop, music wait and skip.
`make test-audio` resolves the result streams and compares one-shot PCM
against the full lead/body reference, including silence after EOF.

The current constructors initialize `f0A` to zero. Its nonzero branch is now
bound to the original comparison: `object+8` is the owning player,
`player+B98` is its world, `world+98` is the signed current-player number,
and `player+BA0` is the owner's full-word number. The framebuffer tests check
matching/mismatching players and invalid owner data. The earlier interpretation
of `object+8` as a world pointer was incorrect.
The building initializer already contains the four annexes as `child[4]`;
the manual live spawn does not execute that full initializer. Object projection,
other queue mask/material paths and complete building lifecycle integration
remain unfinished. These checks do not exercise the original PS2 rasterizer or prove
Dreamcast output, memory usage or performance on a console. Neither the
renderer nor the game is claimed to be complete.

The shared live master-create callback now forwards its received `z` to
`spawn_unit_internal` instead of forcing ground level. Factories reached from
combat, actions and annex creation all use this callback. The live-world
regression creates an elevated object through the master factory and verifies
its stored height, owner and registry identity. This does not replace the
manual spawner with the full building constructor.

Correction to the earlier anchor trace: `31B8E0` selects a master from the
current player's `+70` table, not a live object. Its `master+A0` virtuals
compute and draw the construction preview. `31CDC0` supplies a corrected
tile anchor; `1C8780` derives bounds using master half-extents, whose centre
is added at `31C498..31C4D4` before the preview's `vt+50` call. That route
does not establish how live units are positioned.

The live route is `1D1150 -> object.vt+18`; buildings use
`4DC2D0+18 -> 270F80 -> 264450`. The base draw body adds the object's
`+28/+2A` offsets to the primary anchor and `+2C/+2E` to the ground
anchor, using ground Y for queue depth. Its material/selection/gating
branches remain pending.
The live motion and damage bindings incorrectly used96/48 to generate
offsets against a30/15 map. Both now use the map projection scales.
Live-world regressions verify fractional movement's four offsets and
creation/removal of a projected damage overlay in Wallace and Joan,
normally and with sanitizers. The movement X assertion failed before the
fix (72 instead of22).

The renderer now composes separate primary and ground anchors using the
shared `266D20` offset arithmetic and the tile/elevation origin verified at
`31F13C..31F150` and `31F8C0..31F8F4`. Offsets are recomputed for the
manual spawner, which does not initialize all original projection fields.
Ground Y supplies queue depth; low layers remain on the ground even when
an elevated primary anchor leaves the playfield. Full-word sums are retained
for direct graphic drawing; sprite lists perform their own original
signed16 narrowing. Same-type selection
shares the renderer's sprite-or-ground anchor culling and camera radius, so
an elevated unit with its ground layers in view is not lost. Diagnosed
callback errors propagate, including non-finite object/camera coordinates before
camera-radius rejection. Shared terrain
rounding is unchanged. Real-SLP tests cover separate anchors, fractional
camera-relative positions, clipping, health placement and non-finite input.

Sprite rendering now permits states3..6 and excludes state7+, matching
`264450`, instead of suppressing every state above2. Selection remains
restricted to living objects. Eight original R5900 fixtures verify primary
and ground dispatch, overflow differences between list/direct drawing,
ground depth, the state6/state7 cutoff and type25's per-player suppression
mask. The live renderer also applies `270F80`'s reciprocal-alliance gate
for state0 foundations with zero construction progress. Five original
fixtures and native framebuffer regressions cover asymmetric/mutual
alliances and the progress/state bypasses; this is not the whole override.

The per-object routing decisions of `1D1150` now replace the live type-based
fog heuristic. The renderer reads the raw tile visibility and uses `f57`,
the type50+ `fC6/fF4` mask overrides and class34 exception. Explored `f57=0`
objects can submit selection only; `f57=3` uses the nonzero LOS relation
and saved ghost color, not the alliance byte. Forced-visible dispatch clears
the sprite queue mask. Missing visibility/color services fail explicitly.
Real villager SLP pixels verify that a saved ghost color survives changing
the owner's current color; the check compares playfield pixels, not HUD colors.
Twenty-four original R5900 fixtures verify dispatch, color and queue-mask
restoration; native routing/framebuffer tests pass with sanitizers. This
helper does not port tile traversal, `326A80` range changes, ghost render
IDs or all material branches of the base draw method.
Selection-only dispatch goes directly through `264A70/264AD0`, without
requiring a sprite list or applying the sprite-body state, ghost-mask or
foundation gates. A framebuffer regression failed before correcting that
gate order and passes afterwards. Drag and same-type selection share the
draw gates, omit objects without a drawn sprite and propagate visibility
errors; they do not make dead objects selectable or implement PS2 render IDs.

Mouse picking now admits state0 building sprites below layer11. The original
construction SLP237 is on layer10, so the previous layer filter excluded the
visible site from both selection and right-click command targeting. Opaque
pixel, visibility, clipping and living-state checks remain unchanged; other
low-layer objects remain excluded. The native live-world regression builds a
house halfway, sends its worker away, verifies that progress stops, selects
the site through the real SLP picker and resumes through `13A280`. The same
building then completes without losing progress or paying its wood cost again.

The shared `1D0350` projection now performs offset addition/subtraction as
unsigned32 arithmetic before its signed16 stores, matching the original
`addu/subu`. Extreme signed-word origins previously triggered UBSan.
Three original CPU fixtures, including negative signed16 scales, and
campaign normal/sanitized regressions verify the wrapping fix.

`270E30` is also ported beside the existing building terrain functions:
FF is a no-op; otherwise `270BA0` completes before clearing the pending
byte. Diagnosed native errors retain that byte without rolling back writes.
Three original fixtures check dispatch/reset ordering; native terrain tests
check real painting/dirty tiles and unavailable-service errors. This flush
now binds to the live renderer for visible buildings with pending terrain,
using the same live map and owned native overlay sidecar as farm construction.
Host campaign/live/HAL suites with sanitizers pass for the anchors, followed
by live-world and terrain normal/sanitized checks for the state/flush changes.
Live-world normal/sanitized tests and the SH-4/payload build also pass after
the foundation, ghost-mask, fog-routing and selection/projection fixes. No console
validation or new CDI is implied.

The HAL link rule currently uses macOS's `-force_load` linker option.
Do not assume that particular target works unchanged on other host platforms.

Other existing targets are `test-tribe`, `test-tribe-registration`,
`test-group`, `test-spatial-delete`, `test-terrain`, `test-action`,
`test-technology`, `test-ai`, `test-rms` and `test-audio`. The first seven,
and `test-event`, also have `-sanitize` variants. See
[tests.mk](../mk/tests.mk) for exact arguments and prerequisites.
Some error messages are deliberate invalid-input cases; a passing run must
still end with a successful process exit. Do not suppress failures by piping
a build directly into `tail` without preserving its exit status.

`PYTHON` can select an existing interpreter for Make's Python commands.
Use a virtual environment for package installation; no global installation
is needed for the standard-library-only tools.

## Tools

| Tool | Role |
| --- | --- |
| [export_menu.py](../tools/export_menu.py), [drs_list.py](../tools/drs_list.py), [render_ui.py](../tools/render_ui.py) | UI extraction helpers also imported by the Builder; retain their module names and paths |
| [alldata_catalog.py](../tools/alldata_catalog.py), [slp42k.py](../tools/slp42k.py) | Original resource catalog and sprite-format inspection |
| [pss-audio.c](../tools/pss-audio.c) | PSS audio demuxer compiled by the shell movie preparation step |
| [make_boot_logo.swift](../tools/make_boot_logo.swift) | Optional macOS-only boot credit image generator |

## Builder payload and application packaging

```sh
source ~/dctools/kos/environ.sh
make builder-payload
```

This writes `builder/payload/` and `build/aoe2dc-payload.zip`. The payload
contains the compiled Dreamcast runtime and its accompanying dependency
notices; it does not contain the extracted game resources. The engine in it follows that of
the PS2 game, whose rights belong to its owners.
See the [Builder guide](../builder/README.md) for PyInstaller commands and the
[release workflow](../.github/workflows/build-release.yml) for automation.
No release or upload happens during a local `make` invocation.

## Local archives and Git hygiene

During the local reorganization, the previous `build/` workspace and the
root-level ELF/source-directory objects were moved into
`.local/archive/2026-12-02-restructure/`, without deleting them. Verified game
inputs remain at `build/disc/`. The archive contains `moves.tsv` with the exact
old/new paths and `baseline-sha256.txt` with checksums recorded before moving.
Its presence is specific to the maintainer's working copy, not a fresh clone.

Local Ghidra scripts and their investigation notes are under
`.local/research/`, unused menu prototypes under `.local/legacy/`, and optional
debug utilities under `.local/tools/`. Existing editor settings and virtual
environments stay where they were. `.local/` is ignored in its entirety.

Before any later commit:

```sh
git status --short
git diff --check
git diff --stat
git diff --cached --name-status
```

Review the staged paths explicitly. Do not force-add game data, archives,
virtual environments, payload binaries or generated disc images.

## Voices, streams and vibration

The music has 24 voices and the effects 20 (SOUNDCD `9D88`, called with 0x2C; every
instrument sample of the eight songs goes to the core with the echo and no effect does). A note without a free
voice takes the first one that is fading out, then the one with the same note, or is not
heard (`3F2C`); an effect without a free voice is not heard (`BCA0`). The port had 40
voices for the music and took the oldest. Between two songs there are 551 vblanks of
silence, 11.0 s at 50 Hz; the port counted them at 60.

Each voice has its own vibrato (controllers 14 to 17, `27C0`) and tremolo (19 to 1C, `2518`),
and controller 5 makes the pitch of a channel slide from the note before (`3344`, `5FEC`).
Four of the eight songs ask for vibrato and the first also for the other two. A note tied to
one before that has another sample keeps the old sample in the original; here it starts
again (4 of 68 ties, all in song 5002).

The long streams (menu music, victory, defeat, campaign speech) have a fixed attenuation
of 27 of 127 (`220E90`) that the sliders never change. Here the music slider still turns
them down when it is under its first position, and off at zero: that part is of the port.

The original never vibrates: its routine (`126750`; `128800` in BOOT) has no callers. It
shows nothing either when a controller is taken out during a game.

## Edges between terrains and of the fog

Added after 0.1.2, in `src/dc_live_play.c`. All the data is read from the
player's own disc when a game starts.

- `3213B0` draws a tile whose neighbours have a terrain of higher priority
  (`map+B8 + terrain*1A0`) together with those terrains. `323330` picks each
  texture, `319410` the shape of each neighbour and `319A60` mixes the texels with
  the masks of resource 97: four sets of 31 masks of 931 texels, of which the
  first two are the same. Mixed tiles are kept in a cache of 1,024 places that
  gives way when memory is needed.
- `3189B0` reads the edges of the fog (resource 90) and of what is not explored
  (91): runs of pixels for 17 slopes and 47 combinations of neighbours. `321020`
  finds the neighbours beyond and `31EEC0` draws. The edge of the map counts as not
  explored, and not as fog. The first list of each slope is the shape of the whole
  tile, which the sloped tiles of the port now follow.
- This is only drawing: neither what the player sees nor what the computer players
  know changes.
- `319DD0` draws the slopes. Resource 94 has, for each of the 17 shapes, the texels
  that each pixel mixes and its place in a light of 64x64; `324980` to `326640` choose
  the masks of resource 96 by the slopes of the eight neighbours, which darken or lighten
  a shade from 0 to 17; resource 95 turns the shade into one of nine levels, and resource
  92 gives the colour of each level. The lit pixels of a tile are kept in the table of
  mixed tiles. The screen keeps 5 bits of each colour where the original mixes 8, so a
  mixed pixel can be one step apart. The tables take about 570 KB.
- `308C20` gives the ground of the minimap: each terrain has three colours in resource
  168 (`map+BC`), for level ground and two kinds of slopes. `1A3640` keeps that picture
  and paints on it what is explored, which the fog does not darken. The port paints a
  quarter of its rows in each frame.
- The statistics page has the help of its tabs and of its button (`23ADC0`), with Y held
  as in a game. Its notice, picture `0xDBB1`, shows a triangle and is not drawn.

## The modem, and two people of one colour

- `dc_net_modem.c` is the third way to join two consoles. The original only had a modem to
  call an Internet provider, for servers that no longer exist; here one console calls the
  other. `ps2_net_modem.c` has all that does not need the hardware: the call step by step
  (dial tone, digits, engaged by its rhythm, no answer, no carrier) and the line, which is
  the framing of the serial cable (`ps2_net_wire.c`) with at most 250 ms waiting to go out.
  Another thread drives the modem of KOS, since it blocks for seconds. The bytes go straight
  to the chip: the ring of KOS waits for ever in the interrupt when the line is gone.
  While it is used it takes about 11 KB, and KOS 2 KB and a stack of 32 KB more.
- `make test-net-modem` tries the calls and the line with a pretended exchange;
  `make test-net-modem-play` plays whole games over lines of 33,600 to 2,400 bits, with
  noise, cuts and changes of speed. `mk/net_disc.sh OUT '-DNET_TEST_MODEM="12"'` makes a
  small disc that only calls (or waits, with `""`).
- `2FC350` gives the people of one colour the same player of the world, and the computers
  come after them. `ps2_rms_shared` says when, and `ps2_rms_generate_session` builds that
  world. The host gives the civilization and the team to both (`3825F0`), two peoples are
  needed to start (`379440`), and the shared one gives up only when both have (`19C880`).
  `ps2_net_match_t.sender` tells who gave each order.
- A slow line refuses what does not fit, so what cannot be lost is tried until it is taken:
  the start of the game, and that this console is ready, which goes before any turn. That
  greeting says whether the other is known to be ready; otherwise the two would answer each
  other for ever. `make test-net-slow` plays hundreds of games over slow lines without a
  world, in seconds.
- `343F90` and `343FE0`: the player's record has settings for the game of two apart from
  those of one. The host's are kept when it leaves or starts, and go to the card with Save
  settings (`377F70`) or with anything else that saves the player. `3768F0` brings them back
  with two people and with nobody's civilization, colour or team. In the card they are eight
  entries after the hotkeys, in a file of version 5, only for who has them. Without any the
  map is 144 wide: `342DF0` starts them with the second size, and those of one with the first.
- `37EA10`: the host's Reset asks 3112 and then puts the first settings back; how many play
  and their civilization, colour and team stay. The original resets the speed too, which
  is not a setting of this lobby.
- `18E070` and `2902A0`: the computers hear the number that a message begins with, 1 to 256
  (`ps2_net_order_heard`), in the same turn on both consoles, and alone too: the messages
  window can be written in. Their scripts answer some: an ally gives food, wood, gold or
  stone when asked with 3, 4, 5 or 6, from the moderate level up,
  if it has a market and more than 200 of it. For wood (4) its script must not need wood: with
  less than 100 in the dark age it does until the feudal age. For gold (5) it must have given
  up the wonder, which it does when an ally says 200. Games from before `PS2_RULES_HEARD` do not have it.
  Nobody can write in a game of the original on the PS2. `make test-net-heard`.

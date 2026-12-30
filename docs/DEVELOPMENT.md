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
  decomp_units.mk    Generated, versioned external engine source selection
  tests.mk           C/C++ host test rules
src/                 Port sources and headers; no compiler products
tests/               Host regressions and manifest tool tests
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
| `build/generated/` | Generated ELF global-storage C file and AICA firmware header |
| `build/decomp_obj/`, `build/decomp_inc/` | External engine objects and staged C headers |
| `build/host/`, `build/host_san/` | HAL host objects, normal and sanitized |
| `build/engine/`, `build/engine_san/` | Shared host simulation-test objects |
| `build/tests/`, `build/tools/` | Host test executables and the PSS audio extraction helper |
| `build/logs/` | Local build/test logs |
| `build/source-media/`, `build/cd_root/` | Movie conversion scratch files and Dreamcast disc staging |
| `builder/.venv/`, `builder/build/`, `builder/dist/`, `builder/payload/` | Builder environment, packaging outputs and local runtime payload |
| `.local/` | Local research, obsolete prototypes and reversible archives |

Do not move a Python virtual environment: its launchers can contain absolute
paths. Keep disc images, the external source checkout and the optional credit
image in the locations above so the existing default commands keep working.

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

The external engine checkout must be present at
`third_party/age-of-empires-2-decomp`, at revision
`505de76dfcb1f3a2eab081a4370d517cb16025ee`. Its source is recorded in
[the provenance file](../third_party/age-of-empires-2-decomp-SOURCE.txt).
That checkout is ignored, not vendored, and is not included in this project's
license grant. Do not copy its bundled executables or proprietary tools
into the tracked tree.

The executables published with 0.1.2 and 0.1.3 were built with small local changes to three
files of that checkout (`include/game_window.h`, `src/app/screen_manager.cpp` and
`src/app/tribe_app.cpp`) that are not included here. A clean checkout builds and
starts, but gives a different executable, and `test-runtime` and `test-hal`
(also with `-sanitize`) do not compile with it.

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
The temporary artwork and menu instance are released before movie playback.
The movie sequence is now MSLOGO, ESLOGO, the original static Konami screen,
then AGE2. Bootstrap `140910`/`144030`/`144370` supplies this ordering and the
Konami image (raw resource 197, shared CLUT 193, UV y=16..464). The logo fades
from/to black in 32 steps of 4/128 and holds for 181 ticks, matching the
original counter's `> 0xB4` condition; PAL ticks are scheduled at 20 ms.
Confirmation/Cancel skips through the fade-out. No cursor, text or menu BGM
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
bell is `2E4640`/`2E4A90` with `279B80` and `279C80`; `2E4E30` (send only the
villagers back to work) is not ported. A saved game holds patrols after its last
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
(`151120` drops state 0x262 and with it the target), and so it does here. The
change to a better target inside `14F7D0` is not ported.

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
Trigger effect 1 uses the same function. `314A10`, which numbers the teams, and
the notices to computer players (0x20A) are not ported.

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
all walk to the first enemy object. Not ported: groups `0x6C`, the
automatic groups of `sn-number-attack-groups` (always 0 in the shipped scripts),
and the extra worth of kings, wonders and castles as
targets. A dock needs a beach (terrain 2) beside it. The random maps
from before `PS2_RULES_BEACHES` have none: on those every shore will do.
From `PS2_RULES_TRANSPORTS` on, `src/ps2_ai_transport.c` ports the groups that cross
the water. Each transport is a group `0x68` (`2BCA20`). With one free, an attack
group may choose a target across (`2A2360`, `2B4580`); if so it takes the ship and
boards (state `0xB`, `2B3180`), waits for the last ones (`0xD`, `2B33C0`; those that
do not fit make another group, `2AC0A0`), and lands and attacks (`0xE`, `2B3750`)
while the ship goes home. `sn-number-forward-builders` does the same with villagers
(group `0x6B`, `2B25D0`). They land on a beach near the target (`29E360`), without
the enemies remembered there, which the original reads out of bounds. "Across" is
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
`set-difficulty-parameter` is stored but nothing reads it yet.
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
know every resource from the start; there is no hunting by group or minimum time on a task (`+AA8`/`+AAC`); a mill or
camp goes to the first free site around the closest resource, not through the
original's placement search, which is not ported.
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
Handlers 15..17 are under "Help, statistics and old messages". The actual game-screen hotkey dispatcher is not fully ported. The 2E2050 codes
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
- `lp_block_fits` tests for a free block with a `volatile` pointer. Without it
  GCC removes the `malloc`/`free` pair and assumes that it succeeded.
- `live_index_explored` also empties the allied batch of explored tiles, which
  the original clears after drawing the minimap (`1A3640`).
- Small allocations that outlive a game split the heap for the next one. The
  live-world test plays and releases several games and fails on any growth.

Per-player master tables hold only the present entries (574 instead of 750 of
576 bytes for most civilizations): `ps2_object_master_table_entry` finds one by
unit id. Decoded sprites and terrain tiles take `w * h` pixels, and the live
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
  the menu loop in `dc_decomp_play_scenario` keeps a save of the game in play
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
  buttons scroll. The help of a node appears after half a second on it, or with A.
  A on nothing tells about the civilization, and on its name opens the list.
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

## Instructions during a game

Row 0 of the options (`1DA1350`) opens the same pages as the main menu (`1DA4F40`).
`src/dc_instructions.c` draws them for both. The game reads each background to video
memory (560 KB, given back at the end) and needs up to 128 KB of its cache.

Hotkeys (row 1, `25A9E0`) stays grey. The original only opens it with a USB keyboard
(`136230`) and shows string 3110 without one, and this port has no table of keys to
change.

## Speed and place of the screen

Game Speed is slow, normal or fast: 1.5, 2 and 3 times the real time in the original
(`331270`, preference `+BCC`). This port has always run its normal at 1, so
`dc_live_play_step_ms` keeps only the proportion between the three.
`DC_LIVE_SPEED_NORMAL` is the place to change that. Keys 0x14 and 0x15 (`24C5A0`)
need a keyboard, and the lock of the speed (`188510`) is not ported.

Adjust Screen (`1D9EEC0`) moves the picture up to 32 points each way with the video
chip (`223FD0`); `hal_screen_position` writes `PVR_BITMAP_X` and `PVR_BITMAP_Y`.
It has not been seen on a console. Both options go with the player: their file is
now version 2, and version 1 loads with normal speed and the picture in its place.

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
2000 objects in all. The cliffs (`228AD0`) are not ported.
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
- **Sprites** are kept as RGB565 screen pixels. Greens 1 and 3 cannot come from
  either source format, so they mark transparent runs (with their length) and
  shadows. The cache holds 256 frames, found by hash and replaced by last use.
- **Minimap:** only the 99 tile diagonals that the original draws are visited.
  Their tiles and colours are kept in a table (up to 20 KB), and the objects to
  mark are noted while the visible ones are collected.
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
  rectangles were current (8 KB) until `ps2_navigation_source_version` changes.
  **Code that writes the terrain of a map tile or bit 4000 of the obstruction
  grid must raise that number**, or routes will use old grids.

`test-live-speed` compares the last two and the float conversion `123350` with
the long way round.

The optimised frames and simulation states were compared with the previous code
on several missions with units being trained and ordered; both were identical.

## Tests

Host-only targets and `make help` do not require a KallistiOS environment.

Small checks without game data:

```sh
make test-event test-campaign-progress test-movie-clock test-tools
```

Builder checks, using its own interpreter:

```sh
make test-builder PYTHON="$PWD/builder/.venv/bin/python"
```

Integration checks using the local `build/disc/` data:

```sh
make -j4 test-runtime test-hal test-campaign test-live-world test-live-save
make -j4 test-runtime-sanitize test-hal-sanitize \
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
signed16 narrowing. Drag uses the primary projection; same-type selection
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

## Generated manifests and tools

| Tool | Role |
| --- | --- |
| [extract_elf_globals.py](../tools/extract_elf_globals.py) | Generates `build/generated/elf_globals.c` from the local executable layout; run automatically by Make |
| [decomp_cc.py](../tools/decomp_cc.py) | Header adaptation and compilation support used by the build and manifest tools |
| [decomp_manifest.py](../tools/decomp_manifest.py) | Expensive maintainer source-selection/link-closure investigation; writes `mk/decomp_units.mk`, `src/decomp_manifest_info.h` and local reports |
| [decomp_audit.py](../tools/decomp_audit.py) | Source compilation investigation; not part of an ordinary build |
| [export_menu.py](../tools/export_menu.py), [drs_list.py](../tools/drs_list.py), [render_ui.py](../tools/render_ui.py) | UI extraction helpers also imported by the Builder; retain their module names and paths |
| [alldata_catalog.py](../tools/alldata_catalog.py), [slp42k.py](../tools/slp42k.py) | Original resource catalog and sprite-format inspection |
| [pss-audio.c](../tools/pss-audio.c) | PSS audio demuxer compiled by the shell movie preparation step |
| [make_boot_logo.swift](../tools/make_boot_logo.swift) | Optional macOS-only boot credit image generator |

Do not regenerate the engine source manifest as part of routine cleanup.
It changes the selected/link-closed source subset and needs a separate review.
The count header in `src/` is deliberately versioned with the source manifest;
it is not a disposable compiler output.

## Builder payload and application packaging

```sh
source ~/dctools/kos/environ.sh
make builder-payload
```

This writes `builder/payload/` and `build/aoe2dc-payload.zip`. The payload
contains the compiled Dreamcast runtime and its accompanying dependency
notices; it does not contain the extracted game resources. It still includes
recompiled engine code and must not be treated as exempt from licensing review.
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
  know changes. The minimap is as it was.
- Not ported: the light on the slopes (`319DD0`, resources 92 and 94 to 96) and the help
  of the statistics page, whose notice (picture `0xDBB1`) is not drawn.

# Changelog

Main changes per release. The [development guide](docs/DEVELOPMENT.md)
documents each ported routine, its original address and its current limits.

## 0.1.3 (beta)

Experimental pre-release of 2026-12-30. Only fixes on top of 0.1.2. Checked with the
tests of the project on a Mac and in Flycast, where every menu and the panels of the
game were also walked with the pad alone. **It has not been tried on a real
Dreamcast.** The known gaps and the note on the published executable of 0.1.2 still apply.

- **Water, beaches and land no longer look like squares.** The port did not blend a
  terrain with the ones around it, as the original does. All versions had it.
- **The fog and the unexplored area have soft edges**, as in the original.
- **All the missions of William Wallace can be chosen.** 0.1.2 only opened the first.
- **A game starts looking at your town or your troops** and not at another place.
- **Every button of the game set-up can be reached with the pad.**
- **The menu has music again after a game.**
- The summary of a random game shows the size of the map that was chosen.
- Diplomacy shows the civilizations in the language of the game.
- The statistics page no longer announces a help that it does not have.

In Flycast, the two heaviest missions run less than 2% slower than in 0.1.2, and a
view full of coast about 5% slower.

## 0.1.2 (beta)

Experimental pre-release of 2026-12-29. Everything since 0.1.1. Checked with the tests of the project on a Mac and in
Flycast: the 31 missions and eight random maps play in the emulator, and longer
games with random orders on the Mac. **It has not been tried on a real
Dreamcast**, and speeds are those of the emulator.

Known gaps: no network play, no cliffs on random maps, no map editor (the PS2 game
has none), the keyboard shortcuts screen stays disabled, soldiers already in a fight do not
look for a better target, a single unit cannot be taken out of a building, and
normal speed is half that of the PS2 game.

The published executable was built with small local changes to three files of
`age-of-empires-2-decomp` that are not included, so a clean checkout builds a
different one and two tests do not compile; see the
[development guide](docs/DEVELOPMENT.md).

### Missions and siege

- **Every mission starts in the age and with the technologies its author chose.** All of
  them began in the Dark Age with everything allowed. Missions already saved go on as
  they were.
- **Castles can train trebuchets**, for people and for computers, which also attack with them.
- A technology no longer stops the game when an ally is inside one of your buildings.

### Random maps

- **Random maps are drawn as in the original**: beaches between land and water, forests
  with a tree on every tile, rivers with fords, lands with natural edges and the walls of
  Fortress with their gates. Scouts no longer start in the water nor fish on land.
  Docks need a beach. Cliffs are still missing. Games saved before keep their map.

### Screens and help

- **Help while playing.** What a click would do is written at the foot of the view.
  Holding Y shows the long help of units, buildings, technologies, buttons and
  counters, with cost, hit points, attack and armour.
- **Statistics and old messages.** The three shortcuts that did nothing now show points,
  troops or villagers by work, and go back through the messages. The menu button
  blinks when an objective changes, orders leave their mark on the ground and a
  building shows the flag of its gather point.

### Less work per frame

- **Less work per frame and per turn**, with identical pictures and games: terrain,
  slopes, minimap, automatic targets and navigation grids. In the fifth mission of
  Barbarossa the screen needs about half the memory reads.

### Trebuchets and computer players

- **Trebuchets work.** They fold to move and unfold to fire, with their two buttons,
  alone or in a group. Those of the computer players do it by themselves. A game can
  be saved in the middle of it.

- **Computer players follow the rest of their scripts.** They send tributes, answer
  those they get, change stances, talk, set resources aside, build forward, put
  walls and gates around their town, use spies in a regicide and resign when they are
  lost. When something of theirs is hit, villagers fight or run by the odds or go
  into the town centre, the soldiers at hand go for the attacker, and allied
  computers turn against it. Games saved before go on as they were.

- **Computer players explore, fish, trade and attack in groups.** They only know
  what they have seen, build docks and fishing ships where their script asks, and
  their soldiers gather before they leave and walk in formation.
- **Computer players cross the water.** When their script trains transports, their
  soldiers go aboard, land on a beach near the enemy and attack, and the ship goes
  back for more. Some scripts also send villagers ahead to build. Saved games keep
  the behaviour they started with.
- **Trade works.** Carts and cogs stopped for good at the first market. Now they
  bring the gold home, also those of the human player. Saved games keep the
  behaviour they started with.

### Fixes, notices and texts

- **Two errors that ended a game are gone.** Orders near a flag that had been removed, or
  a long path on a crowded map, could stop the game.
- **The military score counts everything**: the value of what is killed and lost, and
  the buildings razed, which were counted as units.
- **Units can be queued without houses.** They wait for their turn, with a notice.
- **More notices**: a new age, pictures of what is built, trained or researched, failed
  landings, blocked exits and sites, a changed objective and spies.

- **Texts no longer cover each other.** The messages of a mission start under the
  resource bar and leave when their time is over, notices go in rows below them, and
  the name of the age makes room for the alert pictures. Every screen was checked in
  the five languages: long names, the market, groups, diplomacy, the score, the
  campaign maps, players and saved games. The text of a campaign has pages: Y turns
  them. The population limit no longer shows a stray "%d".

### Monks, repairs and formations

- **Monks convert and heal, and villagers repair.** These orders were accepted and
  did nothing. A conversion spends the monk's faith, which comes back with time,
  and buildings and other monks need their technologies. Monks with nothing to do
  heal the wounded nearby; those of the computer players also look for somebody
  to convert and keep away from enemies. Villagers mend buildings, siege weapons
  and ships for half their price, and the game says why when it cannot be done.

- **Units move and attack in groups**, as in the original. Several soldiers sent
  somewhere go in formation along one route and share out the places around the
  enemy. Four new buttons choose line, box, staggered or flank formation. Games
  saved before keep the old way of moving.
- Units set off at once when they get an order. They used to wait one step to
  look for their route.

### History, technology tree and minimap

- **History.** The entry of the main menu opens the encyclopedia of the original, with
  its 49 texts and their drawings in the five languages. The disc must be built again.
- **Instructions during a game**, from the options, with the pages of the main menu.
- **Technology tree.** Its button in Civilization Setting works: the whole tree of
  each civilization, what it lacks, what each thing needs, costs and does.
- **More command buttons**: gather point for new units, heal, convert, drop a relic,
  signal to allies and five units at once (Y held and A). The formation in use stays
  lit. Monks can now pick up relics and leave them in a monastery.
- **Minimap as in the original**: relics, gold, stone and berries, the marks of each
  mode, and the right colours for players 5 to 8.
- Texts and buttons that named the PlayStation 2 pad and card now name the Dreamcast
  controller and the VMU, in the five languages, with words of this port.
- **Game speed and screen position** can be changed in the options of a game.

### Victories, civilizations and lobby

- **Regicide** has its own defeat rule: a player loses when their king dies,
  whatever else they still own. The Treason technology is not offered, as in
  the original start of that mode.

- **The four victories of the menu work.** Only conquest did. In a standard
  game, whoever keeps a wonder standing or holds every relic until the clock
  runs out wins. Time gives the game to the best score and Score to the first
  player or team that reaches it. The original messages, sounds, clocks at the
  top right and final music are there. Wonders and the monasteries that hold
  all the relics are visible to everybody. Campaign missions with a standard
  victory have the same rules.
- **Relics are on every map of 96 or more.** They were missing from about two
  out of three maps, and the rest had all five in one heap. They now follow the
  original rule: far from the players and from each other. Saved random maps
  keep the map they had.

- **Each civilization has its own bonuses** and the team
  bonus of its allies.
- **The lobby options do what they say**: starting resources, starting age,
  revealed map, teams, colours and population (75 each with four players).
  Most had no effect.
- **Upgrades reach the units already on the map**, and moving to a new age
  changes the buildings that stand.
- Skirmish AI players now run the `randomgame` E[4] script instead of
  `ai_petersen_rules`, and starting housing comes from the native population
  storages (Town Center and houses) rather than a fixed headroom of 5.
- **Computer players run a real economy.** They read the script's questions and
  names as the original does, share their villagers between food, wood, stone
  and gold by the script's percentages, move them when one is short, pick
  berries, put mills and camps next to what they gather, and finish buildings
  left half done. In simulated games they used to stay in the first age or run
  out of food; now all of them advance and build an army.
- **A computer player no longer gets stuck in an age.** It could give the order
  to advance again and again, and each one restarted the research. Orders now go
  to a free building and share the work among those of the same kind.
- **On easier levels computer players attack with fewer soldiers**: the script's
  share on the two hardest, then three quarters, half and a quarter.

### Saved games

- **Games can be saved on a VMU** and loaded or deleted, from the menu during a
  game and from Single Player > Saved Game, with the original screens in the
  five languages. It works in campaign missions and random maps.
- A save holds only what differs from the start of the mission: units and
  their orders, resources, technologies, explored map, objectives, triggers
  and computer players. Typical games of 25 to 60 minutes take 9 to 26 KB and
  the largest one measured, with 162 units, 34 KB. A VMU has 100 KB.
- After loading, units work out their route again and arrows in flight are
  gone. A game that has already been won or lost cannot be saved.
- A save is written under a new name and read back before the old one is
  deleted, so removing the card or switching off never loses the previous
  save. Damaged saves are rejected and the game in play goes on. Files of
  other games and player profiles are not touched.
- **Restarting a campaign mission** from the menu works again. It ended the
  game with "scenario restart failed".

### Performance

- **Missions run several times faster.** Every walking unit made the game
  rebuild the route maps around it several times per second, even when nothing
  had changed. They are now rebuilt only when an obstacle or the terrain
  really differs. In the emulator most missions go from 4-9 to 20-30 frames
  per second; a real console has not been measured.
- Route searches, sprites, terrain and the minimap draw the same result with
  less work, and up to 256 decoded sprites are kept instead of 64.

### Memory and stability

- **Campaign missions load on a 16 MB console.** Barbarossa 1 and the other
  campaign missions stopped with "could not allocate native player master
  table": they needed about 18 MB of the 14.9 MB heap. Nothing was removed
  from the maps. Players that a scenario does not have are no longer created,
  civilization data that the live world has copied is released, path grids are
  built when first needed, and the unused Shift-JIS glyphs stay on the disc.
- **Barbarossa 5** keeps more than 1 MB free: per-player unit tables hold only
  the units that exist, the frame buffer has no invisible columns and decoded
  graphics no longer round their size up to a power of two.
- **Long games no longer stop with "out of memory"** while graphics could still
  be released: the compiler had removed the test that decides when to release
  them. The list of tiles explored by allies also grew for the whole game.
- The bitmap shared by some small graphics is read in 16 KB pieces when
  needed. It used to need 477 KB in one block and stopped a long game.
- A game with more than 200 arrows in the air no longer stops.
- Units killed or removed by a scenario now leave the map completely.
- **Playing several games in a row** no longer runs out of memory: routes of
  units still walking were lost at the end of each game and split the heap.
- **Objects missing from large missions:** the reduced Dreamcast object, sprite
  and action-list pools were smaller than the scenarios, so buildings and
  trees were dropped. They now have the original limits and take storage as
  they fill.
- **"live world update failed"** in missions with more than 2048 obstructions
  or a crowded map cell: the collision pool wiped its live records when it
  grew, and full cells overwrote their neighbours.
- Graphics that were not drawn lately are released when memory runs short, and
  out-of-memory messages state the bytes needed and free.
- **Arrows flying in one direction ended the game** with a drawing error: their
  bitmap has no frames for it. As in the original, nothing is drawn then.
- The fatal error notice's OK button is centred and no longer overlaps long
  messages. Slow mouse movement keeps its full speed in 16:9.

### Gameplay

- **Siege weapons do damage.** Mangonels, onagers, siege onagers, bombard
  cannons, capped and siege rams, elite war elephants and demolition ships
  attacked without hurting anybody. They now damage the area around the hit,
  including your own units near a stone, as in the original.
- **The dead leave a body, and fallen buildings rubble.** Nothing remained of
  them, and some scenery that disappeared left an invisible object behind.
- The Achievements screen shows each player in their own colour. Player 1 was
  red, player 2 green and so on.
- **Patrol.** The new button makes soldiers walk back and forth between two
  points. They fight on the way and then go on. Scenario patrols do it too.
- **Stop, stances, guard, follow and kill.** The order buttons of the original:
  units can be stopped, set to aggressive, defensive, stand ground or no attack,
  told to guard or follow, and any unit or building of the player can be
  destroyed after a confirmation. Defensive units no longer chase an enemy
  across the map: they go back to their place.
- **The market buys and sells** wood, food and stone, with the fee and the
  moving prices of the original. Computer players use it too in new games.
- **Diplomacy works.** The panel changes the stance towards each player, sends
  tributes with their fee (with a market) and sets the allied victory, and the
  game tells when another player does it. Units leave the buildings of a player
  who is no longer an ally.
- Allies share what they see only after Cartography, as in the original, in new
  games. Before, researching it could also make units attack their allies.
- The name of an order is shown while the pointer is over its button.
- **Attack ground.** Siege weapons and cannon galleons can fire at a place.
- **Town bell.** Town centers can call the villagers inside and let them go
  back to work.
- **Villagers run away when somebody attacks them** and go back to their work
  afterwards. They still fight wolves and other wild animals. Idle units that
  cannot hit whoever attacks them also step away.
- **Garrisoning.** Units can be ordered into buildings and transports with the
  new Garrison button, and let out again. Passengers add arrows to towers,
  town centers and castles. Newly trained units can be rallied straight inside.
- **Transports work:** units board, the ship sails and unloads them at the
  chosen shore. Scenario scripts can also order a landing.
- **Gates** open for their owner and allies, close behind them, and can be
  locked with a button or by a scenario script.
- **Towers, town centers and castles shoot by themselves**, and military units
  choose their targets with the original rules instead of "the nearest enemy".
- **Neutral units and buildings join you when you find them.** Thirteen
  missions rely on this: Orleans in Joan of Arc 2, the army in Joan of Arc 5,
  the ships of Barbarossa 4. They used to stay neutral for the whole mission.
- **Units that start inside a ship or building** are now really inside (Joan of
  Arc 5, Genghis Khan 5, Barbarossa 4, Wallace 5 and 7) and are not drawn on
  top of it. The landing of Wallace 7 now takes place.
- **Units no longer walk through locked gates, cliffs and large buildings** when
  there is no direct way: a search setting was left at the wrong value.
- **Change of ownership** by a scenario moves housing, cancels production, lets
  out the garrison and applies the new owner's technologies.
- Computer players are now told apart from people, which enables the original
  difficulty adjustments: easy computers build, train and research more slowly
  and see less far.
- Scenario conditions for difficulty, garrisoned units and visible objects,
  and effects for unloading, stopping and locking gates, are implemented.
- **Missions that ended by themselves:** Wallace 2 and 3 were won about a
  second after they started, because the port always created eight rivals and
  counted the missing ones as defeated. A scenario now has only its own
  players, as in the original.
- **Joan of Arc 5 and Genghis Khan 6** turned a win into a defeat when their
  final trigger also gave victory to allies. The trigger now marks each named
  player as a winner before anyone else loses.
- **Genghis Khan 2** was won after 93 seconds without playing: the AI attacked
  at once and its leader died in the player's town. AI scripts now wait for
  the scenario's signal (`event-detected`, `set-signal`, trigger effect 10 and
  condition 12).
- **AI attacks** use the soldier classes, `defend-soldier-count` and
  `sn-percent-attack-soldiers` of the scripts instead of sending every unit,
  and the AI counts villagers whatever their task.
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

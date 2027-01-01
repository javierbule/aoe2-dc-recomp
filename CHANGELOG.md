# Changelog

Main changes per release. The [development guide](docs/DEVELOPMENT.md)
documents each ported routine, its original address and its current limits.

## 1.0

The first version with everything of the original in it. Checked with the tests of the project on a Mac and in Flycast: every
mission and several random maps were started there, and one whole game was played with the pad
and the pointer by a test program, from the Dark Age to the victory, with resources to spare.
**It has not been tried on a real Dreamcast.**

- **A notice at each start**, before the movies, in the five languages: who made the port, its
  version, that the CDI is not to be shared, and that each person needs the original PlayStation 2
  disc to make their own with the Builder. It goes away by itself after twelve seconds, or with any
  button after the first one.
- **The menus went through by hand, in the five languages and every screen mode**: more room
  between the rows of Options, titles inside their plates, buttons without lines across them, and
  words no longer joined in the smallest letters. More than a hundred misprints of the original
  texts are corrected, and "Off" no longer reads "low" in French and "quiet" in German.
- **Fixed: the names and the figures of the score were blots**, letters and outline in the same dark
  colour. Now the names are white and the figures in the ink of each player, as in the original.
- **Fixed: letters broke up in the Normal screen mode with 16:9**, in the menus and in the game.
- **Fixed: a finished farm could not be chosen, nor a villager sent back to it.** The pointer
  did not see it. Now all of its ground answers. All versions had it.
- **Fixed: gold, stone, berries and trees being cut could not be chosen**, only given as the
  target of an order.
- **Fixed: a spent farm did not take the order to lay it again**, and what was left of it went
  on under the new one.
- **Fixed: villagers got stuck against a sheep**, mostly by the town center with a full load, and
  never delivered it. This one comes from the original, which loses some of the ways out around
  what a unit touches, and it is corrected here. Saved games keep the old way.
- **Fixed: units stopped in front of a long wood or shore** instead of going round it. They
  looked for the way less than a third as far as in the original.
- **Fixed: a long game could end by itself**, for two reasons. With the memory split by an hour of
  play a large drawing found no room in one piece, though there were megabytes free: now
  drawings are kept in small parts and in memory of their own, apart from that of the game, and
  give it back when the game needs it. If even so something does not fit, that part is left out
  (a picture, a message, a new way to go) instead of ending the game. And a sound that did not
  fit in the sound memory stopped the game: now older sounds make room, and at worst one is not
  heard.
- **Fixed: after a very long game there could be no room to save it**, for the same reason, nor
  to load another one from the menu of a game on a large map.
- **Fixed: Objectives or Options could end a long game** on a large map: their background did not
  find room in one piece. Now it goes to the video memory.
- **Fixed: the objectives were listed backwards**, the sentence that introduces them at the end.
- **The button of the next age says what is missing**: how many buildings and which ones, in the
  five languages, and pressing it says so too. Before, it was dark and gave only its price. As
  in the original, it is not there while the town center trains somebody.
- **The command panel is that of the original**: 15 places, each button always in its own,
  and the buildings in two pages, economic and military, instead of one long list.
- **The pad works as on the PlayStation 2** as far as its buttons reach: L opens the wide
  panel, R changes what the cross is for, X held moves the view, Y held is Shift and the long
  help. The Instructions pages show it, and three of them can be tried.
- **Each campaign mission asks for its difficulty**, as in the original. The first time it
  offers Easy; before, all were played at Moderate. Saved games keep theirs.
- **Units go through several points**: Shift, or Y, with the right button for each one, and
  the last order without it. Two consoles need the same version to play together.
- New options during a game: garrison with the right button alone, and the triggers as mouse
  buttons. The game asks whether to save the options that changed.
- Set-up of a random game: it asks before leaving, or before losing what was changed, plays
  the music of the chosen civilization at the start, and random civilizations never repeat.
- **The set-up of a random game is that of the original**: the players with their civilization,
  colour and team on one side and the settings with their icons on the other, also for two
  consoles. Team Together, All Techs and Lock Teams can be chosen again.
- Regicide is always won by conquest and offers neither victory nor resources; a death match
  has no resources and its scores start at 8000. Saved games keep theirs.
- The objectives of a random game say how it is played.
- The technology tree lights the way to what is pointed at and opens its help only when asked;
  the menu of the player has the help of its buttons.
- The keyboard of the screen has the buttons of the original: X is a space, L capitals,
  R accents and Y closes it.
- Units answer when they are told to stop or to change their stance, and the frame of the
  view on the minimap keeps its shape at the edges of the map.
- A press near a unit is enough, as in the original: units come before buildings, and pressing
  again in the same place chooses the one behind. Orders go to what the chosen units can use.
- The selection box takes a unit with any part of it inside. With none of yours it chooses what
  is near its middle, a building too. Shift or Ctrl add to the selection, and a click on
  somebody selected takes them out.
- On random maps with hills, trees, mines and buildings are drawn on the ground they stand on, and
  not below it, where a press did not find them. Saved games are put right when they are loaded.
- The wheel, the side button and the middle one (as the second side button) of the mouse can be
  chosen as hotkeys, also to move the view.
- The computers do not stop in front of a wall: a group that cannot reach its target takes
  another at once, or breaks the first wall on its way. They go through all the targets they
  know, not only four. Saved games keep how it was.
- **The players take their turns one after another**, each with its groups and its units, as in
  the original. Before, the units of all of them moved together. Saved games keep how it was.
- A building under attack blinks on the map of its owner, and the computers know of it. Before,
  only those that shoot did. In games started with this version.
- The help window of the technology tree has the size of the original.
- **Nothing of the public decompilation is used any more**: the program is built only from the
  sources of this project, KallistiOS and pl_mpeg, and takes some 125 KB less memory.
- The computers have the names of the leaders of their civilization, and the player that of
  their profile.
- The game says when the speed changes between two consoles and when the other disconnects.
- The panel of a trebuchet shows how much of its folding or unfolding is done.
- The Options of the main menu have the rows that were missing: Adjust Screen, the speed of
  the game, the garrison with the right button alone, and the triggers as mouse buttons.
- **The wide panel can be pressed**: a unit waiting in the queue leaves it, the research
  stops and the foundation is given up. Each cell has its own help.
- What another player has is no longer chosen once it goes out of sight.
- **Two consoles can play together** a random map, as in the original, with or without
  computers: Multiplayer in the main menu. They are joined by a broadband or LAN adapter in
  the same home network, by a serial cable, or by the modem: one calls the telephone number
  of the other, with nothing else in between. There is a chat, and a game can be saved and
  gone on with. Both need the same disc. Nothing goes out to the Internet. Whole games were
  tried only with the adapter of two copies of Flycast on one Mac, with an earlier build of
  this version; the cable and the modem, only with simulated lines. **Nothing was tried on
  real consoles**.
- Two people who choose the same colour in a game of two lead **one people together**
  against the computers, as in the original. It needs a computer at least.
- **The settings of the game of two are saved** with the player, apart from those of one,
  with the Save settings button; Reset puts the first ones back.
  A version from before cannot read a card with them.
- **The computers hear the numbers that are written** in the messages window (Enter, with a
  keyboard), also in a game of one: an ally may give food, wood, gold or stone when asked
  with 3, 4, 5 or 6, from the moderate level up. Only in games started with this version.
- **The game goes at the speed of the PlayStation 2**: twice as fast as in the versions
  before. Slow and fast change in the same proportion, saved games go on at the new speed,
  and the options still have the three. The missions of William Wallace always use normal,
  as in the original.
- **Resolution** in the options, and in Adjust Screen during a match: 640x480 as always, the
  full screen and, except with a VGA cable, sharp (without the flicker filter) or PAL,
  640x512 at 50 Hz as in the PlayStation 2. Each says its lines and frequency. It goes back by itself after ten seconds if it is
  not accepted. **If there is no picture, hold X and Y while the game starts.** They show the
  same part of the map and the same detail. Not tried on a real television.
- Messages and instructions stay on the screen for the time of the original at any speed.
- **The keyboard works**, with the 113 hotkeys of the original, and the Hotkeys screen
  changes them. They are saved with the player. It has not been tried on a real keyboard.
- **Walls are drawn in a line and gates turn.** Hold the button from one end to the other;
  each piece takes the shape its neighbours ask for, a gate replaces the wall under it, and
  a building is seen before it is placed.
- **Who is behind a building or a tree shows its outline** in the colour of its player. Its
  pixels were drawn as dark dots around every unit.
- **A building to place is red, pulsing, where it does not fit**, and only a farm has a
  square. A gate is seen with its posts, and a selected unit with the number of its group.
- Units in the fog, shadows on the ground and the colours of all sprites are those of the
  original.
- **The events of the missions follow the clock of the original**: they are looked at once a
  second, and one that waits for somebody who is gone no longer happens. Nobody takes
  refuge in buildings in the first three missions of William Wallace.
- The limits of town centres, gates and buildings are also for the computers.
- **Pointing takes what is meant**, not only what is under the exact pixel, and the small map
  marks units and buildings as in the original; who is attacked blinks.
- **Villagers go on by themselves** with the next building or the next bush, tree or mine.
- **Repair has its button**, and the game says what is missing to build or to research and
  when the limit of a building is reached.
- **The map sizes of the original**: 120, 144 and 168 tiles. They were 96, 120 and 144 with
  the same names. Saved games keep their map.
- **Set-up of a random game**: save and restore the settings, a random choice of map, map
  names in the language of the game and the first values of the original.
- The game announces who is defeated or surrenders and who sends a tribute. The view glides
  in the missions, and their triggers create and send units to the exact place.
- **Soldiers help each other**: the idle ones nearby, and those of allies, go for whoever
  hits a unit or a building. Who left a patrol to fight goes back to it even after another
  order, as in the original. They choose their targets as in the original, do not chase what
  they cannot reach, take the next one at once and leave wild animals alone. Saved games go
  on with the old behaviour.
- **Units turn to what they attack**, villagers take what they carry only to a place they can
  walk to, farms leave bare ground behind and the time line at the end shows the battles.
  Only in games begun with this version.
- **Blows from high ground do more damage** and from low ground less; meat spoils, and
  towers keep relics.
- The volume of music and effects, and the side a sound comes from, are those of the original.
- **The music of a match has its echo**, made by the sound chip as in the PlayStation 2. It
  has not been heard on a real console.
- A patrol can go through several points: Shift, or Y, with each click. With the pointer on
  the panel, the cross goes from button to button.
- The computers plan what they build and try again somewhere else, and warn each other.
- **Wolves attack whoever comes near and deer run away**, as in the original.
- **The computers look after their villagers better**: these take refuge in a building when
  they are attacked, share out the work by the numbers of the scripts, move to the new mill
  or camp and hunt boars together. Idle carts and boats keep away from enemies. Each computer
  follows the part of the scripts written for its civilization. Games saved before go on
  as they were.
- **A computer no longer knows of buildings that it has not seen**: one that goes up on
  ground that it explored long ago is unknown to it until somebody passes by.
- **The attacks of a computer go around the towers and castles that have killed its people**,
  when there is another way, and its transports land away from the defences that it knows.
- **The units of a player who loses stay on the map**, standing still, as in the original.
- **Fixed: some orders ended the game with an error**, such as a saved guard or follow order,
  or a building told to attack something that was gone.
- **Fixed: a unit told to go less than one tile away did not move.**
- **Random maps have cliffs**, where the original puts them. Games saved before keep their map.
- **The cliffs and trees of the missions show the pictures their author chose.** Many
  cliffs had pieces that did not meet. All versions had it. A mission saved before keeps
  the pictures it had until it is started again.
- **The slopes have light and shade**, as in the original: hills can be told apart from
  level ground.
- **The minimap has the colours of the original** for each terrain and for the slopes,
  and what you have explored stays bright under the fog.
- **The game runs faster**, more so in the missions with many units: the bars around the
  view and the ground of the minimap are no longer worked out in every frame, and texts,
  units, buildings and the ground are painted with less work. Routes, and what is in the
  way of a unit, are found with less work too. In Flycast, a match of two consoles and two
  computers on a large map goes from 16-19 to 22-26 frames per second.
- **Crowded towns no longer crawl.** With more than 48 different graphics in view the game
  read them from the disc again in every frame: in Flycast, the fifth and sixth missions
  of Saladin started at about 6 frames per second in 0.1.3, and now at 17 or 18.
- **Soldiers change to a better target during a fight**, and units with a minimum range
  keep it.
- **One unit can be taken out of a building or a ship**, and yours out of an ally's building.
- **A click on a spent farm or fish trap lays it again.** Fishing ships build fish traps.
- **The target of an order blinks** for a second and a half, and so does a unit or a
  sheep that becomes yours. Moving the gather point of a building with the order button
  marks the place and makes its sound.
- **Castles, towers and town centers attack what you point at**, and the game says when a
  target is too close for a unit or too far away for a building.
- **The population lights up** while training waits for houses or for the limit. What you
  convert over the limit is lost, and now a message says so.
- New buttons: send the villagers back to work, and research Treason when kings are in play.
- **Nobody builds on slopes that are too steep, or where nothing has been explored**, as in
  the original. Games saved before keep their rule.
- **The computers look after their town.** They repair their castles, let their villagers
  out when the danger is over, attack what others build there, choose where to build as
  in the original, give up a building site when attacked, and send monks for relics.
- **Computers have a character** in random games from the moderate level on, as in the
  original: three in ten are bullies, builders or tribute payers.
- The music of a victory or a defeat no longer starts again before the screen closes.
- **The VMU is looked at when the console starts**, as in the original: the game says if
  there is none, if it is full or if it does not answer, and lets you go on or change it.
- **START skips all the intros** and goes to the title; A or B skip one.
- The pointer moves with the three speeds of the original. On a controller without a stick
  the cross moves it, and Y with the cross moves the view. Not tried on a real controller.
- The voices of the music and of the effects, the pause between two songs and the volume of
  the menu music are those of the original, and so are its vibrato, tremolo and slides.
- **Cliffs keep away from the towns** in new random maps, as in the original. Saved games
  keep their map.
- The statistics show the number of each team, and the help of each page with Y held.
- More warnings and sounds of the original.
- **Credits of the port** in the main menu: its version, what changed in each one, and
  why the disc is not to be shared.
- **Accents**: "ò" and "ó" had each other's accent in the large letters of the disc, and "Ü" a
  tilde in the small ones. They are now right in every text.
- In a random game, a computer that the script orders to delete a building or a unit only does
  so when it has a finished one, as in the original. Saved games keep their rule.
- In long games with large armies the console no longer writes thousands of lines to the serial
  port when no more paths fit.
- **The Builder no longer carries FFmpeg**, so its downloads are smaller. For the intro movies
  it uses the one installed on the computer or the one you choose; if there is none, it says how
  to get it from its official page. Without it, the disc can be built without the movies.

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

# GB Solo Legacy

Native recompilation of the Pokémon games of the first three generations into a
single program for **Windows and Android**, with one launcher, one shared save
folder and **trading between your own save files**:

- Game Boy / Game Boy Color: **Red**, **Blue**, **Yellow**, **Gold**, **Silver**, **Crystal**
- Game Boy Advance: **Ruby**, **Sapphire**, **Emerald**, **FireRed**, **LeafGreen**

> **No ROMs are included.** You must provide your own legally obtained copies.
> The build output (`build/`, `dist/`, the APK) contains code translated from
> those ROMs and must never be shared. This project is not affiliated with
> Nintendo, Game Freak or The Pokémon Company.

*Version française : [README.fr.md](README.fr.md)*

![Launcher](docs/launcher.png)

![Legacy Home](docs/legacy-home.png)

## Features

### Games
- **Static recompilation, not emulation**: each Game Boy game's LR35902 code is
  translated to C with [gb-recompiled](https://github.com/arcanite24/gb-recompiled)
  and compiled natively; all six games live in one executable. The five GBA
  games are statically recompiled with [gba-recomp](https://github.com/JRickey/gba-recomp)
  (built-in HLE BIOS: no BIOS file needed).
- **Android**: the same launcher and games as an APK for arm64 phones, with
  on-screen touch controls, controller support and the GBA games running in
  the built-in player.
- Save states are disabled on purpose: they could desynchronize trades. Use the
  games' own save.

### Launcher
- Four tabs: **Library**, **Exchange**, **Boxes** and **Options**. Keyboard,
  controller, mouse and touch all work everywhere.
- **Library**: every game is a cartridge on a shelf, and the screen takes the
  color of the one you pick. It shows your **play time, badges, Pokédex
  progress and number of trades**, trainer name and ID, and the Pokémon waiting
  at the trade counter.
- **Light or dark** like your system, with a layout made for phones on Android.
- **Delete a save**: the **...** button next to *Continue*, then type the
  game's name to confirm. **Options > Saves > Delete All Saves** erases every
  save (type `DELETE ALL`).
- **Sync Pokédex** (top right) shares what you caught and saw between all your
  existing saves (each game up to its own Pokédex: 151, 251 or 386). It cannot
  be undone, so you type `SYNC` to confirm.

### Trading between your saves
1. **Deposit**: talk to the trade receptionist and pick a Pokémon from your
   party: Cable Club (Gen 1, right counter of a Pokémon Center), Trade Center
   (Gen 2, Pokémon Center 2nd floor), Trade Center (Ruby / Sapphire) or Direct
   Corner (Emerald, FireRed, LeafGreen). The game **saves at once**, so cloning
   is impossible.
2. **Trade**: in the launcher's **Exchange Room**, pick two deposited Pokémon
   from different games and confirm. The game's original trade animation plays.
3. **Collect**: talk to the receptionist again. You receive the Pokémon (party,
   or PC box when the Gen 1 party is full) and the game saves.

- All dialogue, menus and animations are the games' own routines, driven from
  native code.
- **Across generations**: Gen 1 ↔ Gen 2 follows the **Time Capsule** rules
  (anything goes up; only #1–151 without Gen 2 moves come back down). Gen 2 ↔
  Gen 3 conversion follows the receiving game's Pokédex (and the Network
  Machine in FireRed / LeafGreen).
- **Trade evolutions** in every generation (with or without a held item): in
  Gen 1 and 2 the evolution plays in the Exchange Room, with the trade and
  evolution music.
- Traded Pokémon keep their original trainer name and ID, like real trades
  (boosted EXP, obedience badges). Eggs and Pokémon holding Mail cannot be
  deposited.
- Trades are stored in `saves/exchange.dat`, written atomically: never a clone,
  never a lost Pokémon.

### Legacy Home
- The **Boxes** tab (**Legacy Home**) shows two panels side by side: on
  each side, pick the storage or one of your saves, then its party or one of
  its boxes. Move Pokémon one by one (pick, then drop) or a **whole box**
  at once (X / R), in both directions.
- **100 storage boxes** of 30 outside the games (`saves/home.dat`), shared by
  all generations: each Pokémon keeps its own format and is only converted
  when it enters a game.
- Same rules as the Exchange Room between generations, but **no trade
  evolution** here. A Pokémon that enters a game counts as caught in its
  Pokédex. Every save is backed up before its first change
  (`saves/backup/legacy-home-...`).
- Each Pokémon is shown with its box icon, **in its shiny colors and with a
  star when it is shiny**, and the selected one with a **summary card** (front
  sprite, level, stats, experience, ability and nature in Gen 3), read at
  runtime from your own FireRed ROM
  (or Ruby / LeafGreen / Sapphire / Emerald).
- Nothing is written until you press **Save Changes** (you are asked when
  leaving), and **Undo** takes back your last moves. **Move Box...** lets you
  pick the destination save and box (another box of the same save
  works too).
- Controls: arrows to move, L1/R1 (Q/E) to change box, L2/R2 (Z/C) to change
  save, X (R) to move a whole box, B to go back.

### Extras in Red / Blue / Yellow
- **Marina** appears in your house once you have caught 100 Pokémon and gives
  you a **Mew** (original distribution trainer "GF"). Your mother calls you to
  let you know.

- **19 PC boxes** instead of 12: in the PC, *Change box* shows two pages
  (Left / Right). Boxes 13-19 are kept in `saves/<game>.boxes` (synced to the
  cloud and deleted with the save, like the `.sav`).
- **HMs with the A button**, like in Gold / Silver / Crystal: press A in front
  of a tree that can be cut, of water or of a boulder and the game offers
  **CUT**, **SURF** or **STRENGTH**, if you have the badge and a party Pokémon
  knows the move.

### Extras in Gold / Silver / Crystal
- Once you have beaten the **Pokémon League**, your mother calls: a visitor
  from Ilex Forest is waiting at home. The **Shrine keeper** gives you a
  **Celebi** (level 30) in your house.

### Full box: switch when you throw a Poké Ball (Gen 1 and Gen 2)
- When your party and your current box are both full, the game refuses Poké
  Balls. Now, if another box has room, the battle asks first: *"BOX 1 is full!
  Switch to BOX 2?"* **Yes** switches to that box and the ball is thrown;
  **No** keeps the original behavior. Gold / Silver / Crystal use your box
  names.
- Nothing is saved for you: your next save keeps the change. Quit without
  saving and nothing has changed.

### "Already caught" icon (Gen 1 and Gen 2)
- Like in recent games, a small **Poké Ball** appears under the name of a wild
  Pokémon whose species is marked as caught in your Pokédex.

### Gym rematches (all 11 games)
- Once you've beaten a Gym Leader, a **reporter** waits near the gym entrance.
  Accept her offer and the gym trainers and the Leader battle you again, at the
  original levels or **5 to 25 levels higher**: their Pokémon evolve (by level,
  and by stone or trade from "10 LV UP"), learn new moves and get new stats.
- Each extra 5 levels gives **20 % more prize money**. "5 LV UP" is open right
  away; beating the Leader at a level opens the next one. Talk to the reporter
  again to call off a challenge. No badge or TM is given again.
- At the top level ("25 LV UP"), the Leader brings a **(semi-)legendary of the
  gym's type** (Zapdos for Lt. Surge, Kyogre for Juan, Latios and Latias for
  Tate & Liza...) and every gym trainer a strong Pokémon of that type, one
  level above their strongest. A full team swaps out its weakest Pokémon.
  Beat a Leader at that level and they have a few words for you (about their
  legendary, for those who have one).
- Once the Leader is beaten (or the challenge called off), the other gym
  trainers leave you alone again until the next rematch.
- Red / Blue / Yellow: the trainer card shows a small star per level beaten
  next to each badge number, and a big star between two pairs of small ones
  once all five are done.
- Red / Blue / Yellow: beat the first four gyms at the top level and the
  Pokémon League calls you to PROF.OAK's lab, where **Jessica** wants to see who
  this unknown trainer is. Her varied team is level 50; beat her and she gives
  you an **Eevee** (level 5). Once all eight gyms are beaten at 3 stars or
  more, the League calls again: Jessica wants a rematch, at level 70, and gives
  you a second Eevee if you win.
- Red / Blue / Yellow, after Jessica's second Eevee: a post-game story,
  **The Network's Shadow**. PROF.OAK calls you to Celadon City, where a
  Pokémon is stolen from the Pokémon Center; the trail leads to hackers in
  Diglett's Cave (cables, generators, broken screens) and to a forgotten lab
  in Vermilion City, then to the Power Plant, where four NEXUS commanders
  guard a machine that opens a portal into Cyberspace (inverted colors,
  wild Porygon, two guardians) and its core, home of the NEXUS CHIEF and
  GLITCH-0. Trainers level 60 to 85, with their own sprite, who spot you and
  walk up to you. Epilogue: PROF.OAK gives you a unique level 70 Porygon
  (Tri Attack, Recover, Hyper Beam, Conversion), shiny once moved to Gen 2.
- 8 gyms in Red / Blue / Yellow, 16 in Gold / Silver / Crystal, 8 in each Gen 3
  game (Tate & Liza's is a double battle).

### Second and third starter (all games)
- After the **2nd badge**, the professor's aide calls you and waits by the
  Pokémon Center of the 2nd gym's town; after the **5th badge**, by the one of
  the 5th gym's town. He offers the starters you don't have yet (level 5), one
  at a time.
- Red / Blue / Yellow: Cerulean and Fuchsia. Gold / Silver / Crystal: Azalea and
  Cianwood (Prof. Elm calls on the Pokégear). Ruby / Sapphire / Emerald:
  Dewford and Petalburg (message on the PokéNav). FireRed / LeafGreen: Cerulean
  and Fuchsia. In Gen 3 the aide appears after your first step on the map.

### Cloud saves (WebDAV)
- Sync your saves between PC and phone with **your own WebDAV server**:
  Nextcloud, ownCloud, a Synology/QNAP NAS, Koofr, Yandex Disk...
- Options > *Cloud > Set Up a Server*: address, user name and password (an app
  password is best). Saves go to a `GBSoloLegacy` folder there.
- Automatic sync at startup, after each game and whenever a save changes; only
  uploads while a game is running. Deleted saves are deleted online too (queued
  if offline). On Windows the password is encrypted with your Windows account.
- Example for Koofr: address `https://app.koofr.net/dav/Koofr/`, your Koofr
  e-mail, and an app password (Preferences > Password > App passwords).

### Auto-save
- Optional **save on every map change** in all 11 games: Options > *Game > Auto-Save*,
  the game's settings menu (Game Boy) or the pause menu (GBA). Silent: a small
  Poké Ball shows at the bottom left, without slowing you down.
- Never over another adventure's save (start a new game? save once by hand),
  and not in the Safari Zone, the Bug-Catching Contest, link rooms or the
  Battle Frontier challenges.

### RetroArch shaders
- Options > *Display > Shader* opens a shader menu with a **live preview** on the last
  frame of your last Game Boy game. It offers 14 of the most popular GLSL presets of
  [libretro/glsl-shaders](https://github.com/libretro/glsl-shaders), for every
  game on PC and Android: CRT (zfast, Easymode, Geom, Lottes, Guest, Royale),
  Game Boy / GBC / GBA LCD screens, sharp pixels, xBRZ and ScaleFX.
- Multi-pass presets, LUT textures, parameters and frame history are supported.
  On PC the whole pack is downloaded by the build: put any preset (your own or
  from the pack) in `dist\GBSoloLegacy\shaders\custom` to add it to the list.
  Cg and Slang presets are not supported.
- GBA games: the shader can also be changed during the game, from the pause
  menu (Left / Right).

### Controls
| Action | Keyboard | Xbox controller |
| --- | --- | --- |
| D-pad | Arrows | D-pad or left stick |
| A / B | Z / X | B / A (Game Boy layout) |
| L / R (GBA) | A / S | LB / RB |
| Start / Select | Enter / Backspace | Menu / View |
| Speed up: x1 → x2 → x3 → x5 | Tab | RT |
| Slow down | ` (key under Esc) | LT |
| Auto-fire A / B (while held) | C / V | Y / X |
| Settings menu, back to the launcher | Esc or F10 | L3 (left stick click) or Xbox button |

When sped up, the Game Boy games (Red to Crystal) keep their music and sound
effects at normal speed and pitch: the sound simply lags behind the game, and
moments where the game waits for a sound (fanfares, cries) play at normal
speed. The GBA games keep the normal pitch and play the sound in short chunks
while the game runs ahead.

Menus (launcher and games) follow the same layout: **B** (right) confirms,
**A** (bottom) goes back.

Every key and button can be rebound in **Options**, along with the volume and
the window size (up to fullscreen).

## Supported ROMs

Trading requires these exact dumps. Other dumps of the same games are detected
from the cartridge header and are playable, but without trading.

| Game | SHA-1 |
| --- | --- |
| Red (USA, Europe) | `ea9bcae617fdf159b045185467ae58b2e4a48b9a` |
| Blue (USA, Europe) | `d7037c83e1ae5b39bde3c30787637ba1d4c48ce2` |
| Yellow (USA, Europe) | `cc7d03262ebfaf2f06772c1a480c7d9d5f4a38e1` |
| Gold (USA, Europe) | `d8b8a3600a465308c9953dfa04f0081c05bdcb94` |
| Silver (USA, Europe) | `49b163f7e57702bc939d642a18f591de55d92dae` |
| Crystal (USA, Europe, rev. 0) | `f4cd194bdee0d04ca4eac29e09b8e4e9d818c133` |
| Ruby (USA, rev. 2) | `5b64eacf892920518db4ec664e62a086dd5f5bc8` |
| Sapphire (USA) | `3ccbbd45f8553c36463f13b938e833f652b793e4` |
| Emerald (USA) | `f3ae088181bf583e55daf962a92bb46f4f1d07b7` |
| FireRed (USA 1.0) | `41cb23d8dccc8ebd7c649cd8fbb58eeace6e2fdc` |
| LeafGreen (USA 1.0) | `574fa542ffebb14be69902d1d36f1ec0a4afd71e` |

## Building (Windows and Android)

Requirements: [Git for Windows](https://git-scm.com/) (for Git Bash), an
internet connection for the first build, and [Rust](https://rustup.rs) for the
GBA games (they are skipped if Rust is missing). Visual Studio is not needed:
the build installs Rust's `windows-gnu` toolchain next to the default one
(about 300 MB, once).

1. Put your ROMs (.gb, .gbc, .gba) in a folder named `Roms`.
2. Double-click **`Install.cmd`**. Choose the **install folder** (the game and
   your saves go there; by default `Documents\GB Solo Legacy`), then build the
   **Windows** version, the **Android** APK, or both. The installer shows the
   progress of the compilation (current step, progress bar, elapsed time, log).
3. **Updates**: extract the new version anywhere, put your ROMs in its `Roms`
   folder and run `Install.cmd` again with the same install folder. With
   *Keep the build cache* checked (about 5 GB in
   `%LOCALAPPDATA%\GBSoloLegacy\cache`), only what changed is recompiled: a
   few minutes instead of 10-20. *Clear cache* frees the space at any time.

Or from PowerShell:

```powershell
git clone --recursive https://github.com/starlyner-boop/GB-Solo-Legacy
cd GB-Solo-Legacy
.\build.ps1                                          # Windows
.\build.ps1 -Target both -AcceptAndroidLicenses      # Windows + Android APK
```

- Everything is portable: the build downloads its tools into `toolchain/`
  (llvm-mingw, CMake, Ninja, SDL2), nothing is installed system-wide.
- **Time**: 10 to 20 minutes for Windows (a real compilation: the CPU stays at
  100%). Android adds a portable JDK, Android SDK/NDK and Gradle (about 2 GB,
  once) and requires accepting the
  [Android SDK license terms](https://developer.android.com/studio/terms).
- **Disk space**: up to about 5 GB during the build, cleaned at the end unless
  you keep the build cache (`.\build.ps1 -Keep` keeps the intermediate files).
- Output with the installer: `GBSoloLegacy-v<version>.exe` and
  `GBSoloLegacy-v<version>.apk` (for example `GBSoloLegacy-v1.0.4.exe`) in your
  install folder, saves in its `saves\` folder; an update replaces the previous
  ones. With `build.ps1`: `dist\GBSoloLegacy\GBSoloLegacy-v<version>.exe` and
  `dist\GBSoloLegacy-v<version>.apk`.

Useful options: `GBSoloLegacy-v<version>.exe --game red|blue|yellow|gold|silver|crystal`,
`GBSoloLegacy-v<version>.exe --exchange`, `.\build.ps1 -Clean`.

## How it works

- `scripts/build.sh` identifies the ROMs, generates each Game Boy game
  separately with gbrecomp (`--prefixed-symbols`, pret symbols and a native
  patch), translates the GBA games with gba-recomp, then links everything with
  the launcher (`src/`). `scripts/build_android.sh` builds the APK from the
  same generated code.
- `patches/gb-recompiled.patch` and `patches/gba-recomp.patch` hold our changes
  to the two recompilers (speed steps, auto-fire, programmatic exit, shader
  hook, trade counters...). They are applied automatically.
- Gen 1 / Gen 2: native patches replace the trade receptionist routine
  (`CableClubNPC`, the `SetBitsForLinkTradeRequest` special). They write a small
  routine to unused WRAM and redirect the return address, so the game runs its
  own text, menu and save code step by step (`src/solo/`).
- Gen 3: the receptionist's script is redirected in memory to a script written
  in unused ROM space, whose native calls are handled by the runtime.
- Symbol files come from the [pret](https://github.com/pret) disassemblies.

## Credits

- [gb-recompiled](https://github.com/arcanite24/gb-recompiled) (MIT), the
  static recompiler and runtime for Game Boy / Game Boy Color.
- [gba-recomp](https://github.com/JRickey/gba-recomp) (MIT / Apache-2.0), the
  static recompiler and runtime for Game Boy Advance.
- [pret](https://github.com/pret) for the pokered, pokeyellow, pokegold and
  pokecrystal disassemblies and symbol files.
- [libretro/glsl-shaders](https://github.com/libretro/glsl-shaders), downloaded
  at build time (each shader keeps its own license).
- [Montserrat](https://github.com/JulietaUla/Montserrat) by Julieta Ulanovsky
  and contributors, the launcher font (SIL Open Font License 1.1,
  `assets/launcher/OFL.txt`).
- [SDL2](https://www.libsdl.org), [Dear ImGui](https://github.com/ocornut/imgui),
  [stb_image](https://github.com/nothings/stb).
- Pokémon is a trademark of Nintendo, Creatures Inc. and GAME FREAK inc. Game
  names are used only to describe compatibility.

## License

The original code of this repository is released under the [MIT License](LICENSE).
Privacy policy for cloud saves: [docs/PRIVACY.md](docs/PRIVACY.md).

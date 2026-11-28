# GB Solo Legacy

Native PC recompilation of the Game Boy / Game Boy Color games Pokémon **Red**,
**Blue**, **Yellow**, **Gold**, **Silver**, **Crystal**, and of the Game Boy Advance
games **Ruby**, **Sapphire**, **Emerald**, **FireRed** and **LeafGreen** in a single program, with one launcher, one shared
save folder and **trading between your own save files**.

> **No ROMs are included.** You must provide your own legally obtained copies.
> The build output (`build/`, `dist/`) contains code translated from those ROMs
> and must never be shared. This project is not affiliated with Nintendo,
> Game Freak or The Pokémon Company.

*Version française : [README.fr.md](README.fr.md)*

## Features

- **Static recompilation**: each game's Game Boy (LR35902) code is translated to
  C with [gb-recompiled](https://github.com/arcanite24/gb-recompiled) and
  compiled natively. All six games live in one executable.
- **3rd generation**: the five GBA games are statically recompiled with
  [gba-recomp](https://github.com/JRickey/gba-recomp) at build time and started
  from the same launcher, each in its own window (built-in HLE BIOS, so no BIOS
  file is needed). Trading is not available for Gen 3 yet.
- **Launcher**: 1st generation and 2nd generation rows, save summary (trainer
  name, date, trainer ID), trade notifications, and the **Exchange Room**.
- **Trading between saves**:
  1. *Deposit*: talk to the Cable Club receptionist (Gen 1, right counter of any
     Pokémon Center) or the Trade Center receptionist (Gen 2, Pokémon Center
     2nd floor). Pick a Pokémon from your party. The game **saves
     automatically**, so cloning is impossible.
  2. *Trade*: in the launcher's Exchange Room, select two deposited Pokémon from
     different games and confirm. The game's original trade animation plays.
  3. *Collect*: talk to the receptionist again. You receive the Pokémon (party,
     or PC box when the Gen 1 party is full) and the game saves.
  - All dialogue, menus and animations are the games' own routines, driven
    from native code.
  - Cross-generation rules follow the **Time Capsule**: anything can go from
    Gen 1 to Gen 2. Only Pokémon #1–151 without Gen 2 moves can go to Gen 1.
    Eggs and Pokémon holding Mail cannot be deposited.
  - Traded Pokémon keep their original trainer name and ID, so they behave like
    real traded Pokémon (boosted EXP, obedience badges).
- **Controls**: Xbox controller support, speed steps x1/x2/x3/x5/x10 on R2/L2,
  auto-fire A/B on X/Y.
- **RetroArch shaders**: Options > Shader lists the 600+ presets of
  [libretro/glsl-shaders](https://github.com/libretro/glsl-shaders) (CRT,
  LCD/handheld, xBR, ScaleFX...), downloaded by the build. Multi-pass presets,
  LUT textures and parameters are supported. You can add your own `.glslp`
  presets to `dist\GBSoloLegacy\shaders`. Cg and Slang presets are not supported.
- **Deleting saves**: open a game in the launcher, choose *Delete save* and
  type the game's name to confirm. Options > *Delete all saves* erases every
  save (type `DELETE ALL`). When a cloud server is set up, the cloud copies are
  deleted too.
- Save states are disabled on purpose: they could desynchronize trades.

## Supported ROMs

Trading requires these exact USA/Europe dumps. Other dumps of the same games are
detected from the cartridge header and are playable, but without trading.

| Game | SHA-1 |
| --- | --- |
| Red | `ea9bcae617fdf159b045185467ae58b2e4a48b9a` |
| Blue | `d7037c83e1ae5b39bde3c30787637ba1d4c48ce2` |
| Yellow | `cc7d03262ebfaf2f06772c1a480c7d9d5f4a38e1` |
| Gold | `d8b8a3600a465308c9953dfa04f0081c05bdcb94` |
| Silver | `49b163f7e57702bc939d642a18f591de55d92dae` |
| Crystal (rev. 0) | `f4cd194bdee0d04ca4eac29e09b8e4e9d818c133` |
| Ruby (rev. 2) | `5b64eacf892920518db4ec664e62a086dd5f5bc8` |
| Sapphire | `3ccbbd45f8553c36463f13b938e833f652b793e4` |
| Emerald | `f3ae088181bf583e55daf962a92bb46f4f1d07b7` |
| FireRed | `41cb23d8dccc8ebd7c649cd8fbb58eeace6e2fdc` |
| LeafGreen | `574fa542ffebb14be69902d1d36f1ec0a4afd71e` |

## Building (Windows and Android)

Requirements: [Git for Windows](https://git-scm.com/) (for Git Bash), an
internet connection for the first build, and [Rust](https://rustup.rs) for the
3rd generation (the GBA games are skipped if Rust is missing).

1. Put your ROMs (.gb, .gbc, .gba) in a folder named `Roms`.
2. Double-click **`Install.cmd`**. The installer lets you build the
   **Windows** version, the **Android** APK, or both, and shows the progress of
   the compilation (current step, progress bar, elapsed time, log).

Or from PowerShell:

```powershell
git clone --recursive https://github.com/starlyner-boop/GB-Solo-Legacy
cd GB-Solo-Legacy
.\build.ps1                                          # Windows
.\build.ps1 -Target both -AcceptAndroidLicenses      # Windows + Android APK
```

The Android build downloads a portable JDK, Android SDK/NDK and Gradle into
`toolchain/android` (about 2 GB, once) and requires accepting the
[Android SDK license terms](https://developer.android.com/studio/terms). The
APK is written to `dist\GBSoloLegacy.apk` (arm64 phones).

Cloud saves use **your own WebDAV server** (Nextcloud, ownCloud, Synology/QNAP
NAS, Koofr, Yandex Disk...): Options > *Cloud saves (WebDAV)*, enter the
WebDAV address, user name and password (an app password is best). Saves are
kept in a `GBSoloLegacy` folder there and synced between your PC and phone.

The build downloads a portable toolchain into `toolchain/` (llvm-mingw, CMake,
Ninja, SDL2), so nothing is installed system-wide. It then translates each ROM
to C and compiles everything into `dist\GBSoloLegacy\GBSoloLegacy.exe`.

- **Time**: 10 to 20 minutes depending on your machine. It is a real
  compilation, so the CPU stays at 100% the whole time.
- **Disk space**: up to **4.6 GB** during the build. The intermediate files are
  deleted at the end, leaving only `dist\GBSoloLegacy` (about 330 MB). Use
  `.\build.ps1 -Keep` to keep them.

Saves are stored in `dist\GBSoloLegacy\saves\`.

Useful options: `GBSoloLegacy.exe --game red|blue|yellow|gold|silver|crystal`,
`GBSoloLegacy.exe --exchange`, `.\build.ps1 -Clean`.

## How it works

- `scripts/build.sh` identifies the ROMs, generates each game separately with
  gbrecomp (`--prefixed-symbols`, pret symbols, and a native patch), then links
  everything with the launcher (`src/`).
- `patches/gb-recompiled.patch` holds our changes to gb-recompiled (speed steps,
  auto-fire, programmatic exit, `--prefixed-symbols`, disabled save states). It
  is applied automatically.
- The native patches replace the trade receptionist routine (`CableClubNPC` in
  Gen 1, the `SetBitsForLinkTradeRequest` special in Gen 2). They write a small
  routine to unused WRAM and redirect the return address, so the game runs its
  own text, menu and save code step by step (`src/solo/`).
- Symbol files come from the [pret](https://github.com/pret) disassemblies.

## Credits

- [gb-recompiled](https://github.com/arcanite24/gb-recompiled) (MIT), the
  static recompiler and runtime for Game Boy / Game Boy Color.
- [gba-recomp](https://github.com/JRickey/gba-recomp) (MIT / Apache-2.0), the
  static recompiler and runtime for Game Boy Advance.
- [pret](https://github.com/pret) for the pokered, pokeyellow, pokegold and
  pokecrystal disassemblies and symbol files.
- Pokémon is a trademark of Nintendo, Creatures Inc. and GAME FREAK inc. Game
  names are used only to describe compatibility.

## License

The original code of this repository is released under the [MIT License](LICENSE).
It grants no rights to any game, ROM or trademark. gb-recompiled is MIT-licensed
by its authors.

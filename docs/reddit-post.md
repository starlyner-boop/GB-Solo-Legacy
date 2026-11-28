**Title:** I made GB Solo Legacy: Gen 1–3 Pokémon statically recompiled to native PC code, in one launcher, with trading between your own save files

---

Hi everyone! I wanted a single place to play my Pokémon cartridges on PC, with one more thing: being able to **trade between my own save files** without needing a second console or a second person. So I made **GB Solo Legacy**.

**What it is**

- **Static recompilation, not emulation**: each game's code is translated ahead of time into C and compiled into a native Windows program. Game Boy / Game Boy Color games use [gb-recompiled](https://github.com/arcanite24/gb-recompiled), and GBA games use [gba-recomp](https://github.com/JRickey/gba-recomp).
- **11 games in one launcher**:
  - Gen 1: Red, Blue, Yellow
  - Gen 2: Gold, Silver, Crystal
  - Gen 3: Ruby, Sapphire, Emerald, FireRed, LeafGreen
- **Exchange Room (Gen 1 & 2)**:
  - Talk to the Cable Club / Trade Center receptionist in any Pokémon Center and leave a Pokémon for trade. The game saves right away, so cloning is impossible.
  - In the launcher, pick two deposited Pokémon from different saves and confirm. The **original in-game trade animation** plays.
  - Go back to the receptionist in each game to collect your new Pokémon.
- **Cross-generation trades follow the real Time Capsule rules**: only #1–151 without Gen 2 moves can go back to Gen 1. Traded Pokémon keep their OT and ID, so they get boosted EXP and can disobey, just like a real trade.
- **QoL**:
  - Xbox controller support
  - speed steps x1 / x2 / x3 / x5 / x10 on R2 / L2
  - auto-fire A / B on X / Y
  - L3 + R3 opens the settings menu
  - the GBA real-time clock follows your PC's clock

**No ROMs included.** You bring your own legally obtained cartridge dumps. You build the executable yourself because it contains code translated from your ROMs, so it can't be shared. `build.ps1` does everything: it downloads a portable toolchain (nothing is installed system-wide), recompiles the games and cleans up afterwards. Expect 10–20 minutes and up to ~5 GB of temporary disk space. Rust is needed for the GBA games.

**Known limitations**

- Windows only for now.
- Trading for Gen 3 isn't done yet. It's next on the list.
- Gen 2 trading hasn't been tested as much as Gen 1.

**Links**

- GitHub: https://github.com/starlyner-boop/GB-Solo-Legacy
- Latest release (source archive + build instructions): https://github.com/starlyner-boop/GB-Solo-Legacy/releases/latest

This project was built with AI assistance (Claude), on top of the excellent open-source recompilers above. Huge thanks to their authors and to the [pret](https://github.com/pret) disassembly projects.

Feedback and bug reports are very welcome!

*Not affiliated with Nintendo, Game Freak or The Pokémon Company. Game names are only used to describe compatibility.*

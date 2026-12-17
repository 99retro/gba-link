<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="brand/logo-mark-dark.svg">
    <img src="brand/logo-mark.svg" width="128" alt="GBA Link">
  </picture>
</p>

<h1 align="center">GBA Link</h1>

<p align="center">
  An ESP32-S3 on the Game Boy Advance's link port that puts the console online:
  RetroAchievements, save backups, Google Drive, Discord and Home Assistant, on a real GBA
  with an EZ-Flash Omega Definitive Edition.
</p>

<p align="center">
  <a href="https://github.com/99retro/gba-link/actions/workflows/ci.yml"><img src="https://github.com/99retro/gba-link/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="https://github.com/99retro/gba-link/releases/latest"><img src="https://img.shields.io/github/v/release/99retro/gba-link" alt="Release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/99retro/gba-link" alt="License"></a>
  <a href="https://99retro.github.io/gba-link/"><img src="https://img.shields.io/badge/site-99retro.github.io-4b3f9e" alt="Site"></a>
</p>

<p align="center">
  <img src="docs/img/web-home.webp" width="270" alt="Now playing">
  <img src="docs/img/web-trophies.webp" width="270" alt="Achievements">
  <img src="docs/img/web-saves.webp" width="270" alt="Save copies">
</p>

## What it does

- **RetroAchievements** (softcore) on the real console: unlocks, rich presence, points, all on the Link's web page.
- **Save copies**: one minute after a game starts and every ten minutes, the Link reads the save from the cartridge and keeps it when it changed (ten per game). Download it as the EZ-Flash's `.sav`, or in the layout emulators use.
- **Google Drive**: every new copy also goes to a folder "GBA Link" in your Drive.
- **Discord**: your profile shows the game and what you are doing in it, with no computer on.
- **Library**: pick the microSD card on the page; ROMs are hashed in your browser, nothing is uploaded. The Link learns each game's MD5, save type and name.
- **microSD manager** on the [site](https://99retro.github.io/gba-link/roms.html): games with their save type and save, add/rename/delete, back up and replace saves, all in the browser.
- **Play history** and favourites, **Home Assistant** through MQTT discovery, a **status LED** on the board, an optional **password** for the page, the running game's **Wikipedia summary** on Home, **cheats** per game (CodeBreaker without encryption, address:value).
- **Updates** from GitHub releases with one click (or by themselves, never while a game runs).
- **Experimental** (kernel agent v3-v8): restart the game, go back to the EZ-Flash menu (checked on the cartridge with v3); put a save copy back into the cartridge (v4 on, checked on the cartridge); a box with the achievement at the top of the GBA's screen (v6 on, cleanest with v8; v4 and v5 flash the screen).

  ![The achievement notice, in mGBA](docs/img/notice-mgba.png)

## How it works

The EZ-Flash Omega DE runs games from a microSD. GBA Link's kernel ([99retro/omega-de-kernel](https://github.com/99retro/omega-de-kernel), a fork of the official K1.03) does everything the official one does, and when a game is started with **BOOT WITH ADDON** it also places a small *link agent* (about 800 bytes) in the game's interrupt handler. The ESP32 talks to that agent through the link port in multiplayer mode, 16 bits at a time, and can read any of the GBA's memory: work RAM, save RAM, ROM, I/O. That is all RetroAchievements and the save copies need.

- Games on the microSD are never modified. **CLEAN BOOT** runs a game exactly as the official kernel does, with no agent.
- Every run of words is read twice and only kept when both readings agree, so a flipped bit on the wire can't unlock an achievement.
- The EZ-Flash copies the cartridge's save RAM to `SAVER/<game>.sav` byte for byte, so a copy the Link makes *is* that file.

## What you need

| | |
|---|---|
| Console | Game Boy Advance (any model with a link port) |
| Cartridge | EZ-Flash Omega Definitive Edition (tested: K1.03, FW 6, Rev. B) |
| Board | ESP32-S3 DevKitC-1 **N16R8** (16 MB flash, 8 MB PSRAM) |
| Cable | a GBA link cable you can cut, or a link port breakout |

### Wiring

Four wires. The GBA's link port, looking into the console's socket:

| Link pin | Signal | ESP32-S3 |
|:-:|---|---|
| 1 | VCC 3.3 V | **not connected** |
| 2 | SO | not used |
| 3 | SI | GPIO 13 |
| 4 | SD | GPIO 12 |
| 5 | SC | GPIO 11 |
| 6 | GND | GND |

Wire colours differ between cables: find each pin with a multimeter before you solder. The ESP32 is powered from its own USB-C, never from the link port.

## Install

1. **Firmware**: open the [site](https://99retro.github.io/gba-link/) in Chrome or Edge and press *Install* with the board on USB, or download `gba-link-<version>-*.bin` from the [latest release](https://github.com/99retro/gba-link/releases/latest). The Link starts a Wi-Fi network called **GBA-Link**; join it and pick your Wi-Fi.
2. **Kernel**: copy `gba-link-kernel-1.03.bin` from the release to the root of the microSD as **`ezkernelnew.bin`**, put the card in the EZ-Flash, and power on holding **R**. The upgrade screen is the official one. To go back, do the same with the official `ezkernelnew.bin` from EZ-Flash.
3. **Play**: start a game with **BOOT WITH ADDON**. Open **http://gbalink.local/** (or the IP the Link shows), log in to RetroAchievements and, in *Library*, read your microSD once.

### Which kernel

| File | Agent | Status |
|---|---|---|
| `gba-link-kernel-1.03.bin` | v2: reads memory | tested on the cartridge |
| `gba-link-kernel-1.03-v8-experimental.bin` | v8: also writes memory, resets the game, draws the achievement notice | resets and writes checked on the cartridge (v3/v4); the notice tested in mGBA |

Why v4: on the cartridge, with *Castlevania: Aria of Sorrow* (a game that holds the link interrupt back), a v3 byte served late landed one place off, sometimes in a run already checked, and the game stopped answering. In v4 each byte names the low 4 bits of its address and the agent refuses it when they don't match. The Link refuses to put a save back with v3.

Both are built in CI from fixed commits of the fork (`tools/build_kernel.sh`), bit for bit the same as the files that were tested.

## Case

<p align="center"><img src="docs/case/render-all.webp" width="600" alt="Case"></p>

A printable case for the ESP32-S3 (38 × 69 × 11 mm): the link cable runs inside a channel beside the board and leaves through the short side opposite the USB ports, held by three ribs that bend it so a tug doesn't reach the solder joints. Two lids: one with a D-pad and A/B, one with the logo; multicolour versions included. Prints without supports, about 40 minutes on a Bambu Lab A1. STLs in [`docs/case/`](docs/case) and in each release; sources and notes in [`case/`](case).

## Building

```sh
cd firmware && pio run -e link             # firmware (the page is embedded at build time)
pio run -e ota -t upload                   # update a Link on the network (gbalink.local)
python3 tools/dev_server.py                # the page with a fake Link, at http://localhost:8790/
tools/release.sh                           # firmware into docs/firmware, both kernels into kernel/ (needs Docker)
```

A release is a tag: `git tag v0.2.0 && git push --tags` builds everything and publishes it with that version's part of [CHANGELOG.md](CHANGELOG.md).

## Limits

- Softcore only: the Link reads memory a few times a second, not every frame.
- The agent is there only with BOOT WITH ADDON. Games that use the link port themselves (multiplayer, e-Reader, GameCube link) can't use it while the Link is attached.
- Google Drive and Discord log in with codes (no password typed on the Link), through the 99retro apps.
- Not affiliated with Nintendo, EZ-Flash or RetroAchievements.

What comes next: [ROADMAP.md](ROADMAP.md).

## Prior art

- [CanoFlash](https://hackaday.io/project/206669-canoflash-online-multiplayer-for-original-gba): an ESP32-S3 on the link port for online multiplayer in homebrew games built with its SDK.
- [gba-link-connection](https://github.com/afska/gba-link-connection): the reference library for the link port's modes.
- [GB Operator](https://opencritic.com/news/18251/retroachievements-gb-operator-collab-lets-you-earn-achievements-in-classic-game-boy-games-techraptor): RetroAchievements for real cartridges, played on a PC.
- Siblings: [PS1 Link](https://github.com/99retro/ps1-link), [SC64 Link](https://github.com/99retro/sc64-link), [SAROO Link](https://github.com/99retro/saroo-link).

## License

GPL-3.0. The kernel fork keeps EZ-Flash's Apache-2.0 license. [rcheevos](https://github.com/RetroAchievements/rcheevos) is MIT.

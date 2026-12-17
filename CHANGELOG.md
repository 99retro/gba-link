# Changelog

## 0.4.1 — 2026-12-17

- **Wi-Fi in the Online tab, first**, above Discord: the network the Link is on with its signal, and the networks around as a list (strongest first, one row per name, signal bars, a lock on the ones with a password), looked up as the tab opens. A click on one opens its password and Join right under it; "Other network…" is for a hidden one.

## 0.4.0 — 2026-12-17

- **14 languages**, the same as SAROO Link's: Português, English, Español, Français, Deutsch, Italiano, Polski, Română, Svenska, Ελληνικά, Русский, 日本語, 简体中文 and 繁體中文, on the Link's page, the site and the microSD manager. Chinese for Taiwan, Hong Kong and Macau browsers opens in 繁體中文.
- **Wi-Fi first under System**, as on SAROO Link; the RetroAchievements login moved to the Trophies tab, beside the achievements.
- **The microSD manager in the new pattern**: the language key with its flag, and the page's own box (instead of the browser's) to confirm a delete, name a game or pick the folder. Its texts live in `docs/lang/<code>.json` with the site's, checked by `tools/check_lang.py`. The site's language key is the same one (`docs/kit.js`, `docs/kit.css`, `docs/sprites.css` drawn by `tools/pixel_art.py`).

## 0.3.9 — 2026-12-17

- **The page in SAROO Link's pattern**: the mark, the language and the tabs in a column beside the page (over it on a phone), each tab with its pixel icon; the language a key with its flag that opens the list of them; every "are you sure?" in the page's own box instead of the browser's; picking the ROM file a key like the others. The game with no RetroAchievements icon yet shows a cartridge instead of a broken picture.
- **A new mark**: the Game Boy Advance with a trophy on its screen and waves out of its link port, on a slab of its bezel (`tools/pixel_art.py` draws it, the page's icons and flags).

## 0.3.8 — 2026-12-17

- **The achievement box without blinks** (agent v7, no new kernel): the flag goes on and the pings start under one hold of the link (it blinked twice as it came on); the pings run with no gap while the box shows, at most ~0.45 ms apart, above the web and saves tasks on that core (a yield every 10 ms left 1.8 ms without a word, beat against the frame and blinked in pairs); on the way out, a block of the game's graphics it rewrote meanwhile stays as the game has it (putting back the copy from 4 s before showed Castlevania's streamed sprite tiles stale for frames). The log shows the pings' worst gap. Checked on the cartridge with Castlevania: one blink is left now and then, when the game updates its sprites after the last line the box can be copied on. An agent v8 that copied on any line but the box's own garbled the game's own sprites on the cartridge and was dropped (it is still recognised).

## 0.3.7 — 2026-12-17

- **Agent v7** (`gba-link-kernel-1.03-v7-experimental.bin`): the box is copied only late in the VBlank (line 192 on). With v6 a copy could land while the box's lines were drawn and the box showed small tears (seen on the cartridge); it also cost the game CPU at the ~0.5 ms ping pace. v6 still works as before.

## 0.3.6 — 2026-12-17

- **The badge in the achievement box** (agent v6, no new kernel): the Link fetches the achievement's badge from RetroAchievements, shrinks it to 16x16 and draws it at the box's left in the 12 colours it uses most (the box's own palette has 13 free); 13 characters a line beside it. The box is drawn again about every 0.5 ms while it shows (it flickered at one word per 1.5-2 ms) and leaves in one step, through one byte of the flag (sliding it up moved the four sprites one byte at a time and tore them for a frame). `POST /api/diag/flash` takes `badge=` (a badge number) to try it. Seen in mGBA; sent to the cartridge.

## 0.3.5 — 2026-12-17

- **Cheats**, as on SAROO Link but with no kernel change: a Cheats panel on Home for the running game; the codes are kept on the Link (`/cheats/<key>.txt`) and written into its work RAM twice a second (agent v4 on). CodeBreaker codes without encryption (`3AAAAAAA 00VV`, `8AAAAAAA VVVV`, master codes skipped) or `address:value`; encrypted codes are named as not understood. Checked on the cartridge with Castlevania (a byte the game leaves alone). Host test: `tools/test_cheats.cpp`.

## 0.3.4 — 2026-12-17

- **What the game is**, as on SAROO Link: Home shows the summary and picture of the running game's Wikipedia page, in the page's language or else English, fetched by the browser (`docs/img/web-home-wiki.png`).

## 0.3.3 — 2026-12-17

- **A password for the page**, as on SC64 Link: off by default; set in Settings, it guards the page, its API and updates over Wi-Fi (HTTP Basic, user `gba`). Checked on the device: 401 without it, 200 with it, open again once removed.

## 0.3.2 — 2026-12-17

- **Status LED** on the ESP32-S3 board, as on SC64 Link: gold blinking for eight seconds after an unlock, green while a game's agent answers, blue blinking while the Wi-Fi setup network is up, dim white otherwise.
- **Achievement box checked on the cartridge** (agent v6, Castlevania): shown for four seconds; it now slides up off the screen and its sprites are hidden before the game's tiles go back (before, the box broke up while they were put back). Each piece written to the GBA is tried three times.

## 0.3.1 — 2026-12-17

- **Achievement notice, agent v6** (`gba-link-kernel-1.03-v6-experimental.bin`): with v5 the box lasted a single frame on Castlevania, which streams its sprites into the same VRAM and owns the VCount interrupt. The box now waits at the end of EWRAM (0x0203F800, only when the game leaves that zeroed) and the agent draws it again at each serial interrupt while the ESP pings, for four seconds; then the game's tiles, palette and OAM go back the same way and that memory is zeroed. Agent v5 now gets the white flash.

## 0.3.0 — 2026-12-17

- **Achievement notice on the GBA's screen** (kernel agent v5, `gba-link-kernel-1.03-v5-experimental.bin`): a box at the top with the achievement's title and points, for four seconds, drawn with four sprites (OAM 124-127, OBJ palette 15, the last tiles of OBJ VRAM). The agent puts them back every frame after the game's own OAM update; the game's sprites, palette and tiles are put back afterwards. With agent v4 the screen flashes instead.
- `/api/diag/flash` shows a test notice.

## 0.2.5 — 2026-12-17

- `/api/diag/flash`: the unlock flash on demand, to check it on a game.
- Agent v4 checked on the cartridge: a whole 32 KB save put back into *Castlevania: Aria of Sorrow* and read back identical, with the game running.

## 0.2.4 — 2026-12-17

- **Unlock flash**: with agent v4 the GBA's screen flashes white three times when an achievement unlocks (the agent now writes the blend registers 0x50-0x55, and no other I/O). Games that rewrite those registers every frame hide it.

## 0.2.3 — 2026-12-17

- **Kernel agent v4** (`gba-link-kernel-1.03-v4-experimental.bin`, replaces v3): each byte written names the low 4 bits of its address and the agent refuses it when they don't match its own. With v3 a byte served late could land one place off (seen on the cartridge with *Castlevania: Aria of Sorrow*).
- Putting a save back into the cartridge needs agent v4; afterwards the Link reads the whole save back and fixes any byte that differs (up to four passes) before it reports success.
- `/api/diag/write`: one byte written with every answer on the cable shown, for diagnosis.

## 0.2.2 — 2026-12-17

- When Google Drive gets linked, the newest copy of every game the Link already kept goes up too, not only the copies made afterwards.

## 0.2.1 — 2026-12-17

- **microSD manager** on the site (https://99retro.github.io/gba-link/roms.html): open the EZ-Flash's card in Chrome or Edge and see every game with its save type and its save; add, rename (the save follows) and delete games; download, replace (the old one is kept as `.sav.bak`) and back up every save at once. Nothing leaves the computer. The Link's Library has a button to it.
- The log says when a save copy was made and nothing had changed since the last one (the Home Assistant button now always leaves a trace).

## 0.2.0 — 2026-12-17

- **Library**: pick the EZ-Flash's microSD (or a ROM folder) on the Link's page; every `.gba` is hashed in the browser (nothing is uploaded) and the Link learns its MD5, save type and name. RetroAchievements uses the exact ROM.
- **Save copies**: while a game runs the Link reads its save from the cartridge one minute after it starts and every ten minutes, keeps the copy when it changed, ten per game. Download it as the EZ-Flash's `.sav` or in the layout emulators use (EEPROM blocks byte-swapped).
- **Google Drive**: every new copy also goes to a folder "GBA Link" in your Drive (`drive.file` permission only).
- **Discord**: your profile shows the game, its RetroAchievements rich presence and your progress, with no computer on.
- **Home Assistant**: MQTT discovery, game, achievements, points, last unlock, a button to copy the save.
- **Play history**: time played per game, favourites.
- **Updates**: the Link checks GitHub releases and installs a new firmware with one click, or by itself when no game runs.
- **The GBA** (needs kernel agent v3, experimental): restart the game or go back to the EZ-Flash menu from the page; put a save copy back into the cartridge.
- A new page in pixel art, in the GBA's colours, English and Portuguese.
- A printable case for the ESP32-S3 with a channel for the link cable.
- Kernel: `gba-link-kernel-1.03.bin` (agent v2, reads only, tested on the cartridge) and `gba-link-kernel-1.03-v3-experimental.bin` (agent v3: writes and resets, tested in mGBA only).

## 0.1.1

- A run of words only counts when two readings agree: no more false unlocks from a bit flipped on the wire.

## 0.1.0

- First firmware: Wi-Fi, web page, RetroAchievements (softcore) through the link agent in the EZ-Flash kernel.

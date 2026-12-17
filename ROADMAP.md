# Roadmap

What's done is in [CHANGELOG.md](CHANGELOG.md). What's next, roughly in order:

## Needs the console in hand
- [x] Agent v3 on the cartridge (17/12): writes to work RAM land, *Restart the game* and *Back to the EZ-Flash menu* work.
- [x] Save RAM writes with an SRAM game (Castlevania: Aria of Sorrow, 17/12): one byte changed and put back, checked.
- [x] Agent v4 on the cartridge (17/12): a whole 32 KB save put back into Castlevania twice, read back identical, the game kept running (16 bytes fixed by the read-back pass, 785 with v3).
- [ ] EEPROM games (Zelda): the agent writes but save RAM does not change while the EZ-Flash plays EEPROM. Write through the EEPROM protocol, or keep the microSD route (the site's manager).
- [ ] Try more games with BOOT WITH ADDON (SRAM, FLASH 64K/128K, EEPROM 512): agent attaches, save copy size and content match `SAVER/*.sav`.
- [ ] FLASH 128K saves: the Link can only read the bank the game selected; read both banks (switch bank through the agent, v4).
- [ ] Print the case, measure the real cable, tune `RIB_P`, `HOLE`, `CH_W` in `case/build_case.py`; check Wi-Fi with the cable beside the antenna.
- [x] microSD manager on the real card (17/12): 1140 games listed; replace save (old one kept as .sav.bak), rename (the save follows), delete.
- [x] Discord and Google Drive logins end to end on the device (17/12: presence shown, a save copy sent to Drive).

## Software
- [x] Unlock flash with agent v4 seen on the cartridge (17/12).
- [x] Agent v6's achievement box seen on the cartridge (17/12, Castlevania) (tested in mGBA, 1D and 2D OBJ mapping, with the game trashing OBJ VRAM every frame). v5 lasted one frame on Castlevania: the game streams sprites into the VRAM that held the box. Games that use the end of EWRAM get the white flash instead. Later: a wider box or scrolling for long descriptions, the badge.
- [ ] Hardcore mode: needs reading every frame (agent pushes a snapshot each VBlank).
- [ ] GBA Link's own Discord application and Google app name (it shares SAROO Link's today).
- [x] ROM management on the microSD from the site (0.2.1).
- [ ] In the manager: which games have achievements (RetroAchievements hash list), free space, cover art.
- [ ] Game covers in the library (RetroAchievements boxart).
- [ ] More languages (es, de, fr, ja).
- [ ] Kernel releases on 99retro/omega-de-kernel itself, and the agent's mGBA test in CI.
- [ ] Host tests for the save layout conversion and the library parser.

## What the sibling Links have (SAROO, SC64, PS1) and GBA Link does not yet
- [x] Status LED on the board (0.3.2): gold blinking after an unlock, green with a game, blue while the Wi-Fi setup network is up.
- [x] A password for the web page, its API and updates over Wi-Fi (0.3.3).
- [x] The badge in the box on the GBA's screen (0.3.6, 12 colours, 16x16). Later: a wider box for longer text.
- [x] Cheats per game (0.3.5): unencrypted CodeBreaker and address:value, written twice a second. Later: decrypt GameShark/Action Replay and encrypted CodeBreaker codes.
- [ ] The cartridge's clock from NTP (the Omega DE has an RTC; needs a write path to its GPIO port, which the agent refuses today).
- [x] What the game is: Wikipedia summary and picture on Home (0.3.4).
- [ ] The Link's own screens in the EZ-Flash menu (SAROO/SC64 have a menu of their own).

## Hardware
- [ ] A small PCB with the link plug and the ESP32-S3 module, instead of a DevKit and a cut cable.
- [ ] Power from the link port (only 3.3 V, little current: probably not enough for Wi-Fi).

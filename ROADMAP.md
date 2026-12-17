# Roadmap

What's done is in [CHANGELOG.md](CHANGELOG.md). What's next, roughly in order:

## Needs the console in hand
- [x] Agent v3 on the cartridge (17/12): writes to work RAM land, *Restart the game* and *Back to the EZ-Flash menu* work.
- [ ] Putting a save back into the cartridge: with an EEPROM game (Zelda) the agent writes but save RAM does not change (the EZ-Flash seems to keep it read-only while it plays EEPROM). Check an SRAM game; for EEPROM, write through the EEPROM protocol or keep the SD-card route.
- [ ] Try more games with BOOT WITH ADDON (SRAM, FLASH 64K/128K, EEPROM 512): agent attaches, save copy size and content match `SAVER/*.sav`.
- [ ] FLASH 128K saves: the Link can only read the bank the game selected; read both banks (switch bank through the agent, v3).
- [ ] Print the case, measure the real cable, tune `RIB_P`, `HOLE`, `CH_W` in `case/build_case.py`; check Wi-Fi with the cable beside the antenna.
- [x] Discord and Google Drive logins end to end on the device (17/12: presence shown, a save copy sent to Drive).

## Software
- [ ] A message on the GBA's screen when an achievement unlocks (agent v3 writes into VRAM/OAM, or a tiny overlay the kernel adds).
- [ ] Hardcore mode: needs reading every frame (agent pushes a snapshot each VBlank).
- [ ] GBA Link's own Discord application and Google app name (it shares SAROO Link's today).
- [x] ROM management on the microSD from the site (0.2.1).
- [ ] In the manager: which games have achievements (RetroAchievements hash list), free space, cover art.
- [ ] Game covers in the library (RetroAchievements boxart).
- [ ] More languages (es, de, fr, ja).
- [ ] Kernel releases on 99retro/omega-de-kernel itself, and the agent's mGBA test in CI.
- [ ] Host tests for the save layout conversion and the library parser.

## Hardware
- [ ] A small PCB with the link plug and the ESP32-S3 module, instead of a DevKit and a cut cable.
- [ ] Power from the link port (only 3.3 V, little current: probably not enough for Wi-Fi).

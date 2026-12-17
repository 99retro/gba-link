// The GBA side of the Link: multiplayer-mode parent talking to the link agent
// in the game (gba_link_agent.s in omega-de-kernel, protocol v2).
// Wires: SC, SD, SI, GND. Call everything from one task, pinned to one core:
// an exchange is bit-banged with that core's interrupts off.
#pragma once
#include <Arduino.h>

static const int LINK_MAX_RUN = 30;   // the agent's read counter wraps at 32

void link_begin();
// The agent answers with its magic. False when no patched game is running (or
// the game owns the port).
bool link_hello();
// One STATUS word, nothing asked of the answer: wakes the agent (it draws the notice again at each word, v6).
bool link_ping();
// The agent's protocol from the last hello: 2 reads only, 3 also writes and
// resets; 0 when none answered.
int link_version();
// n <= LINK_MAX_RUN words at byte offsets (even) inside one 64 KiB page. Read
// twice and only returned when both readings agree; repeated a few times when
// the agent dropped a word or the readings differ.
bool link_run(int page, const uint16_t *offsets, int n, uint16_t *out);
// The agent's page for a GBA address, or -1 when it cannot be read.
int link_page(uint32_t address);
// len bytes from an even GBA address.
bool link_read(uint32_t address, uint8_t *out, int len);

extern uint32_t link_gap_us;                 // pause after each exchange: the agent's time to answer
extern uint32_t link_words, link_repeats;    // words read, runs repeated
extern uint32_t link_mismatches;             // pairs of readings that differed
// v3: len bytes at any address in EWRAM, IWRAM or save RAM, each run read
// back and compared. False on a v2 agent, ROM or I/O, or when it would not stick.
bool link_write(uint32_t address, const uint8_t *data, int len);
// A write not read back (write-only registers): v4 answers already say where each byte went.
bool link_poke(uint32_t address, const uint8_t *data, int len);
// v3: restart the game, or go back to the EZ-Flash menu. True once the agent
// took it; the link goes quiet until the game is back (hello again).
bool link_reset(bool to_menu);
String link_write_trace(uint32_t address, uint8_t b);

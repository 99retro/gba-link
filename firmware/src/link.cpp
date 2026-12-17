#include "link.h"

#include "esp_cpu.h"
#include "soc/gpio_struct.h"
#include <algorithm>

static const int SC = 11, SD = 12, SI = 13;     // GBA pin names, ESP32 GPIO numbers
static const uint32_t BAUD = 115200;

#define MAGIC_V2 0x4C02
#define MAGIC_V3 0x4C03
#define MAGIC_V4 0x4C04
#define MAGIC_V5 0x4C05
#define MAGIC_V6 0x4C06
#define MAGIC_V7 0x4C07
#define MAGIC_V8 0x4C08
#define READ(offset) (((offset) >> 1) & 0x7FFF)
#define SETPAGE(page) (0x8000 | (page))
#define STATUS_MAGIC 0xC000
#define STATUS_STATE 0xC001
// v3 (gba_link_agent.s): a write is ADDR_HI, ADDR_LO, ARM, then DATA per byte;
// each step answered so the next can be checked. Resets need RESET_ARM first.
#define ADDR_HI(o) (0xA000 | ((o) >> 8))
#define ADDR_LO(o) (0xA100 | ((o) & 0xFF))
#define ARM 0xA200
#define DATA(o, b) (0xB000 | ((o) & 0xF) << 8 | (b))  // v4: the agent refuses it unless o matches its offset
#define RESET_ARM 0xA500
#define RESET_GAME 0xA600
#define RESET_MENU 0xA601
static const int WRITE_RUN = 28;               // bytes per sequence
static int version;

uint32_t link_gap_us = 100;
uint32_t link_words, link_repeats, link_mismatches;
static uint32_t bit;                            // CPU cycles per bit

static inline void lo(int p) { GPIO.out_w1tc = 1u << p; }
static inline void hi(int p) { GPIO.out_w1ts = 1u << p; }
static inline int rd(int p) { return (GPIO.in >> p) & 1; }
static inline uint32_t cc() { return esp_cpu_get_cycle_count(); }
static inline void until(uint32_t t0, uint32_t d) { while ((uint32_t)(cc() - t0) < d) {} }

// One exchange. Returns the child's word, or -1 if it stayed silent.
static int IRAM_ATTR xfer(uint16_t w) {
    int r = -1;
    portDISABLE_INTERRUPTS();
    // the GBA times the frame from SC falling: SC and the start bit go together
    lo(SC);
    uint32_t t = cc();
    lo(SD);
    for (int i = 0; i < 16; i++) {
        until(t, bit * (i + 1));
        if ((w >> i) & 1) hi(SD); else lo(SD);
    }
    until(t, bit * 17);
    hi(SD);
    until(t, bit * 18);
    lo(SI);                                     // child's turn
    uint32_t t1 = cc();
    bool edge = true;
    while (rd(SD)) {
        if ((uint32_t)(cc() - t1) > bit * 12) { edge = false; break; }
    }
    if (edge) {
        uint32_t ts = cc();
        uint16_t v = 0;
        for (int i = 0; i < 16; i++) {
            until(ts, bit * (i + 1) + bit / 2);
            v |= rd(SD) << i;
        }
        until(ts, bit * 18);
        r = v;
    }
    hi(SC);
    hi(SI);
    portENABLE_INTERRUPTS();
    delayMicroseconds(link_gap_us);
    return r;
}

void link_begin() {
    bit = getCpuFrequencyMhz() * 1000000UL / BAUD;
    for (int p : {SC, SD, SI}) {
        pinMode(p, OUTPUT_OPEN_DRAIN | PULLUP);  // only ever pull low, like a GBA does
        digitalWrite(p, HIGH);
    }
}

// The lines rest high only when the GBA sits in multiplayer mode (or leaves
// the port alone). Never pull against anything else.
static bool idle() { return rd(SC) && rd(SD) && rd(SI); }

bool link_hello() {
    version = 0;
    if (!idle()) return false;
    xfer(STATUS_MAGIC);
    int magic = xfer(STATUS_MAGIC);
    version = magic == MAGIC_V8 ? 8 : magic == MAGIC_V7 ? 7 : magic == MAGIC_V6 ? 6 : magic == MAGIC_V5 ? 5 : magic == MAGIC_V4 ? 4 : magic == MAGIC_V3 ? 3 : magic == MAGIC_V2 ? 2 : 0;
    return version != 0;
}

int link_version() { return version; }

bool link_ping() { return version && xfer(STATUS_MAGIC) >= 0; }

// One run: every READ served, by the agent's count. That does not prove the
// words arrived intact (see link_run).
static bool run_once(int page, const uint16_t *offsets, int n, uint16_t *out) {
    for (int tries = 0; tries < 5; tries++) {
        if (!idle()) return false;
        int rx[LINK_MAX_RUN + 3], k = 0;
        rx[k++] = xfer(SETPAGE(page));
        for (int i = 0; i < n; i++) rx[k++] = xfer(READ(offsets[i]));
        rx[k++] = xfer(STATUS_STATE);
        rx[k++] = xfer(STATUS_MAGIC);
        // The answer to word i came with word i + 1; the read counter proves
        // that the agent served every READ.
        bool ok = rx[n + 2] == (page << 8 | n);
        for (int i = 0; ok && i < n; i++) ok = rx[i + 2] >= 0;
        if (ok) {
            for (int i = 0; i < n; i++) out[i] = rx[i + 2];
            link_words += n;
            return true;
        }
        if (rx[n + 2] < 0 && rx[0] < 0) return false;   // nobody there
        link_repeats++;
        if (tries >= 2) delay(17);              // let a frame go by
    }
    return false;
}

// The link has no checksum, and on a real console about one word in 2000 comes
// back wrong (the answer shifted in time when the game held its interrupts off
// at the wrong moment). One wrong bit is enough to "earn" an achievement, so a
// run only counts when two readings in a row agree. The second goes in reverse
// order: an error tied to the position in the run cannot repeat itself.
bool link_run(int page, const uint16_t *offsets, int n, uint16_t *out) {
    uint16_t order[LINK_MAX_RUN], a[LINK_MAX_RUN], b[LINK_MAX_RUN];
    if (!run_once(page, offsets, n, a)) return false;
    for (int pass = 0; pass < 6; pass++) {
        bool reversed = !(pass & 1);
        for (int i = 0; i < n; i++) order[i] = offsets[reversed ? n - 1 - i : i];
        if (!run_once(page, order, n, b)) return false;
        if (reversed)
            for (int i = 0; i < n / 2; i++) std::swap(b[i], b[n - 1 - i]);
        if (!memcmp(a, b, n * sizeof *a)) {
            memcpy(out, b, n * sizeof *b);
            return true;
        }
        link_mismatches++;
        memcpy(a, b, n * sizeof *a);
    }
    return false;
}

int link_page(uint32_t address) {
    switch (address >> 24) {
        case 2: return (address >> 16) & 3;
        case 3: return 4;
        case 0xE: return 5;
        case 8: return address < 0x08010000 ? 6 : -1;
        case 4: return 7;
    }
    return -1;
}

bool link_read(uint32_t address, uint8_t *out, int len) {
    while (len > 0) {
        int page = link_page(address);
        if (page < 0) return false;
        uint32_t offset = address & 0xFFFF;
        int n = min(min((len + 1) / 2, LINK_MAX_RUN), (int)(0x10000 - offset) / 2);
        uint16_t offsets[LINK_MAX_RUN], words[LINK_MAX_RUN];
        for (int i = 0; i < n; i++) offsets[i] = offset + i * 2;
        if (!link_run(page, offsets, n, words)) return false;
        int got = min(n * 2, len);
        memcpy(out, words, got);                // little endian on both sides
        address += got, out += got, len -= got;
    }
    return true;
}

// One sequence of up to WRITE_RUN bytes inside a page. The address is only
// armed once its echo came back right, and every byte's answer is the offset
// of the next, so a dropped or corrupted word is seen and the sequence redone.
static bool write_once(int page, uint16_t offset, const uint8_t *data, int n) {
    if (!idle()) return false;
    xfer(SETPAGE(page));
    xfer(ADDR_HI(offset));
    int hi_echo = xfer(ADDR_LO(offset));
    int lo_echo = xfer(ARM);                    // ADDR_LO's answer: the offset
    if (hi_echo != ADDR_HI(offset) || lo_echo != offset) {
        xfer(STATUS_MAGIC);                     // anything else disarms
        return false;
    }
    bool ok = true;
    for (int i = 0; i < n; i++) ok &= xfer(DATA(offset + i, data[i])) == (uint16_t)(offset + i);  // ARM's answer, then each DATA's
    ok &= xfer(STATUS_MAGIC) == (uint16_t)(offset + n);
    return ok;
}

// One write of one byte, every answer kept (for /api/diag/write).
String link_write_trace(uint32_t address, uint8_t b) {
    int page = link_page(address);
    uint16_t offset = address & 0xFFFF;
    if (page < 0 || page == 6 || !idle()) return "refused";
    uint16_t sent[] = {(uint16_t)SETPAGE(page), (uint16_t)ADDR_HI(offset), (uint16_t)ADDR_LO(offset), ARM, (uint16_t)DATA(offset, b), STATUS_MAGIC, STATUS_MAGIC};
    String out;
    for (uint16_t w : sent) {
        char t[16];
        snprintf(t, sizeof t, "%04X>%04X ", w, xfer(w));
        out += t;
    }
    return out;
}

bool link_write(uint32_t address, const uint8_t *data, int len) {
    if (version < 4) return false;  // v3 put a byte served late one place off (Castlevania, 17/12)
    while (len > 0) {
        int page = link_page(address);
        if (page < 0 || page == 6) return false;  // ROM: no; on page 7 the agent says what it takes
        uint16_t offset = address & 0xFFFF;
        int n = min(min(len, WRITE_RUN), (int)(0x10000 - offset));
        // Read back what landed: the even range around it.
        uint32_t from = address & ~1u;
        int span = ((address + n + 1) & ~1u) - from;
        uint8_t back[WRITE_RUN + 2];
        bool done = false;
        for (int tries = 0; tries < 5 && !done; tries++) {
            if (!write_once(page, offset, data, n)) {
                link_repeats++;
                if (!idle()) return false;
                continue;
            }
            done = link_read(from, back, span) && !memcmp(back + (address - from), data, n);
            if (!done) link_mismatches++;
        }
        if (!done) return false;
        address += n, data += n, len -= n;
    }
    return true;
}

bool link_poke(uint32_t address, const uint8_t *data, int len) {
    if (version < 4 || len > WRITE_RUN) return false;
    int page = link_page(address);
    for (int tries = 0; tries < 5; tries++)
        if (write_once(page, address & 0xFFFF, data, len)) return true;
    return false;
}

// RESET_ARM's answer comes back during the reset's own exchange: 5AFE means
// the agent saw it as well and is resetting (unless the reset word itself was
// dropped: the caller sees the game carry on, and may ask again).
bool link_reset(bool to_menu) {
    if (version < 3) return false;
    for (int tries = 0; tries < 5; tries++) {
        if (!idle()) return false;
        xfer(RESET_ARM);
        if (xfer(to_menu ? RESET_MENU : RESET_GAME) == 0x5AFE) {
            version = 0;
            return true;
        }
    }
    return false;
}

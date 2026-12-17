#include "link.h"

#include "esp_cpu.h"
#include "soc/gpio_struct.h"
#include <algorithm>

static const int SC = 11, SD = 12, SI = 13;     // GBA pin names, ESP32 GPIO numbers
static const uint32_t BAUD = 115200;

#define MAGIC 0x4C02
#define READ(offset) (((offset) >> 1) & 0x7FFF)
#define SETPAGE(page) (0x8000 | (page))
#define STATUS_MAGIC 0xC000
#define STATUS_STATE 0xC001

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
    if (!idle()) return false;
    xfer(STATUS_MAGIC);
    return xfer(STATUS_MAGIC) == MAGIC;
}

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

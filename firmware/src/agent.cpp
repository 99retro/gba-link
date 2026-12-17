// Link agent client test: the ESP32 is the multiplayer-mode parent and reads
// GBA memory through the agent (protocol v2, see gba_link_agent.s in
// omega-de-kernel). Wires: SC, SD, SI, GND. Lines are open drain.
#include <Arduino.h>
#include "esp_cpu.h"
#include "soc/gpio_struct.h"

static const int SC = 11, SD = 12, SI = 13;	// GBA pin names
static const uint32_t BAUD = 115200;

#define MAGIC 0x4C02
#define READ(offset) (((offset) >> 1) & 0x7FFF)
#define SETPAGE(page) (0x8000 | (page))
#define STATUS_MAGIC 0xC000
#define STATUS_STATE 0xC001
#define MAX_RUN 30	// the agent's read counter wraps at 32

static inline void lo(int p) { GPIO.out_w1tc = 1u << p; }
static inline void hi(int p) { GPIO.out_w1ts = 1u << p; }
static inline int rd(int p) { return (GPIO.in >> p) & 1; }
static inline uint32_t cc() { return esp_cpu_get_cycle_count(); }
static inline void until(uint32_t t0, uint32_t d) { while ((uint32_t)(cc() - t0) < d) {} }

static uint32_t gapUs = 300;	// pause after each exchange: the agent's time to answer

// One exchange. Returns the child's word, or -1 if it stayed silent.
static int IRAM_ATTR xfer(uint16_t w) {
	const uint32_t bit = getCpuFrequencyMhz() * 1000000UL / BAUD;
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
	lo(SI);					// child's turn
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
	delayMicroseconds(gapUs);
	return r;
}

static uint32_t runs, repeats;

// 64 KiB pages the agent can reach. -1: not readable.
static int pageOf(uint32_t addr) {
	switch (addr >> 24) {
	case 2: return (addr >> 16) & 3;
	case 3: return 4;
	case 0xE: return 5;
	case 8: return addr < 0x08010000 ? 6 : -1;
	case 4: return 7;
	}
	return -1;
}

// One run of n READs inside a page. The answer to word i arrives with word
// i + 1; the run ends by asking for the read counter, which proves no word
// was dropped.
static bool readRun(int page, uint32_t offset, uint8_t* out, int n) {
	int rx[MAX_RUN + 3];
	int k = 0;
	rx[k++] = xfer(SETPAGE(page));
	for (int i = 0; i < n; i++) rx[k++] = xfer(READ(offset + i * 2));
	rx[k++] = xfer(STATUS_STATE);
	rx[k++] = xfer(STATUS_MAGIC);
	runs++;
	if (rx[n + 2] != (page << 8 | n)) return false;
	for (int i = 0; i < n; i++) {
		if (rx[i + 2] < 0) return false;
		out[i * 2] = rx[i + 2];
		out[i * 2 + 1] = rx[i + 2] >> 8;
	}
	return true;
}

// Read len bytes from an even address.
static bool readMem(uint32_t addr, uint8_t* out, int len) {
	while (len > 0) {
		int page = pageOf(addr);
		if (page < 0) return false;
		uint32_t offset = addr & 0xFFFF;
		int n = (len + 1) / 2;
		if (n > MAX_RUN) n = MAX_RUN;
		if (n > (int)(0x10000 - offset) / 2) n = (0x10000 - offset) / 2;
		uint8_t buf[MAX_RUN * 2];
		int tries = 0;
		while (!readRun(page, offset, buf, n)) {
			repeats++;
			if (++tries == 6) return false;
			if (tries >= 3) delay(20);	// let a frame go by
		}
		int got = n * 2 > len ? len : n * 2;
		memcpy(out, buf, got);
		addr += got, out += got, len -= got;
	}
	return true;
}

static bool idleHigh(uint32_t ms) {
	uint32_t t = millis();
	while (millis() - t < ms)
		if (!rd(SC) || !rd(SD) || !rd(SI)) return false;
	return true;
}

void setup() {
	Serial.begin(115200);
	for (int p : {SC, SD, SI}) {
		pinMode(p, OUTPUT_OPEN_DRAIN | PULLUP);
		digitalWrite(p, HIGH);
	}
}

void loop() {
	delay(2000);
	Serial.println("--- GBA Link agent test ---");
	if (!idleHigh(300)) {
		Serial.printf("linhas nao estao em repouso (SC=%d SD=%d SI=%d)\n", rd(SC), rd(SD), rd(SI));
		return;
	}
	gapUs = 500;
	xfer(STATUS_MAGIC);
	int m = xfer(STATUS_MAGIC);
	Serial.printf("magic: %04X %s\n", m & 0xFFFF, m == MAGIC ? "OK" : "(esperado 4C02)");
	if (m != MAGIC) return;
	{	// raw view of one run, for when reads fail
		uint16_t seq[] = {SETPAGE(0), READ(0x200), READ(0x202), READ(0x204), STATUS_STATE, STATUS_MAGIC, STATUS_MAGIC};
		Serial.print("cru:");
		for (uint16_t w : seq) Serial.printf(" %04X>%04X", w, xfer(w) & 0xFFFF);
		Serial.println(" (esperado 4C02 8000 0A03 1811 261F 0003 4C02)");
	}

	uint8_t b[256];
	if (readMem(0x080000A0, b, 16)) Serial.printf("titulo da ROM: %.12s  codigo: %.4s\n", (char*)b, (char*)b + 12);
	else Serial.println("titulo: falhou");
	if (readMem(0x03000400, b, 4)) Serial.printf("IWRAM 03000400: %02X%02X%02X%02X (esperado C0FFEE42)\n", b[3], b[2], b[1], b[0]);
	else Serial.println("IWRAM: falhou");
	if (readMem(0x02000200, b, 64)) {
		int bad = 0;
		for (int i = 0; i < 64; i++) bad += b[i] != (uint8_t)(i * 7 + 3);
		Serial.printf("EWRAM padrao: %d/64 bytes certos\n", 64 - bad);
	} else Serial.println("EWRAM: falhou");
	uint32_t f0 = 0, f1 = 0;
	readMem(0x02000100, (uint8_t*)&f0, 4);
	delay(1000);
	readMem(0x02000100, (uint8_t*)&f1, 4);
	Serial.printf("quadros do jogo em 1 s: %lu\n", (unsigned long)(f1 - f0));

	for (uint32_t g : {1000u, 500u, 300u, 200u, 120u, 60u}) {
		gapUs = g;
		runs = repeats = 0;
		uint32_t bytes = 0, bad = 0, t0 = millis();
		while (millis() - t0 < 1500) {
			if (!readMem(0x02000200, b, 128)) break;
			for (int i = 0; i < 64; i++) bad += b[i] != (uint8_t)(i * 7 + 3);
			bytes += 128;
		}
		Serial.printf("pausa %4lu us: %5lu bytes/s, %lu blocos, %lu repetidos, %lu bytes errados\n",
			(unsigned long)g, (unsigned long)(bytes * 1000 / (millis() - t0)), (unsigned long)runs, (unsigned long)repeats, (unsigned long)bad);
	}
}

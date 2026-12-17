// Multiplayer-mode link test: the ESP32 is the parent, the GBA (running
// mp-test/gba-link-mp.gba) is the 1st child. Wires: SC, SD, SI, GND.
// Every line is open drain: the ESP32 only ever pulls low, like a GBA does.
#include <Arduino.h>
#include "esp_cpu.h"
#include "soc/gpio_struct.h"

static const int SC = 11, SD = 12, SI = 13;	// GBA pin names
static const uint32_t BAUDS[4] = {9600, 38400, 57600, 115200};

static inline void lo(int p) { GPIO.out_w1tc = 1u << p; }
static inline void hi(int p) { GPIO.out_w1ts = 1u << p; }
static inline int rd(int p) { return (GPIO.in >> p) & 1; }
static inline uint32_t cc() { return esp_cpu_get_cycle_count(); }
static inline void until(uint32_t t0, uint32_t d) { while ((uint32_t)(cc() - t0) < d) {} }

struct Res { bool reply; uint16_t rx; uint32_t lagUs; int stop; };

// One multiplayer transfer. tailBits: extra wait before releasing SC.
static Res IRAM_ATTR xfer(uint16_t w, int b, uint32_t tailBits) {
	const uint32_t mhz = getCpuFrequencyMhz();
	const uint32_t bit = mhz * 1000000UL / BAUDS[b];
	Res r = {false, 0xFFFF, 0, 0};
	portDISABLE_INTERRUPTS();
	lo(SC);
	uint32_t t = cc();
	until(t, bit);
	t = cc();
	lo(SD);					// start bit
	for (int i = 0; i < 16; i++) {
		until(t, bit * (i + 1));
		if ((w >> i) & 1) hi(SD); else lo(SD);
	}
	until(t, bit * 17);
	hi(SD);					// stop bit
	until(t, bit * 18);
	lo(SI);					// child's turn
	uint32_t t1 = cc();
	bool edge = true;
	while (rd(SD)) {
		if ((uint32_t)(cc() - t1) > bit * 12) { edge = false; break; }
	}
	if (edge) {
		uint32_t ts = cc();
		r.lagUs = (ts - t1) / mhz;
		uint16_t v = 0;
		for (int i = 0; i < 16; i++) {
			until(ts, bit * (i + 1) + bit / 2);
			v |= rd(SD) << i;
		}
		until(ts, bit * 17 + bit / 2);
		r.stop = rd(SD);
		r.reply = true;
		r.rx = v;
		until(ts, bit * 18);
	}
	t = cc();
	until(t, bit * tailBits + 1);
	hi(SC);
	hi(SI);
	portENABLE_INTERRUPTS();
	return r;
}

// The lines idle high only when the GBA sits in multiplayer mode. Refuse to
// pull anything low otherwise (another ROM may be driving them).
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
	Serial.println("--- GBA Link multiplayer test ---");
	if (!idleHigh(300)) {
		Serial.printf("linhas nao estao em repouso (SC=%d SD=%d SI=%d): abra o gba-link-mp\n", rd(SC), rd(SD), rd(SI));
		return;
	}
	for (int target = 0; target < 4; target++) {
		// the ROM may be at any rate: send the switch command at all of them
		for (int cur = 0; cur < 4; cur++)
			for (int k = 0; k < 2; k++) { xfer(0xBA00 | target, cur, 0); delay(5); }
		uint16_t prev = xfer(0x0000, target, 0).rx; delay(5);
		prev = 0x0000;
		int n = 300, replies = 0, good = 0, stops = 0;
		uint32_t lagMin = ~0u, lagMax = 0;
		uint16_t s[4] = {0}, e[4] = {0}; int bad = 0;
		uint32_t t0 = micros();
		for (int i = 0; i < n; i++) {
			uint16_t w = (uint16_t)esp_random();
			if ((w & 0xFFFC) == 0xBA00) w ^= 0x100;
			Res r = xfer(w, target, 0);
			if (r.reply) {
				replies++; stops += r.stop;
				if (r.lagUs < lagMin) lagMin = r.lagUs;
				if (r.lagUs > lagMax) lagMax = r.lagUs;
				if (r.rx == (uint16_t)(prev + 1)) good++;
				else if (bad < 4) { s[bad] = prev + 1; e[bad] = r.rx; bad++; }
			}
			prev = w;
			delayMicroseconds(1500);
		}
		uint32_t dt = micros() - t0;
		Serial.printf("%6lu baud: %d/%d respostas, %d corretas, stop ok %d, atraso %lu-%lu us, %lu trocas/s\n",
			(unsigned long)BAUDS[target], replies, n, good, stops,
			(unsigned long)(replies ? lagMin : 0), (unsigned long)lagMax, (unsigned long)(n * 1000000ULL / dt));
		for (int i = 0; i < bad; i++) Serial.printf("    esperado %04X veio %04X\n", s[i], e[i]);
	}
}

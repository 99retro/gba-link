// Wire probe: tells which link port signal is soldered to which GPIO.
// The GBA runs probe-rom, which toggles each link line at its own rate:
// SC every frame, SD every 2, SI every 4, SO every 8 (about 60, 30, 15 and
// 7.5 edges per second). This side only listens, so no wiring mistake can
// make two outputs fight.
//
// Reads the pins as analog: the first version used digital inputs with
// pull-downs and saw nothing, while a multimeter showed 0.5 to 1 V on the
// wires. Analog shows the real swing whatever the level.
#include <Arduino.h>

static const int PINS[] = {11, 12, 13};
static const int N = sizeof(PINS) / sizeof(PINS[0]);

static const char* name(float perSecond) {
	if (perSecond > 45 && perSecond < 75) return "SC (pino 5)";
	if (perSecond > 22 && perSecond < 38) return "SD (pino 4)";
	if (perSecond > 11 && perSecond < 19) return "SI (pino 3)";
	if (perSecond > 5.5 && perSecond < 9.5) return "SO (pino 2)";
	return perSecond < 1 ? "parado" : "indefinido";
}

void setup() {
	Serial.begin(115200);
	for (int i = 0; i < N; i++) {
		pinMode(PINS[i], INPUT); // no pulls: do not load the line
	}
}

void loop() {
	Serial.println("--- GBA Link wire probe ---");
	for (int i = 0; i < N; i++) {
		// 2 s at about 2 kHz: min, max, and crossings of the midpoint.
		static uint16_t mv[4000];
		for (int k = 0; k < 4000; k++) {
			mv[k] = analogReadMilliVolts(PINS[i]);
			delayMicroseconds(400);
		}
		uint16_t lo = 65535, hi = 0;
		for (int k = 0; k < 4000; k++) {
			if (mv[k] < lo) lo = mv[k];
			if (mv[k] > hi) hi = mv[k];
		}
		int mid = (lo + hi) / 2, band = (hi - lo) / 4, edges = 0;
		bool high = mv[0] > mid;
		for (int k = 1; k < 4000; k++) { // hysteresis so noise is not counted
			if (high && mv[k] < mid - band) { high = false; edges++; }
			else if (!high && mv[k] > mid + band) { high = true; edges++; }
		}
		float perSecond = (hi - lo) < 300 ? 0 : edges / 2.0f;
		Serial.printf("GPIO %d: min %u mV, max %u mV, %.1f bordas/s -> %s\n", PINS[i], lo, hi, perSecond, name(perSecond));
	}
	delay(500);
}

// Wire probe: tells which link port signal is soldered to which GPIO.
// The GBA runs probe-rom, which toggles each link line at its own rate:
// SC every frame, SD every 2, SI every 4, SO every 8 (about 60, 30, 15 and
// 7.5 edges per second). This side only listens, so no wiring mistake can
// make two outputs fight.
#include <Arduino.h>

static const int PINS[] = {11, 12, 13};
static const int N = sizeof(PINS) / sizeof(PINS[0]);
static volatile uint32_t edges[N];

static void IRAM_ATTR onEdge(void* arg) {
	edges[(intptr_t) arg]++;
}

static const char* name(float perSecond) {
	if (perSecond > 45 && perSecond < 75) return "SC (pino 5)";
	if (perSecond > 22 && perSecond < 38) return "SD (pino 4)";
	if (perSecond > 11 && perSecond < 19) return "SI (pino 3)";
	if (perSecond > 5.5 && perSecond < 9.5) return "SO (pino 2)";
	return perSecond < 1 ? "parado" : "ruido/indefinido";
}

void setup() {
	Serial.begin(115200);
	for (int i = 0; i < N; i++) {
		pinMode(PINS[i], INPUT_PULLDOWN); // an unconnected wire reads a steady 0
		attachInterruptArg(PINS[i], onEdge, (void*) (intptr_t) i, CHANGE);
	}
}

void loop() {
	uint32_t before[N];
	for (int i = 0; i < N; i++) before[i] = edges[i];
	delay(4000);
	Serial.println("--- GBA Link wire probe ---");
	for (int i = 0; i < N; i++) {
		float perSecond = (edges[i] - before[i]) / 4.0f;
		Serial.printf("GPIO %d: nivel %d, %.1f bordas/s -> %s\n", PINS[i], digitalRead(PINS[i]), perSecond, name(perSecond));
	}
}

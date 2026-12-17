// Multiplayer-mode test ROM: the GBA is the 1st child, the dongle is the
// parent. Needs only SC, SD, SI and GND (the "child" end of a 2P cable).
// Answers every word with word+1 in the next transfer. A word 0xBA00|n
// switches the baud rate to n (0-3: 9600,38400,57600,115200).
#include <gba.h>
#include <stdio.h>

static volatile u32 count;
static volatile u16 last, cnt, baud;

static void sio(void) {
	u16 m = REG_SIOMULTI0;
	cnt = REG_SIOCNT;
	last = m;
	count++;
	REG_SIOMLT_SEND = m + 1;
	if ((m & 0xFFFC) == 0xBA00) {
		baud = m & 3;
		REG_SIOCNT = 0x6000 | baud;
	}
}

int main(void) {
	irqInit();
	irqSet(IRQ_SERIAL, sio);
	irqEnable(IRQ_VBLANK | IRQ_SERIAL);
	consoleDemoInit();
	REG_RCNT = 0;
	REG_SIOCNT = 0x6000;	// multiplayer, IRQ on, 9600
	REG_SIOMLT_SEND = 0x5A5A;
	iprintf("\n GBA LINK - TESTE MULTI\n\n Deixe ligado.\n");
	static const int rates[] = {9600, 38400, 57600, 115200};
	while (1) {
		VBlankIntrWait();
		iprintf("\x1b[7;1Hbaud   %6d\x1b[8;1Htrocas %6lu\x1b[9;1Hultimo   %04X\x1b[10;1HSIOCNT   %04X (irq %04X)\x1b[11;1HRCNT     %04X",
			rates[baud], count, last, REG_SIOCNT, cnt, REG_RCNT);
	}
}

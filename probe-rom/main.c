// Wire probe ROM: toggles every link port line at its own rate so the
// dongle can tell them apart. General purpose mode, all four as outputs.
#include <gba.h>
#include <stdio.h>

int main(void) {
	irqInit();
	irqEnable(IRQ_VBLANK);
	consoleDemoInit();
	iprintf("\n GBA LINK - TESTE DE FIOS\n\n SC SD SI SO piscando\n\n Deixe ligado.\n");
	u32 frame = 0;
	while (1) {
		VBlankIntrWait();
		frame++;
		// bit 15: general purpose; bits 4-7: SC SD SI SO as outputs; bits 0-3: levels
		REG_RCNT = 0x80F0 | (frame & 0xF);
	}
}

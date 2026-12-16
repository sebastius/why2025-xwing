/* Diagnosis on the badge: the bare Nuked OPL3 emulator, 1 s of 44.1 kHz audio with nine voices playing.
 * SPDX-License-Identifier: MIT */
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "opl3.h"

void XwBench_Opl3(void) {
	opl3_chip* chip = heap_caps_calloc(1, sizeof *chip, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
	static int16_t buf[1024 * 2];
	if (!chip)
		return;
	OPL3_Reset(chip, 44100);
	OPL3_WriteReg(chip, 0x105, 1);
	for (int ch = 0; ch < 9; ch++) {
		OPL3_WriteReg(chip, 0x20 + ch, 0x01);
		OPL3_WriteReg(chip, 0x40 + ch, 0x10);
		OPL3_WriteReg(chip, 0x60 + ch, 0xf0);
		OPL3_WriteReg(chip, 0x80 + ch, 0x77);
		OPL3_WriteReg(chip, 0xa0 + ch, 0x98);
		OPL3_WriteReg(chip, 0xb0 + ch, 0x31);
		OPL3_WriteReg(chip, 0xc0 + ch, 0x30);
	}
	int64_t t0 = esp_timer_get_time();
	for (int i = 0; i < 44100 / 1024; i++)
		OPL3_GenerateStream(chip, buf, 1024);
	int64_t t1 = esp_timer_get_time();
	ESP_LOGW("bench", "OPL3: %d frames in %lld us = %.2f us/frame", (44100 / 1024) * 1024, (long long)(t1 - t0),
			 (double)(t1 - t0) / ((44100 / 1024) * 1024));
	heap_caps_free(chip);
}

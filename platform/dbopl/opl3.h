/* X-Wing on the WHY2025 badge: the part of Nuked-OPL3's API that iMUSE's AdLib backend (midi_xwing_adlib.c) uses,
 * on top of DOSBox's dbopl (third_party/dbopl). Nuked computes every sample at the chip's 49716 Hz and does not fit
 * the ESP32-P4's second core next to the game's other audio work; dbopl computes at the output rate.
 * Register writes take effect at once (no write buffer): the buffer looks empty to im_opl_write_space.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef XW_DBOPL_OPL3_H
#define XW_DBOPL_OPL3_H
#include <stdint.h>

#define OPL_WRITEBUF_SIZE 1024
/* Nuked stays in the build for the General MIDI backend: other names for the same calls */
#define OPL3_Reset XwDbopl_Reset
#define OPL3_WriteRegBuffered XwDbopl_WriteRegBuffered
#define OPL3_GenerateResampled XwDbopl_GenerateResampled
#define XW_DBOPL_BLOCK 64

typedef struct opl3_writebuf {
	uint16_t reg; /* never 0x200 (Nuked's "pending" mark): writes take effect at once */
} opl3_writebuf;

typedef struct opl3_chip {
	void* db; /* DBOPL::Chip */
	uint32_t writebuf_cur, writebuf_last;
	opl3_writebuf writebuf[1];
	int32_t block[XW_DBOPL_BLOCK * 2];
	int pos, len;
} opl3_chip;

#ifdef __cplusplus
extern "C" {
#endif
void OPL3_Reset(opl3_chip* chip, uint32_t samplerate);
void OPL3_WriteRegBuffered(opl3_chip* chip, uint16_t reg, uint8_t v);
void OPL3_GenerateResampled(opl3_chip* chip, int16_t* buf);
#ifdef __cplusplus
}
#endif
#endif

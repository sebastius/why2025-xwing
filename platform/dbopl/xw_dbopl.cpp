/* Nuked-OPL3's API (the part iMUSE's AdLib backend uses) on DOSBox's dbopl; see opl3.h.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "opl3.h"

#include <new>
#include <stdlib.h>

#include "dbopl.h"

using OPL::DOSBox::DBOPL::Chip;

static Chip* db(opl3_chip* chip) { return static_cast<Chip*>(chip->db); }

extern "C" void OPL3_Reset(opl3_chip* chip, uint32_t samplerate) {
	static bool tables;
	if (!tables) {
		OPL::DOSBox::DBOPL::InitTables();
		tables = true;
	}
	if (chip->db) {
		db(chip)->~Chip();
		free(chip->db);
	}
	void* mem = malloc(sizeof(Chip)); /* the caller's chip lives in internal RAM; this follows malloc's choice */
	chip->db = mem ? new (mem) Chip() : nullptr;
	chip->writebuf_cur = chip->writebuf_last = 0;
	chip->pos = chip->len = 0;
	if (chip->db)
		db(chip)->Setup(samplerate);
}

extern "C" void OPL3_WriteRegBuffered(opl3_chip* chip, uint16_t reg, uint8_t v) {
	if (chip->db)
		db(chip)->WriteReg(reg, v);
}

extern "C" void OPL3_GenerateResampled(opl3_chip* chip, int16_t* buf) {
	if (chip->pos >= chip->len) {
		Chip* c = db(chip);
		if (!c) {
			buf[0] = buf[1] = 0;
			return;
		}
		if (c->opl3Active) {
			c->GenerateBlock3(XW_DBOPL_BLOCK, chip->block);
		} else { /* OPL2: mono, to both sides */
			int32_t mono[XW_DBOPL_BLOCK];
			c->GenerateBlock2(XW_DBOPL_BLOCK, mono);
			for (int i = 0; i < XW_DBOPL_BLOCK; i++)
				chip->block[2 * i] = chip->block[2 * i + 1] = mono[i];
		}
		chip->pos = 0;
		chip->len = XW_DBOPL_BLOCK;
	}
	for (int ch = 0; ch < 2; ch++) {
		int32_t s = chip->block[2 * chip->pos + ch];
		buf[ch] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
	}
	chip->pos++;
}

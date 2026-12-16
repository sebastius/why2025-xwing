/* X-Wing on the WHY2025 badge: display, keys. */
#ifndef AERON_BADGE_H
#define AERON_BADGE_H
#include <stdbool.h>
#include <stdint.h>

/* After bsp_device_initialize: the PPA present task and the key queue */
bool AeronBadge_Init(void);
/* Fn + Esc was pressed */
bool AeronBadge_QuitRequested(void);
/* The whole screen in one colour (errors before the game runs) */
void AeronBadge_ShowColor(uint16_t rgb565);

#endif

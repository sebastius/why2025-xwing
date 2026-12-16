/* Aeron without a GPU: what the platform (badge or PC test build) supplies and gets. */
#ifndef AERON_SOFT_H
#define AERON_SOFT_H
#include <stddef.h>
#include <stdint.h>

/* A buffer for the next picture, RGB565, width x height (at most 640x480), tightly packed; NULL drops it. */
uint16_t* AeronSoft_BeginFrame(int width, int height);
/* The picture is complete: show it. The pixels have a 4:3 shape (logical 640x480). */
void AeronSoft_EndFrame(uint16_t* pixels, int width, int height);
uint64_t AeronSoft_PresentedFrames(void);
/* Aeron's (dummy) SDL window, NULL before Aeron_Init */
struct SDL_Window* AeronSoft_Window(void);

#endif

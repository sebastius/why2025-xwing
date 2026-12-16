/* PC test build: frames to PPM files, keys from a script.
 *   XW_SHOTS=dir        write every XW_SHOT_EVERY-th frame (default 60) to dir/frame-NNNNNN.ppm
 *   XW_SCRIPT="frame:KEY,frame:click:X:Y,frame:move:X:Y"
 *                       press KEY (SDL scancode name) at that frame for 3 frames, or move the mouse
 *                       to / click the left button at logical X,Y (640x480)
 *   XW_FRAMES=n         quit after n presented frames */
#include "aeron_soft.h"
#include "internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

SDL_WindowFlags AeronHost_GetWindowFlags(SDL_Window* window);
SDL_WindowFlags AeronHost_GetWindowFlags(SDL_Window* window) {
	return SDL_GetWindowFlags(window) | SDL_WINDOW_INPUT_FOCUS | SDL_WINDOW_MOUSE_FOCUS;
}

static uint16_t frame_buffer[640 * 480];

uint16_t* AeronSoft_BeginFrame(int width, int height) {
	return width * height <= 640 * 480 ? frame_buffer : NULL;
}

typedef struct ScriptKey {
	uint64_t frame;
	SDL_Scancode code; /* SDL_SCANCODE_UNKNOWN: mouse */
	int click, x, y;
} ScriptKey;
static float mouse_x = -1, mouse_y = -1; /* window coordinates */

void AeronHost_GetGlobalMouseState(float* x, float* y);
void AeronHost_GetGlobalMouseState(float* x, float* y) {
	int wx = 0, wy = 0;
	if (g_aeron.window)
		SDL_GetWindowPosition(g_aeron.window, &wx, &wy);
	*x = mouse_x + (float)wx;
	*y = mouse_y + (float)wy;
}

static void MouseTo(int lx, int ly) {
	SDL_Rect r;
	int ww = 0, wh = 0;
	SDL_GetWindowSize(g_aeron.window, &ww, &wh);
	Aeron_ComputePresentationRect(ww, wh, &r);
	mouse_x = (float)r.x + ((float)lx + 0.5f) * (float)r.w / (float)g_aeron.logical_width;
	mouse_y = (float)r.y + ((float)ly + 0.5f) * (float)r.h / (float)g_aeron.logical_height;
}

static void SendButton(bool down) {
	SDL_Event e;
	SDL_zero(e);
	e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	e.button.windowID = SDL_GetWindowID(g_aeron.window);
	e.button.button = SDL_BUTTON_LEFT;
	e.button.down = down;
	e.button.clicks = 1;
	e.button.x = mouse_x;
	e.button.y = mouse_y;
	SDL_PushEvent(&e);
}
static ScriptKey script[256];
static int script_count = -1;

static void LoadScript(void) {
	script_count = 0;
	const char* s = getenv("XW_SCRIPT");
	while (s && *s && script_count < 256) {
		char name[64];
		unsigned long long frame;
		int used = 0;
		if (sscanf(s, "%llu:%63[^,]%n", &frame, name, &used) != 2)
			break;
		int mx, my;
		if (sscanf(name, "click:%d:%d", &mx, &my) == 2 || sscanf(name, "move:%d:%d", &mx, &my) == 2)
			script[script_count++] = (ScriptKey) { frame, SDL_SCANCODE_UNKNOWN, name[0] == 'c', mx, my };
		else if (SDL_GetScancodeFromName(name) == SDL_SCANCODE_UNKNOWN)
			fprintf(stderr, "XW_SCRIPT: unknown key %s\n", name);
		else
			script[script_count++] = (ScriptKey) { frame, SDL_GetScancodeFromName(name), 0, 0, 0 };
		s += used;
		if (*s == ',')
			++s;
	}
}

static void SendKey(SDL_Scancode code, bool down) {
	SDL_Event e;
	SDL_zero(e);
	e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	e.key.windowID = g_aeron.window ? SDL_GetWindowID(g_aeron.window) : 0;
	e.key.scancode = code;
	e.key.key = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
	e.key.down = down;
	SDL_PushEvent(&e);
	/* Letters, digits and space also type text */
	static const char* const texts[] = { "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m",
										 "n", "o", "p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z" };
	static const char* const digits[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0" };
	const char* text = NULL;
	if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z)
		text = texts[code - SDL_SCANCODE_A];
	else if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_0)
		text = digits[code - SDL_SCANCODE_1];
	else if (code == SDL_SCANCODE_SPACE)
		text = " ";
	if (down && text) {
		SDL_zero(e);
		e.type = SDL_EVENT_TEXT_INPUT;
		e.text.windowID = g_aeron.window ? SDL_GetWindowID(g_aeron.window) : 0;
		e.text.text = text;
		SDL_PushEvent(&e);
	}
}

/* Main-thread CPU time per presented frame, every 300 frames */
static void ReportCpu(uint64_t n) {
	static struct timespec last;
	static uint64_t last_n;
	struct timespec now;
	clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
	if (last_n && n - last_n >= 300) {
		double us = ((double)(now.tv_sec - last.tv_sec) * 1e6 + (double)(now.tv_nsec - last.tv_nsec) / 1e3);
		fprintf(stderr, "cpu: frames %llu-%llu: %.0f us/frame main thread\n", (unsigned long long)last_n,
				(unsigned long long)n, us / (double)(n - last_n));
	}
	if (!last_n || n - last_n >= 300) {
		last = now;
		last_n = n;
	}
}

void AeronSoft_EndFrame(uint16_t* pixels, int width, int height) {
	uint64_t n = AeronSoft_PresentedFrames();
	if (getenv("XW_CPU"))
		ReportCpu(n);
	if (script_count < 0)
		LoadScript();
	for (int i = 0; i < script_count; ++i) {
		if (script[i].code == SDL_SCANCODE_UNKNOWN) {
			if (script[i].frame == n)
				MouseTo(script[i].x, script[i].y);
			if (script[i].click && script[i].frame + 2 == n)
				SendButton(true);
			if (script[i].click && script[i].frame + 5 == n)
				SendButton(false);
			continue;
		}
		if (script[i].frame == n)
			SendKey(script[i].code, true);
		if (script[i].frame + 3 == n)
			SendKey(script[i].code, false);
	}
	const char* dir = getenv("XW_SHOTS");
	int every = getenv("XW_SHOT_EVERY") ? atoi(getenv("XW_SHOT_EVERY")) : 60;
	if (dir && every > 0 && n % (uint64_t)every == 0) {
		char path[512];
		snprintf(path, sizeof path, "%s/frame-%06llu.ppm", dir, (unsigned long long)n);
		FILE* f = fopen(path, "wb");
		if (f) {
			fprintf(f, "P6\n%d %d\n255\n", width, height);
			for (int y = 0; y < height; ++y)
				for (int x = 0; x < width; ++x) {
					uint16_t p = pixels[(size_t)y * width + x];
					uint8_t rgb[3] = { (uint8_t)((p >> 8) & 0xf8), (uint8_t)((p >> 3) & 0xfc), (uint8_t)(p << 3) };
					fwrite(rgb, 1, 3, f);
				}
			fclose(f);
		}
	}
	const char* frames = getenv("XW_FRAMES");
	if (frames && n >= strtoull(frames, NULL, 10))
		Aeron_RequestQuit();
}

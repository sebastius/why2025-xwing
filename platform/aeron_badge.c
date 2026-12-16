/* X-Wing on the WHY2025 badge: the picture to the panel, the badge's keys to SDL.
 *
 * Picture: aeron_soft.c composes each frame into an RGB565 buffer (320x200 for the VGA screens, else 640x480);
 * a present task scales it with the PPA to the largest 4:3 rectangle on the panel, in the panel's rotation.
 * Three buffers: the one shown, the newest finished one and the one being drawn. The newest wins.
 * Keys: the BSP's PC scancodes become SDL key events (and text) through SDL's own keyboard code, so SDL keeps
 * modifiers and focus right. Fn + Esc asks to go back to the launcher.
 *
 * SPDX-License-Identifier: MIT */
#include "aeron_badge.h"
#include "aeron_soft.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <string.h>

#include "bsp/display.h"
#include "bsp/input.h"
#include "driver/ppa.h"
#include "esp_heap_caps.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char* TAG = "xw.badge";

/* ---------------------------------------------------------------- picture */

#define PIC_MAX (640 * 480)

typedef struct Picture {
	uint16_t* pixels;
	int width, height;
} Picture;

static size_t panel_w, panel_h;
static uint16_t* fb[2];
static int fb_back;
static int fb_geometry[2];
static int geometry = 1;
static ppa_client_handle_t ppa_srm, ppa_fill;
static ppa_srm_rotation_angle_t rotation = PPA_SRM_ROTATION_ANGLE_0;
static TaskHandle_t present_task;
static Picture pics[3];
static int pic_shown = -1, pic_pending = -1, pic_writing = -1;
static int last_w, last_h;
static SemaphoreHandle_t pic_lock;

static void update_rotation(void) {
	ppa_srm_rotation_angle_t r;
	switch (bsp_display_get_rotation()) {
		case BSP_DISPLAY_ROTATION_90:
			r = PPA_SRM_ROTATION_ANGLE_90;
			break;
		case BSP_DISPLAY_ROTATION_180:
			r = PPA_SRM_ROTATION_ANGLE_180;
			break;
		case BSP_DISPLAY_ROTATION_270:
			r = PPA_SRM_ROTATION_ANGLE_270;
			break;
		default:
			r = PPA_SRM_ROTATION_ANGLE_0;
			break;
	}
	if (r != rotation) {
		rotation = r;
		geometry++;
	}
}

static void present_one(const Picture* p) {
	update_rotation();
	if (p->width != last_w || p->height != last_h) { /* another size: another place on the panel */
		last_w = p->width;
		last_h = p->height;
		geometry++;
	}
	uint16_t* dst = fb[fb_back];
	if (fb_geometry[fb_back] != geometry) { /* black everywhere first */
		ppa_fill_oper_config_t f = {
			.out = { .buffer = dst,
					 .buffer_size = panel_w * panel_h * 2,
					 .pic_w = panel_w,
					 .pic_h = panel_h,
					 .fill_cm = PPA_FILL_COLOR_MODE_RGB565 },
			.fill_block_w = panel_w,
			.fill_block_h = panel_h,
			.mode = PPA_TRANS_MODE_BLOCKING,
		};
		if (ppa_do_fill(ppa_fill, &f) != ESP_OK)
			memset(dst, 0, panel_w * panel_h * 2);
		fb_geometry[fb_back] = geometry;
	}
	bool sideways = rotation == PPA_SRM_ROTATION_ANGLE_90 || rotation == PPA_SRM_ROTATION_ANGLE_270;
	int room_w = sideways ? panel_h : panel_w, room_h = sideways ? panel_w : panel_h;
	/* As large as fits with a 4:3 shape, in the PPA's steps of 1/16 */
	const float aspect = (float)p->width * 3.0f / 4.0f / (float)p->height; /* vertical stretch for 4:3 */
	float sx = floorf((float)room_w / p->width * 16.0f) / 16.0f;
	float sy = floorf(sx * aspect * 16.0f) / 16.0f;
	if (p->height * sy > room_h) {
		sy = floorf((float)room_h / p->height * 16.0f) / 16.0f;
		sx = floorf(sy / aspect * 16.0f) / 16.0f;
	}
	int ow = (int)(p->width * sx), oh = (int)(p->height * sy);
	int pw = sideways ? oh : ow, ph = sideways ? ow : oh;
	ppa_srm_oper_config_t op = {
		.in = { .buffer = p->pixels,
				.pic_w = p->width,
				.pic_h = p->height,
				.block_w = p->width,
				.block_h = p->height,
				.srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
		.out = { .buffer = dst,
				 .buffer_size = panel_w * panel_h * 2,
				 .pic_w = panel_w,
				 .pic_h = panel_h,
				 .block_offset_x = (panel_w - pw) / 2,
				 .block_offset_y = (panel_h - ph) / 2,
				 .srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
		.rotation_angle = rotation,
		.scale_x = sx,
		.scale_y = sy,
		.mode = PPA_TRANS_MODE_BLOCKING,
	};
	if (ppa_do_scale_rotate_mirror(ppa_srm, &op) != ESP_OK) {
		ESP_LOGW(TAG, "PPA failed");
		return;
	}
	bsp_display_blit(0, 0, panel_w, panel_h, dst);
	bsp_display_wait(100);
	fb_back ^= 1;
}

static void present_main(void* arg) {
	(void)arg;
	for (;;) {
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
		xSemaphoreTake(pic_lock, portMAX_DELAY);
		int next = pic_pending;
		if (next >= 0) {
			pic_shown = next;
			pic_pending = -1;
		}
		xSemaphoreGive(pic_lock);
		if (next >= 0)
			present_one(&pics[next]);
	}
}

uint16_t* AeronSoft_BeginFrame(int width, int height) {
	if (!present_task || width * height > PIC_MAX)
		return NULL;
	xSemaphoreTake(pic_lock, portMAX_DELAY);
	int i = 0;
	while (i == pic_shown || i == pic_pending)
		i++;
	pic_writing = i;
	xSemaphoreGive(pic_lock);
	pics[i].width = width;
	pics[i].height = height;
	return pics[i].pixels;
}

void AeronSoft_EndFrame(uint16_t* pixels, int width, int height) {
	(void)pixels;
	(void)width;
	(void)height;
	xSemaphoreTake(pic_lock, portMAX_DELAY);
	pic_pending = pic_writing;
	pic_writing = -1;
	xSemaphoreGive(pic_lock);
	xTaskNotifyGive(present_task);

	/* Every 10 s on the log: pictures per second */
	static int64_t window_start;
	static int frames;
	int64_t now = esp_timer_get_time();
	if (!window_start)
		window_start = now;
	frames++;
	if (now - window_start >= 10000000) {
		ESP_LOGI(TAG, "%.1f fps (%dx%d)", frames * 1e6 / (double)(now - window_start), width, height);
		window_start = now;
		frames = 0;
	}
}

static bool display_init(void) {
	bsp_display_color_format_t fmt;
	bsp_display_get_parameters(&panel_w, &panel_h, &fmt, NULL);
	esp_lcd_panel_handle_t panel;
	if (bsp_display_get_panel(&panel) != ESP_OK ||
		esp_lcd_dpi_panel_get_frame_buffer(panel, 2, (void**)&fb[0], (void**)&fb[1]) != ESP_OK) {
		ESP_LOGE(TAG, "no framebuffers");
		return false;
	}
	fb_back = 1; /* the panel shows fb[0] first */
	ppa_client_config_t pc = { .oper_type = PPA_OPERATION_SRM, .max_pending_trans_num = 1 };
	ppa_client_config_t fc = { .oper_type = PPA_OPERATION_FILL, .max_pending_trans_num = 1 };
	if (ppa_register_client(&pc, &ppa_srm) != ESP_OK || ppa_register_client(&fc, &ppa_fill) != ESP_OK) {
		ESP_LOGE(TAG, "no PPA");
		return false;
	}
	for (int i = 0; i < 3; i++) {
		pics[i].pixels = heap_caps_aligned_calloc(64, 1, (PIC_MAX * 2 + 63) & ~63, MALLOC_CAP_SPIRAM);
		if (!pics[i].pixels)
			return false;
	}
	pic_lock = xSemaphoreCreateMutex();
	if (!pic_lock || xTaskCreatePinnedToCore(present_main, "present", 4096, NULL, 6, &present_task, 1) != pdPASS)
		return false;
	update_rotation();
	ESP_LOGI(TAG, "panel %ux%u, rotation %d", (unsigned)panel_w, (unsigned)panel_h, (int)rotation);
	return true;
}

void AeronBadge_ShowColor(uint16_t rgb565) {
	uint16_t* p = AeronSoft_BeginFrame(320, 200);
	if (!p)
		return;
	for (int i = 0; i < 320 * 200; i++)
		p[i] = rgb565;
	AeronSoft_EndFrame(p, 320, 200);
}

/* ---------------------------------------------------------------- keys */

/* SDL internals (events/SDL_keyboard_c.h, events/SDL_mouse_c.h) */
extern bool SDL_SendKeyboardKey(Uint64 timestamp, SDL_KeyboardID keyboardID, int rawcode, SDL_Scancode scancode,
								bool down);
extern void SDL_SendKeyboardText(const char* text);
extern bool SDL_SetKeyboardFocus(SDL_Window* window);
extern void SDL_SetMouseFocus(SDL_Window* window);
#define SDL_DEFAULT_KEYBOARD_ID 1 /* events/SDL_keyboard_c.h */

static QueueHandle_t input_queue;
static bool fn_held;
static volatile bool quit_requested;

static SDL_Scancode scancode_to_sdl(uint32_t sc) {
	static const SDL_Scancode set1[0x59] = {
		[0x01] = SDL_SCANCODE_ESCAPE,      [0x02] = SDL_SCANCODE_1,           [0x03] = SDL_SCANCODE_2,
		[0x04] = SDL_SCANCODE_3,           [0x05] = SDL_SCANCODE_4,           [0x06] = SDL_SCANCODE_5,
		[0x07] = SDL_SCANCODE_6,           [0x08] = SDL_SCANCODE_7,           [0x09] = SDL_SCANCODE_8,
		[0x0A] = SDL_SCANCODE_9,           [0x0B] = SDL_SCANCODE_0,           [0x0C] = SDL_SCANCODE_MINUS,
		[0x0D] = SDL_SCANCODE_EQUALS,      [0x0E] = SDL_SCANCODE_BACKSPACE,   [0x0F] = SDL_SCANCODE_TAB,
		[0x10] = SDL_SCANCODE_Q,           [0x11] = SDL_SCANCODE_W,           [0x12] = SDL_SCANCODE_E,
		[0x13] = SDL_SCANCODE_R,           [0x14] = SDL_SCANCODE_T,           [0x15] = SDL_SCANCODE_Y,
		[0x16] = SDL_SCANCODE_U,           [0x17] = SDL_SCANCODE_I,           [0x18] = SDL_SCANCODE_O,
		[0x19] = SDL_SCANCODE_P,           [0x1A] = SDL_SCANCODE_LEFTBRACKET, [0x1B] = SDL_SCANCODE_RIGHTBRACKET,
		[0x1C] = SDL_SCANCODE_RETURN,      [0x1D] = SDL_SCANCODE_LCTRL,       [0x1E] = SDL_SCANCODE_A,
		[0x1F] = SDL_SCANCODE_S,           [0x20] = SDL_SCANCODE_D,           [0x21] = SDL_SCANCODE_F,
		[0x22] = SDL_SCANCODE_G,           [0x23] = SDL_SCANCODE_H,           [0x24] = SDL_SCANCODE_J,
		[0x25] = SDL_SCANCODE_K,           [0x26] = SDL_SCANCODE_L,           [0x27] = SDL_SCANCODE_SEMICOLON,
		[0x28] = SDL_SCANCODE_APOSTROPHE,  [0x29] = SDL_SCANCODE_GRAVE,       [0x2A] = SDL_SCANCODE_LSHIFT,
		[0x2B] = SDL_SCANCODE_BACKSLASH,   [0x2C] = SDL_SCANCODE_Z,           [0x2D] = SDL_SCANCODE_X,
		[0x2E] = SDL_SCANCODE_C,           [0x2F] = SDL_SCANCODE_V,           [0x30] = SDL_SCANCODE_B,
		[0x31] = SDL_SCANCODE_N,           [0x32] = SDL_SCANCODE_M,           [0x33] = SDL_SCANCODE_COMMA,
		[0x34] = SDL_SCANCODE_PERIOD,      [0x35] = SDL_SCANCODE_SLASH,       [0x36] = SDL_SCANCODE_RSHIFT,
		[0x37] = SDL_SCANCODE_KP_MULTIPLY, [0x38] = SDL_SCANCODE_LALT,        [0x39] = SDL_SCANCODE_SPACE,
		[0x3A] = SDL_SCANCODE_CAPSLOCK,    [0x3B] = SDL_SCANCODE_F1,          [0x3C] = SDL_SCANCODE_F2,
		[0x3D] = SDL_SCANCODE_F3,          [0x3E] = SDL_SCANCODE_F4,          [0x3F] = SDL_SCANCODE_F5,
		[0x40] = SDL_SCANCODE_F6,          [0x41] = SDL_SCANCODE_F7,          [0x42] = SDL_SCANCODE_F8,
		[0x43] = SDL_SCANCODE_F9,          [0x44] = SDL_SCANCODE_F10,         [0x45] = SDL_SCANCODE_NUMLOCKCLEAR,
		[0x46] = SDL_SCANCODE_SCROLLLOCK,  [0x47] = SDL_SCANCODE_KP_7,        [0x48] = SDL_SCANCODE_KP_8,
		[0x49] = SDL_SCANCODE_KP_9,        [0x4A] = SDL_SCANCODE_KP_MINUS,    [0x4B] = SDL_SCANCODE_KP_4,
		[0x4C] = SDL_SCANCODE_KP_5,        [0x4D] = SDL_SCANCODE_KP_6,        [0x4E] = SDL_SCANCODE_KP_PLUS,
		[0x4F] = SDL_SCANCODE_KP_1,        [0x50] = SDL_SCANCODE_KP_2,        [0x51] = SDL_SCANCODE_KP_3,
		[0x52] = SDL_SCANCODE_KP_0,        [0x53] = SDL_SCANCODE_KP_PERIOD,   [0x57] = SDL_SCANCODE_F11,
		[0x58] = SDL_SCANCODE_F12,
	};
	if (sc < 0x59)
		return set1[sc];
	switch (sc) {
		case 0xe01c:
			return SDL_SCANCODE_KP_ENTER;
		case 0xe01d:
			return SDL_SCANCODE_RCTRL;
		case 0xe035:
			return SDL_SCANCODE_KP_DIVIDE;
		case 0xe038:
			return SDL_SCANCODE_RALT;
		case 0xe047:
			return SDL_SCANCODE_HOME;
		case 0xe048:
			return SDL_SCANCODE_UP;
		case 0xe049:
			return SDL_SCANCODE_PAGEUP;
		case 0xe04b:
			return SDL_SCANCODE_LEFT;
		case 0xe04d:
			return SDL_SCANCODE_RIGHT;
		case 0xe04f:
			return SDL_SCANCODE_END;
		case 0xe050:
			return SDL_SCANCODE_DOWN;
		case 0xe051:
			return SDL_SCANCODE_PAGEDOWN;
		case 0xe052:
			return SDL_SCANCODE_INSERT;
		case 0xe053:
			return SDL_SCANCODE_DELETE;
		case 0xe05b:
			return SDL_SCANCODE_LGUI;
		case 0xe05c:
			return SDL_SCANCODE_RGUI;
		case 0xe05d:
			return SDL_SCANCODE_APPLICATION;
		default:
			return SDL_SCANCODE_UNKNOWN;
	}
}

/* ---------------------------------------------------------------- the keys as a gamepad
 * OpenXW steers only with a mouse or a gamepad, so the badge offers a virtual gamepad: the arrow keys move its left
 * stick (yaw and pitch, the stick going over in a quarter of a second, like a joystick pushed by hand; up = stick
 * forward = nose down, as in a flight sim), Ctrl is its south button (fire). The keys still go to the keyboard too. */
static SDL_Joystick* pad;
static bool pad_up, pad_down, pad_left, pad_right, pad_fire, pad_fire_sent;
static float pad_x, pad_y;
static Uint64 pad_last;

static void pad_attach(void) {
	if (pad || !SDL_WasInit(SDL_INIT_JOYSTICK))
		return;
	SDL_VirtualJoystickDesc d;
	SDL_INIT_INTERFACE(&d);
	d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
	d.naxes = SDL_GAMEPAD_AXIS_COUNT;
	d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
	d.axis_mask = (1u << SDL_GAMEPAD_AXIS_LEFTX) | (1u << SDL_GAMEPAD_AXIS_LEFTY);
	d.button_mask = 1u << SDL_GAMEPAD_BUTTON_SOUTH;
	d.name = "Badge keys";
	SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
	if (id)
		pad = SDL_OpenJoystick(id);
	if (!pad)
		SDL_Log("badge: no virtual gamepad: %s", SDL_GetError());
}

static bool pad_key(SDL_Scancode s, bool down) {
	switch (s) {
		case SDL_SCANCODE_UP: pad_up = down; return true;
		case SDL_SCANCODE_DOWN: pad_down = down; return true;
		case SDL_SCANCODE_LEFT: pad_left = down; return true;
		case SDL_SCANCODE_RIGHT: pad_right = down; return true;
		case SDL_SCANCODE_LCTRL:
		case SDL_SCANCODE_RCTRL: pad_fire = down; return true;
		default: return false;
	}
}

static float pad_move(float now, float target, float step) {
	if (now < target)
		return now + step > target ? target : now + step;
	return now - step < target ? target : now - step;
}

static void pad_update(void) {
	pad_attach();
	if (!pad)
		return;
	Uint64 t = SDL_GetTicks();
	float step = pad_last ? (float)(t - pad_last) / 250.0f : 1.0f; /* full travel in 250 ms */
	pad_last = t;
	float tx = (float)pad_right - (float)pad_left, ty = (float)pad_down - (float)pad_up;
	float nx = pad_move(pad_x, tx, step), ny = pad_move(pad_y, ty, step);
	if (nx != pad_x)
		SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, (Sint16)(nx * 32767.0f));
	if (ny != pad_y)
		SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTY, (Sint16)(ny * 32767.0f));
	pad_x = nx;
	pad_y = ny;
	if (pad_fire != pad_fire_sent) {
		SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_SOUTH, pad_fire);
		pad_fire_sent = pad_fire;
	}
}

static void translate(const bsp_input_event_t* ev) {
	switch (ev->type) {
		case INPUT_EVENT_TYPE_SCANCODE: {
			uint32_t raw = ev->args_scancode.scancode;
			bool release = raw & BSP_INPUT_SCANCODE_RELEASE_MODIFIER;
			uint32_t code = raw & ~(uint32_t)BSP_INPUT_SCANCODE_RELEASE_MODIFIER;
			if (code == BSP_INPUT_SCANCODE_FN) {
				fn_held = !release;
				return;
			}
			if (code == BSP_INPUT_SCANCODE_ESC && fn_held && !release) {
				quit_requested = true; /* Fn + Esc: back to the launcher */
				return;
			}
			SDL_Scancode s = scancode_to_sdl(code);
			pad_key(s, !release);
			if (s != SDL_SCANCODE_UNKNOWN)
				SDL_SendKeyboardKey(SDL_GetTicksNS(), SDL_DEFAULT_KEYBOARD_ID, (int)code, s, !release);
			return;
		}
		case INPUT_EVENT_TYPE_KEYBOARD: {
			if (ev->args_keyboard.modifiers & (BSP_INPUT_MODIFIER_CTRL | BSP_INPUT_MODIFIER_ALT))
				return;
			char text[8] = { 0 };
			const char* u = ev->args_keyboard.utf8;
			if (!u[0] && ev->args_keyboard.ascii)
				text[0] = ev->args_keyboard.ascii;
			else
				snprintf(text, sizeof text, "%s", u);
			if ((unsigned char)text[0] < ' ' || text[0] == 0x7f)
				return;
			SDL_SendKeyboardText(text);
			return;
		}
		default:
			return;
	}
}

/* events.c calls this for SDL_PollEvent (compile definition): the badge's keys go in first, on the game's
 * own thread. */
bool AeronBadge_PollEvent(SDL_Event* event) {
	static SDL_Window* focused;
	SDL_Window* window = AeronSoft_Window();
	if (window && window != focused) {
		SDL_SetKeyboardFocus(window);
		SDL_SetMouseFocus(window);
		focused = window;
	}
	if (input_queue) {
		bsp_input_event_t ev;
		while (xQueueReceive(input_queue, &ev, 0) == pdTRUE)
			translate(&ev);
	}
	pad_update();
	return SDL_PollEvent(event);
}

bool AeronBadge_QuitRequested(void) { return quit_requested; }

/* ---------------------------------------------------------------- start */

bool AeronBadge_Init(void) {
	if (!display_init())
		return false;
	if (bsp_input_get_queue(&input_queue) != ESP_OK)
		input_queue = NULL;
	return true;
}

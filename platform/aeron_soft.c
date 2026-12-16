/* Aeron without a GPU, for the WHY2025 badge and its PC test build.
 *
 * Replaces the parts of Aeron's render_backend.c that the classic (1994/1998 software) X-Wing path
 * needs: pixel layers are collected each frame and composed on the CPU into one RGB565 picture, which the
 * platform shows (AeronSoft_BeginFrame/EndFrame). The picture has the logical size (640x480), or the size of
 * the bottom layer when that is an opaque picture over the whole frame at a lower resolution (the 320x200 VGA
 * screen of menus and flight): the badge's PPA scales it to the panel. Texture layers, render targets,
 * command buffers and Direct3D are not available: callers get a clean failure. */
#include "aeron_soft.h"
#include "internal.h"
#include "compat/internal.h"

#include "aeron/audio_decode.h"
#include "aeron/dialog.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static uint64_t presented_frames;

static void SetRenderError(const char* format, ...) {
	va_list args;
	va_start(args, format);
	SDL_vsnprintf(g_aeron.render_error, sizeof g_aeron.render_error, format, args);
	va_end(args);
}

/* ---- Lifecycle ---- */

int Aeron_RenderBackendInit(void) {
	g_aeron.presentation_vsync_divisor = 1;
	return 1;
}

void Aeron_RenderBackendShutdown(void) {}

int Aeron_WaitForPresentationSlot(void) { return 1; }

void Aeron_ClearRenderSubmissions(void) {
	g_aeron.render_submission_generation =
		g_aeron.render_submission_generation == UINT16_MAX ? 1 : (uint16_t)(g_aeron.render_submission_generation + 1u);
	g_aeron.render_layer_count = 0;
	g_aeron.pixel_layer_upload_count = 0;
}

void Aeron_RequestFatalRendererError(const char* operation) {
	char message[1024];
	SDL_snprintf(message, sizeof message, "A rendering error occurred during %s.\n\nError: %s",
				 operation && operation[0] ? operation : "drawing",
				 g_aeron.render_error[0] ? g_aeron.render_error : "no detail recorded");
	Aeron_RequestFatalError("Renderer Error", message);
}

/* ---- HDR: never; the badge screen is SDR ---- */

int Aeron_SetOutputHdr(int enabled) {
	g_aeron.hdr_output_desired = enabled;
	return 1;
}
void Aeron_ApplyPendingOutputHdr(void) {}
void Aeron_OnOutputHdrStateChanged(void) {}
int Aeron_OutputHdrEnabled(void) { return 0; }
AeronHdrOutputStatus Aeron_OutputHdrStatus(void) {
	return g_aeron.hdr_output_desired ? AERON_HDR_OUTPUT_DISPLAY_SDR : AERON_HDR_OUTPUT_DISABLED;
}
const char* Aeron_OutputHdrStatusName(AeronHdrOutputStatus status) {
	return status == AERON_HDR_OUTPUT_DISABLED ? "disabled" : "display not in HDR mode";
}
void Aeron_SetOutputPaperWhiteNits(float nits) { (void)nits; }
void Aeron_SetOutputSdrContentGamma(float gamma) { (void)gamma; }

/* ---- Layers ---- */

static int BytesPerPixel(AeronPixelFormat format) {
	switch (format) {
		case AERON_PIXEL_FORMAT_INDEX8:
			return 1;
		case AERON_PIXEL_FORMAT_RGB555:
		case AERON_PIXEL_FORMAT_RGB565:
			return 2;
		case AERON_PIXEL_FORMAT_XRGB8888:
		case AERON_PIXEL_FORMAT_ARGB8888:
		case AERON_PIXEL_FORMAT_RGBA8888:
		case AERON_PIXEL_FORMAT_BGRA8888:
			return 4;
		default:
			return 0;
	}
}

AeronRenderSubmission Aeron_SubmitPixelLayer(const AeronPixelLayerDesc* desc) {
	if (!desc || !desc->frame.pixels || desc->frame.width <= 0 || desc->frame.height <= 0 || desc->frame.pitch <= 0 ||
		desc->logical_rect.width <= 0 || desc->logical_rect.height <= 0) {
		SetRenderError("Invalid pixel-layer submission");
		return 0;
	}
	int bpp = BytesPerPixel(desc->frame.format);
	if (!bpp || desc->frame.pitch < desc->frame.width * bpp ||
		(desc->frame.format == AERON_PIXEL_FORMAT_INDEX8 && !desc->frame.palette)) {
		SetRenderError("Invalid pixel-layer pitch, format or palette");
		return 0;
	}
	if (g_aeron.render_layer_count >= AERON_MAX_RENDER_LAYERS) {
		SetRenderError("Pixel-layer submission capacity exceeded");
		return 0;
	}
	int index = g_aeron.render_layer_count++;
	AeronRenderLayer* layer = &g_aeron.render_layers[index];
	layer->kind = AERON_RENDER_LAYER_PIXEL;
	layer->pixel_upload_index = -1;
	layer->u.pixel = *desc;
	return ((uint32_t)g_aeron.render_submission_generation << 16) | (uint32_t)(index + 1);
}

AeronRenderSubmission Aeron_SubmitTextureLayer(const AeronTextureLayerDesc* desc) {
	(void)desc;
	SetRenderError("Texture layers need a GPU");
	return 0;
}

/* Source pixel as 0xAARRGGBB; *keyed is set when the color key hits. */
static inline uint32_t FetchPixel(const AeronPixelFrameView* f, const uint8_t* row, int x, const AeronPixelLayerDesc* d,
								  int* keyed) {
	uint32_t raw, argb;
	switch (f->format) {
		case AERON_PIXEL_FORMAT_INDEX8: {
			raw = row[x];
			const AeronPaletteEntry* p = &f->palette[raw];
			argb = ((uint32_t)p->a << 24) | ((uint32_t)p->r << 16) | ((uint32_t)p->g << 8) | p->b;
			break;
		}
		case AERON_PIXEL_FORMAT_RGB565: {
			raw = ((const uint16_t*)row)[x];
			uint32_t r = (raw >> 11) & 31, g = (raw >> 5) & 63, b = raw & 31;
			argb = 0xff000000u | ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
			break;
		}
		case AERON_PIXEL_FORMAT_RGB555: {
			raw = ((const uint16_t*)row)[x];
			uint32_t r = (raw >> 10) & 31, g = (raw >> 5) & 31, b = raw & 31;
			argb = 0xff000000u | ((r << 3 | r >> 2) << 16) | ((g << 3 | g >> 2) << 8) | (b << 3 | b >> 2);
			break;
		}
		case AERON_PIXEL_FORMAT_XRGB8888:
			raw = ((const uint32_t*)row)[x];
			argb = raw | 0xff000000u;
			break;
		case AERON_PIXEL_FORMAT_ARGB8888:
			raw = argb = ((const uint32_t*)row)[x];
			break;
		case AERON_PIXEL_FORMAT_RGBA8888: { /* bytes R,G,B,A */
			const uint8_t* p = row + x * 4;
			raw = ((const uint32_t*)row)[x];
			argb = ((uint32_t)p[3] << 24) | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
			break;
		}
		case AERON_PIXEL_FORMAT_BGRA8888: { /* bytes B,G,R,A */
			const uint8_t* p = row + x * 4;
			raw = ((const uint32_t*)row)[x];
			argb = ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
			break;
		}
		default:
			raw = argb = 0;
			break;
	}
	*keyed = d->color_key_enabled && raw == d->color_key;
	return argb;
}

typedef struct Canvas {
	uint16_t* pixels; /* RGB565 */
	int width, height;
	/* logical -> canvas, 16.16 */
	uint32_t scale_x, scale_y;
} Canvas;

static inline uint16_t To565(uint32_t argb) {
	return (uint16_t)(((argb >> 8) & 0xf800) | ((argb >> 5) & 0x07e0) | ((argb >> 3) & 0x001f));
}

static void ComposeLayer(const Canvas* c, const AeronPixelLayerDesc* d) {
	const AeronPixelFrameView* f = &d->frame;
	/* The layer's rectangle and scissor, from logical to canvas pixels */
	AeronRectI lr = d->logical_rect;
	int rx = (int)(((int64_t)lr.x * c->scale_x) >> 16), ry = (int)(((int64_t)lr.y * c->scale_y) >> 16);
	int rw = (int)(((int64_t)lr.width * c->scale_x + 0x8000) >> 16), rh = (int)(((int64_t)lr.height * c->scale_y + 0x8000) >> 16);
	if (rw <= 0 || rh <= 0)
		return;
	int x0 = rx, y0 = ry, x1 = rx + rw, y1 = ry + rh;
	if (d->scissor.width > 0 && d->scissor.height > 0) {
		int sx0 = (int)(((int64_t)d->scissor.x * c->scale_x) >> 16), sy0 = (int)(((int64_t)d->scissor.y * c->scale_y) >> 16);
		int sx1 = (int)(((int64_t)(d->scissor.x + d->scissor.width) * c->scale_x) >> 16);
		int sy1 = (int)(((int64_t)(d->scissor.y + d->scissor.height) * c->scale_y) >> 16);
		if (x0 < sx0) x0 = sx0;
		if (y0 < sy0) y0 = sy0;
		if (x1 > sx1) x1 = sx1;
		if (y1 > sy1) y1 = sy1;
	}
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > c->width) x1 = c->width;
	if (y1 > c->height) y1 = c->height;
	if (x0 >= x1 || y0 >= y1)
		return;
	const uint32_t step_x = (uint32_t)(((uint64_t)f->width << 16) / (uint32_t)rw);
	const uint32_t step_y = (uint32_t)(((uint64_t)f->height << 16) / (uint32_t)rh);
	const int opaque = d->blend_mode == AERON_LAYER_BLEND_OPAQUE && !d->color_key_enabled && !d->coverage &&
					   !(d->tint_enabled && d->tint_rgba[3] < 1.0f);

	/* Fast path: an opaque 8-bit picture without tint, the VGA screen */
	if (opaque && f->format == AERON_PIXEL_FORMAT_INDEX8 && !d->tint_enabled) {
		uint16_t lut[256];
		for (int i = 0; i < 256; ++i) {
			const AeronPaletteEntry* p = &f->palette[i];
			lut[i] = (uint16_t)(((p->r & 0xf8) << 8) | ((p->g & 0xfc) << 3) | (p->b >> 3));
		}
		for (int y = y0; y < y1; ++y) {
			int sy = (int)(((uint64_t)(y - ry) * step_y + step_y / 2) >> 16);
			if (sy >= f->height) sy = f->height - 1;
			const uint8_t* row = (const uint8_t*)f->pixels + (size_t)sy * f->pitch;
			uint16_t* out = c->pixels + (size_t)y * c->width;
			if (step_x == 0x10000 && rx == 0) {
				for (int x = x0; x < x1; ++x)
					out[x] = lut[row[x]];
				continue;
			}
			uint32_t sx_fixed = (uint32_t)(x0 - rx) * step_x + step_x / 2;
			for (int x = x0; x < x1; ++x, sx_fixed += step_x) {
				int sx = (int)(sx_fixed >> 16);
				out[x] = lut[row[sx < f->width ? sx : f->width - 1]];
			}
		}
		return;
	}

	uint32_t tint[4] = { 256, 256, 256, 256 };
	if (d->tint_enabled)
		for (int i = 0; i < 4; ++i) {
			float t = d->tint_rgba[i];
			tint[i] = t <= 0 ? 0 : t >= 1 ? 256 : (uint32_t)(t * 256.0f + 0.5f);
		}
	const int coverage_pitch = d->coverage_pitch ? d->coverage_pitch : f->width;
	for (int y = y0; y < y1; ++y) {
		int sy = (int)(((uint64_t)(y - ry) * step_y + step_y / 2) >> 16);
		if (sy >= f->height) sy = f->height - 1;
		const uint8_t* row = (const uint8_t*)f->pixels + (size_t)sy * f->pitch;
		const uint8_t* cov = d->coverage ? d->coverage + (size_t)sy * coverage_pitch : NULL;
		uint16_t* out = c->pixels + (size_t)y * c->width;
		uint32_t sx_fixed = (uint32_t)(x0 - rx) * step_x + step_x / 2;
		for (int x = x0; x < x1; ++x, sx_fixed += step_x) {
			int sx = (int)(sx_fixed >> 16);
			if (sx >= f->width) sx = f->width - 1;
			int keyed;
			uint32_t s = FetchPixel(f, row, sx, d, &keyed);
			uint32_t sr = ((s >> 16) & 255) * tint[0] >> 8, sg = ((s >> 8) & 255) * tint[1] >> 8,
					 sb = (s & 255) * tint[2] >> 8;
			if (opaque) {
				out[x] = To565((sr << 16) | (sg << 8) | sb);
				continue;
			}
			if (keyed)
				continue;
			uint32_t a = d->blend_mode == AERON_LAYER_BLEND_OPAQUE ? 255 : s >> 24;
			if (cov)
				a = a * cov[sx] / 255;
			a = a * tint[3] >> 8;
			if (!a)
				continue;
			if (d->blend_mode == AERON_LAYER_BLEND_PREMULTIPLIED && d->tint_enabled) {
				sr = sr * tint[3] >> 8;
				sg = sg * tint[3] >> 8;
				sb = sb * tint[3] >> 8;
			}
			uint32_t dst = out[x];
			uint32_t dr = (dst >> 8) & 0xf8, dg = (dst >> 3) & 0xfc, db = (dst << 3) & 0xf8, ia = 255 - a;
			if (d->blend_mode == AERON_LAYER_BLEND_PREMULTIPLIED) {
				dr = sr + dr * ia / 255;
				dg = sg + dg * ia / 255;
				db = sb + db * ia / 255;
				if (dr > 255) dr = 255;
				if (dg > 255) dg = 255;
				if (db > 255) db = 255;
			} else {
				dr = (sr * a + dr * ia) / 255;
				dg = (sg * a + dg * ia) / 255;
				db = (sb * a + db * ia) / 255;
			}
			out[x] = To565((dr << 16) | (dg << 8) | db);
		}
	}
}

/* The canvas: the bottom layer's own size when it is an opaque picture over the whole frame at a lower
 * resolution, else the logical size. */
static void CanvasSize(int lw, int lh, int* w, int* h) {
	*w = lw;
	*h = lh;
	if (g_aeron.render_layer_count <= 0 || g_aeron.render_layers[0].kind != AERON_RENDER_LAYER_PIXEL)
		return;
	const AeronPixelLayerDesc* d = &g_aeron.render_layers[0].u.pixel;
	if (d->blend_mode != AERON_LAYER_BLEND_OPAQUE || d->color_key_enabled || d->coverage || d->tint_enabled ||
		d->logical_rect.x != 0 || d->logical_rect.y != 0 || d->logical_rect.width != lw ||
		d->logical_rect.height != lh || d->frame.width > lw || d->frame.height > lh || d->frame.width < 64)
		return;
	*w = d->frame.width;
	*h = d->frame.height;
}

int Aeron_Present(void) {
	if (!g_aeron.initialized) {
		SetRenderError("Aeron_Present before Aeron_Init");
		return 0;
	}
	if (g_aeron.render_layer_count == 0)
		return 1; /* nothing new: the last picture stays on screen */
	int lw = g_aeron.logical_width, lh = g_aeron.logical_height;
	if (lw <= 0 || lh <= 0)
		return 1;
	Canvas c;
	CanvasSize(lw, lh, &c.width, &c.height);
	c.pixels = AeronSoft_BeginFrame(c.width, c.height);
	if (!c.pixels)
		return 1; /* the platform has no buffer free: drop this picture */
	c.scale_x = (uint32_t)(((uint64_t)c.width << 16) / (uint32_t)lw);
	c.scale_y = (uint32_t)(((uint64_t)c.height << 16) / (uint32_t)lh);
	const AeronPixelLayerDesc* bottom = &g_aeron.render_layers[0].u.pixel;
	if (!(c.width != lw && bottom->frame.width == c.width)) {
		uint16_t clear = To565(((uint32_t)(g_aeron.clear_color_rgba[0] * 255.0f) << 16) |
							   ((uint32_t)(g_aeron.clear_color_rgba[1] * 255.0f) << 8) |
							   (uint32_t)(g_aeron.clear_color_rgba[2] * 255.0f));
		for (size_t i = 0, n = (size_t)c.width * c.height; i < n; ++i)
			c.pixels[i] = clear;
	}
	for (int i = 0; i < g_aeron.render_layer_count; ++i)
		if (g_aeron.render_layers[i].kind == AERON_RENDER_LAYER_PIXEL)
			ComposeLayer(&c, &g_aeron.render_layers[i].u.pixel);
	++presented_frames;
	AeronSoft_EndFrame(c.pixels, c.width, c.height);
	return 1;
}

uint64_t AeronSoft_PresentedFrames(void) { return presented_frames; }

SDL_Window* AeronSoft_Window(void) { return g_aeron.window; }

/* ---- GPU objects: not available ---- */

AeronCommandBuffer* Aeron_AcquireCommandBuffer(void) {
	SetRenderError("No GPU command buffers on this platform");
	return NULL;
}
void Aeron_CancelCommandBuffer(AeronCommandBuffer* command_buffer) { (void)command_buffer; }
int Aeron_SubmitCommandBuffer(AeronCommandBuffer* command_buffer) {
	(void)command_buffer;
	return 0;
}
AeronRenderPass* Aeron_BeginRenderPass(const AeronRenderPassDesc* desc) {
	(void)desc;
	return NULL;
}
void Aeron_EndRenderPass(AeronRenderPass* pass) { (void)pass; }
int Aeron_CopyTextureCmd(AeronCommandBuffer* command_buffer, const AeronTextureCopyDesc* desc) {
	(void)command_buffer;
	(void)desc;
	return 0;
}
void Aeron_DestroyDepthTarget(AeronDepthTarget* target) { (void)target; }
void Aeron_DestroyRenderTarget(AeronRenderTarget* target) { (void)target; }
AeronTexture* Aeron_RenderTargetGetTexture(AeronRenderTarget* target) {
	(void)target;
	return NULL;
}
int Aeron_ReadRenderTargetPixels(AeronRenderTarget* target, void* dst, int pitch, AeronPixelFormat format) {
	(void)target;
	(void)dst;
	(void)pitch;
	(void)format;
	return 0;
}
int Aeron_ComposePixelLayerToRenderTarget(AeronRenderTarget* target, const AeronPixelLayerDesc* desc,
										  int clear_color, const float clear_color_rgba[4]) {
	(void)target;
	(void)desc;
	(void)clear_color;
	(void)clear_color_rgba;
	return 0;
}

IDirect3D* D3DCompat_CreateD3D(DDrawShim* dd) {
	(void)dd;
	return NULL;
}
IDirect3DDevice* D3DCompat_CreateDeviceForSurface(DDrawSurfaceShim* surface) {
	(void)surface;
	return NULL;
}
IDirect3DTexture* D3DCompat_CreateTexture(DDrawSurfaceShim* surface) {
	(void)surface;
	return NULL;
}
int D3DCompat_FlushRenderTargetPass(DDrawSurfaceShim* s) {
	(void)s;
	return 0;
}
void D3DCompat_Shutdown(void) {}

/* ---- Message boxes: to the log, first button ---- */

int Aeron_ShowMessageBox(const AeronMessageBoxOptions* options, int* selected_button) {
	if (!options || !options->buttons || !options->button_count)
		return 0;
	Aeron_LogWarn("aeron.dialog", "%s: %s", options->title ? options->title : "", options->message ? options->message : "");
	size_t pick = 0;
	for (size_t i = 0; i < options->button_count; ++i)
		if (options->buttons[i].is_default)
			pick = i;
	if (selected_button)
		*selected_button = options->buttons[pick].id;
	return 1;
}

/* ---- Compressed audio (1998 CD music): not built in ---- */

AeronAudioDecoder* Aeron_AudioDecoderOpen(AeronVfs* vfs, AeronVfsRoot root, const char* path) {
	(void)vfs;
	(void)root;
	Aeron_LogWarn("aeron.audio", "no audio decoder for %s", path ? path : "?");
	return NULL;
}
AeronAudioDecoder* Aeron_AudioDecoderOpenFile(AeronFile* file, const char* debug_name) {
	(void)file;
	Aeron_LogWarn("aeron.audio", "no audio decoder for %s", debug_name ? debug_name : "?");
	return NULL;
}
void Aeron_AudioDecoderClose(AeronAudioDecoder* decoder) { (void)decoder; }
void Aeron_AudioDecoderGetInfo(const AeronAudioDecoder* decoder, AeronAudioDecoderInfo* out) {
	(void)decoder;
	if (out)
		memset(out, 0, sizeof *out);
}
size_t Aeron_AudioDecoderRead(AeronAudioDecoder* decoder, int16_t* pcm, size_t max_frames) {
	(void)decoder;
	(void)pcm;
	(void)max_frames;
	return 0;
}
int Aeron_AudioDecoderSeekUs(AeronAudioDecoder* decoder, int64_t position_us) {
	(void)decoder;
	(void)position_us;
	return 0;
}

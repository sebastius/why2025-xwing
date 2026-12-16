/* SDL 3 on the WHY2025 badge: where things are on the SD card, and sound through the badge's codec.
 * SPDX-License-Identifier: MIT */
#include "SDL_internal.h"

#include "audio/SDL_sysaudio.h"
#include "filesystem/SDL_sysfilesystem.h"

#include "bsp/audio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* ---- Paths: the program's resources and the user's files both live in /sd/xwing ---- */

#define BADGE_HOME "/sd/xwing/"

char *SDL_SYS_GetBasePath(void) { return SDL_strdup(BADGE_HOME); }
char *SDL_SYS_GetExeName(void) { return SDL_strdup(BADGE_HOME "xwing"); }
char *SDL_SYS_GetPrefPath(const char *org, const char *app) {
	(void)org;
	(void)app;
	return SDL_strdup(BADGE_HOME);
}
char *SDL_SYS_GetUserFolder(SDL_Folder folder) {
	(void)folder;
	return SDL_strdup(BADGE_HOME);
}
char *SDL_SYS_GetCurrentDirectory(void) { return SDL_strdup(BADGE_HOME); }

/* ---- Sound: 48 kHz 16-bit stereo to the codec's I2S channel; the write blocks, so it paces SDL's audio
 * thread ---- */

#define BADGE_AUDIO_RATE 48000
#define BADGE_AUDIO_FRAMES 256

struct SDL_PrivateAudioData {
	Uint8 *mixbuf;
	int pending; /* bytes of mixbuf that PlayDevice handed over and WaitDevice still has to write */
};

static i2s_chan_handle_t badge_i2s;

static bool BADGEAUDIO_OpenDevice(SDL_AudioDevice *device) {
	if (device->recording)
		return SDL_SetError("no recording on the badge");
	if (!badge_i2s && bsp_audio_get_i2s_handle(&badge_i2s) != ESP_OK)
		return SDL_SetError("no audio codec");
	device->hidden = (struct SDL_PrivateAudioData *)SDL_calloc(1, sizeof(*device->hidden));
	if (!device->hidden)
		return false;
	device->spec.format = SDL_AUDIO_S16LE;
	device->spec.channels = 2;
	if (device->spec.freq < 8000 || device->spec.freq > 48000)
		device->spec.freq = BADGE_AUDIO_RATE; /* else the rate asked for: SDL then has nothing to convert */
	device->sample_frames = BADGE_AUDIO_FRAMES;
	SDL_UpdatedAudioDeviceFormat(device);
	device->hidden->mixbuf = (Uint8 *)SDL_malloc(device->buffer_size);
	if (!device->hidden->mixbuf)
		return false;
	SDL_memset(device->hidden->mixbuf, device->silence_value, device->buffer_size);
	i2s_channel_disable(badge_i2s); /* the rate only changes while the channel is off */
	bsp_audio_set_rate((uint32_t)device->spec.freq);
	i2s_channel_enable(badge_i2s);
	bsp_audio_set_volume(100); /* Fn + -/= set the badge's master volume */
	bsp_audio_set_amplifier(true);
	return true;
}

/* SDL calls PlayDevice with the device lock held and WaitDevice without it: the blocking write to the codec
 * happens in WaitDevice, or the audio thread (high priority) would hold the lock nearly all the time and the
 * game thread could never open or feed a stream. mixbuf is not refilled before WaitDevice returns. */
static bool BADGEAUDIO_WaitDevice(SDL_AudioDevice *device) {
	struct SDL_PrivateAudioData *h = device->hidden;
	static bool warned;
	if (h->pending > 0) {
		size_t written;
		if (i2s_channel_write(badge_i2s, h->mixbuf, (size_t)h->pending, &written, pdMS_TO_TICKS(200)) != ESP_OK &&
			!warned) {
			warned = true;
			ESP_LOGW("sdl", "I2S write failed");
		}
		h->pending = 0;
	} else {
		vTaskDelay(1); /* nothing was played: do not spin at the audio thread's high priority */
	}
	return true;
}

static bool BADGEAUDIO_PlayDevice(SDL_AudioDevice *device, const Uint8 *buffer, int buflen) {
	struct SDL_PrivateAudioData *h = device->hidden;
	if (buffer != h->mixbuf)
		SDL_memcpy(h->mixbuf, buffer, (size_t)buflen);
	h->pending = buflen;
	return true;
}

static Uint8 *BADGEAUDIO_GetDeviceBuf(SDL_AudioDevice *device, int *buffer_size) {
	(void)buffer_size;
	return device->hidden->mixbuf;
}

static void BADGEAUDIO_CloseDevice(SDL_AudioDevice *device) {
	if (device->hidden) {
		SDL_free(device->hidden->mixbuf);
		SDL_free(device->hidden);
		device->hidden = NULL;
	}
}

static bool BADGEAUDIO_Init(SDL_AudioDriverImpl *impl) {
	impl->OpenDevice = BADGEAUDIO_OpenDevice;
	impl->WaitDevice = BADGEAUDIO_WaitDevice;
	impl->PlayDevice = BADGEAUDIO_PlayDevice;
	impl->GetDeviceBuf = BADGEAUDIO_GetDeviceBuf;
	impl->CloseDevice = BADGEAUDIO_CloseDevice;
	impl->OnlyHasDefaultPlaybackDevice = true;
	return true;
}

AudioBootStrap PRIVATEAUDIO_bootstrap = { "why2025", "WHY2025 badge codec", BADGEAUDIO_Init, false, false };

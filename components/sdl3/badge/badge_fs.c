/* SDL 3 on the WHY2025 badge: paths for ESP-IDF's FAT layer, which knows no "." segments ("/sd/xwing/."
 * and "/sd/xwing/./config.yaml" fail), and condition variables without pthread_condattr_* (not implemented in
 * ESP-IDF). SDL's POSIX functions are renamed *_posix at compile time (CMakeLists.txt) and called from here.
 *
 * SPDX-License-Identifier: MIT */
#include "SDL_internal.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

/* "a/./b/." -> "a/b", "a//b" -> "a/b"; "/" stays "/" */
static void badge_clean_path(const char *in, char *out, size_t size) {
	size_t n = 0;
	const char *p = in;
	if (*p == '/' && n + 1 < size)
		out[n++] = '/';
	while (*p) {
		while (*p == '/')
			p++;
		const char *seg = p;
		while (*p && *p != '/')
			p++;
		size_t len = (size_t)(p - seg);
		if (len == 0 || (len == 1 && seg[0] == '.'))
			continue;
		if (n > 0 && out[n - 1] != '/' && n + 1 < size)
			out[n++] = '/';
		if (n + len >= size)
			len = size - n - 1;
		memcpy(out + n, seg, len);
		n += len;
	}
	if (n == 0 && size > 1)
		out[n++] = '.';
	out[n] = 0;
}

#define CLEAN(var, path) \
	char var[512];       \
	badge_clean_path(path, var, sizeof var)

extern bool SDL_SYS_EnumerateDirectory_posix(const char *path, SDL_EnumerateDirectoryCallback cb, void *userdata);
extern bool SDL_SYS_RemovePath_posix(const char *path);
extern bool SDL_SYS_RenamePath_posix(const char *oldpath, const char *newpath);
extern bool SDL_SYS_CopyFile_posix(const char *oldpath, const char *newpath);
extern bool SDL_SYS_CreateDirectory_posix(const char *path);
extern bool SDL_SYS_GetPathInfo_posix(const char *path, SDL_PathInfo *info);

bool SDL_SYS_EnumerateDirectory(const char *path, SDL_EnumerateDirectoryCallback cb, void *userdata) {
	CLEAN(p, path);
	return SDL_SYS_EnumerateDirectory_posix(p, cb, userdata);
}
bool SDL_SYS_RemovePath(const char *path) {
	CLEAN(p, path);
	return SDL_SYS_RemovePath_posix(p);
}
/* POSIX rename() replaces an existing file; ESP-IDF's FAT layer refuses (FR_EXIST). OpenXW saves pilots and settings
 * as "write name.tmp, rename over name", so without this only the first save of a file ever worked. */
bool SDL_SYS_RenamePath(const char *oldpath, const char *newpath) {
	CLEAN(a, oldpath);
	CLEAN(b, newpath);
	if (SDL_SYS_RenamePath_posix(a, b))
		return true;
	struct stat st;
	if (stat(a, &st) != 0 || stat(b, &st) != 0 || S_ISDIR(st.st_mode) || strcasecmp(a, b) == 0)
		return false;
	if (unlink(b) != 0)
		return SDL_SetError("Can't replace %s: %s", b, strerror(errno));
	return SDL_SYS_RenamePath_posix(a, b);
}
bool SDL_SYS_CopyFile(const char *oldpath, const char *newpath) {
	CLEAN(a, oldpath);
	CLEAN(b, newpath);
	return SDL_SYS_CopyFile_posix(a, b);
}
bool SDL_SYS_CreateDirectory(const char *path) {
	CLEAN(p, path);
	return SDL_SYS_CreateDirectory_posix(p);
}
bool SDL_SYS_GetPathInfo(const char *path, SDL_PathInfo *info) {
	CLEAN(p, path);
	return SDL_SYS_GetPathInfo_posix(p, info);
}

/* SDL_iostream.c opens files with this */
FILE *badge_fopen(const char *path, const char *mode) {
	CLEAN(p, path);
	return fopen(p, mode);
}

/* SDL_syscond.c: ESP-IDF's pthread_cond_init takes no attributes */
int badge_condattr_init(pthread_condattr_t *attr) {
	(void)attr;
	return 0;
}
int badge_condattr_destroy(pthread_condattr_t *attr) {
	(void)attr;
	return 0;
}
int badge_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr) {
	(void)attr;
	return pthread_cond_init(cond, NULL);
}

// Shared guard for fbdev EGL backends that zero their freshly allocated
// display buffers when SDL creates a window. On the Linux handheld targets
// those buffers are the panel's live framebuffer pages, so the clear blanks
// the screen before the saved launch/return frame can be presented.

#ifndef NEXTUI_FB_CLEAR_GUARD_H
#define NEXTUI_FB_CLEAR_GUARD_H

#include <stddef.h>

#if defined(__linux__) && defined(__aarch64__)
#include <dlfcn.h>

static size_t display_clear_guard_bytes = 0;
static int display_clear_guard_armed = 0;
static void* (*libc_memset_fn)(void*, int, size_t) = NULL;
static __thread int memset_resolving = 0;

void PLAT_guardDisplayClear(int armed, size_t bytes) {
	if (armed && !libc_memset_fn) {
		memset_resolving = 1;
		libc_memset_fn = dlsym(RTLD_NEXT, "memset");
		memset_resolving = 0;
	}
	display_clear_guard_bytes = bytes;
	display_clear_guard_armed = armed;
}

// The display driver allocates and clears full-screen buffers with
// memset(ptr, 0, width * height * 4) during SDL_CreateWindow. Skip only that
// exact clear while a handoff frame is on screen; every other memset goes
// straight to libc.
__attribute__((used, noinline, visibility("default")))
void* memset(void* s, int c, size_t n) {
	if (display_clear_guard_armed && c == 0 && n == display_clear_guard_bytes) {
		return s;
	}
	void* (*fn)(void*, int, size_t) = libc_memset_fn;
	if (!fn && !memset_resolving) {
		memset_resolving = 1;
		fn = dlsym(RTLD_NEXT, "memset");
		libc_memset_fn = fn;
		memset_resolving = 0;
	}
	if (!fn) {
		volatile unsigned char* p = (volatile unsigned char*)s;
		for (size_t i = 0; i < n; i++) p[i] = (unsigned char)c;
		return s;
	}
	return fn(s, c, n);
}
#else
void PLAT_guardDisplayClear(int armed, size_t bytes) {
	(void)armed;
	(void)bytes;
}
#endif

#endif

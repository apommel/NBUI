// Block - a quiet Neo-brutalist clock for NextUI.
//
// The screen is deliberately calm: one oversized paper card, one minute tick,
// and a handful of ink-and-accent details. Keeping the idle loop off the 60fps
// path makes it comfortable to leave open on a desk. Every color comes from
// the shared Neo palette, so Block follows the system Dark mode setting.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <msettings.h>

#include "defines.h"
#include "api.h"
#include "utils.h"
#include "neo.h"

typedef struct {
	SDL_Rect card;
	int pad;
	int top_h;
	int bottom_h;
	int time_y;
	int date_y;
	int gap;
} BlockLayout;

static BlockLayout layout;
static TTF_Font* time_font = NULL;
static TTF_Font* date_font = NULL;
static int time_font_owned = 0;
static int date_font_owned = 0;

static void upper_ascii(char* s) {
	for (unsigned char* p = (unsigned char*)s; *p; p++) *p = (unsigned char)toupper(*p);
}

static TTF_Font* load_res_font(const char* name, int px, TTF_Font* fallback, int* owned) {
	char path[MAX_PATH];
	snprintf(path, sizeof(path), "%s/%s", RES_PATH, name);
	TTF_Font* f = TTF_OpenFont(path, px);
	*owned = f ? 1 : 0;
	return f ? f : fallback;
}

static void layout_screen(int w, int h) {
	int pad = SCALE1(PADDING);
	int header_bottom = pad + NEO_HEADER_H;

	// 5% of screen width on each side. Use the same value under the title and
	// at the bottom so the card sits in an even frame rather than floating in
	// the middle of the screen.
	int side = w * 5 / 100;
	int card_w = w - side * 2;
	int card_y = header_bottom + side;
	int card_h = h - side - card_y;
	if (card_h < SCALE1(110)) card_h = SCALE1(110);

	layout.card = (SDL_Rect){ side, card_y, card_w, card_h };
	layout.pad = SCALE1(8);
	layout.top_h = SCALE1(16);
	layout.bottom_h = SCALE1(16);
	layout.gap = SCALE1(6);

	int avail = card_h - layout.pad * 2 - layout.top_h - layout.bottom_h;
	if (avail < SCALE1(20)) avail = SCALE1(20);

	int time_px = avail * 82 / 100;
	int cap_h = (int)(MIN(w, h) * 0.42f);
	// "88:88" is about 3x the point size in Archivo Black. Keep a little
	// breathing room on square panels as well as short ones.
	int cap_w = (card_w - layout.pad * 2) * 33 / 100;
	int cap = MIN(cap_h, cap_w);
	if (time_px > cap) time_px = cap;
	if (time_px < SCALE1(24)) time_px = SCALE1(24);

	time_font = load_res_font("font-display.ttf", time_px, font.display, &time_font_owned);
	int line_h = TTF_FontHeight(time_font);

	// Archivo Black has a tall line box. Shrink once if the requested size
	// would collide with the date rail on shorter screens.
	if (line_h > avail && time_font_owned) {
		int smaller = (time_px * avail) / line_h - 2;
		if (smaller < SCALE1(18)) smaller = SCALE1(18);
		TTF_CloseFont(time_font);
		time_font = load_res_font("font-display.ttf", smaller, font.display, &time_font_owned);
		line_h = TTF_FontHeight(time_font);
	}

	layout.time_y = layout.card.y + layout.pad + layout.top_h + (avail - line_h) / 2;
	layout.date_y = layout.card.y + layout.card.h - layout.pad - layout.bottom_h;

	date_font = load_res_font("font-label.ttf", SCALE1(12), font.label, &date_font_owned);
}

static int chip_width(TTF_Font* font, const char* label) {
	return NEO_text_width(font, label) + SCALE1(12);
}

static int draw_chip(SDL_Surface* dst, TTF_Font* font, const char* label,
	int x, int y, int h, uint32_t fill) {
	int w = chip_width(font, label);
	NEO_round_card_flat(dst, (SDL_Rect){x, y, w, h}, fill,
		MAX(3, SCALE1(1)), NEO_RADIUS_SM);
	// Accent fills keep dark ink in both themes so the chips stay readable.
	NEO_text(dst, font, label, x, y + (h - TTF_FontHeight(font)) / 2,
		w, NEO_color(NEO_ACCENT_INK), 0);
	return w;
}

static void format_clock(char* out, size_t size, const struct tm* tm, int use24) {
	if (use24) {
		snprintf(out, size, "%02d:%02d", tm->tm_hour, tm->tm_min);
	}
	else {
		int hour = tm->tm_hour % 12;
		if (hour == 0) hour = 12;
		snprintf(out, size, "%d:%02d", hour, tm->tm_min);
	}
}

static void draw_card(SDL_Surface* screen, const struct tm* tm, int use24) {
	SDL_Rect card = layout.card;
	int b = MAX(3, SCALE1(1));
	int shadow = MAX(5, SCALE1(2));

	NEO_card(screen, card, NEO_color(NEO_PAPER), b, shadow);

	char mode[16];
	if (use24) snprintf(mode, sizeof(mode), "24H");
	else snprintf(mode, sizeof(mode), "12H %s", tm->tm_hour < 12 ? "AM" : "PM");
	int mode_w = chip_width(font.neoBold, mode);
	draw_chip(screen, font.neoBold, mode,
		card.x + card.w - layout.pad - mode_w, card.y + layout.pad,
		layout.top_h, NEO_color(NEO_ORANGE));

	char clock_text[16];
	format_clock(clock_text, sizeof(clock_text), tm, use24);
	NEO_text(screen, time_font, clock_text, card.x, layout.time_y,
		card.w, NEO_color(NEO_INK), 0);

	char weekday[16], date[32], week[8];
	if (!strftime(weekday, sizeof(weekday), "%a", tm)) strcpy(weekday, "---");
	if (!strftime(date, sizeof(date), "%d %b %Y", tm)) strcpy(date, "-- --- ----");
	if (!strftime(week, sizeof(week), "%V", tm)) strcpy(week, "--");
	upper_ascii(weekday);
	upper_ascii(date);

	int x = card.x + layout.pad;
	x += draw_chip(screen, font.neoBold, weekday, x, layout.date_y,
		layout.bottom_h, NEO_color(NEO_LILAC));
	x += layout.gap;

	NEO_text(screen, date_font, date, x,
		layout.date_y + (layout.bottom_h - TTF_FontHeight(date_font)) / 2,
		0, NEO_color(NEO_INK), -1);

	char week_label[24];
	snprintf(week_label, sizeof(week_label), "WEEK %s", week);
	int week_w = chip_width(font.neoBold, week_label);
	draw_chip(screen, font.neoBold, week_label,
		card.x + card.w - layout.pad - week_w, layout.date_y,
		layout.bottom_h, NEO_color(NEO_CYAN));
}

static long minute_key(const struct tm* tm) {
	return (((long)(tm->tm_year + 1900) * 13 + tm->tm_mon) * 32 + tm->tm_mday) * 1440
		+ tm->tm_hour * 60 + tm->tm_min;
}

int main(int argc, char* argv[]) {
	PWR_setCPUSpeed(CPU_SPEED_AUTO);
	InitSettings();

	GFX_UI_NEO = 1;
	SDL_Surface* screen = GFX_init(MODE_MAIN);
	GFX_setClearColor(NEO_color(NEO_BG));
	PAD_init();
	PWR_init();
	// A clock is meant to stay visible. Don't auto-sleep or sleep on a power
	// tap while Block is open; holding power still powers the device off.
	PWR_disableAutosleep();
	PWR_disableSleep();

	layout_screen(screen->w, screen->h);

	int quit = 0;
	int dirty = 1;
	int show_setting = 0;
	long last_key = -1;

	int was_online = PWR_isOnline();
	int had_bt = PLAT_btIsConnected();
	int had_charging = PWR_isCharging();
	int had_battery = PWR_getBattery();
	int had_audio = GetAudioSink();
	ConnectionStrength had_strength = PLAT_connectionStrength();
	uint32_t next_status_check = 0;

	while (!quit) {
		GFX_startFrame();
		PAD_poll();

		// TrimUI/Menu is the exit control. A tap exits; Menu + volume still
		// adjusts brightness because PAD_tappedMenu ignores modified presses.
		uint32_t tick = SDL_GetTicks();
		if (PAD_tappedMenu(tick)) {
			quit = 1;
		}
		else if (PAD_justPressed(BTN_A)) {
			CFG_setClock24H(!CFG_getClock24H());
			dirty = 1;
		}

		PWR_update(&dirty, &show_setting, NULL, NULL);

		struct tm tm;
		time_t now = time(NULL);
		localtime_r(&now, &tm);
		long key = minute_key(&tm);
		if (key != last_key) {
			last_key = key;
			dirty = 1;
		}

		if (tick >= next_status_check) {
			next_status_check = tick + 1000;

			int online = PWR_isOnline();
			int charging = PWR_isCharging();
			int battery = PWR_getBattery();
			int bt = PLAT_btIsConnected();
			int audio = GetAudioSink();
			ConnectionStrength strength = PLAT_connectionStrength();
			if (online != was_online || charging != had_charging ||
				battery != had_battery || bt != had_bt ||
				audio != had_audio || strength != had_strength) {
				was_online = online;
				had_charging = charging;
				had_battery = battery;
				had_bt = bt;
				had_audio = audio;
				had_strength = strength;
				dirty = 1;
			}
		}

		if (GFX_hdmiChanged()) quit = 1;

		if (dirty) {
			GFX_clear(screen);
			NEO_fill(screen, (SDL_Rect){0, 0, screen->w, screen->h}, NEO_color(NEO_BG));

			int pill_w = NEO_blitHardwareGroupEx(screen, show_setting, 0);
			NEO_header(screen, "TOOLS / CLOCK", "BLOCK",
				screen->w - SCALE1(PADDING) - pill_w - SCALE1(10));

			draw_card(screen, &tm, CFG_getClock24H());

			GFX_flip(screen);
			dirty = 0;
		}
		else {
			SDL_Delay(100);
		}
	}

	if (time_font_owned) TTF_CloseFont(time_font);
	if (date_font_owned) TTF_CloseFont(date_font);

	QuitSettings();
	PWR_quit();
	PAD_quit();
	GFX_quit();

	return EXIT_SUCCESS;
}

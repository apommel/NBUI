/*
 * Scraper tool UI for NextUI.
 *
 * A small Neo-styled front end for the headless ScreenScraper backend. It lists
 * the ROM folders on the card and runs `scraper.elf` as a child process so the
 * network work never blocks input or rendering. The child's output is streamed
 * into the progress screen.
 */

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <msettings.h>

#include "defines.h"
#include "api.h"
#include "utils.h"
#include "config.h"
#include "neo.h"
#include "sc_builtin.h"

#define SCRAPER_PATH SYSTEM_PATH "/bin/scraper.elf"
#define SCRAPER_CREDENTIALS SHARED_USERDATA_PATH "/screenscraper.txt"
#define CREDENTIALS_HELP "Request dev keys at screenscraper.fr"
#define MAX_TARGETS 40
#define MAX_LINES 7
#define VISIBLE_ROWS 8

typedef struct {
	char label[160];
	char filter[64];
	int roms;
} ScrapeTarget;

typedef enum {
	UI_MAIN,
	UI_SETUP,
	UI_RUNNING,
	UI_DONE,
} UiState;

static SDL_Surface* screen;
static ScrapeTarget targets[MAX_TARGETS];
static int target_count;
static int selected;
static int scroll;
static UiState state = UI_MAIN;

static char notice[256];
static char summary[512];
static char lines[MAX_LINES][512];
static int line_count;
static char line_buffer[1024];
static int line_length;

static pid_t child_pid = -1;
static int child_fd = -1;
static Uint32 child_start;
static int child_canceled;
static int child_exit_code;
static int child_reaped;
static int spinner;

static void set_notice(const char* text) {
	snprintf(notice, sizeof(notice), "%s", text ? text : "");
}

typedef enum {
	CREDENTIALS_MISSING,
	CREDENTIALS_INCOMPLETE,
	CREDENTIALS_BUILTIN,
	CREDENTIALS_OK,
} CredentialsState;

static CredentialsState credentials_status = CREDENTIALS_MISSING;

static int has_value(const char* text) {
	while (text && *text) {
		if (!isspace((unsigned char)*text)) return 1;
		text++;
	}
	return 0;
}

static CredentialsState credentials_state(void) {
	FILE* file = fopen(SCRAPER_CREDENTIALS, "r");
	if (!file) {
#if SC_HAS_BUILTIN_CREDENTIALS
		return CREDENTIALS_BUILTIN;
#else
		return CREDENTIALS_MISSING;
#endif
	}

	char devid[256] = "";
	char devpassword[256] = "";
	char line[512];
	while (fgets(line, sizeof(line), file)) {
		char* text = line;
		if (text[0] && text[1] && text[2] &&
				(unsigned char)text[0] == 0xEF &&
				(unsigned char)text[1] == 0xBB &&
				(unsigned char)text[2] == 0xBF) {
			text += 3;
		}
		while (*text == ' ' || *text == '\t') text++;
		if (!*text || *text == '#' || *text == '\r' || *text == '\n') continue;

		char* equals = strchr(text, '=');
		if (!equals) continue;
		*equals = '\0';
		char* key = text;
		char* value = equals + 1;
		char* end = key + strlen(key);
		while (end > key && (end[-1] == ' ' || end[-1] == '\t')) *--end = '\0';
		while (*value == ' ' || *value == '\t') value++;
		end = value + strlen(value);
		while (end > value && (end[-1] == ' ' || end[-1] == '\t' ||
				end[-1] == '\r' || end[-1] == '\n')) {
			*--end = '\0';
		}
		size_t length = strlen(value);
		if (length >= 2 && ((value[0] == '"' && value[length - 1] == '"') ||
				(value[0] == '\'' && value[length - 1] == '\''))) {
			value[length - 1] = '\0';
			value++;
		}
		if (!strcasecmp(key, "devid")) snprintf(devid, sizeof(devid), "%s", value);
		else if (!strcasecmp(key, "devpassword")) snprintf(devpassword, sizeof(devpassword), "%s", value);
	}
	fclose(file);

	if (has_value(devid) && has_value(devpassword)) return CREDENTIALS_OK;
#if SC_HAS_BUILTIN_CREDENTIALS
	return CREDENTIALS_BUILTIN;
#else
	return CREDENTIALS_INCOMPLETE;
#endif
}

// Create the editable credentials file if it is missing. Release builds may
// compile in app credentials; the template still lets users add their account
// or override the developer pair.
static void ensure_credentials_template(void) {
	if (exists(SCRAPER_CREDENTIALS)) return;

	mkdir(SDCARD_PATH "/.userdata", 0755);
	mkdir(SHARED_USERDATA_PATH, 0755);

	FILE* file = fopen(SCRAPER_CREDENTIALS, "w");
	if (!file) return;
	if (SC_HAS_BUILTIN_CREDENTIALS) {
		fputs(
			"# NBUI includes app developer credentials; no keys are required.\n"
			"# Optional: add your own ScreenScraper account for a higher limit.\n"
			"ssid=\n"
			"sspassword=\n"
			"\n"
			"# Optional: override the built-in developer credentials.\n"
			"devid=\n"
			"devpassword=\n"
			"softname=NBUI-Scraper\n",
			file);
	}
	else {
		fputs(
			"# ScreenScraper credentials for the Scraper tool.\n"
			"# These are YOUR OWN developer credentials; they are not included with NBUI.\n"
			"# Request developer access in the ScreenScraper forum:\n"
			"# https://www.screenscraper.fr/forumsujets.php?frub=12\n"
			"devid=\n"
			"devpassword=\n"
			"softname=NBUI-Scraper\n"
			"\n"
			"# Optional: your own ScreenScraper account raises the request limit.\n"
			"ssid=\n"
			"sspassword=\n",
			file);
	}
	fclose(file);
}

static void fit_text(TTF_Font* font, const char* in, char* out, int maxw) {
	if (!in) {
		out[0] = '\0';
		return;
	}
	if (NEO_text_width(font, in) <= maxw) {
		snprintf(out, 256, "%s", in);
		return;
	}
	char tmp[256];
	snprintf(tmp, sizeof(tmp), "%s", in);
	int ell = NEO_text_width(font, "...");
	int len = (int)strlen(tmp);
	while (len > 0) {
		tmp[len] = '\0';
		if (NEO_text_width(font, tmp) + ell <= maxw) break;
		len--;
	}
	strncat(tmp, "...", sizeof(tmp) - strlen(tmp) - 1);
	snprintf(out, 256, "%s", tmp);
}

static int is_hidden(const char* name) {
	return !name || !name[0] || name[0] == '.';
}

static const char* name_extension(const char* name) {
	const char* dot = strrchr(name, '.');
	return dot && dot[1] ? dot + 1 : "";
}

static int extension_in(const char* ext, const char* const* list) {
	for (int i = 0; list[i]; i++) {
		if (!strcasecmp(ext, list[i])) return 1;
	}
	return 0;
}

static int same_base_ext_exists(const char* directory, const char* filename, const char* wanted) {
	char copy[1024];
	snprintf(copy, sizeof(copy), "%s", filename);
	char* dot = strrchr(copy, '.');
	if (dot) *dot = '\0';
	char path[1024];
	snprintf(path, sizeof(path), "%s/%s.%s", directory, copy, wanted);
	return exists(path);
}

static int directory_has_extension(const char* directory, const char* const* list) {
	DIR* dir = opendir(directory);
	if (!dir) return 0;
	int found = 0;
	struct dirent* entry;
	while ((entry = readdir(dir)) != NULL) {
		if (is_hidden(entry->d_name)) continue;
		const char* ext = name_extension(entry->d_name);
		if (extension_in(ext, list)) {
			found = 1;
			break;
		}
	}
	closedir(dir);
	return found;
}

static int count_candidate(const char* directory, const char* name,
		int dir_has_m3u, int dir_has_descriptor) {
	const char* ext = name_extension(name);
	if (!ext[0]) return 0;

	static const char* ignored[] = {
		"sav", "srm", "rtc", "state", "st0", "st1", "st2", "st3",
		"st4", "st5", "st6", "st7", "st8", "st9", "txt", "json",
		"png", "jpg", "jpeg", "bmp", "gif", "cht", "xml", "db", "log",
		"cfg", "ini", "keep", "bak", "tmp", "part", NULL
	};
	static const char* cartridge[] = {
		"gba", "gbc", "gb", "sfc", "smc", "fig", "mgd", "swc", "nes",
		"fds", "md", "gen", "smd", "sms", "gg", "32x", "pce", "sgx",
		"vb", "n64", "z64", "v64", "ngp", "ngc", "ws", "wsc", "a26",
		"a52", "a78", "lnx", "col", "rom", "c64", "prg", "d64", "t64",
		"adf", "dsk", "min", "p8", "nds", NULL
	};
	static const char* disc[] = {
		"m3u", "cue", "gdi", "chd", "iso", "pbp", "ccd", "img",
		"cdi", "cso", "mdf", "mds", "nrg", "zip", "7z", NULL
	};

	if (extension_in(ext, ignored)) return 0;
	if (dir_has_m3u) return !strcasecmp(ext, "m3u");
	if (!strcasecmp(ext, "m3u")) return 1;
	if (!strcasecmp(ext, "gdi")) return 1;
	if (!strcasecmp(ext, "cue")) return !same_base_ext_exists(directory, name, "gdi");
	if (!strcasecmp(ext, "bin")) {
		if (same_base_ext_exists(directory, name, "cue")) return 0;
		if (same_base_ext_exists(directory, name, "gdi")) return 0;
		return !dir_has_descriptor;
	}
	if (extension_in(ext, disc)) return 1;
	return extension_in(ext, cartridge);
}

static int count_roms(const char* directory) {
	DIR* dir = opendir(directory);
	if (!dir) return 0;

	static const char* playlist_exts[] = { "m3u", NULL };
	static const char* descriptor_exts[] = { "cue", "gdi", "ccd", "mds", NULL };
	int has_m3u = directory_has_extension(directory, playlist_exts);
	int has_descriptor = directory_has_extension(directory, descriptor_exts);

	int count = 0;
	struct dirent* entry;
	while ((entry = readdir(dir)) != NULL) {
		if (is_hidden(entry->d_name) || !strcmp(entry->d_name, ".media")) continue;
		char path[1024];
		snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
		struct stat st;
		if (stat(path, &st) != 0) continue;
		if (S_ISDIR(st.st_mode)) {
			count += count_roms(path);
			continue;
		}
		if (S_ISREG(st.st_mode) && count_candidate(directory, entry->d_name,
				has_m3u, has_descriptor)) {
			count++;
		}
	}
	closedir(dir);
	return count;
}

static void extract_filter(const char* folder, char* out, size_t out_size) {
	const char* open = strrchr(folder, '(');
	const char* close = open ? strrchr(open, ')') : NULL;
	if (open && close && close > open + 1) {
		size_t len = (size_t)(close - open - 1);
		if (len >= out_size) len = out_size - 1;
		memcpy(out, open + 1, len);
		out[len] = '\0';
	}
	else {
		snprintf(out, out_size, "%s", folder);
	}
}

static int compare_targets(const void* a, const void* b) {
	const ScrapeTarget* ta = a;
	const ScrapeTarget* tb = b;
	return strcasecmp(ta->label, tb->label);
}

static void load_targets(void) {
	target_count = 0;
	ScrapeTarget all;
	snprintf(all.label, sizeof(all.label), "All systems");
	all.filter[0] = '\0';
	all.roms = 0;
	targets[target_count++] = all;
	targets[0].roms = 0;

	DIR* dir = opendir(ROMS_PATH);
	if (dir) {
		struct dirent* entry;
		while ((entry = readdir(dir)) != NULL && target_count < MAX_TARGETS) {
			if (is_hidden(entry->d_name) || !strcmp(entry->d_name, ".media")) continue;
			char folder[1024];
			snprintf(folder, sizeof(folder), "%s/%s", ROMS_PATH, entry->d_name);
			struct stat st;
			if (stat(folder, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
			int roms = count_roms(folder);
			if (roms <= 0) continue;
			ScrapeTarget* target = &targets[target_count++];
			snprintf(target->label, sizeof(target->label), "%s", entry->d_name);
			extract_filter(entry->d_name, target->filter, sizeof(target->filter));
			target->roms = roms;
			targets[0].roms += roms;
		}
		closedir(dir);
	}
	if (target_count > 1) qsort(&targets[1], (size_t)target_count - 1, sizeof(ScrapeTarget), compare_targets);
}

static void clear_lines(void) {
	line_count = 0;
	line_length = 0;
	line_buffer[0] = '\0';
	summary[0] = '\0';
}

static void add_line(const char* text) {
	if (!text || !text[0]) return;
	if (line_count < MAX_LINES) {
		snprintf(lines[line_count++], sizeof(lines[0]), "%s", text);
	}
	else {
		for (int i = 1; i < MAX_LINES; i++) snprintf(lines[i - 1], sizeof(lines[0]), "%s", lines[i]);
		snprintf(lines[MAX_LINES - 1], sizeof(lines[0]), "%s", text);
	}
	if (!strncmp(text, "Summary:", 8)) snprintf(summary, sizeof(summary), "%s", text);
}

static void feed_output(const char* data, size_t length) {
	for (size_t i = 0; i < length; i++) {
		char c = data[i];
		if (c == '\n' || c == '\r') {
			if (line_length > 0) {
				line_buffer[line_length] = '\0';
				add_line(line_buffer);
				line_length = 0;
			}
		}
		else if (line_length + 1 < (int)sizeof(line_buffer)) {
			line_buffer[line_length++] = c;
		}
	}
}

static void drain_child_output(void) {
	if (child_fd < 0) return;
	char buffer[512];
	for (;;) {
		ssize_t count = read(child_fd, buffer, sizeof(buffer));
		if (count > 0) feed_output(buffer, (size_t)count);
		else if (count == 0) {
			close(child_fd);
			child_fd = -1;
			break;
		}
		else {
			if (errno == EAGAIN || errno == EWOULDBLOCK) break;
			close(child_fd);
			child_fd = -1;
			break;
		}
	}
}

static void finish_child(void) {
	if (child_fd >= 0) {
		drain_child_output();
		close(child_fd);
		child_fd = -1;
	}
	if (!child_reaped && child_pid > 0) {
		int status = 0;
		pid_t result = waitpid(child_pid, &status, WNOHANG);
		if (result == child_pid || result < 0) {
			child_reaped = 1;
			child_exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
		}
	}
	if (child_reaped) {
		if (line_length > 0) {
			line_buffer[line_length] = '\0';
			add_line(line_buffer);
			line_length = 0;
		}
		state = UI_DONE;
		child_pid = -1;
	}
}

static void start_scrape(const ScrapeTarget* target) {
	clear_lines();
	set_notice("");
	child_canceled = 0;
	child_exit_code = 0;
	child_reaped = 0;

	int pipe_fds[2];
	if (pipe(pipe_fds) != 0) {
		set_notice("Could not start scraper");
		state = UI_DONE;
		return;
	}

	pid_t pid = fork();
	if (pid < 0) {
		close(pipe_fds[0]);
		close(pipe_fds[1]);
		set_notice("Could not start scraper");
		state = UI_DONE;
		return;
	}
	if (pid == 0) {
		setpgid(0, 0);
		dup2(pipe_fds[1], STDOUT_FILENO);
		dup2(pipe_fds[1], STDERR_FILENO);
		close(pipe_fds[0]);
		close(pipe_fds[1]);
		if (target->filter[0]) {
			execl(SCRAPER_PATH, "scraper.elf", "--system", target->filter, "--verbose", NULL);
		}
		else {
			execl(SCRAPER_PATH, "scraper.elf", "--verbose", NULL);
		}
		_exit(127);
	}

	close(pipe_fds[1]);
	child_pid = pid;
	child_fd = pipe_fds[0];
	int flags = fcntl(child_fd, F_GETFL, 0);
	if (flags >= 0) fcntl(child_fd, F_SETFL, flags | O_NONBLOCK);
	child_start = SDL_GetTicks();
	state = UI_RUNNING;
}

static void stop_child(void) {
	if (child_pid > 0) {
		child_canceled = 1;
		kill(-child_pid, SIGTERM);
		kill(child_pid, SIGTERM);
	}
}

static void cleanup_child(void) {
	if (child_pid > 0) {
		kill(-child_pid, SIGKILL);
		kill(child_pid, SIGKILL);
		waitpid(child_pid, NULL, 0);
		child_pid = -1;
	}
	if (child_fd >= 0) {
		close(child_fd);
		child_fd = -1;
	}
}

static void draw_status_line(int y) {
	int strength = PLAT_connectionStrength();
	const char* wifi = strength > SIGNAL_STRENGTH_OFF ? "Wi-Fi: ON" : "Wi-Fi: OFF";
	uint32_t wifi_color = strength > SIGNAL_STRENGTH_OFF ? NEO_color(NEO_GREEN) : NEO_color(NEO_RED);
	const char* cred = "Credentials: OK";
	uint32_t cred_color = NEO_color(NEO_GREEN);
	if (credentials_status == CREDENTIALS_MISSING) {
		cred = "Credentials: MISSING";
		cred_color = NEO_color(NEO_RED);
	}
	else if (credentials_status == CREDENTIALS_INCOMPLETE) {
		cred = "Credentials: INCOMPLETE";
		cred_color = NEO_color(NEO_YELLOW);
	}
	else if (credentials_status == CREDENTIALS_BUILTIN) {
		cred = "Credentials: BUILT-IN";
		cred_color = NEO_color(NEO_GREEN);
	}

	NEO_text(screen, font.label, wifi, SCALE1(PADDING), y, screen->w / 2, wifi_color, -1);
	NEO_text(screen, font.label, cred, screen->w / 2, y, screen->w / 2 - SCALE1(PADDING), cred_color, 1);
}

static void draw_main(void) {
	NEO_fill(screen, (SDL_Rect){0, 0, screen->w, screen->h}, NEO_color(NEO_BG));
	int pad = SCALE1(PADDING);
	int hardware_w = NEO_blitHardwareGroup(screen, 0);
	NEO_header(screen, "TOOL", "SCRAPER", screen->w - pad - hardware_w - SCALE1(12));

	int status_y = pad + NEO_HEADER_H + SCALE1(2);
	draw_status_line(status_y);
	int list_top = status_y + SCALE1(16);
	int list_h = screen->h - list_top - SCALE1(PADDING + PILL_SIZE + 8);
	int rows = list_h / NEO_ROW_H;
	if (rows < 1) rows = 1;
	if (rows > VISIBLE_ROWS) rows = VISIBLE_ROWS;
	if (selected < scroll) scroll = selected;
	if (selected >= scroll + rows) scroll = selected - rows + 1;

	for (int i = 0; i < rows; i++) {
		int index = scroll + i;
		if (index >= target_count) break;
		int y = list_top + i * NEO_ROW_H;
		SDL_Rect row = {pad, y, screen->w - pad * 2, NEO_ROW_H};
		char fitted[256];
		int text_w = row.w - SCALE1(90);
		fit_text(font.neoBold, targets[index].label, fitted, text_w);
		if (index == selected) {
			NEO_card(screen, row, NEO_color(NEO_ROLE_SELECT), MAX(3, SCALE1(1)), MAX(5, SCALE1(2)));
			NEO_text(screen, font.neoBold, fitted, row.x + SCALE1(10),
				row.y + (row.h - TTF_FontHeight(font.neoBold)) / 2,
				text_w, NEO_color(NEO_ACCENT_INK), -1);
		}
		else {
			NEO_text(screen, font.neo, fitted, row.x + SCALE1(10),
				row.y + (row.h - TTF_FontHeight(font.neo)) / 2,
				text_w, NEO_color(NEO_INK), -1);
		}
		char count[32];
		snprintf(count, sizeof(count), "%d", targets[index].roms);
		NEO_text(screen, font.label, count, row.x + row.w - SCALE1(48),
			row.y + (row.h - TTF_FontHeight(font.label)) / 2,
			SCALE1(38), index == selected ? NEO_color(NEO_ACCENT_INK) : NEO_color(NEO_INK_SOFT), 1);
	}

	if (notice[0]) {
		NEO_text(screen, font.label, notice, pad, screen->h - SCALE1(PADDING + PILL_SIZE + 22),
			screen->w - pad * 2, NEO_color(NEO_RED), -1);
	}
	else if (PLAT_connectionStrength() <= SIGNAL_STRENGTH_OFF) {
		NEO_text(screen, font.label, "No Wi-Fi. Connect in Quick Menu.", pad,
			screen->h - SCALE1(PADDING + PILL_SIZE + 22),
			screen->w - pad * 2, NEO_color(NEO_RED), -1);
	}
	NEO_blitButtonGroup((char*[]){ "B","BACK", "Y","SETUP", "A","SCRAPE", NULL }, 1, screen, 1);
}

#if SC_HAS_BUILTIN_CREDENTIALS
static void draw_setup(void) {
	NEO_fill(screen, (SDL_Rect){0, 0, screen->w, screen->h}, NEO_color(NEO_BG));
	int pad = SCALE1(PADDING);
	int hardware_w = NEO_blitHardwareGroup(screen, 0);
	NEO_header(screen, "SCRAPER", "SETUP", screen->w - pad - hardware_w - SCALE1(12));

	TTF_Font* body = font.label;
	TTF_Font* section = font.neoSmall;
	int body_h = TTF_FontHeight(body);
	int section_h = TTF_FontHeight(section);
	int y = pad + NEO_HEADER_H + SCALE1(4);
	draw_status_line(y);
	y += TTF_FontHeight(font.label) + SCALE1(4);

	int body_w = screen->w - pad * 2;
	int inset = pad + SCALE1(10);

	NEO_text(screen, font.neoBold,
		credentials_status == CREDENTIALS_OK ? "Your developer credentials are set." : "App credentials are built in.",
		pad, y, body_w, NEO_color(NEO_INK), -1);
	y += TTF_FontHeight(font.neoBold) + SCALE1(4);
	NEO_text(screen, body,
		credentials_status == CREDENTIALS_OK ? "Built-in app credentials remain as a fallback." : "No developer keys are needed.",
		pad, y, body_w, NEO_color(NEO_INK_SOFT), -1);
	y += body_h + SCALE1(8);

	NEO_text(screen, section, "OPTIONAL: FASTER SCRAPING", pad, y, body_w, NEO_color(NEO_YELLOW), -1);
	y += section_h + SCALE1(2);
	NEO_text(screen, body, "Add your own ScreenScraper account in:", pad, y, body_w, NEO_color(NEO_INK), -1);
	y += body_h + SCALE1(2);
	NEO_text(screen, body, "/.userdata/shared/screenscraper.txt", inset, y, body_w - SCALE1(10), NEO_color(NEO_INK), -1);
	y += body_h + SCALE1(2);
	NEO_text(screen, body, "Hidden folder; enable hidden files.", inset, y, body_w - SCALE1(10), NEO_color(NEO_INK_SOFT), -1);
	y += body_h + SCALE1(8);

	NEO_text(screen, section, "ADD", pad, y, body_w, NEO_color(NEO_YELLOW), -1);
	y += section_h + SCALE1(2);
	NEO_text(screen, body, "ssid=...", inset, y, body_w - SCALE1(10), NEO_color(NEO_INK), -1);
	y += body_h + SCALE1(2);
	NEO_text(screen, body, "sspassword=...", inset, y, body_w - SCALE1(10), NEO_color(NEO_INK), -1);
	y += body_h + SCALE1(8);
	NEO_text(screen, body, "devid/devpassword are optional overrides.", pad, y, body_w, NEO_color(NEO_INK_SOFT), -1);

	NEO_blitButtonGroup((char*[]){ "B","BACK", "A","RETRY", NULL }, 1, screen, 1);
}
#else
static void draw_setup(void) {
	NEO_fill(screen, (SDL_Rect){0, 0, screen->w, screen->h}, NEO_color(NEO_BG));
	int pad = SCALE1(PADDING);
	int hardware_w = NEO_blitHardwareGroup(screen, 0);
	NEO_header(screen, "SCRAPER", "SETUP", screen->w - pad - hardware_w - SCALE1(12));

	TTF_Font* body = font.label;
	TTF_Font* section = font.neoSmall;
	int body_h = TTF_FontHeight(body);
	int section_h = TTF_FontHeight(section);
	int y = pad + NEO_HEADER_H + SCALE1(4);
	draw_status_line(y);
	y += TTF_FontHeight(font.label) + SCALE1(4);

	int body_w = screen->w - pad * 2;
	int inset = pad + SCALE1(10);

	NEO_text(screen, font.neoBold, "Developer credentials are not included.", pad, y, body_w, NEO_color(NEO_INK), -1);
	y += TTF_FontHeight(font.neoBold) + SCALE1(4);

	NEO_text(screen, section, "1. REQUEST ACCESS", pad, y, body_w, NEO_color(NEO_YELLOW), -1);
	y += section_h + SCALE1(2);
	NEO_text(screen, body, "https://www.screenscraper.fr/forumsujets.php?frub=12", inset, y, body_w - SCALE1(10), NEO_color(NEO_INK), -1);
	y += body_h + SCALE1(4);

	NEO_text(screen, section, "2. OPEN THE FILE", pad, y, body_w, NEO_color(NEO_YELLOW), -1);
	y += section_h + SCALE1(2);
	NEO_text(screen, body, "/.userdata/shared/screenscraper.txt", inset, y, body_w - SCALE1(10), NEO_color(NEO_INK), -1);
	y += body_h + SCALE1(2);
	NEO_text(screen, body, "Hidden folder; enable hidden files.", inset, y, body_w - SCALE1(10), NEO_color(NEO_INK_SOFT), -1);
	y += body_h + SCALE1(4);

	NEO_text(screen, section, "3. FILL IN", pad, y, body_w, NEO_color(NEO_YELLOW), -1);
	y += section_h + SCALE1(2);
	NEO_text(screen, body, "devid=...", inset, y, body_w - SCALE1(10), NEO_color(NEO_INK), -1);
	y += body_h + SCALE1(2);
	NEO_text(screen, body, "devpassword=...", inset, y, body_w - SCALE1(10), NEO_color(NEO_INK), -1);
	y += body_h + SCALE1(2);
	NEO_text(screen, body, "softname=NBUI", inset, y, body_w - SCALE1(10), NEO_color(NEO_INK), -1);
	y += body_h + SCALE1(4);

	NEO_text(screen, body, "Optional: ssid=... / sspassword=... for a higher limit", pad, y, body_w, NEO_color(NEO_INK_SOFT), -1);

	NEO_blitButtonGroup((char*[]){ "B","BACK", "A","RETRY", NULL }, 1, screen, 1);
}
#endif

static void draw_running(void) {
	NEO_fill(screen, (SDL_Rect){0, 0, screen->w, screen->h}, NEO_color(NEO_BG));
	int pad = SCALE1(PADDING);
	int hardware_w = NEO_blitHardwareGroup(screen, 0);
	char title[160];
	snprintf(title, sizeof(title), "%s", selected >= 0 && selected < target_count ? targets[selected].label : "SCRAPER");
	NEO_header(screen, "SCRAPER", title, screen->w - pad - hardware_w - SCALE1(12));

	int y = pad + NEO_HEADER_H + SCALE1(12);
	int elapsed = (int)((SDL_GetTicks() - child_start) / 1000);
	char status[128];
	snprintf(status, sizeof(status), "Working... %ds", elapsed);
	NEO_text(screen, font.neoBold, status, pad, y, screen->w - pad * 2 - SCALE1(40), NEO_color(NEO_INK), -1);
	const char* spin[] = { "|", "/", "-", "\\" };
	NEO_text(screen, font.neoBold, spin[spinner % 4], screen->w - pad - SCALE1(24), y, SCALE1(24), NEO_color(NEO_YELLOW), 1);

	y += SCALE1(30);
	for (int i = 0; i < line_count; i++) {
		char fitted[256];
		fit_text(font.neoSmall, lines[i], fitted, screen->w - pad * 2);
		NEO_text(screen, font.neoSmall, fitted, pad, y, screen->w - pad * 2,
			NEO_color(i == line_count - 1 ? NEO_INK : NEO_INK_SOFT), -1);
		y += TTF_FontHeight(font.neoSmall) + SCALE1(3);
	}
	if (line_count == 0) {
		NEO_text(screen, font.neoSmall, "Starting scraper...", pad, y, screen->w - pad * 2, NEO_color(NEO_INK_SOFT), -1);
	}
	NEO_blitButtonGroup((char*[]){ "B","STOP", NULL }, 1, screen, 1);
}

static void draw_done(void) {
	NEO_fill(screen, (SDL_Rect){0, 0, screen->w, screen->h}, NEO_color(NEO_BG));
	int pad = SCALE1(PADDING);
	int hardware_w = NEO_blitHardwareGroup(screen, 0);
	NEO_header(screen, "SCRAPER", child_canceled ? "STOPPED" : "FINISHED", screen->w - pad - hardware_w - SCALE1(12));

	int y = pad + NEO_HEADER_H + SCALE1(12);
	if (summary[0]) {
		const char* text = summary;
		if (!strncmp(text, "Summary: ", 9)) text += 9;
		char fitted[256];
		fit_text(font.neoSmall, text, fitted, screen->w - pad * 2);
		NEO_text(screen, font.neoSmall, fitted, pad, y, screen->w - pad * 2, NEO_color(NEO_INK), -1);
		y += TTF_FontHeight(font.neoSmall) + SCALE1(8);
	}
	if (notice[0]) {
		NEO_text(screen, font.neo, notice, pad, y, screen->w - pad * 2, NEO_color(NEO_RED), -1);
		y += TTF_FontHeight(font.neo) + SCALE1(8);
	}
	for (int i = 0; i < line_count && i < MAX_LINES - 1; i++) {
		char fitted[256];
		fit_text(font.neoSmall, lines[i], fitted, screen->w - pad * 2);
		NEO_text(screen, font.neoSmall, fitted, pad, y, screen->w - pad * 2, NEO_color(NEO_INK_SOFT), -1);
		y += TTF_FontHeight(font.neoSmall) + SCALE1(3);
	}
	if (!child_reaped && !child_canceled) {
		set_notice("Scraper exited unexpectedly.");
	}
	NEO_blitButtonGroup((char*[]){ "B","BACK", "A","OK", NULL }, 1, screen, 1);
}

int main(int argc, char** argv) {
	(void)argc;
	(void)argv;
	PWR_setCPUSpeed(CPU_SPEED_AUTO);
	InitSettings();
	ensure_credentials_template();
	credentials_status = credentials_state();
	if (credentials_status == CREDENTIALS_INCOMPLETE) set_notice(CREDENTIALS_HELP);
	GFX_UI_NEO = 1;
	screen = GFX_init(MODE_MENU);
	PAD_init();
	PWR_init();

	load_targets();
	selected = 0;
	scroll = 0;
	spinner = 0;

	int quit = 0;
	while (!quit) {
		GFX_startFrame();
		PAD_poll();
		if (state == UI_RUNNING) {
			drain_child_output();
			if (child_pid > 0) {
				int status = 0;
				pid_t result = waitpid(child_pid, &status, WNOHANG);
				if (result == child_pid) {
					child_reaped = 1;
					child_exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
				}
				else if (result < 0) {
					child_reaped = 1;
					child_exit_code = -1;
				}
			}
			if (child_reaped) finish_child();
		}

		if (state == UI_MAIN) {
			if (PAD_justRepeated(BTN_UP)) {
				selected = selected > 0 ? selected - 1 : target_count - 1;
			}
			else if (PAD_justRepeated(BTN_DOWN)) {
				selected = selected + 1 < target_count ? selected + 1 : 0;
			}
			else if (PAD_justPressed(BTN_A)) {
				if (!exists(SCRAPER_PATH)) {
					set_notice("scraper.elf is missing from .system");
				}
				else {
					ensure_credentials_template();
					credentials_status = credentials_state();
					if (credentials_status == CREDENTIALS_MISSING) {
						set_notice("Could not create .userdata/shared/screenscraper.txt");
					}
					else if (credentials_status == CREDENTIALS_INCOMPLETE) {
						set_notice("");
						state = UI_SETUP;
					}
					else {
						start_scrape(&targets[selected]);
					}
				}
			}
			else if (PAD_justPressed(BTN_Y)) {
				ensure_credentials_template();
				credentials_status = credentials_state();
				set_notice("");
				state = UI_SETUP;
			}
			else if (PAD_justPressed(BTN_B)) {
				quit = 1;
			}
			draw_main();
		}
		else if (state == UI_SETUP) {
			if (PAD_justPressed(BTN_A)) {
				ensure_credentials_template();
				credentials_status = credentials_state();
				if (credentials_status == CREDENTIALS_OK || credentials_status == CREDENTIALS_BUILTIN) {
					set_notice("");
					state = UI_MAIN;
				}
				else if (credentials_status == CREDENTIALS_MISSING) {
					set_notice("Could not create .userdata/shared/screenscraper.txt");
				}
				else {
					set_notice(CREDENTIALS_HELP);
				}
			}
			else if (PAD_justPressed(BTN_B)) {
				if (credentials_status == CREDENTIALS_INCOMPLETE) set_notice(CREDENTIALS_HELP);
				else set_notice("");
				state = UI_MAIN;
			}
			draw_setup();
		}
		else if (state == UI_RUNNING) {
			if (PAD_justPressed(BTN_B)) {
				stop_child();
				finish_child();
			}
			spinner = (spinner + 1) % 4;
			draw_running();
		}
		else {
			if (PAD_justPressed(BTN_A)) {
				state = UI_MAIN;
				set_notice("");
			}
			else if (PAD_justPressed(BTN_B)) {
				quit = 1;
			}
			draw_done();
		}

		GFX_flip(screen);
		GFX_delay();
	}

	cleanup_child();
	GFX_quit();
	PAD_quit();
	PWR_quit();
	QuitSettings();
	return 0;
}

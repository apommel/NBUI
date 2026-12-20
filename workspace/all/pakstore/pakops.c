/*
 * Download, extract and remove Paks for the storage-backed Pak Store.
 *
 * Pak archives are fetched with curl and unpacked with libzip. Regular zips
 * land in Tools or Emus under the current platform; `.pakz` archives extract
 * at the SD card root, matching the original Pak Store package layout.
 */

#include "pakops.h"
#include "defines.h"
#include "sdl.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <zip.h>

extern char** environ;

#define PAK_TMP_ZIP "/tmp/pakstore-download.zip"
#define PAK_TMP_HEADERS "/tmp/pakstore-headers.txt"
#define COPY_CHUNK (64 * 1024)

static int mkdirs(const char* path) {
	if (!path || !*path) return 0;
	char temp[1024];
	snprintf(temp, sizeof(temp), "%s", path);
	size_t len = strlen(temp);
	while (len > 1 && temp[len - 1] == '/') temp[--len] = '\0';
	for (char* p = temp + (temp[0] == '/' ? 1 : 0); ; p++) {
		if (*p == '/' || *p == '\0') {
			char saved = *p;
			*p = '\0';
			if (temp[0]) {
				if (mkdir(temp, 0755) != 0 && errno != EEXIST) return 0;
			}
			*p = saved;
			if (!saved) break;
		}
	}
	struct stat st;
	return stat(temp, &st) == 0 && S_ISDIR(st.st_mode);
}

void pakops_pak_folder(const Pak* pak, char* out, size_t out_size) {
	if (!out || out_size == 0) return;
	if (!pak) {
		out[0] = '\0';
		return;
	}
	snprintf(out, out_size, "%s/%s/%s/%s.pak", SDCARD_PATH,
		pak->is_emu ? "Emus" : "Tools", PLATFORM, pak->name);
}

static void join_path(const char* dir, const char* name, char* out, size_t out_size) {
	size_t len = strlen(dir);
	if (len > 0 && dir[len - 1] == '/') snprintf(out, out_size, "%s%s", dir, name);
	else snprintf(out, out_size, "%s/%s", dir, name);
}

int pakops_remove_tree(const char* path) {
	if (!path || !*path || !strcmp(path, "/")) return 0;
	struct stat st;
	if (lstat(path, &st) != 0) return errno == ENOENT;
	if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) {
		return unlink(path) == 0 || errno == ENOENT;
	}
	DIR* dir = opendir(path);
	if (!dir) return 0;
	int ok = 1;
	struct dirent* de;
	while ((de = readdir(dir)) != NULL) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
		char child[1024];
		join_path(path, de->d_name, child, sizeof(child));
		if (!pakops_remove_tree(child)) {
			ok = 0;
			break;
		}
	}
	closedir(dir);
	if (!ok) return 0;
	return rmdir(path) == 0 || errno == ENOENT;
}

static void make_release_url(const Pak* pak, char* out, size_t out_size) {
	char base[512];
	snprintf(base, sizeof(base), "%s", pak->repo_url);
	size_t len = strlen(base);
	while (len > 0 && base[len - 1] == '/') base[--len] = '\0';
	snprintf(out, out_size, "%s/releases/download/%s/%s",
		base, pak->version, pak->release_filename);
}

static void kill_reap(pid_t pid) {
	if (pid <= 1) return;
	kill(pid, SIGTERM);
	for (int i = 0; i < 40; i++) {
		int status = 0;
		pid_t r = waitpid(pid, &status, WNOHANG);
		if (r == pid || r < 0) return;
		usleep(10 * 1000);
	}
	kill(pid, SIGKILL);
	for (int i = 0; i < 40; i++) {
		int status = 0;
		pid_t r = waitpid(pid, &status, WNOHANG);
		if (r == pid || r < 0) return;
		usleep(10 * 1000);
	}
}

static int spawn_curl(const char* url, const char* dest, const char* headers,
		pid_t* out_pid) {
	const char* argv[] = {
		"curl", "-f", "-s", "-k", "-L", "--http1.1",
		"--connect-timeout", "15", "--speed-limit", "1024", "--speed-time", "30",
		"-A", "NBUI", "-D", headers, "-o", dest, url, NULL
	};
	posix_spawn_file_actions_t actions;
	posix_spawnattr_t attr;
	posix_spawn_file_actions_init(&actions);
	posix_spawnattr_init(&attr);
	posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
	posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
	sigset_t all, none;
	sigfillset(&all);
	sigemptyset(&none);
	posix_spawnattr_setsigdefault(&attr, &all);
	posix_spawnattr_setsigmask(&attr, &none);
	posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK);
	pid_t pid = 0;
	int rc = posix_spawnp(&pid, "curl", &actions, &attr,
		(char* const*)argv, environ);
	posix_spawn_file_actions_destroy(&actions);
	posix_spawnattr_destroy(&attr);
	if (rc != 0) return 0;
	*out_pid = pid;
	return 1;
}

static long long header_content_length(const char* path) {
	FILE* file = fopen(path, "rb");
	if (!file) return -1;
	char line[512];
	long long length = -1;
	while (fgets(line, sizeof(line), file)) {
		char* p = line;
		while (*p == ' ' || *p == '\t') p++;
		if (!strncasecmp(p, "Content-Length:", 15)) {
			p += 15;
			while (*p == ' ' || *p == '\t') p++;
			if (isdigit((unsigned char)*p)) {
				long long value = strtoll(p, NULL, 10);
				if (value > 0) length = value;
			}
		}
	}
	fclose(file);
	return length;
}

static long long file_size(const char* path) {
	struct stat st;
	if (stat(path, &st) != 0) return 0;
	return st.st_size > 0 ? (long long)st.st_size : 0;
}

static void describe_curl_exit(int status, char* err, size_t err_size) {
	if (!WIFEXITED(status)) {
		snprintf(err, err_size, "Download interrupted");
		return;
	}
	int code = WEXITSTATUS(status);
	switch (code) {
	case 6:
	case 7:
		snprintf(err, err_size, "Could not reach the server");
		break;
	case 22:
		snprintf(err, err_size, "Download failed (server error)");
		break;
	case 28:
		snprintf(err, err_size, "Download timed out");
		break;
	case 18:
	case 52:
	case 55:
	case 56:
	case 92:
		snprintf(err, err_size, "Connection interrupted while downloading");
		break;
	default:
		snprintf(err, err_size, "Download failed (curl exit %d)", code);
		break;
	}
}

static int download_archive(const Pak* pak, const char* url, const char* dest,
		int overall, PakOpTick tick, void* userdata, char* err, size_t err_size) {
	unlink(dest);
	unlink(PAK_TMP_HEADERS);
	pid_t pid = 0;
	if (!spawn_curl(url, dest, PAK_TMP_HEADERS, &pid)) {
		snprintf(err, err_size, "Could not start curl");
		return 0;
	}
	time_t started = time(NULL);
	long long total = -1;
	PakOpProgress progress;
	memset(&progress, 0, sizeof(progress));
	progress.title = "PAK STORE";
	progress.stage = "DOWNLOADING";
	progress.item = pak->storefront_name[0] ? pak->storefront_name : pak->name;
	progress.overall_percent = overall;
	progress.cancellable = 1;
	int status = 0;
	int exit_ok = 0;
	int cancelled = 0;
	while (1) {
		pid_t r = waitpid(pid, &status, WNOHANG);
		if (r == pid) {
			exit_ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
			break;
		}
		if (r < 0) {
			snprintf(err, err_size, "Download failed");
			break;
		}
		long long header_total = header_content_length(PAK_TMP_HEADERS);
		if (header_total > 0) total = header_total;
		long long done = file_size(dest);
		progress.bytes_done = done;
		progress.bytes_total = total;
		if (total > 0) {
			int percent = (int)(done * 100 / total);
			if (percent < 0) percent = 0;
			if (percent > 100) percent = 100;
			progress.percent = percent;
		}
		else {
			progress.percent = 0;
		}
		if (tick && tick(&progress, userdata)) {
			kill_reap(pid);
			cancelled = 1;
			break;
		}
		if (time(NULL) - started > 600) {
			kill_reap(pid);
			snprintf(err, err_size, "Download timed out");
			break;
		}
		usleep(50 * 1000);
	}
	unlink(PAK_TMP_HEADERS);
	if (cancelled) {
		unlink(dest);
		return -1;
	}
	if (!exit_ok) {
		if (!err[0]) describe_curl_exit(status, err, err_size);
		unlink(dest);
		return 0;
	}
	if (file_size(dest) <= 0) {
		snprintf(err, err_size, "Downloaded file is empty");
		unlink(dest);
		return 0;
	}
	progress.percent = 100;
	progress.bytes_done = file_size(dest);
	progress.bytes_total = progress.bytes_done;
	if (tick) tick(&progress, userdata);
	return 1;
}

static int zip_entry_safe(const char* name) {
	if (!name || !*name) return 0;
	if (name[0] == '/' || name[0] == '\\') return 0;
	const char* p = name;
	while (*p) {
		const char* slash = strchr(p, '/');
		size_t len = slash ? (size_t)(slash - p) : strlen(p);
		if (len == 2 && p[0] == '.' && p[1] == '.') return 0;
		if (slash && slash[1] == '\\') return 0;
		if (!slash) break;
		p = slash + 1;
	}
	return 1;
}

static int pattern_match(const char* pattern, const char* text) {
	return fnmatch(pattern, text, FNM_PATHNAME) == 0;
}

static int should_ignore_entry(const Pak* pak, const char* name) {
	if (!pak || pak->update_ignore_count <= 0) return 0;
	for (int i = 0; i < pak->update_ignore_count; i++) {
		const char* pattern = pak->update_ignore[i];
		if (!*pattern) continue;
		if (pattern_match(pattern, name)) return 1;
		char partial[1024];
		const char* p = name;
		int have = 0;
		while (*p) {
			const char* slash = strchr(p, '/');
			size_t len = slash ? (size_t)(slash - p) : strlen(p);
			if (len >= sizeof(partial)) break;
			if (!have) {
				memcpy(partial, p, len);
				partial[len] = '\0';
			}
			else {
				size_t cur = strlen(partial);
				if (cur + 1 + len >= sizeof(partial)) break;
				partial[cur] = '/';
				memcpy(partial + cur + 1, p, len);
				partial[cur + 1 + len] = '\0';
			}
			have = 1;
			if (pattern_match(pattern, partial)) return 1;
			if (slash) {
				// Stop once a directory component is itself a pak folder.
				size_t plen = strlen(partial);
				if (plen > 4 && !strcasecmp(partial + plen - 4, ".pak")) break;
			}
			if (!slash) break;
			p = slash + 1;
		}
	}
	return 0;
}

typedef struct {
	zip_uint64_t index;
	char name[1024];
	zip_uint64_t size;
	int is_dir;
} ZipEntry;

static void extract_progress(PakOpProgress* progress, const char* item,
		long long done, long long total, int overall, PakOpTick tick, void* userdata) {
	progress->stage = "EXTRACTING";
	progress->item = item;
	progress->bytes_done = done;
	progress->bytes_total = total;
	progress->percent = total > 0 ? (int)(done * 100 / total) : 100;
	if (progress->percent < 0) progress->percent = 0;
	if (progress->percent > 100) progress->percent = 100;
	progress->overall_percent = overall;
	progress->cancellable = 0;
	if (tick) tick(progress, userdata);
}

static int extract_archive(const Pak* pak, const char* zip_path, int is_update,
		int overall, PakOpTick tick, void* userdata, char* err, size_t err_size) {
	int zerr = 0;
	zip_t* za = zip_open(zip_path, ZIP_RDONLY, &zerr);
	if (!za) {
		snprintf(err, err_size, "Could not open package");
		return 0;
	}
	char root[1024];
	if (pak->is_pakz) {
		snprintf(root, sizeof(root), "%s", SDCARD_PATH);
	}
	else {
		pakops_pak_folder(pak, root, sizeof(root));
	}
	if (!mkdirs(root)) {
		zip_close(za);
		snprintf(err, err_size, "Could not create pak folder");
		return 0;
	}

	ZipEntry* entries = NULL;
	int entry_count = 0;
	int entry_cap = 0;
	zip_int64_t count = zip_get_num_entries(za, 0);
	long long total_bytes = 0;
	for (zip_int64_t i = 0; i < count; i++) {
		zip_stat_t st;
		if (zip_stat_index(za, i, 0, &st) != 0 || !(st.valid & ZIP_STAT_NAME) || !st.name)
			continue;
		if (!zip_entry_safe(st.name)) continue;
		if (is_update && should_ignore_entry(pak, st.name)) continue;
		size_t namelen = strlen(st.name);
		if (namelen >= sizeof(entries[0].name)) continue;
		int is_dir = namelen > 0 && (st.name[namelen - 1] == '/' || st.name[namelen - 1] == '\\');
		if (entry_count == entry_cap) {
			int next = entry_cap ? entry_cap * 2 : 64;
			ZipEntry* grown = realloc(entries, sizeof(ZipEntry) * (size_t)next);
			if (!grown) {
				free(entries);
				zip_close(za);
				snprintf(err, err_size, "Out of memory");
				return 0;
			}
			entries = grown;
			entry_cap = next;
		}
		ZipEntry* entry = &entries[entry_count++];
		memset(entry, 0, sizeof(*entry));
		entry->index = (zip_uint64_t)i;
		snprintf(entry->name, sizeof(entry->name), "%s", st.name);
		entry->size = (st.valid & ZIP_STAT_SIZE) ? st.size : 0;
		entry->is_dir = is_dir;
		if (!is_dir) total_bytes += (long long)entry->size;
	}
	if (entry_count == 0) {
		free(entries);
		zip_close(za);
		snprintf(err, err_size, "Package has no usable files");
		return 0;
	}

	struct statvfs vfs;
	if (statvfs(root, &vfs) == 0) {
		unsigned long long avail = (unsigned long long)vfs.f_bavail * (unsigned long long)vfs.f_frsize;
		if (avail > 0 && total_bytes > 0 &&
				avail < (unsigned long long)total_bytes + 8ULL * 1024 * 1024) {
			free(entries);
			zip_close(za);
			snprintf(err, err_size, "Not enough free space (need %lld MB)",
				(total_bytes + 1024 * 1024 - 1) / (1024 * 1024));
			return 0;
		}
	}

	char* buffer = malloc(COPY_CHUNK);
	if (!buffer) {
		free(entries);
		zip_close(za);
		snprintf(err, err_size, "Out of memory");
		return 0;
	}
	PakOpProgress progress;
	memset(&progress, 0, sizeof(progress));
	progress.title = "PAK STORE";
	long long done = 0;
	uint32_t last_draw = 0;
	int ok = 1;
	for (int i = 0; i < entry_count && ok; i++) {
		ZipEntry* entry = &entries[i];
		char dest[2048];
		if (strlen(root) + 1 + strlen(entry->name) >= sizeof(dest)) {
			snprintf(err, err_size, "Package path is too long");
			ok = 0;
			break;
		}
		snprintf(dest, sizeof(dest), "%s/%s", root, entry->name);
		if (entry->is_dir) {
			if (!mkdirs(dest)) {
				snprintf(err, err_size, "Could not create %s", entry->name);
				ok = 0;
			}
			continue;
		}
		char* slash = strrchr(dest, '/');
		if (slash) {
			*slash = '\0';
			if (!mkdirs(dest)) {
				snprintf(err, err_size, "Could not create folder for %s", entry->name);
				ok = 0;
				break;
			}
			*slash = '/';
		}
		zip_file_t* zf = zip_fopen_index(za, entry->index, 0);
		if (!zf) {
			snprintf(err, err_size, "Could not read %s", entry->name);
			ok = 0;
			break;
		}
		char temp[2048];
		snprintf(temp, sizeof(temp), "%s.tmp", dest);
		int fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC, 0755);
		if (fd < 0) {
			zip_fclose(zf);
			snprintf(err, err_size, "Could not write %s", entry->name);
			ok = 0;
			break;
		}
		zip_int64_t n;
		while ((n = zip_fread(zf, buffer, COPY_CHUNK)) > 0) {
			ssize_t written = 0;
			while (written < n) {
				ssize_t w = write(fd, buffer + written, (size_t)(n - written));
				if (w < 0) {
					if (errno == EINTR) continue;
					ok = 0;
					break;
				}
				written += w;
			}
			if (!ok) break;
			done += n;
			uint32_t now = SDL_GetTicks();
			if (now - last_draw >= 60) {
				last_draw = now;
				extract_progress(&progress, entry->name, done, total_bytes,
					overall, tick, userdata);
			}
		}
		if (ok && n < 0) ok = 0;
		if (ok) fchmod(fd, 0755);
		zip_fclose(zf);
		if (close(fd) != 0) ok = 0;
		if (!ok) {
			unlink(temp);
			snprintf(err, err_size, "Could not extract %s (disk full?)", entry->name);
			break;
		}
		if (rename(temp, dest) != 0) {
			unlink(temp);
			snprintf(err, err_size, "Could not save %s (disk full?)", entry->name);
			ok = 0;
			break;
		}
	}
	extract_progress(&progress, "Finishing", done, total_bytes, overall, tick, userdata);
	free(buffer);
	free(entries);
	zip_close(za);
	return ok;
}

int pakops_install(const Pak* pak, int is_update, int overall_percent,
		PakOpTick tick, void* userdata, char* err, size_t err_size) {
	if (err && err_size) err[0] = '\0';
	if (!pak) {
		if (err) snprintf(err, err_size, "Missing pak");
		return 0;
	}
	char url[1024];
	make_release_url(pak, url, sizeof(url));
	PakOpProgress start;
	memset(&start, 0, sizeof(start));
	start.title = "PAK STORE";
	start.stage = "DOWNLOADING";
	start.item = pak->storefront_name[0] ? pak->storefront_name : pak->name;
	start.overall_percent = overall_percent;
	start.cancellable = 1;
	if (tick) tick(&start, userdata);
	int result = download_archive(pak, url, PAK_TMP_ZIP, overall_percent,
		tick, userdata, err, err_size);
	if (result <= 0) {
		unlink(PAK_TMP_ZIP);
		return result;
	}
	result = extract_archive(pak, PAK_TMP_ZIP, is_update, overall_percent,
		tick, userdata, err, err_size);
	unlink(PAK_TMP_ZIP);
	return result;
}

int pakops_uninstall(const Pak* pak, PakOpTick tick, void* userdata,
		char* err, size_t err_size) {
	if (err && err_size) err[0] = '\0';
	if (!pak) {
		if (err) snprintf(err, err_size, "Missing pak");
		return 0;
	}
	PakOpProgress progress;
	memset(&progress, 0, sizeof(progress));
	progress.title = "PAK STORE";
	progress.stage = "REMOVING";
	progress.item = pak->storefront_name[0] ? pak->storefront_name : pak->name;
	progress.percent = 0;
	progress.cancellable = 0;
	if (tick) tick(&progress, userdata);
	char folder[1024];
	pakops_pak_folder(pak, folder, sizeof(folder));
	if (!pakops_remove_tree(folder)) {
		if (err) snprintf(err, err_size, "Could not remove pak files");
		return 0;
	}
	progress.percent = 100;
	if (tick) tick(&progress, userdata);
	return 1;
}

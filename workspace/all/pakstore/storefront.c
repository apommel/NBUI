#include "storefront.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "http.h"
#include "defines.h"

#define JSMN_HEADER
#include "jsmn.h"

#define STOREFRONT_URL "https://raw.githubusercontent.com/LoveRetro/nextui-pak-store/refs/heads/gh-pages/storefront.json"
#define STOREFRONT_CACHE_PATH USERDATA_PATH "/nextui-pak-store/storefront-cache.json"

static char* read_file(const char* path, size_t* out_size) {
	FILE* file = fopen(path, "rb");
	if (!file) return NULL;
	if (fseek(file, 0, SEEK_END) != 0) {
		fclose(file);
		return NULL;
	}
	long length = ftell(file);
	if (length < 0) {
		fclose(file);
		return NULL;
	}
	rewind(file);
	char* data = malloc((size_t)length + 1);
	if (!data) {
		fclose(file);
		return NULL;
	}
	size_t got = fread(data, 1, (size_t)length, file);
	fclose(file);
	data[got] = '\0';
	if (out_size) *out_size = got;
	return data;
}

static void write_file(const char* path, const char* data, size_t size) {
	if (!path || !data || size == 0) return;
	FILE* file = fopen(path, "wb");
	if (!file) return;
	fwrite(data, 1, size, file);
	fclose(file);
}

static int try_cache(char** out_data, size_t* out_size) {
	char* data = read_file(STOREFRONT_CACHE_PATH, out_size);
	if (!data || !*data) {
		free(data);
		return 0;
	}
	if (out_data) *out_data = data;
	else free(data);
	return 1;
}

int storefront_fetch_data(char** out_data, size_t* out_size,
		char* err, size_t err_size) {
	if (out_data) *out_data = NULL;
	if (out_size) *out_size = 0;
	if (err && err_size) err[0] = '\0';
	const char* override = getenv("STOREFRONT_OVERRIDE");
	const char* source = (override && *override) ? override : STOREFRONT_URL;

	if (!strncasecmp(source, "http://", 7) || !strncasecmp(source, "https://", 8)) {
		HTTP_Response* response = HTTP_get(source);
		if (!response) {
			if (try_cache(out_data, out_size)) return 1;
			if (err) snprintf(err, err_size, "Could not reach the storefront.");
			return 0;
		}
		if (response->http_status != 200 || !response->data) {
			int status = response->http_status;
			HTTP_freeResponse(response);
			if (try_cache(out_data, out_size)) return 1;
			if (err) {
				if (status > 0) snprintf(err, err_size, "Storefront request failed (HTTP %d).", status);
				else snprintf(err, err_size, "Could not reach the storefront.");
			}
			return 0;
		}
		char* copy = malloc(response->size + 1);
		if (!copy) {
			HTTP_freeResponse(response);
			if (try_cache(out_data, out_size)) return 1;
			if (err) snprintf(err, err_size, "Out of memory");
			return 0;
		}
		memcpy(copy, response->data, response->size);
		copy[response->size] = '\0';
		write_file(STOREFRONT_CACHE_PATH, copy, response->size);
		if (out_data) *out_data = copy;
		else free(copy);
		if (out_size) *out_size = response->size;
		HTTP_freeResponse(response);
		return 1;
	}

	const char* path = source;
	if (!strncasecmp(path, "file://", 7)) path += 7;
	size_t size = 0;
	char* data = read_file(path, &size);
	if (!data) {
		if (err) snprintf(err, err_size, "Could not read storefront file");
		return 0;
	}
	if (out_data) *out_data = data;
	else free(data);
	if (out_size) *out_size = size;
	return 1;
}

///////////////////////////////////////
// JSON helpers

static int hex4(const char* p) {
	int value = 0;
	for (int i = 0; i < 4; i++) {
		char c = p[i];
		value <<= 4;
		if (c >= '0' && c <= '9') value |= c - '0';
		else if (c >= 'a' && c <= 'f') value |= c - 'a' + 10;
		else if (c >= 'A' && c <= 'F') value |= c - 'A' + 10;
		else return -1;
	}
	return value;
}

static int utf8_write(char* dst, size_t size, size_t* used, unsigned cp) {
	int count = 1;
	if (cp < 0x80) count = 1;
	else if (cp < 0x800) count = 2;
	else if (cp < 0x10000) count = 3;
	else if (cp <= 0x10FFFF) count = 4;
	else { cp = 0xFFFD; count = 3; }
	if (*used + (size_t)count >= size) return -1;
	char* out = dst + *used;
	if (count == 1) out[0] = (char)cp;
	else if (count == 2) {
		out[0] = (char)(0xC0 | (cp >> 6));
		out[1] = (char)(0x80 | (cp & 0x3F));
	}
	else if (count == 3) {
		out[0] = (char)(0xE0 | (cp >> 12));
		out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
		out[2] = (char)(0x80 | (cp & 0x3F));
	}
	else {
		out[0] = (char)(0xF0 | (cp >> 18));
		out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
		out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
		out[3] = (char)(0x80 | (cp & 0x3F));
	}
	*used += (size_t)count;
	return 0;
}

static void token_decode(const char* json, const jsmntok_t* token,
		char* dst, size_t dst_size) {
	if (!dst || dst_size == 0) return;
	dst[0] = '\0';
	if (!json || !token || token->type != JSMN_STRING) return;
	size_t used = 0;
	const char* p = json + token->start;
	const char* end = json + token->end;
	while (p < end) {
		unsigned char c = (unsigned char)*p++;
		if (c != '\\') {
			if (used + 1 < dst_size) dst[used++] = (char)c;
			continue;
		}
		if (p >= end) break;
		char esc = *p++;
		int out_ch = esc;
		switch (esc) {
		case '"': out_ch = '"'; break;
		case '\\': out_ch = '\\'; break;
		case '/': out_ch = '/'; break;
		case 'b': out_ch = '\b'; break;
		case 'f': out_ch = '\f'; break;
		case 'n': out_ch = '\n'; break;
		case 'r': out_ch = '\r'; break;
		case 't': out_ch = '\t'; break;
		case 'u': {
			if (end - p < 4) {
				p = end;
				break;
			}
			int code = hex4(p);
			p += 4;
			if (code < 0) break;
			unsigned cp = (unsigned)code;
			if (code >= 0xD800 && code <= 0xDBFF && end - p >= 6 &&
					p[0] == '\\' && p[1] == 'u') {
				int low = hex4(p + 2);
				if (low >= 0xDC00 && low <= 0xDFFF) {
					cp = 0x10000u + (((unsigned)code - 0xD800u) << 10) +
						((unsigned)low - 0xDC00u);
					p += 6;
				}
			}
			if (utf8_write(dst, dst_size, &used, cp) != 0) p = end;
			continue;
		}
		default: out_ch = (unsigned char)esc; break;
		}
		if (used + 1 < dst_size) dst[used++] = (char)out_ch;
	}
	dst[used] = '\0';
}

static char* token_decode_dup(const char* json, const jsmntok_t* token) {
	if (!token || token->type != JSMN_STRING) return NULL;
	size_t max = (size_t)(token->end - token->start) + 1;
	char* out = malloc(max);
	if (!out) return NULL;
	token_decode(json, token, out, max);
	return out;
}

static int token_eq(const char* json, const jsmntok_t* token, const char* text) {
	if (!json || !token || token->type != JSMN_STRING || !text) return 0;
	size_t len = (size_t)(token->end - token->start);
	return strlen(text) == len && strncmp(json + token->start, text, len) == 0;
}

static int json_skip(const jsmntok_t* tokens, int count, int index) {
	if (!tokens || index < 0 || index >= count) return count;
	int end = index + 1;
	if (tokens[index].type == JSMN_OBJECT) {
		for (int i = 0; i < tokens[index].size; i++) {
			end = json_skip(tokens, count, end);
			end = json_skip(tokens, count, end);
		}
	}
	else if (tokens[index].type == JSMN_ARRAY) {
		for (int i = 0; i < tokens[index].size; i++)
			end = json_skip(tokens, count, end);
	}
	return end;
}

static int obj_get(const char* json, const jsmntok_t* tokens, int count,
		int object, const char* key) {
	if (!tokens || object < 0 || object >= count ||
			tokens[object].type != JSMN_OBJECT) return -1;
	int index = object + 1;
	for (int i = 0; i < tokens[object].size; i++) {
		int key_index = index;
		int value_index = json_skip(tokens, count, key_index);
		if (value_index >= count) break;
		if (token_eq(json, &tokens[key_index], key)) return value_index;
		index = json_skip(tokens, count, value_index);
	}
	return -1;
}

static int obj_get_text(const char* json, const jsmntok_t* tokens, int count,
		int object, const char* key, char* dst, size_t dst_size) {
	int value = obj_get(json, tokens, count, object, key);
	if (value < 0 || tokens[value].type != JSMN_STRING) return -1;
	token_decode(json, &tokens[value], dst, dst_size);
	return 0;
}

static char* obj_get_dup_text(const char* json, const jsmntok_t* tokens,
		int count, int object, const char* key) {
	int value = obj_get(json, tokens, count, object, key);
	if (value < 0 || tokens[value].type != JSMN_STRING) return NULL;
	return token_decode_dup(json, &tokens[value]);
}

static int obj_get_bool(const char* json, const jsmntok_t* tokens, int count,
		int object, const char* key) {
	int value = obj_get(json, tokens, count, object, key);
	if (value < 0 || tokens[value].type != JSMN_PRIMITIVE) return 0;
	int len = tokens[value].end - tokens[value].start;
	return len == 4 && !strncmp(json + tokens[value].start, "true", 4);
}

static void parse_string_array(const char* json, const jsmntok_t* tokens,
		int count, int array, void* out, size_t stride, size_t item_size,
		int max, int* out_count) {
	if (out_count) *out_count = 0;
	if (array < 0 || array >= count || tokens[array].type != JSMN_ARRAY || !out) return;
	int current = array + 1;
	int used = 0;
	for (int i = 0; i < tokens[array].size && current < count; i++) {
		if (tokens[current].type == JSMN_STRING && used < max) {
			char* dst = (char*)out + (size_t)used * stride;
			token_decode(json, &tokens[current], dst, item_size);
			if (dst[0]) used++;
		}
		current = json_skip(tokens, count, current);
	}
	if (out_count) *out_count = used;
}

static void parse_script(const char* json, const jsmntok_t* tokens, int count,
		int object, const char* key, PakScript* out) {
	int scripts = obj_get(json, tokens, count, object, "scripts");
	if (scripts < 0 || tokens[scripts].type != JSMN_OBJECT) return;
	int script = obj_get(json, tokens, count, scripts, key);
	if (script < 0 || tokens[script].type != JSMN_OBJECT) return;
	obj_get_text(json, tokens, count, script, "path", out->path, sizeof(out->path));
	int args = obj_get(json, tokens, count, script, "args");
	if (args >= 0 && tokens[args].type == JSMN_ARRAY) {
		parse_string_array(json, tokens, count, args, out->args,
			sizeof(out->args[0]), sizeof(out->args[0]),
			PAKSTORE_MAX_SCRIPT_ARGS, &out->arg_count);
	}
}

static int ends_with_nocase(const char* text, const char* suffix) {
	if (!text || !suffix) return 0;
	size_t len = strlen(text);
	size_t slen = strlen(suffix);
	return len >= slen && !strcasecmp(text + len - slen, suffix);
}

static int parse_pak(const char* json, const jsmntok_t* tokens, int count,
		int object, int force_experimental, Pak* pak) {
	if (object < 0 || object >= count || tokens[object].type != JSMN_OBJECT) return 0;
	memset(pak, 0, sizeof(*pak));
	obj_get_text(json, tokens, count, object, "id", pak->id, sizeof(pak->id));
	obj_get_text(json, tokens, count, object, "storefront_name",
		pak->storefront_name, sizeof(pak->storefront_name));
	obj_get_text(json, tokens, count, object, "name", pak->name, sizeof(pak->name));
	obj_get_text(json, tokens, count, object, "version",
		pak->version, sizeof(pak->version));
	obj_get_text(json, tokens, count, object, "type", pak->type, sizeof(pak->type));
	obj_get_text(json, tokens, count, object, "author",
		pak->author, sizeof(pak->author));
	obj_get_text(json, tokens, count, object, "repo_url",
		pak->repo_url, sizeof(pak->repo_url));
	obj_get_text(json, tokens, count, object, "release_filename",
		pak->release_filename, sizeof(pak->release_filename));
	pak->description = obj_get_dup_text(json, tokens, count, object, "description");
	if (!pak->description) pak->description = strdup("");
	pak->is_emu = !strcasecmp(pak->type, "EMU");
	pak->is_pakz = ends_with_nocase(pak->release_filename, ".pakz");
	pak->disabled = obj_get_bool(json, tokens, count, object, "disabled");
	pak->experimental = force_experimental ||
		obj_get_bool(json, tokens, count, object, "experimental");
	pak->large_pak = obj_get_bool(json, tokens, count, object, "large_pak");

	parse_string_array(json, tokens, count,
		obj_get(json, tokens, count, object, "categories"),
		pak->categories, sizeof(pak->categories[0]), sizeof(pak->categories[0]),
		PAKSTORE_MAX_CATEGORIES, &pak->category_count);
	parse_string_array(json, tokens, count,
		obj_get(json, tokens, count, object, "platforms"),
		pak->platforms, sizeof(pak->platforms[0]), sizeof(pak->platforms[0]),
		PAKSTORE_MAX_PLATFORMS, &pak->platform_count);
	parse_string_array(json, tokens, count,
		obj_get(json, tokens, count, object, "update_ignore"),
		pak->update_ignore, sizeof(pak->update_ignore[0]), sizeof(pak->update_ignore[0]),
		PAKSTORE_MAX_UPDATE_IGNORE, &pak->update_ignore_count);
	parse_string_array(json, tokens, count,
		obj_get(json, tokens, count, object, "screenshots"),
		pak->screenshots, sizeof(pak->screenshots[0]), sizeof(pak->screenshots[0]),
		PAKSTORE_MAX_SCREENSHOTS, &pak->screenshot_count);
	parse_string_array(json, tokens, count,
		obj_get(json, tokens, count, object, "previous_names"),
		pak->previous_names, sizeof(pak->previous_names[0]), sizeof(pak->previous_names[0]),
		PAKSTORE_MAX_PREVIOUS, &pak->previous_name_count);
	parse_string_array(json, tokens, count,
		obj_get(json, tokens, count, object, "previous_repo_urls"),
		pak->previous_repo_urls, sizeof(pak->previous_repo_urls[0]),
		sizeof(pak->previous_repo_urls[0]), PAKSTORE_MAX_PREVIOUS,
		&pak->previous_repo_url_count);
	parse_script(json, tokens, count, object, "post_install", &pak->post_install);
	parse_script(json, tokens, count, object, "post_update", &pak->post_update);
	parse_script(json, tokens, count, object, "post_uninstall", &pak->post_uninstall);
	int changelog = obj_get(json, tokens, count, object, "changelog");
	if (changelog >= 0 && tokens[changelog].type == JSMN_OBJECT) {
		int current = changelog + 1;
		int entries = tokens[changelog].size;
		if (entries > 0) {
			pak->changelog = calloc((size_t)entries, sizeof(PakChangelogEntry));
		}
		for (int i = 0; i < entries && current < count; i++) {
			int key_index = current;
			int value_index = json_skip(tokens, count, key_index);
			if (value_index >= count) break;
			if (pak->changelog && tokens[key_index].type == JSMN_STRING &&
					tokens[value_index].type == JSMN_STRING) {
				PakChangelogEntry* entry = &pak->changelog[pak->changelog_count];
				token_decode(json, &tokens[key_index], entry->version,
					sizeof(entry->version));
				entry->text = token_decode_dup(json, &tokens[value_index]);
				if (entry->text) pak->changelog_count++;
			}
			current = json_skip(tokens, count, value_index);
		}
	}
	return 1;
}

static void parse_pak_array(const char* json, const jsmntok_t* tokens, int count,
		int array, int force_experimental, Storefront* sf) {
	if (array < 0 || array >= count || tokens[array].type != JSMN_ARRAY) return;
	int current = array + 1;
	for (int i = 0; i < tokens[array].size && current < count; i++) {
		int next = json_skip(tokens, count, current);
		if (tokens[current].type == JSMN_OBJECT) {
			Pak parsed;
			if (parse_pak(json, tokens, count, current, force_experimental, &parsed)) {
				if (sf->count == sf->capacity) {
					int capacity = sf->capacity ? sf->capacity * 2 : 64;
					Pak* grown = realloc(sf->paks, sizeof(Pak) * (size_t)capacity);
					if (!grown) {
						free(parsed.description);
						for (int c = 0; c < parsed.changelog_count; c++)
							free(parsed.changelog[c].text);
						free(parsed.changelog);
						return;
					}
					sf->paks = grown;
					sf->capacity = capacity;
				}
				sf->paks[sf->count++] = parsed;
			}
		}
		current = next;
	}
}

int storefront_parse(const char* json, size_t size, Storefront* out) {
	if (!json || !out) return 0;
	memset(out, 0, sizeof(*out));
	jsmn_parser parser;
	jsmn_init(&parser);
	int token_count = jsmn_parse(&parser, json, size, NULL, 0);
	if (token_count <= 0) return 0;
	jsmntok_t* tokens = calloc((size_t)token_count, sizeof(jsmntok_t));
	if (!tokens) return 0;
	jsmn_init(&parser);
	int parsed = jsmn_parse(&parser, json, size, tokens, (unsigned int)token_count);
	if (parsed <= 0 || tokens[0].type != JSMN_OBJECT) {
		free(tokens);
		return 0;
	}
	obj_get_text(json, tokens, parsed, 0, "name", out->name, sizeof(out->name));
	obj_get_text(json, tokens, parsed, 0, "url", out->url, sizeof(out->url));
	parse_pak_array(json, tokens, parsed,
		obj_get(json, tokens, parsed, 0, "paks"), 0, out);
	parse_pak_array(json, tokens, parsed,
		obj_get(json, tokens, parsed, 0, "experimental_paks"), 1, out);
	free(tokens);
	return out->count > 0;
}

void storefront_free(Storefront* sf) {
	if (!sf) return;
	for (int i = 0; i < sf->count; i++) {
		Pak* pak = &sf->paks[i];
		free(pak->description);
		for (int c = 0; c < pak->changelog_count; c++)
			free(pak->changelog[c].text);
		free(pak->changelog);
	}
	free(sf->paks);
	memset(sf, 0, sizeof(*sf));
}

///////////////////////////////////////
// Versions

typedef struct {
	char core[8][32];
	int core_count;
	char pre[8][64];
	int pre_count;
} ParsedVersion;

static void parse_version(const char* version, ParsedVersion* out) {
	memset(out, 0, sizeof(*out));
	if (!version) return;
	char buffer[256];
	snprintf(buffer, sizeof(buffer), "%s", version);
	char* start = buffer;
	while (*start && isspace((unsigned char)*start)) start++;
	char* end = start + strlen(start);
	while (end > start && isspace((unsigned char)end[-1])) end--;
	*end = '\0';
	if (*start == 'v' || *start == 'V') start++;
	char* plus = strchr(start, '+');
	if (plus) *plus = '\0';
	char* dash = strchr(start, '-');
	char* core = start;
	char* pre = NULL;
	if (dash) {
		*dash = '\0';
		pre = dash + 1;
	}
	char* save = NULL;
	for (char* part = strtok_r(core, ".", &save);
			part && out->core_count < 8;
			part = strtok_r(NULL, ".", &save)) {
		int len = 0;
		while (part[len] && isdigit((unsigned char)part[len]) && len < 31) len++;
		memcpy(out->core[out->core_count], part, (size_t)len);
		out->core[out->core_count][len] = '\0';
		out->core_count++;
	}
	if (pre && *pre) {
		save = NULL;
		for (char* part = strtok_r(pre, ".", &save);
				part && out->pre_count < 8;
				part = strtok_r(NULL, ".", &save)) {
			snprintf(out->pre[out->pre_count], sizeof(out->pre[0]), "%s", part);
			out->pre_count++;
		}
	}
}

static int is_numeric_identifier(const char* s) {
	if (!s || !*s) return 0;
	for (const char* p = s; *p; p++) {
		if (!isdigit((unsigned char)*p)) return 0;
	}
	return 1;
}

static int compare_numeric(const char* a, const char* b) {
	while (*a == '0') a++;
	while (*b == '0') b++;
	size_t la = strlen(a), lb = strlen(b);
	if (la != lb) return la < lb ? -1 : 1;
	return strcmp(a, b);
}

static int compare_prerelease(const char* a, const char* b) {
	int na = is_numeric_identifier(a);
	int nb = is_numeric_identifier(b);
	if (na && nb) return compare_numeric(a, b);
	if (na) return -1;
	if (nb) return 1;
	return strcmp(a, b);
}

int compare_versions(const char* a, const char* b) {
	ParsedVersion pa, pb;
	parse_version(a, &pa);
	parse_version(b, &pb);
	int count = pa.core_count > pb.core_count ? pa.core_count : pb.core_count;
	for (int i = 0; i < count; i++) {
		const char* va = i < pa.core_count ? pa.core[i] : "";
		const char* vb = i < pb.core_count ? pb.core[i] : "";
		int result = compare_numeric(va, vb);
		if (result != 0) return result < 0 ? -1 : 1;
	}
	if (pa.pre_count == 0 && pb.pre_count == 0) return 0;
	if (pa.pre_count == 0) return 1;
	if (pb.pre_count == 0) return -1;
	int pre_count = pa.pre_count < pb.pre_count ? pa.pre_count : pb.pre_count;
	for (int i = 0; i < pre_count; i++) {
		int result = compare_prerelease(pa.pre[i], pb.pre[i]);
		if (result != 0) return result < 0 ? -1 : 1;
	}
	if (pa.pre_count == pb.pre_count) return 0;
	return pa.pre_count < pb.pre_count ? -1 : 1;
}

int pak_has_update(const char* installed_version, const char* latest_version) {
	return compare_versions(installed_version, latest_version) < 0;
}

int pak_supports_platform(const Pak* pak, const char* platform) {
	if (!pak || !platform) return 0;
	if (pak->platform_count == 0) return 1;
	for (int i = 0; i < pak->platform_count; i++) {
		if (!strcasecmp(pak->platforms[i], platform)) return 1;
	}
	return 0;
}

int pak_screenshot_url(const Pak* pak, int index, char* out, size_t out_size) {
	if (!pak || !out || out_size == 0) return 0;
	out[0] = '\0';
	if (index < 0 || index >= pak->screenshot_count) return 0;
	char base[512];
	snprintf(base, sizeof(base), "%s", pak->repo_url);
	size_t len = strlen(base);
	while (len > 0 && base[len - 1] == '/') base[--len] = '\0';
	const char* path = pak->screenshots[index];
	while (*path == '/') path++;
	if (!strncmp(base, "https://github.com/", 19)) {
		char converted[768];
		snprintf(converted, sizeof(converted), "https://raw.githubusercontent.com/%s/refs/heads/main/%s",
			base + 19, path);
		snprintf(out, out_size, "%s", converted);
	}
	else {
		snprintf(out, out_size, "%s/refs/heads/main/%s", base, path);
	}
	return out[0] != '\0';
}

int storefront_read_version_file(const char* path, char* out, size_t out_size) {
	if (!out || out_size == 0) return 0;
	out[0] = '\0';
	size_t size = 0;
	char* data = read_file(path, &size);
	if (!data) return 0;
	jsmn_parser parser;
	jsmn_init(&parser);
	int token_count = jsmn_parse(&parser, data, size, NULL, 0);
	if (token_count <= 0) {
		free(data);
		return 0;
	}
	jsmntok_t* tokens = calloc((size_t)token_count, sizeof(jsmntok_t));
	if (!tokens) {
		free(data);
		return 0;
	}
	jsmn_init(&parser);
	int parsed = jsmn_parse(&parser, data, size, tokens, (unsigned int)token_count);
	int ok = 0;
	if (parsed > 0 && tokens[0].type == JSMN_OBJECT) {
		if (obj_get_text(data, tokens, parsed, 0, "version", out, out_size) == 0 && out[0])
			ok = 1;
	}
	free(tokens);
	free(data);
	return ok;
}

const char* pak_changelog_for(const Pak* pak, const char* version) {
	if (!pak || !version) return NULL;
	for (int i = 0; i < pak->changelog_count; i++) {
		if (!strcmp(pak->changelog[i].version, version))
			return pak->changelog[i].text;
	}
	return NULL;
}

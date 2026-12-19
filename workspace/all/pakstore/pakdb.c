/*
 * SQLite storage and JSON config for Pak Store.
 *
 * The installed_paks table and config.json match the original app so existing
 * cards keep their installed metadata and settings.
 */

#include "pakdb.h"
#include "defines.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <sqlite3.h>

#include "jsmn.h"

#define PAKDB_DIR USERDATA_PATH "/nextui-pak-store"
#define PAKDB_PATH PAKDB_DIR "/pak-store.db"
#define PAKDB_CONFIG PAKDB_DIR "/config.json"

static sqlite3* db = NULL;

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

static void copy_col(char* dst, size_t dst_size, sqlite3_stmt* stmt, int col) {
	if (!dst || dst_size == 0) return;
	const unsigned char* text = sqlite3_column_text(stmt, col);
	if (!text) {
		dst[0] = '\0';
		return;
	}
	snprintf(dst, dst_size, "%s", (const char*)text);
}

static int table_has_column(const char* table, const char* column) {
	if (!db) return 0;
	char sql[128];
	snprintf(sql, sizeof(sql), "PRAGMA table_info(%s)", table);
	sqlite3_stmt* stmt = NULL;
	if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return 0;
	int found = 0;
	while (sqlite3_step(stmt) == SQLITE_ROW) {
		const unsigned char* name = sqlite3_column_text(stmt, 1);
		if (name && !strcmp((const char*)name, column)) {
			found = 1;
			break;
		}
	}
	sqlite3_finalize(stmt);
	return found;
}

static int exec_sql(const char* sql) {
	return db && sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK;
}

static int register_self(void) {
	const char* schema =
		"CREATE TABLE IF NOT EXISTS installed_paks ("
		"name text not null,"
		"display_name text not null,"
		"pak_id text,"
		"repo_url text,"
		"type text not null,"
		"version text not null,"
		"can_uninstall int not null,"
		"unique(name));";
	if (!exec_sql(schema)) return 0;
	if (!table_has_column("installed_paks", "repo_url"))
		exec_sql("ALTER TABLE installed_paks ADD COLUMN repo_url TEXT;");
	if (!table_has_column("installed_paks", "pak_id"))
		exec_sql("ALTER TABLE installed_paks ADD COLUMN pak_id TEXT;");

	sqlite3_stmt* stmt = NULL;
	const char* update =
		"UPDATE installed_paks SET display_name='Pak Store', name='Pak Store',"
		"version=?, repo_url=?, pak_id=?"
		" WHERE (pak_id=? OR (name='Pak Store' AND (pak_id IS NULL OR pak_id='')));";
	if (sqlite3_prepare_v2(db, update, -1, &stmt, NULL) == SQLITE_OK) {
		sqlite3_bind_text(stmt, 1, PAKSTORE_SELF_VERSION, -1, SQLITE_STATIC);
		sqlite3_bind_text(stmt, 2, PAKSTORE_SELF_REPO, -1, SQLITE_STATIC);
		sqlite3_bind_text(stmt, 3, PAKSTORE_SELF_ID, -1, SQLITE_STATIC);
		sqlite3_bind_text(stmt, 4, PAKSTORE_SELF_ID, -1, SQLITE_STATIC);
		sqlite3_step(stmt);
		sqlite3_finalize(stmt);
	}
	if (sqlite3_changes(db) == 0) {
		const char* insert =
			"INSERT OR IGNORE INTO installed_paks"
			" (display_name, name, pak_id, repo_url, type, version, can_uninstall)"
			" VALUES ('Pak Store', 'Pak Store', ?, ?, 'TOOL', ?, 0);";
		if (sqlite3_prepare_v2(db, insert, -1, &stmt, NULL) == SQLITE_OK) {
			sqlite3_bind_text(stmt, 1, PAKSTORE_SELF_ID, -1, SQLITE_STATIC);
			sqlite3_bind_text(stmt, 2, PAKSTORE_SELF_REPO, -1, SQLITE_STATIC);
			sqlite3_bind_text(stmt, 3, PAKSTORE_SELF_VERSION, -1, SQLITE_STATIC);
			sqlite3_step(stmt);
			sqlite3_finalize(stmt);
		}
	}
	return 1;
}

int pakdb_init(void) {
	if (db) return 1;
	if (!mkdirs(PAKDB_DIR)) return 0;
	if (sqlite3_open(PAKDB_PATH, &db) != SQLITE_OK) {
		if (db) sqlite3_close(db);
		db = NULL;
		return 0;
	}
	if (!register_self()) {
		sqlite3_close(db);
		db = NULL;
		return 0;
	}
	return 1;
}

void pakdb_close(void) {
	if (db) {
		sqlite3_close(db);
		db = NULL;
	}
}

///////////////////////////////////////
// Config

static char* read_text_file(const char* path, size_t* out_size) {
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
	data[got] = '\0';
	fclose(file);
	if (out_size) *out_size = got;
	return data;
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

static int json_token_eq(const char* json, const jsmntok_t* token, const char* text) {
	if (!token || token->type != JSMN_STRING) return 0;
	size_t len = (size_t)(token->end - token->start);
	return strlen(text) == len && !strncmp(json + token->start, text, len);
}

static int json_obj_get(const char* json, const jsmntok_t* tokens, int count,
		int object, const char* key) {
	if (object < 0 || object >= count || tokens[object].type != JSMN_OBJECT) return -1;
	int index = object + 1;
	for (int i = 0; i < tokens[object].size; i++) {
		int key_index = index;
		int value_index = json_skip(tokens, count, key_index);
		if (value_index >= count) break;
		if (json_token_eq(json, &tokens[key_index], key)) return value_index;
		index = json_skip(tokens, count, value_index);
	}
	return -1;
}

static void json_token_text(const char* json, const jsmntok_t* token,
		char* out, size_t out_size) {
	if (!out || out_size == 0) return;
	out[0] = '\0';
	if (!token || token->type != JSMN_STRING) return;
	size_t len = (size_t)(token->end - token->start);
	if (len >= out_size) len = out_size - 1;
	memcpy(out, json + token->start, len);
	out[len] = '\0';
}

int pakdb_load_config(PakConfig* config) {
	if (!config) return 0;
	memset(config, 0, sizeof(*config));
	config->platform_filter_all = 0;
	config->debug_level = 0;
	config->discover_existing = 1;
	size_t size = 0;
	char* data = read_text_file(PAKDB_CONFIG, &size);
	if (!data) return 1;
	jsmn_parser parser;
	jsmn_init(&parser);
	int token_count = jsmn_parse(&parser, data, size, NULL, 0);
	if (token_count <= 0) {
		free(data);
		return 1;
	}
	jsmntok_t* tokens = calloc((size_t)token_count, sizeof(jsmntok_t));
	if (!tokens) {
		free(data);
		return 1;
	}
	jsmn_init(&parser);
	int parsed = jsmn_parse(&parser, data, size, tokens, (unsigned int)token_count);
	if (parsed > 0 && tokens[0].type == JSMN_OBJECT) {
		int value = json_obj_get(data, tokens, parsed, 0, "platform_filter");
		if (value >= 0 && tokens[value].type == JSMN_STRING) {
			char text[32];
			json_token_text(data, &tokens[value], text, sizeof(text));
			config->platform_filter_all = !strcasecmp(text, "all") ? 1 : 0;
		}
		value = json_obj_get(data, tokens, parsed, 0, "debug_level");
		if (value >= 0 && tokens[value].type == JSMN_STRING) {
			char text[32];
			json_token_text(data, &tokens[value], text, sizeof(text));
			if (!strcasecmp(text, "debug")) config->debug_level = 2;
			else if (!strcasecmp(text, "info")) config->debug_level = 1;
			else config->debug_level = 0;
		}
		value = json_obj_get(data, tokens, parsed, 0, "discover_existing_installs");
		if (value >= 0 && tokens[value].type == JSMN_PRIMITIVE) {
			int len = tokens[value].end - tokens[value].start;
			if (len == 4 && !strncmp(data + tokens[value].start, "true", 4))
				config->discover_existing = 1;
			else if (len == 5 && !strncmp(data + tokens[value].start, "false", 5))
				config->discover_existing = 0;
		}
	}
	free(tokens);
	free(data);
	return 1;
}

int pakdb_save_config(const PakConfig* config) {
	if (!config) return 0;
	if (!mkdirs(PAKDB_DIR)) return 0;
	const char* filter = config->platform_filter_all ? "all" : "match_device";
	const char* debug = config->debug_level >= 2 ? "debug" :
		(config->debug_level == 1 ? "info" : "error");
	FILE* file = fopen(PAKDB_CONFIG, "w");
	if (!file) return 0;
	fprintf(file,
		"{\n"
		"  \"platform_filter\": \"%s\",\n"
		"  \"debug_level\": \"%s\",\n"
		"  \"discover_existing_installs\": %s\n"
		"}\n",
		filter, debug, config->discover_existing ? "true" : "false");
	int ok = fclose(file) == 0;
	return ok;
}

///////////////////////////////////////
// Installed paks

void pakdb_free_list(InstalledList* list) {
	if (!list) return;
	free(list->items);
	list->items = NULL;
	list->count = 0;
	list->capacity = 0;
}

int pakdb_reload(InstalledList* list) {
	if (!list) return 0;
	pakdb_free_list(list);
	if (!db) return 0;
	const char* sql =
		"SELECT rowid, name, display_name, pak_id, repo_url, type, version, can_uninstall"
		" FROM installed_paks ORDER BY name;";
	sqlite3_stmt* stmt = NULL;
	if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return 0;
	while (sqlite3_step(stmt) == SQLITE_ROW) {
		if (list->count == list->capacity) {
			int next = list->capacity ? list->capacity * 2 : 16;
			InstalledPak* grown = realloc(list->items,
				sizeof(InstalledPak) * (size_t)next);
			if (!grown) break;
			list->items = grown;
			list->capacity = next;
		}
		InstalledPak* item = &list->items[list->count++];
		memset(item, 0, sizeof(*item));
		item->rowid = sqlite3_column_int64(stmt, 0);
		copy_col(item->name, sizeof(item->name), stmt, 1);
		copy_col(item->display_name, sizeof(item->display_name), stmt, 2);
		copy_col(item->pak_id, sizeof(item->pak_id), stmt, 3);
		copy_col(item->repo_url, sizeof(item->repo_url), stmt, 4);
		copy_col(item->type, sizeof(item->type), stmt, 5);
		copy_col(item->version, sizeof(item->version), stmt, 6);
		item->can_uninstall = sqlite3_column_int(stmt, 7) != 0;
	}
	sqlite3_finalize(stmt);
	return 1;
}

static int contains_name(const char names[][160], int count, const char* name) {
	if (!name || !*name) return 0;
	for (int i = 0; i < count; i++) {
		if (!strcmp(names[i], name)) return 1;
	}
	return 0;
}

static int contains_url(const char urls[][512], int count, const char* url) {
	if (!url || !*url) return 0;
	for (int i = 0; i < count; i++) {
		if (!strcmp(urls[i], url)) return 1;
	}
	return 0;
}

InstalledPak* pakdb_find_installed(InstalledList* list, const Pak* pak) {
	if (!list || !pak) return NULL;
	for (int i = 0; i < list->count; i++) {
		InstalledPak* item = &list->items[i];
		if (pak->id[0] && item->pak_id[0] && !strcmp(pak->id, item->pak_id))
			return item;
		if (pak->repo_url[0] && item->repo_url[0] &&
				!strcmp(pak->repo_url, item->repo_url))
			return item;
		if (contains_url(pak->previous_repo_urls, pak->previous_repo_url_count,
				item->repo_url))
			return item;
		if (!item->pak_id[0] && !item->repo_url[0]) {
			if (pak->storefront_name[0] &&
					!strcasecmp(pak->storefront_name, item->display_name))
				return item;
			if (contains_name(pak->previous_names, pak->previous_name_count,
					item->display_name))
				return item;
		}
	}
	return NULL;
}

static const Pak* storefront_find_by_id(const Storefront* sf, const char* id) {
	if (!sf || !id || !*id) return NULL;
	for (int i = 0; i < sf->count; i++) {
		if (!strcmp(sf->paks[i].id, id)) return &sf->paks[i];
	}
	return NULL;
}

static void update_row(int col_count, const char** values, long rowid) {
	if (!db || rowid <= 0) return;
	char sql[512];
	snprintf(sql, sizeof(sql),
		"UPDATE installed_paks SET display_name=?, name=?, repo_url=?, pak_id=?"
		" WHERE rowid=?;");
	sqlite3_stmt* stmt = NULL;
	if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return;
	for (int i = 0; i < 4 && i < col_count; i++)
		sqlite3_bind_text(stmt, i + 1, values[i], -1, SQLITE_TRANSIENT);
	sqlite3_bind_int64(stmt, 5, rowid);
	sqlite3_step(stmt);
	sqlite3_finalize(stmt);
}

int pakdb_migrate_pre_id(const Storefront* sf) {
	if (!db || !sf) return 0;
	InstalledList list = {0};
	if (!pakdb_reload(&list)) return 0;
	int changed = 0;
	for (int i = 0; i < list.count; i++) {
		InstalledPak* item = &list.items[i];
		if (item->pak_id[0]) continue;
		const Pak* matched = NULL;
		for (int j = 0; j < sf->count && !matched; j++) {
			const Pak* pak = &sf->paks[j];
			if (item->repo_url[0]) {
				if ((pak->repo_url[0] && !strcmp(item->repo_url, pak->repo_url)) ||
						contains_url(pak->previous_repo_urls,
							pak->previous_repo_url_count, item->repo_url)) {
					matched = pak;
				}
			}
			else if ((pak->storefront_name[0] &&
					!strcasecmp(item->display_name, pak->storefront_name)) ||
					contains_name(pak->previous_names, pak->previous_name_count,
						item->display_name)) {
				matched = pak;
			}
		}
		if (!matched) continue;
		const char* values[4] = {
			matched->storefront_name[0] ? matched->storefront_name : item->display_name,
			matched->name[0] ? matched->name : item->name,
			matched->repo_url,
			matched->id,
		};
		update_row(4, values, item->rowid);
		changed++;
	}
	pakdb_free_list(&list);
	return changed;
}

int pakdb_sync_metadata(const Storefront* sf) {
	if (!db || !sf) return 0;
	InstalledList list = {0};
	if (!pakdb_reload(&list)) return 0;
	int changed = 0;
	for (int i = 0; i < list.count; i++) {
		InstalledPak* item = &list.items[i];
		if (!item->pak_id[0]) continue;
		const Pak* pak = storefront_find_by_id(sf, item->pak_id);
		if (!pak) continue;
		if (!strcmp(item->display_name, pak->storefront_name) &&
				!strcmp(item->name, pak->name) &&
				!strcmp(item->repo_url, pak->repo_url))
			continue;
		const char* values[4] = {
			pak->storefront_name, pak->name, pak->repo_url, pak->id,
		};
		update_row(4, values, item->rowid);
		changed++;
	}
	pakdb_free_list(&list);
	return changed;
}

static int path_exists(const char* path) {
	struct stat st;
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

int pakdb_discover_existing(const Storefront* sf, const PakConfig* config) {
	if (!db || !sf || !config || !config->discover_existing) return 0;
	InstalledList list = {0};
	if (!pakdb_reload(&list)) return 0;
	int added = 0;
	for (int i = 0; i < sf->count; i++) {
		const Pak* pak = &sf->paks[i];
		if (!pak->name[0]) continue;
		int is_emu = pak->is_emu;
		if (!is_emu && strcasecmp(pak->type, "TOOL") != 0) continue;
		if (pakdb_find_installed(&list, pak)) continue;
		char folder[1024];
		snprintf(folder, sizeof(folder), "%s/%s/%s/%s.pak", SDCARD_PATH,
			is_emu ? "Emus" : "Tools", PLATFORM, pak->name);
		if (!path_exists(folder)) continue;
		char version[64] = "discovered";
		char pak_json[1280];
		snprintf(pak_json, sizeof(pak_json), "%s/pak.json", folder);
		char disk_version[64];
		if (storefront_read_version_file(pak_json, disk_version, sizeof(disk_version)) &&
				disk_version[0])
			snprintf(version, sizeof(version), "%s", disk_version);
		const char* sql =
			"INSERT OR REPLACE INTO installed_paks"
			" (display_name, name, pak_id, repo_url, type, version, can_uninstall)"
			" VALUES (?, ?, ?, ?, ?, ?, 1);";
		sqlite3_stmt* stmt = NULL;
		if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) continue;
		sqlite3_bind_text(stmt, 1, pak->storefront_name, -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 2, pak->name, -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 3, pak->id, -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 4, pak->repo_url, -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 5, is_emu ? "EMU" : "TOOL", -1, SQLITE_STATIC);
		sqlite3_bind_text(stmt, 6, version, -1, SQLITE_TRANSIENT);
		if (sqlite3_step(stmt) == SQLITE_DONE) added++;
		sqlite3_finalize(stmt);
	}
	pakdb_free_list(&list);
	return added;
}

int pakdb_record_install(const Pak* pak) {
	if (!db || !pak) return 0;
	InstalledList list = {0};
	if (!pakdb_reload(&list)) return 0;
	InstalledPak* existing = pakdb_find_installed(&list, pak);
	if (existing) {
		const char* sql =
			"UPDATE installed_paks SET display_name=?, name=?, pak_id=?, repo_url=?,"
			" type=?, version=?, can_uninstall=? WHERE rowid=?;";
		sqlite3_stmt* stmt = NULL;
		if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
			pakdb_free_list(&list);
			return 0;
		}
		int can_uninstall = 1;
		if (existing->pak_id[0] && !strcmp(existing->pak_id, PAKSTORE_SELF_ID))
			can_uninstall = 0;
		sqlite3_bind_text(stmt, 1, pak->storefront_name, -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 2, pak->name, -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 3, pak->id, -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 4, pak->repo_url, -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 5, pak->is_emu ? "EMU" : "TOOL", -1, SQLITE_STATIC);
		sqlite3_bind_text(stmt, 6, pak->version, -1, SQLITE_TRANSIENT);
		sqlite3_bind_int(stmt, 7, can_uninstall);
		sqlite3_bind_int64(stmt, 8, existing->rowid);
		int ok = sqlite3_step(stmt) == SQLITE_DONE;
		sqlite3_finalize(stmt);
		pakdb_free_list(&list);
		return ok;
	}
	pakdb_free_list(&list);
	const char* sql =
		"INSERT OR REPLACE INTO installed_paks"
		" (display_name, name, pak_id, repo_url, type, version, can_uninstall)"
		" VALUES (?, ?, ?, ?, ?, ?, ?);";
	sqlite3_stmt* stmt = NULL;
	if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return 0;
	sqlite3_bind_text(stmt, 1, pak->storefront_name, -1, SQLITE_TRANSIENT);
	sqlite3_bind_text(stmt, 2, pak->name, -1, SQLITE_TRANSIENT);
	sqlite3_bind_text(stmt, 3, pak->id, -1, SQLITE_TRANSIENT);
	sqlite3_bind_text(stmt, 4, pak->repo_url, -1, SQLITE_TRANSIENT);
	sqlite3_bind_text(stmt, 5, pak->is_emu ? "EMU" : "TOOL", -1, SQLITE_STATIC);
	sqlite3_bind_text(stmt, 6, pak->version, -1, SQLITE_TRANSIENT);
	sqlite3_bind_int(stmt, 7, 1);
	int ok = sqlite3_step(stmt) == SQLITE_DONE;
	sqlite3_finalize(stmt);
	return ok;
}

int pakdb_record_uninstall(const InstalledPak* installed) {
	if (!db || !installed) return 0;
	const char* sql = "DELETE FROM installed_paks WHERE rowid=?;";
	sqlite3_stmt* stmt = NULL;
	if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return 0;
	sqlite3_bind_int64(stmt, 1, installed->rowid);
	int ok = sqlite3_step(stmt) == SQLITE_DONE;
	sqlite3_finalize(stmt);
	return ok;
}

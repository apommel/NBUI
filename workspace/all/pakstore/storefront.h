#ifndef __PAKSTORE_STOREFRONT_H__
#define __PAKSTORE_STOREFRONT_H__

#include <stddef.h>

#define PAKSTORE_MAX_CATEGORIES 8
#define PAKSTORE_MAX_PLATFORMS 20
#define PAKSTORE_MAX_UPDATE_IGNORE 16
#define PAKSTORE_MAX_SCREENSHOTS 12
#define PAKSTORE_MAX_PREVIOUS 8
#define PAKSTORE_MAX_SCRIPT_ARGS 8

typedef struct {
	char path[256];
	char args[PAKSTORE_MAX_SCRIPT_ARGS][128];
	int arg_count;
} PakScript;

typedef struct {
	char version[64];
	char* text;
} PakChangelogEntry;

typedef struct {
	char id[64];
	char storefront_name[160];
	char name[160];
	char version[64];
	char type[16];
	int is_emu;
	char* description;
	char author[128];
	char repo_url[512];
	char release_filename[160];
	int is_pakz;
	int disabled;
	int experimental;
	int large_pak;
	char categories[PAKSTORE_MAX_CATEGORIES][64];
	int category_count;
	char platforms[PAKSTORE_MAX_PLATFORMS][32];
	int platform_count;
	char update_ignore[PAKSTORE_MAX_UPDATE_IGNORE][160];
	int update_ignore_count;
	char screenshots[PAKSTORE_MAX_SCREENSHOTS][256];
	int screenshot_count;
	char previous_names[PAKSTORE_MAX_PREVIOUS][160];
	int previous_name_count;
	char previous_repo_urls[PAKSTORE_MAX_PREVIOUS][512];
	int previous_repo_url_count;
	PakScript post_install;
	PakScript post_update;
	PakScript post_uninstall;
	PakChangelogEntry* changelog;
	int changelog_count;
} Pak;

typedef struct {
	char name[128];
	char url[256];
	Pak* paks;
	int count;
	int capacity;
} Storefront;

const char* storefront_source_url(void);
int storefront_source_is_http(const char* source);
int storefront_read_source_file(const char* source, char** out_data, size_t* out_size,
	char* err, size_t err_size);
int storefront_read_cache(char** out_data, size_t* out_size);
void storefront_write_cache(const char* data, size_t size);
int storefront_parse(const char* json, size_t size, Storefront* out);
void storefront_free(Storefront* sf);
int compare_versions(const char* a, const char* b);
int pak_has_update(const char* installed_version, const char* latest_version);
int pak_supports_platform(const Pak* pak, const char* platform);
const char* pak_changelog_for(const Pak* pak, const char* version);
int pak_screenshot_url(const Pak* pak, int index, char* out, size_t out_size);
int storefront_read_version_file(const char* path, char* out, size_t out_size);

#endif

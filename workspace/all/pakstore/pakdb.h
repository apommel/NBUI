#ifndef __PAKSTORE_PAKDB_H__
#define __PAKSTORE_PAKDB_H__

#include "storefront.h"

#define PAKSTORE_SELF_ID "xK9mR2vL4w"
#define PAKSTORE_SELF_REPO "https://github.com/LoveRetro/nextui-pak-store"
#define PAKSTORE_SELF_VERSION "v4.3.0"

typedef struct {
	long rowid;
	char name[128];
	char display_name[160];
	char pak_id[64];
	char repo_url[512];
	char type[16];
	char version[64];
	int can_uninstall;
} InstalledPak;

typedef struct {
	InstalledPak* items;
	int count;
	int capacity;
} InstalledList;

typedef struct {
	int platform_filter_all;
	int debug_level;
	int discover_existing;
} PakConfig;

int pakdb_init(void);
void pakdb_close(void);
int pakdb_load_config(PakConfig* config);
int pakdb_save_config(const PakConfig* config);
int pakdb_reload(InstalledList* list);
void pakdb_free_list(InstalledList* list);
InstalledPak* pakdb_find_installed(InstalledList* list, const Pak* pak);
int pakdb_migrate_pre_id(const Storefront* sf);
int pakdb_sync_metadata(const Storefront* sf);
int pakdb_discover_existing(const Storefront* sf, const PakConfig* config);
int pakdb_record_install(const Pak* pak);
int pakdb_record_uninstall(const InstalledPak* installed);

#endif

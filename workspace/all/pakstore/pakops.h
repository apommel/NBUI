#ifndef __PAKSTORE_PAKOPS_H__
#define __PAKSTORE_PAKOPS_H__

#include <stddef.h>

#include "storefront.h"

typedef struct {
	const char* title;
	const char* stage;
	const char* item;
	int percent;
	long long bytes_done;
	long long bytes_total;
	int overall_percent;
	int cancellable;
} PakOpProgress;

// Called while an operation runs so the UI can redraw. Return non-zero to
// request cancellation where the operation supports it.
typedef int (*PakOpTick)(const PakOpProgress* progress, void* userdata);

void pakops_pak_folder(const Pak* pak, char* out, size_t out_size);
int pakops_install(const Pak* pak, int is_update, int overall_percent,
	PakOpTick tick, void* userdata, char* err, size_t err_size);
int pakops_uninstall(const Pak* pak, PakOpTick tick, void* userdata,
	char* err, size_t err_size);
int pakops_remove_tree(const char* path);

#endif

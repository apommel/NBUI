#!/bin/sh

SDCARD_PATH=/mnt/SDCARD
PLATFORM="tg5050"

update_bootlogo() {
	# Refresh the default boot logo on existing NextUI installs, but leave
	# user-selected custom logos alone.
	BOOT_DIR="/mnt/boot"
	TRIMUI_MODEL=$(strings /usr/trimui/bin/MainUI 2>/dev/null | grep '^Trimui')
	if [ "$TRIMUI_MODEL" = "Trimui Brick" ] || [ "$TRIMUI_MODEL" = "Trimui Brick Pro" ] \
		|| [ "$DEVICE" = "brick" ] || [ "$DEVICE" = "brickpro" ]; then
		LOGO_MODEL="brick"
		OLD_LOGO_HASH="472cea39dc5dd841ba1804e92521c77f50d96aeee1417b8d30743559a7844b2a"
		OLD_PRESET_HASH="3a08c3b99267d43cb64dd11db87d036038f0a2eb732ed49c4b2ee4e289b3b7fa"
	else
		LOGO_MODEL="smartpro"
		OLD_LOGO_HASH="e1e8c63178870524f0c876006122d0974ee79bac9750717064ec515288070b19"
		OLD_PRESET_HASH="3ece3915dbdc4a9b09c5991b173dd9f55a11fb1afc94794474627f1443ed4366"
	fi
	NEW_LOGO="$SDCARD_PATH/Tools/$PLATFORM/Bootlogo.pak/$LOGO_MODEL/bootlogo.bmp"
	NEW_PRESET="$SDCARD_PATH/Tools/$PLATFORM/Bootlogo.pak/$LOGO_MODEL/bootlogo_minui_next.bmp"
	[ -f "$NEW_LOGO" ] || return 0
	command -v sha256sum >/dev/null 2>&1 || return 0
	mkdir -p "$BOOT_DIR" 2>/dev/null
	if mount -t vfat /dev/mmcblk0p1 "$BOOT_DIR" 2>/dev/null; then
		CURRENT_HASH=$(sha256sum "$BOOT_DIR/bootlogo.bmp" 2>/dev/null | awk '{print $1}')
		if [ "$CURRENT_HASH" = "$OLD_LOGO_HASH" ]; then
			cp "$NEW_LOGO" "$BOOT_DIR/bootlogo.bmp" 2>/dev/null && sync
		elif [ "$CURRENT_HASH" = "$OLD_PRESET_HASH" ] && [ -f "$NEW_PRESET" ]; then
			cp "$NEW_PRESET" "$BOOT_DIR/bootlogo.bmp" 2>/dev/null && sync
		fi
		umount "$BOOT_DIR" 2>/dev/null
	fi
}

update_bootlogo

# --------------------------------------
# migration code here
# --------------------------------------

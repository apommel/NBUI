#!/bin/sh

SDCARD_PATH=/mnt/SDCARD
PLATFORM="tg5040"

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
# remove old brick system folder
BRICK_PATH=${SDCARD_PATH}/.system/tg3040
echo "check for $BRICK_PATH"
# this might always exist so we can pull up old cards
if [ -d $BRICK_PATH ]; then
	echo "deleting brick system folder $BRICK_PATH"
	rm -rf "$BRICK_PATH"
	
	# copy brick configs from userdata
	SRC_PATH=${SDCARD_PATH}/.userdata/tg3040
	if [ -d "$SRC_PATH" ]; then
		DST_PATH=${SDCARD_PATH}/.userdata/tg5040
		mkdir -p $DST_PATH # just in case
	
		for SUB_PATH in $SRC_PATH/*; do
			if [ -d "$SUB_PATH" ]; then
				SUB_NAME=$(basename $SUB_PATH)
				NEW_PATH=$DST_PATH/$SUB_NAME
			
				if [ ! -d $NEW_PATH ]; then
					echo "creating new path $NEW_PATH"
					mkdir -p $NEW_PATH
				fi
			
				for CFG_PATH in $SUB_PATH/*.cfg; do
					if [ -f $CFG_PATH ]; then
						CFG_NAME=$(basename $CFG_PATH .cfg)
						echo "copying $CFG_PATH to $NEW_PATH/$CFG_NAME-brick.cfg"
						cp $CFG_PATH $NEW_PATH/$CFG_NAME-brick.cfg
					fi
				done
			fi
		done
		echo "deleting brick userdata $SRC_PATH"
		rm -rf $SRC_PATH
		
		UPDATE_PATH=${SDCARD_PATH}/.tmp_update/tg3040
		rm -rf $UPDATE_PATH.sh
		rm -rf $UPDATE_PATH
		
		reboot
		# we need to sleep until reboot otherwise 
		# it will poweroff without rebooting
		while :; do
			sleep 1
		done
	fi
fi
# --------------------------------------

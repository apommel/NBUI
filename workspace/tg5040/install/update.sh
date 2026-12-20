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
		OLD_LOGO_HASHES="472cea39dc5dd841ba1804e92521c77f50d96aeee1417b8d30743559a7844b2a 3a08c3b99267d43cb64dd11db87d036038f0a2eb732ed49c4b2ee4e289b3b7fa bb59272263ac974b9c6d20d0a76593cac3527640dcdd743e0a4419fdf660f0fc cc95130abdcbc90885d5a153dfee897e5586d27510a3c8933471e2bba348bf88 90b6dbfbc6d3fcbb4f2415b6f9ed881c3714c9d3861cff3a958a8c759a8b9db7"
	else
		LOGO_MODEL="smartpro"
		OLD_LOGO_HASHES="e1e8c63178870524f0c876006122d0974ee79bac9750717064ec515288070b19 3ece3915dbdc4a9b09c5991b173dd9f55a11fb1afc94794474627f1443ed4366 1a0a503e03bd9eea236d82db45aef7e75a4460f3a47b978339eedaa769eb96af ed6a0c7e6e09d0d2cdf2f0676fa3232bd54d33b34edfc9a4e2a25568f26d59b9 c2ebb7f6f48895e47437028a02a3162a1b35bd410dceb6a6041f96d3dc886827"
	fi
	NEW_LOGO="$SDCARD_PATH/Tools/$PLATFORM/Bootlogo.pak/$LOGO_MODEL/bootlogo.bmp"
	[ -f "$NEW_LOGO" ] || return 0
	command -v sha256sum >/dev/null 2>&1 || return 0
	mkdir -p "$BOOT_DIR" 2>/dev/null
	if mount -t vfat /dev/mmcblk0p1 "$BOOT_DIR" 2>/dev/null; then
		CURRENT_HASH=$(sha256sum "$BOOT_DIR/bootlogo.bmp" 2>/dev/null | awk '{print $1}')
		REPLACE_LOGO="no"
		for OLD_HASH in $OLD_LOGO_HASHES; do
			if [ "$CURRENT_HASH" = "$OLD_HASH" ]; then
				REPLACE_LOGO="yes"
			fi
		done
		if [ "$REPLACE_LOGO" = "yes" ]; then
			cp "$NEW_LOGO" "$BOOT_DIR/bootlogo.bmp" 2>/dev/null && sync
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

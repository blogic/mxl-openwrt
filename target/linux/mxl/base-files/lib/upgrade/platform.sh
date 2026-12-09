REQUIRE_IMAGE_METADATA=1

RAMFS_COPY_BIN='fw_printenv fw_setenv mkfs.ext4'
RAMFS_COPY_DATA='/etc/fw_env.config /var/lock/fw_printenv.lock'

MXL_BOOT_MNT=/tmp/mxl-boot

mxl_lgm_tar_dir() {
	local dir

	dir=$(tar tf "$1" | grep -m 1 '^sysupgrade-.*/$')
	echo "${dir%/}"
}

mxl_lgm_tar_has() {
	tar tf "$1" "$2" >/dev/null 2>&1
}

mxl_lgm_fail() {
	v "$1"
	umount "$MXL_BOOT_MNT" 2>/dev/null
	exit 1
}

mxl_lgm_do_upgrade() {
	local tar_file="$1"
	local board_dir boot_dev dtb_dev kernel_name rootfs_name rootfs_size

	board_dir=$(mxl_lgm_tar_dir "$tar_file")
	boot_dev=$(find_mmc_part extended_boot_a)
	dtb_dev=$(find_mmc_part dtb_a)
	export EMMC_DATA_DEV="$(find_mmc_part rootfs_data)"
	kernel_name=$(fw_printenv -n bootfile)
	rootfs_name=$(fw_printenv -n rootfs)

	[ -n "$boot_dev" ] || mxl_lgm_fail "partition extended_boot_a not found"
	[ -n "$dtb_dev" ] || mxl_lgm_fail "partition dtb_a not found"
	[ -n "$EMMC_DATA_DEV" ] || mxl_lgm_fail "partition rootfs_data not found"
	[ -n "$kernel_name" ] || mxl_lgm_fail "U-Boot variable bootfile not found"
	[ -n "$rootfs_name" ] || mxl_lgm_fail "U-Boot variable rootfs not found"

	rootfs_size=$(tar xf "$tar_file" "$board_dir/root" -O | wc -c)
	[ "$rootfs_size" -gt 0 ] || mxl_lgm_fail "image has no root filesystem"

	mkfs.ext4 -q -F -b 4096 -O ^metadata_csum,^64bit,^orphan_file "$boot_dev" ||
		mxl_lgm_fail "mkfs.ext4 failed on $boot_dev"
	mkdir -p "$MXL_BOOT_MNT"
	mount -t ext4 "$boot_dev" "$MXL_BOOT_MNT" ||
		mxl_lgm_fail "mount of $boot_dev failed"
	tar xf "$tar_file" "$board_dir/kernel" -O > "$MXL_BOOT_MNT/${kernel_name#/}" ||
		mxl_lgm_fail "write of the kernel failed"
	tar xf "$tar_file" "$board_dir/root" -O > "$MXL_BOOT_MNT/${rootfs_name#/}" ||
		mxl_lgm_fail "write of the root filesystem failed"
	sync
	umount "$MXL_BOOT_MNT" || mxl_lgm_fail "umount of $boot_dev failed"

	tar xf "$tar_file" "$board_dir/dtb" -O | dd of="$dtb_dev" bs=512 conv=fsync ||
		mxl_lgm_fail "write of the device tree failed"

	fw_setenv rootfs_a_filesize "$(printf '%08x' "$rootfs_size")" ||
		mxl_lgm_fail "fw_setenv rootfs_a_filesize failed"

	[ -n "$UPGRADE_BACKUP" ] || dd if=/dev/zero of="$EMMC_DATA_DEV" bs=512 count=8
	sync
}

platform_check_image() {
	local board_dir part

	board_dir=$(mxl_lgm_tar_dir "$1")
	[ -n "$board_dir" ] || {
		v "The image is not a sysupgrade tar file"
		return 1
	}

	for part in kernel root dtb; do
		mxl_lgm_tar_has "$1" "$board_dir/$part" && continue
		v "The image has no $part"
		return 1
	done

	return 0
}

platform_do_upgrade() {
	case "$(board_name)" in
	mxl,mxl25641-hdk-6|\
	mxl,mxl25641-hdk-6-softpath)
		mxl_lgm_do_upgrade "$1"
		;;
	*)
		v "sysupgrade does not support this board"
		exit 1
		;;
	esac
}

platform_copy_config() {
	emmc_copy_config
}

# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=mxl-iwlwav
PKG_VERSION:=6.1.0
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/iwlwav-dev.git
PKG_SOURCE_VERSION:=f9ebab82fc973837df305db53e70e42423125d26
PKG_MIRROR_HASH:=2a0a7d8a716862e497a704271c6b25477d0ce53ef8a5d719bb365c189e7abf8c

PKG_LICENSE:=GPL-2.0-only AND (GPL-2.0-only OR BSD-2-Clause)
PKG_LICENSE_FILES:=COPYING drivers/net/wireless/intel/iwlwav/LICENSE
PKG_MAINTAINER:=John Crispin <john@phrozen.org>

PKG_BUILD_PARALLEL:=1
PKG_BUILD_DEPENDS:=mxl-datapath

include $(INCLUDE_DIR)/package.mk

IWLWAV_TAG:=r2438
IWLWAV_DIR:=$(PKG_BUILD_DIR)/drivers/net/wireless/intel/iwlwav

MXL_DATAPATH_INCLUDE:=$(STAGING_DIR)/usr/include/mxl-datapath

IWLWAV_CFLAGS:= \
	-O2 -D_FORTIFY_SOURCE=2 -Wformat -Wformat-security \
	-Werror=format-security -Wall -fPIE -Wl,-strip-debug \
	-I$(MXL_DATAPATH_INCLUDE) \
	-I$(MXL_DATAPATH_INCLUDE)/uapi \
	-include $(MXL_DATAPATH_INCLUDE)/mxl-datapath-config.h \
	-DCONFIG_DIRECTCONNECT_DP_API=1

IWLWAV_CONFIG_OPTS:= \
	-C "$(PKG_BUILD_DIR)" \
	BACKPORTS_VERSION="v$(LINUX_VERSION)" \
	KLIB="$(LINUX_DIR)" \
	KLIB_BUILD="$(LINUX_DIR)" \
	CFLAGS="$(IWLWAV_CFLAGS)"

IWLWAV_MAKE_OPTS:= \
	$(IWLWAV_CONFIG_OPTS) \
	$(filter-out KERNELRELEASE=%,$(KERNEL_MAKE_FLAGS)) \
	UGW_DRIVER_VERSION="$(PKG_VERSION).$(IWLWAV_TAG)"

define KernelPackage/mxl-iwlwav
  SUBMENU:=Wireless Drivers
  TITLE:=MaxLinear WAV700 WLAN driver with its cfg80211 and mac80211
  DEPENDS:=@TARGET_mxl @PCI_SUPPORT +kmod-mxl-directconnect-dp +kmod-mxl-vpn \
	+kmod-crypto-cmac +kmod-crypto-ccm +kmod-crypto-gcm \
	+kmod-crypto-sha256 +kmod-fs-ext4
  CONFLICTS:=kmod-cfg80211 kmod-mac80211
  FILES:= \
	$(PKG_BUILD_DIR)/compat/compat.ko \
	$(PKG_BUILD_DIR)/net/wireless/cfg80211.ko \
	$(PKG_BUILD_DIR)/net/mac80211/mac80211.ko \
	$(IWLWAV_DIR)/tools/mtlkroot/mtlkroot.ko \
	$(IWLWAV_DIR)/mtlk.ko
  AUTOLOAD:=$(call AutoLoad,91,compat cfg80211 mac80211 mtlkroot mtlk)
  MODPARAMS.mtlk:= \
	fastpath=1,1,1 \
	loggersid=255,255,255 \
	dual_pci=1,1 \
	interface_index=0,2,4,6
endef

define KernelPackage/mxl-iwlwav/description
  WLAN driver of the MaxLinear WAV700 (iwlwav-dev $(IWLWAV_TAG) of UPDK
  9.2.12 from github.com/maxlinear). The source is a backports tree of
  the Linux 6.6 wireless stack with the MaxLinear changes; it builds
  compat.ko, cfg80211.ko, mac80211.ko, mtlkroot.ko and mtlk.ko. The
  stack has its own nl80211 numbers, so it needs the MaxLinear hostapd
  and iw, and it excludes the cfg80211 and mac80211 of OpenWrt.
endef

define Build/Compile
	$(INSTALL_DIR) $(PKG_BUILD_DIR)/defconfigs
	$(CP) ./files/iwlwav.config $(PKG_BUILD_DIR)/defconfigs/iwlwav
	$(MAKE) $(IWLWAV_CONFIG_OPTS) CC="$(HOSTCC)" defconfig-iwlwav
	+$(MAKE) $(PKG_JOBS) $(IWLWAV_MAKE_OPTS) modules
endef

define KernelPackage/mxl-iwlwav/install
	$(INSTALL_DIR) $(1)/lib/preinit
	$(INSTALL_DATA) ./files/60_wlan_calibration $(1)/lib/preinit/
endef

$(eval $(call KernelPackage,mxl-iwlwav))

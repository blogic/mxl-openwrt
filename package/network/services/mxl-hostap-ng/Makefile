# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk

PKG_NAME:=mxl-hostap-ng
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://git.w1.fi/hostap.git
PKG_SOURCE_DATE:=2025-03-06
PKG_SOURCE_VERSION:=95ad71157e3095c52d5212855ca232832b1b5085
PKG_MIRROR_HASH:=9d9b44acfb7e83421539c95f48f6066a2e753672a6bb32f0c99940ab4b8e6316

MXL_FEED_VERSION:=761c84ea7a5abf2a31a804e5ba42b4114538be58
MXL_FEED_SUBDIR:=feed-wlan-$(MXL_FEED_VERSION)
MXL_FEED_SOURCE:=$(MXL_FEED_SUBDIR).tar.zst
MXL_FEED_RECIPE:=wlan_wave_feed/iwlwav-hostap-ng-uci
MXL_FEED_DIR:=feed-wlan
MXL_DEFCONFIG:=defconfig-updk-oss-release

PKG_LICENSE:=BSD-3-Clause
PKG_LICENSE_FILES:=COPYING README
PKG_MAINTAINER:=John Crispin <john@phrozen.org>
PKG_BUILD_PARALLEL:=1
PKG_ASLR_PIE_REGULAR:=1
PKG_BUILD_DEPENDS:=mxl-hostap-ng/host
PKG_CONFIG_DEPENDS:=CONFIG_PACKAGE_mxl-afcd

include $(INCLUDE_DIR)/host-build.mk
include $(INCLUDE_DIR)/package.mk

define Download/feed-wlan
  FILE:=$(MXL_FEED_SOURCE)
  PROTO:=git
  URL:=https://github.com/maxlinear/feed_wlan.git
  SOURCE_VERSION:=$(MXL_FEED_VERSION)
  MIRROR_HASH:=c57e944ecc8966b341abaddb23defff1a4affc8570fc5477921139fb155bfff8
  SUBDIR:=$(MXL_FEED_SUBDIR)
endef

define Package/mxl-hostap-ng
  SECTION:=net
  CATEGORY:=Network
  SUBMENU:=WirelessAPD
  TITLE:=MaxLinear hostapd for the WAV700 Wi-Fi driver
  DEPENDS:=@TARGET_mxl +libopenssl +libnl-core +libnl-genl +libsafec +libjson-c
endef

define Package/mxl-hostap-ng/description
  hostapd and hostapd_cli of the MaxLinear WAV700 Wi-Fi driver of UPDK
  9.2.12: hostap commit 95ad71157e30 from git.w1.fi with the 372 patches
  of the MaxLinear WLAN feed (iwlwav-hostap-ng-uci), built from the
  defconfig that the feed uses for prplOS with open source WLAN packages.
  The MaxLinear driver has its own nl80211 numbers, so that the hostapd
  of OpenWrt cannot drive it.
endef

define Package/mxl-afcd
  SECTION:=net
  CATEGORY:=Network
  SUBMENU:=WirelessAPD
  TITLE:=MaxLinear AFC daemon of the WAV700 hostapd
  DEPENDS:=mxl-hostap-ng +PACKAGE_mxl-afcd:libcurl +libsafec
endef

define Package/mxl-afcd/description
  The Automated Frequency Coordination daemon from the same sources as
  mxl-hostap-ng. It asks an AFC server for the channels and power limits
  of standard power operation in the 6 GHz band and answers the requests
  of hostapd.
endef

define MxlHostap/Prepare
	mkdir -p $(1)/$(MXL_FEED_DIR)
	zstdcat $(DL_DIR)/$(MXL_FEED_SOURCE) | \
		$(TAR) -C $(1)/$(MXL_FEED_DIR) --strip-components=3 -xf - \
			$(MXL_FEED_SUBDIR)/$(MXL_FEED_RECIPE)
	$(if $(3),rm -rf $(1)/patches; mkdir -p $(1)/patches)
	$(call $(2),$(1),$(1)/$(MXL_FEED_DIR)/patches_external,vendor/)
	$(call $(2),$(1),$(PATCH_DIR),openwrt/)
	$(if $(3),touch $(1)/.quilt_used)
endef

define Quilt/Refresh/Package
	$(call Quilt/RefreshDir,$(PKG_BUILD_DIR),$(PATCH_DIR),openwrt/)
endef

define Quilt/Refresh/Host
	$(call Quilt/RefreshDir,$(HOST_BUILD_DIR),$(HOST_PATCH_DIR),openwrt/)
endef

define Host/Prepare
	$(HOST_UNPACK)
	$(call MxlHostap/Prepare,$(HOST_BUILD_DIR),HostPatchDir,$(HOST_QUILT))
endef

define Host/Compile
	$(MAKE) -C $(HOST_BUILD_DIR)/hostapd \
		HOSTCC="$(HOSTCC)" \
		HOST_CFLAGS="$(HOST_CFLAGS)" \
		HOST_LDFLAGS="$(HOST_LDFLAGS) -ldw -lelf -lz -lpthread" \
		CONFIG_VENDOR_MXL=y \
		mxl_hostapd_metadata
endef

define Host/Install
	$(INSTALL_DIR) $(STAGING_DIR_HOSTPKG)/bin
	$(INSTALL_BIN) $(HOST_BUILD_DIR)/hostapd/mxl_hostapd_metadata \
		$(STAGING_DIR_HOSTPKG)/bin/
endef

define Build/Prepare
	$(PKG_UNPACK)
	$(call MxlHostap/Prepare,$(PKG_BUILD_DIR),PatchDir,$(QUILT))
endef

MXL_HOSTAP_CFLAGS:= \
	$(TARGET_CPPFLAGS) $(TARGET_CFLAGS) \
	-I$(STAGING_DIR)/usr/include/safeclib \
	-DHAVE_C99=1 \
	-MMD -Wall -g

MXL_HOSTAP_EXTRA_CFLAGS:= \
	-Wformat -Wformat-security -Werror=format-security -Wtype-limits

MXL_HOSTAP_LDFLAGS:= \
	$(TARGET_LDFLAGS) \
	-lsafec

define MxlHostap/Make
	+CFLAGS="$(MXL_HOSTAP_CFLAGS)" \
	$(MAKE) $(PKG_JOBS) $(TARGET_CONFIGURE_OPTS) -C $(PKG_BUILD_DIR)/$(1) \
		EXTRA_CFLAGS="$(MXL_HOSTAP_EXTRA_CFLAGS)" \
		LDFLAGS="$(MXL_HOSTAP_LDFLAGS)" \
		V=1
endef

define Build/Compile
	$(CP) $(PKG_BUILD_DIR)/$(MXL_FEED_DIR)/files/hostapd/$(MXL_DEFCONFIG) \
		$(PKG_BUILD_DIR)/hostapd/.config
	$(call MxlHostap/Make,hostapd)
	$(STAGING_DIR_HOSTPKG)/bin/mxl_hostapd_metadata \
		$(PKG_BUILD_DIR)/hostapd/hostapd \
		$(PKG_BUILD_DIR)/hostapd/hostapd_metadata.txt
	$(if $(CONFIG_PACKAGE_mxl-afcd),$(call MxlHostap/Make,afc))
endef

define Package/mxl-hostap-ng/install
	$(INSTALL_DIR) $(1)/usr/sbin
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/hostapd/hostapd $(1)/usr/sbin/
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/hostapd/hostapd_cli $(1)/usr/sbin/
	$(INSTALL_DATA) $(PKG_BUILD_DIR)/hostapd/hostapd.eap_user $(1)/usr/sbin/
	$(INSTALL_DIR) $(1)/etc
	$(INSTALL_DATA) \
		$(PKG_BUILD_DIR)/$(MXL_FEED_DIR)/files/hostapd_conf/hostapd-ng-phy1.conf \
		$(PKG_BUILD_DIR)/$(MXL_FEED_DIR)/files/hostapd_conf/hostapd-ng-phy3.conf \
		$(PKG_BUILD_DIR)/hostapd/hostapd_metadata.txt \
		$(1)/etc/
	printf 'iwlwav_hostap_hash="%s"\niwlwav_hostap_tag="%s"\n' \
		'$(PKG_SOURCE_VERSION)' '$(PKG_SOURCE_VERSION)' \
		> $(1)/etc/iwlwav_hostap.ver
endef

define Package/mxl-afcd/install
	$(INSTALL_DIR) $(1)/usr/sbin
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/afc/afcd $(1)/usr/sbin/
endef

$(eval $(call Download,feed-wlan))
$(eval $(call HostBuild))
$(eval $(call BuildPackage,mxl-hostap-ng))
$(eval $(call BuildPackage,mxl-afcd))

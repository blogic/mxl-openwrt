# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk

PKG_NAME:=mxl-iw
PKG_VERSION:=6.7
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/iwlwav-iw.git
PKG_SOURCE_VERSION:=516adc29bf51845c6ed7e86c8723153708f83279
PKG_MIRROR_HASH:=ac628ec773bba2fc0ffdadbd84d630459b9aabeb3a3906e6d1c0fb2aa8eacd98

PKG_LICENSE:=ISC
PKG_LICENSE_FILES:=COPYING
PKG_MAINTAINER:=John Crispin <john@phrozen.org>
PKG_BUILD_PARALLEL:=1

include $(INCLUDE_DIR)/package.mk

define Package/mxl-iw
  SECTION:=net
  CATEGORY:=Network
  TITLE:=MaxLinear iw for the WAV700 Wi-Fi driver
  DEPENDS:=@TARGET_mxl +libnl-core +libnl-genl +libsafec
  PROVIDES:=iw
  CONFLICTS:=iw iw-full
endef

define Package/mxl-iw/description
  The iw of the MaxLinear WAV700 Wi-Fi driver (iwlwav-iw release r2438
  from github.com/maxlinear, iw 6.7 with vendor commands). It carries the
  nl80211.h of the vendor driver, whose numbers differ from mainline, so
  it takes the place of the mainline iw.
endef

MXL_IW_CFLAGS:= \
	-I$(STAGING_DIR)/usr/include/safeclib \
	-DHAVE_C99=1 \
	-Wall -Wformat -Wformat-security -Werror=format-security

MXL_IW_LDFLAGS:= \
	$(TARGET_LDFLAGS) \
	-lsafec

define Build/Compile
	+CFLAGS="$(TARGET_CPPFLAGS) $(TARGET_CFLAGS)" \
	$(MAKE) $(PKG_JOBS) $(TARGET_CONFIGURE_OPTS) -C $(PKG_BUILD_DIR) \
		IFX_CFLAGS="$(MXL_IW_CFLAGS)" \
		IFX_LDFLAGS="$(MXL_IW_LDFLAGS)" \
		CONFIG_MXL_WLAN_OSS_BUILD=y \
		V=1
endef

define Package/mxl-iw/install
	$(INSTALL_DIR) $(1)/usr/sbin
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/iw-mxl $(1)/usr/sbin/iw
	$(INSTALL_DIR) $(1)/etc
	printf 'iwlwav_iw_hash="%s"\niwlwav_iw_tag="%s"\n' \
		'$(PKG_SOURCE_VERSION)' 'r2438' > $(1)/etc/iwlwav_iw.ver
endef

$(eval $(call BuildPackage,mxl-iw))

# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk

PKG_NAME:=libsafec
PKG_VERSION:=3.7.1
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/rurban/safeclib.git
PKG_SOURCE_VERSION:=v$(PKG_VERSION)
PKG_SOURCE_SUBDIR:=libsafec3-7-v$(PKG_VERSION)
PKG_SOURCE:=$(PKG_SOURCE_SUBDIR).tar.gz
PKG_MIRROR_HASH:=9760a4d99dd50bfb87c1bc29f2ab1c662254a9f6917590ae34c3126debb785f3
PKG_BUILD_DIR:=$(BUILD_DIR)/$(PKG_SOURCE_SUBDIR)

PKG_LICENSE:=MIT
PKG_LICENSE_FILES:=COPYING
PKG_MAINTAINER:=John Crispin <john@phrozen.org>

PKG_FIXUP:=autoreconf
PKG_INSTALL:=1
PKG_BUILD_PARALLEL:=1

include $(INCLUDE_DIR)/package.mk

define Package/libsafec
  SECTION:=libs
  CATEGORY:=Libraries
  TITLE:=Safe C library
  URL:=https://github.com/rurban/safeclib
endef

define Package/libsafec/description
  Safe C library 3.7.1: the bounds checking string and memory functions
  of ISO C11 Annex K. The MaxLinear ppacmd tool uses it. The configure
  options are those of the prplOS package libsafec3-7.
endef

CONFIGURE_ARGS += \
	--disable-nullslack \
	--disable-doc \
	--enable-strmax=32768

define Build/InstallDev
	$(INSTALL_DIR) $(1)/usr/include/safeclib
	$(CP) $(PKG_INSTALL_DIR)/usr/include/safeclib/* $(1)/usr/include/safeclib/
	$(INSTALL_DIR) $(1)/usr/lib
	$(CP) $(PKG_INSTALL_DIR)/usr/lib/libsafec*.{a,so*} $(1)/usr/lib/
	$(INSTALL_DIR) $(1)/usr/lib/pkgconfig
	$(CP) $(PKG_INSTALL_DIR)/usr/lib/pkgconfig/libsafec.pc $(1)/usr/lib/pkgconfig/
endef

define Package/libsafec/install
	$(INSTALL_DIR) $(1)/usr/lib
	$(CP) $(PKG_INSTALL_DIR)/usr/lib/libsafec.so* $(1)/usr/lib/
endef

$(eval $(call BuildPackage,libsafec))

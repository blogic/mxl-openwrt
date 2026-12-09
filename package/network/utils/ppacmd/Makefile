# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk

PKG_NAME:=ppacmd
PKG_VERSION:=4.2.3.121.7
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/ppa_drv.git
PKG_SOURCE_VERSION:=4c1b4a57f747a20ed4ba21c312370c8463b4fd83
PKG_MIRROR_HASH:=f4791753fded4c2e30177660f5631d4ef616ebc44c08f5b81dbd5fec091fddc9

PKG_LICENSE:=GPL-2.0-only OR BSD-2-Clause
PKG_LICENSE_FILES:=LICENSE
PKG_MAINTAINER:=John Crispin <john@phrozen.org>
PKG_BUILD_DEPENDS:=mxl-datapath
PKG_BUILD_PARALLEL:=1

include $(INCLUDE_DIR)/package.mk

MXL_DATAPATH_INCLUDE:=$(STAGING_DIR)/usr/include/mxl-datapath

define Package/ppacmd
  SECTION:=net
  CATEGORY:=Network
  TITLE:=MaxLinear PPA command line tool
  DEPENDS:=@TARGET_mxl +libsafec +jshn +kmod-mxl-ppa-api
endef

define Package/ppacmd/description
  Command line tool of the MaxLinear Protocol Processing Accelerator
  (ppacmd of ppa_drv 4.2.3.121.7 from github.com/maxlinear). It starts
  the PPA, adds the LAN and WAN interfaces and shows the sessions.
endef

TARGET_CFLAGS += \
	-I$(STAGING_DIR)/usr/include/safeclib \
	-I$(MXL_DATAPATH_INCLUDE)/uapi \
	-I$(MXL_DATAPATH_INCLUDE) \
	-DCONFIG_PPA_ACCEL \
	-DWMM_QOS_CONFIG=1 \
	-DCONFIG_SOC_LGM

define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
	$(DECOMPRESS_CMD) $(TAR) -C $(PKG_BUILD_DIR) --strip-components=3 \
		-xf - $(PKG_SOURCE_SUBDIR)/tools/ppacmd
	$(DECOMPRESS_CMD) $(TAR) -C $(PKG_BUILD_DIR) --strip-components=1 \
		-xf - $(PKG_SOURCE_SUBDIR)/LICENSE
	$(Build/Patch)
endef

define Package/ppacmd/install
	$(INSTALL_DIR) $(1)/usr/sbin
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/ppacmd $(1)/usr/sbin/
	$(INSTALL_DIR) $(1)/etc/init.d
	$(INSTALL_BIN) ./files/ppa.init $(1)/etc/init.d/ppa
	$(INSTALL_DIR) $(1)/etc/sysctl.d
	$(INSTALL_DATA) ./files/ppa.sysctl $(1)/etc/sysctl.d/12-ppa.conf
endef

$(eval $(call BuildPackage,ppacmd))

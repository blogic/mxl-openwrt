# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk

PKG_NAME:=mxl-vpn-firmware
PKG_VERSION:=2.13.3
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/vpn-firmware.git
PKG_SOURCE_VERSION:=$(PKG_VERSION)
PKG_SOURCE:=$(PKG_NAME)-$(PKG_VERSION).tar.xz
PKG_SOURCE_SUBDIR:=$(PKG_NAME)-$(PKG_VERSION)
PKG_MIRROR_HASH:=2bf8ed434df37f4b3381998e9cc1a27d83b497009664199871bc87666e5026b5

PKG_LICENSE:=MaxLinear
PKG_LICENSE_FILES:=LICENSE
PKG_MAINTAINER:=John Crispin <john@phrozen.org>
PKG_FLAGS:=nonshared

include $(INCLUDE_DIR)/package.mk

define Package/mxl-vpn-firmware
  SECTION:=firmware
  CATEGORY:=Firmware
  TITLE:=MaxLinear VPN firmware for LGM
  DEPENDS:=@TARGET_mxl
endef

define Package/mxl-vpn-firmware/description
  Firmware of the ARC EM6 core of the MaxLinear Lightning Mountain (LGM)
  SoC family. It runs the IPsec offload of the VPN driver and sends the
  UMT counters to DirectConnect devices. Binary only, under the MaxLinear
  Software License Agreement.
endef

define Build/Compile
endef

define Package/mxl-vpn-firmware/install
	$(INSTALL_DIR) $(1)/lib/firmware
	$(INSTALL_DATA) $(PKG_BUILD_DIR)/vpn_fw.img $(1)/lib/firmware/
endef

$(eval $(call BuildPackage,mxl-vpn-firmware))

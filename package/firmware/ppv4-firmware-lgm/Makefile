# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk

PKG_NAME:=ppv4-firmware-lgm
PKG_VERSION:=1.5.85
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/ppv4_fw_bin.git
PKG_SOURCE_VERSION:=$(PKG_VERSION)
PKG_SOURCE:=ppv4-fw-$(PKG_VERSION).tar.gz
PKG_SOURCE_SUBDIR:=$(PKG_NAME)-$(PKG_VERSION)
PKG_MIRROR_HASH:=04a8db82f0c905deb61ac3418f999ca906d2197534742685563c871f5d053f8c

PKG_LICENSE:=MaxLinear
PKG_LICENSE_FILES:=LICENSE
PKG_MAINTAINER:=John Crispin <john@phrozen.org>
PKG_FLAGS:=nonshared

include $(INCLUDE_DIR)/package.mk

define Package/ppv4-firmware-lgm
  SECTION:=firmware
  CATEGORY:=Firmware
  TITLE:=MaxLinear PPv4 packet processor firmware for LGM
  DEPENDS:=@TARGET_mxl
endef

define Package/ppv4-firmware-lgm/description
  Microcontroller and QoS firmware of the PPv4 packet processor of the
  MaxLinear Lightning Mountain (LGM) SoC family. Binary only, under the
  MaxLinear Software License Agreement.
endef

define Build/Compile
endef

define Package/ppv4-firmware-lgm/install
	$(INSTALL_DIR) $(1)/lib/firmware
	$(INSTALL_DATA) $(PKG_BUILD_DIR)/egress_uc.bin $(1)/lib/firmware/
	$(INSTALL_DATA) $(PKG_BUILD_DIR)/ingress_uc.bin $(1)/lib/firmware/
	$(INSTALL_DATA) $(PKG_BUILD_DIR)/ppv4-qos-fw.elf $(1)/lib/firmware/
endef

$(eval $(call BuildPackage,ppv4-firmware-lgm))

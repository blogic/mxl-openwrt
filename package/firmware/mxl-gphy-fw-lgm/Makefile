# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk

PKG_NAME:=mxl-gphy-fw-lgm
PKG_VERSION:=6.6
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/fw_phy_ip_urx8xx.git
PKG_SOURCE_VERSION:=$(PKG_VERSION)
PKG_SOURCE:=$(PKG_NAME)-$(PKG_VERSION).tar.xz
PKG_SOURCE_SUBDIR:=$(PKG_NAME)-$(PKG_VERSION)
PKG_MIRROR_HASH:=fc81c8716c0f8daf5e77b0a28262c1afdbf67847e0fc9ec7346256dc6a0ed5f8

PKG_LICENSE:=MaxLinear
PKG_LICENSE_FILES:=LICENSE
PKG_MAINTAINER:=John Crispin <john@phrozen.org>
PKG_FLAGS:=nonshared

include $(INCLUDE_DIR)/package.mk

define Package/mxl-gphy-fw-lgm
  SECTION:=firmware
  CATEGORY:=Firmware
  TITLE:=MaxLinear P34x GPHY firmware for LGM
  DEPENDS:=@TARGET_mxl
endef

define Package/mxl-gphy-fw-lgm/description
  Firmware of the P34x quad Gigabit Ethernet PHY of the MaxLinear
  Lightning Mountain (LGM) SoC family (URX6xx and URX8xx). Binary only,
  under the MaxLinear Software License Agreement.
endef

define Build/Compile
endef

define Package/mxl-gphy-fw-lgm/install
	$(INSTALL_DIR) $(1)/lib/firmware
	$(INSTALL_DATA) $(PKG_BUILD_DIR)/p34x_fw_v8977.bin \
		$(1)/lib/firmware/mxl_fw_PHY34X_URx8xx_Axx.bin
	$(LN) mxl_fw_PHY34X_URx8xx_Axx.bin \
		$(1)/lib/firmware/ltq_fw_PHY34X_URx8xx_Axx.bin
	$(INSTALL_DATA) $(PKG_BUILD_DIR)/intel_fw_PHY34X_OTP_URx8xx_Axx_R8bac.bin \
		$(1)/lib/firmware/mxl_fw_PHY34X_URx8xx_Bxx.bin
	$(LN) mxl_fw_PHY34X_URx8xx_Bxx.bin \
		$(1)/lib/firmware/ltq_fw_PHY34X_URx8xx_Bxx.bin
	$(INSTALL_DATA) $(PKG_BUILD_DIR)/GPY24X_FLASH_IMAGE_0x8BAC_MSIGNED_BSTEP.bin \
		$(1)/lib/firmware/mxl_fw_PHY34X_URx6xx_Bxx.bin
endef

$(eval $(call BuildPackage,mxl-gphy-fw-lgm))

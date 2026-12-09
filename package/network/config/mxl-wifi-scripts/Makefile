# SPDX-License-Identifier: GPL-2.0-only
#
# Copyright (C) 2026 John Crispin <john@phrozen.org>

include $(TOPDIR)/rules.mk

PKG_NAME:=mxl-wifi-scripts
PKG_VERSION:=1.0
PKG_RELEASE:=1

PKG_LICENSE:=GPL-2.0-only
PKG_MAINTAINER:=John Crispin <john@phrozen.org>

include $(INCLUDE_DIR)/package.mk

define Package/mxl-wifi-scripts
  SECTION:=net
  CATEGORY:=Network
  TITLE:=Wi-Fi configuration scripts for the MaxLinear WAV700
  DEPENDS:=@TARGET_mxl +wifi-scripts +mxl-hostap-ng +mxl-iw +kmod-mxl-iwlwav
  PKGARCH:=all
endef

define Package/mxl-wifi-scripts/description
  The netifd wireless handler of the MaxLinear WAV700 Wi-Fi card. A
  wifi-device of type iwlwav in /etc/config/wireless starts the MaxLinear
  hostapd on the radio, with one BSS for each wifi-iface in AP mode. The
  package also writes the default configuration of the three radios.
endef

define Build/Prepare
endef

define Build/Configure
endef

define Build/Compile
endef

define Package/mxl-wifi-scripts/install
	$(INSTALL_DIR) $(1)/lib/netifd/wireless
	$(INSTALL_BIN) ./files/lib/netifd/wireless/iwlwav.sh $(1)/lib/netifd/wireless/
	$(INSTALL_DIR) $(1)/usr/share/ucode/wifi
	$(INSTALL_DATA) ./files/usr/share/ucode/wifi/iwlwav.uc $(1)/usr/share/ucode/wifi/
	$(INSTALL_DIR) $(1)/lib/wifi
	$(INSTALL_DATA) ./files/lib/wifi/iwlwav.uc $(1)/lib/wifi/
	$(INSTALL_DIR) $(1)/etc/hotplug.d/ieee80211
	$(INSTALL_DATA) ./files/etc/hotplug.d/ieee80211/05-iwlwav-detect $(1)/etc/hotplug.d/ieee80211/
endef

$(eval $(call BuildPackage,mxl-wifi-scripts))

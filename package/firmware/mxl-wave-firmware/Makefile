# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk

PKG_NAME:=mxl-wave-firmware
PKG_VERSION:=2438
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/wave_fw_bin.git
PKG_SOURCE_VERSION:=wlan_master@r2438-d773af
PKG_SOURCE:=wave-fw-bin-r$(PKG_VERSION)-d773af.tar.zst
PKG_SOURCE_SUBDIR:=$(PKG_NAME)-$(PKG_VERSION)
PKG_MIRROR_HASH:=cd8ed7efc78ae0db2fff744f44379e1efb94f9810aa4bce7b4e9440bb1a87369

WAVE_BIN_VERSION:=r$(PKG_VERSION)
WAVE_BIN_SUBDIR:=wave-bin-$(WAVE_BIN_VERSION)
WAVE_BIN_SOURCE:=$(WAVE_BIN_SUBDIR).tar.zst
WAVE_BIN_DIR=$(PKG_BUILD_DIR)/wave_bin

PKG_LICENSE:=MaxLinear
PKG_LICENSE_FILES:=LICENSE wave_bin/LICENSE
PKG_MAINTAINER:=John Crispin <john@phrozen.org>
PKG_FLAGS:=nonshared

include $(INCLUDE_DIR)/package.mk

define Download/wave-bin
  FILE:=$(WAVE_BIN_SOURCE)
  PROTO:=git
  URL:=https://github.com/maxlinear/wave_bin.git
  SOURCE_VERSION:=$(WAVE_BIN_VERSION)
  MIRROR_HASH:=db1bc805b2403efa1ef3b1ea8739a7b4c986d7e7cf1b674e88ad35d90b3e045a
  SUBDIR:=$(WAVE_BIN_SUBDIR)
endef

define Package/mxl-wave-firmware
  SECTION:=firmware
  CATEGORY:=Firmware
  TITLE:=MaxLinear WAV700 Wi-Fi firmware
  DEPENDS:=@TARGET_mxl
  CONFLICTS:=wireless-regdb
endef

define Package/mxl-wave-firmware/description
  Firmware, programming model, PSD, signature and regulatory files of the
  MaxLinear WAV700 Wi-Fi chip (W7_B0, file set gen7b) of UPDK 9.2.12,
  release r2438. Binary only, under the MaxLinear Software License
  Agreement. The calibration files cal_wlan0.bin, cal_wlan2.bin and
  cal_wlan4.bin are links to /tmp/wlanconfig, which the system fills at
  run time.
endef

WAVE_FW_FILES:= \
	ap_ram_gen7b_wrx_700_real_phy.bin \
	tx_sender_gen7b.bin \
	rx_handler_gen7b.bin \
	host_interface_gen7b.bin \
	fw_scd_file.scd

WAVE_SIGNATURE_FILES:= \
	fw_signed_header_gen7b.bin \
	fw_certificate_gen7b.bin \
	dut_certificate_gen7b.bin \
	psd_signed_header_gen7b.bin \
	cal_wlan0_signed_header_gen7b.bin \
	cal_wlan2_signed_header_gen7b.bin \
	cal_wlan4_signed_header_gen7b.bin

WAVE_PROGMODEL_FILES:= \
	ProgModel_gen7b_Common.bin \
	ProgModel_gen7b_DFS.bin \
	ProgModel_gen7b_Seg.bin \
	ProgModel_gen7b_TD_Ant.bin

WAVE_REGULATORY_FILES:= \
	regulatory.db \
	regulatory.db.p7s \
	regulatory.bin \
	db.txt

WAVE_CALIBRATION_FILES:= \
	cal_wlan0.bin \
	cal_wlan2.bin \
	cal_wlan4.bin

define Build/Prepare
	$(call Build/Prepare/Default)
	mkdir -p $(WAVE_BIN_DIR)
	zstdcat $(DL_DIR)/$(WAVE_BIN_SOURCE) | \
		$(TAR) -C $(WAVE_BIN_DIR) --strip-components=1 -xf -
endef

define Build/Compile
endef

define Package/mxl-wave-firmware/install
	$(INSTALL_DIR) $(1)/lib/firmware
	$(INSTALL_DATA) \
		$(addprefix $(PKG_BUILD_DIR)/fw/bin/,$(WAVE_FW_FILES)) \
		$(addprefix $(WAVE_BIN_DIR)/fw/bin/,$(WAVE_SIGNATURE_FILES)) \
		$(addprefix $(WAVE_BIN_DIR)/progmodel/bin/,$(WAVE_PROGMODEL_FILES)) \
		$(WAVE_BIN_DIR)/psd/bin/PSD.bin \
		$(addprefix $(WAVE_BIN_DIR)/regulatory/bin/,$(WAVE_REGULATORY_FILES)) \
		$(1)/lib/firmware/
	$(LN) $(addprefix ../../tmp/wlanconfig/,$(WAVE_CALIBRATION_FILES)) \
		$(1)/lib/firmware/
	$(INSTALL_DIR) $(1)/etc
	$(INSTALL_DATA) $(WAVE_BIN_DIR)/wave_components.ver $(1)/etc/
	printf 'iwlwav_firmware_tag="%s"\n' '$(PKG_SOURCE_VERSION)' \
		> $(1)/etc/iwlwav_firmware.ver
endef

$(eval $(call Download,wave-bin))
$(eval $(call BuildPackage,mxl-wave-firmware))

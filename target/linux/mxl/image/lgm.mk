# SPDX-License-Identifier: GPL-2.0-only
#
# Per-device image build blocks for the mxl/lgm subtarget.
#

define Device/mxl_mxl25641-hdk-6
  DEVICE_VENDOR := MaxLinear
  DEVICE_MODEL  := MxL25641-HDK-6
  DEVICE_DTS    := mxl25641-hdk-6
  DEVICE_PACKAGES := \
	kmod-phy-lgm-usb \
	kmod-usb-dwc3 \
	kmod-usb-dwc3-of-simple \
	kmod-usb3
endef
TARGET_DEVICES += mxl_mxl25641-hdk-6

define Device/mxl_mxl25641-hdk-6-softpath
  DEVICE_VENDOR := MaxLinear
  DEVICE_MODEL  := MxL25641-HDK-6
  DEVICE_VARIANT := software path
  DEVICE_DTS    := mxl25641-hdk-6-softpath
  DEVICE_PACKAGES := \
	ethtool \
	ip-bridge \
	kmod-dsa-mxl-lgm-gswip \
	kmod-phy-aquantia \
	kmod-phy-lgm-usb \
	kmod-phy-marvell \
	kmod-phy-marvell-10g \
	kmod-phy-maxlinear \
	kmod-phy-mxl-lgm-wan-serdes \
	kmod-phy-realtek \
	kmod-sfp \
	kmod-usb-dwc3 \
	kmod-usb-dwc3-of-simple \
	kmod-usb3 \
	rtl826x-firmware
endef
TARGET_DEVICES += mxl_mxl25641-hdk-6-softpath

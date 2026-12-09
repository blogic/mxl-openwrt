# SPDX-License-Identifier: GPL-2.0-only
#
# Per-device image build blocks for the mxl/lgm subtarget.
#

define Device/mxl_mxl25641-hdk-6
  DEVICE_VENDOR := MaxLinear
  DEVICE_MODEL  := MxL25641-HDK-6
  DEVICE_DTS    := mxl25641-hdk-6
  DEVICE_PACKAGES := \
	kmod-gre \
	kmod-gre6 \
	kmod-hwmon-mr75203 \
	kmod-ip6-tunnel \
	kmod-ipip \
	kmod-mxl-directconnect-dp \
	kmod-mxl-dpl \
	kmod-mxl-eth \
	kmod-mxl-gwdpa-dpm \
	kmod-mxl-iwlwav \
	kmod-mxl-mcast-helper \
	kmod-mxl-mib-counters \
	kmod-mxl-p34x-fwdl \
	kmod-mxl-pp-net-adapter \
	kmod-mxl-ppa-api \
	kmod-mxl-ppa-sw-accel \
	kmod-mxl-qos-tc \
	kmod-mxl-toe \
	kmod-mxl-umt \
	kmod-mxl-vpn \
	kmod-phy-aquantia \
	kmod-phy-lgm-usb \
	kmod-phy-marvell \
	kmod-phy-marvell-10g \
	kmod-phy-realtek \
	kmod-sched \
	kmod-sit \
	kmod-usb-dwc3 \
	kmod-usb-dwc3-of-simple \
	kmod-usb3 \
	mxl-hostap-ng \
	mxl-iw \
	mxl-wave-firmware \
	mxl-wifi-scripts \
	ppacmd \
	rtl826x-firmware \
	tc-tiny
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
	kmod-mxl-epu \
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

# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=mxl-pp-net-adapter
PKG_VERSION:=1.0.20
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/pp_net_adapter.git
PKG_SOURCE_VERSION:=67ea467295d98bb198f59c7ada0bd094244c2905
PKG_MIRROR_HASH:=9095aad1e823fe815d679e078c24fe1261df284a3a114546c6c2dbd9346e0a9f

PKG_LICENSE:=GPL-2.0-only
PKG_MAINTAINER:=John Crispin <john@phrozen.org>
PKG_BUILD_PARALLEL:=1
PKG_BUILD_DEPENDS:=mxl-datapath mxl-packet-learn

include $(INCLUDE_DIR)/package.mk

MXL_DATAPATH_INCLUDE:=$(STAGING_DIR)/usr/include/mxl-datapath
MXL_DATAPATH_CFLAGS:= \
	-I$(MXL_DATAPATH_INCLUDE) \
	-I$(MXL_DATAPATH_INCLUDE)/uapi \
	-include $(MXL_DATAPATH_INCLUDE)/mxl-datapath-config.h

define KernelPackage/mxl-pp-net-adapter
  SUBMENU:=Network Devices
  TITLE:=MaxLinear packet processor network adapter
  DEPENDS:=@TARGET_mxl +kmod-mxl-packet-learn +kmod-mxl-gwdpa-dpm \
	   +kmod-mxl-ppv4 +kmod-mxl-dpm-api +ppv4-firmware-lgm
  FILES:=$(PKG_BUILD_DIR)/pp_net_adapter.ko
  AUTOLOAD:=$(call AutoLoad,51,pp_net_adapter)
endef

define KernelPackage/mxl-pp-net-adapter/description
  Network adapter of the MaxLinear PPv4 packet processor
  (pp_net_adapter 1.0.20 from github.com/maxlinear). It loads the PPv4
  firmware and opens the datapath.
endef

define Build/Compile
	$(KERNEL_MAKE) M="$(PKG_BUILD_DIR)" \
		NOSTDINC_FLAGS="$(KERNEL_NOSTDINC_FLAGS) $(MXL_DATAPATH_CFLAGS)" \
		modules
endef

$(eval $(call KernelPackage,mxl-pp-net-adapter))

# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=mxl-dpl
PKG_VERSION:=1.0.32
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/dpl.git
PKG_SOURCE_VERSION:=b1de3431847546003844949b981adf01fd0d59e2
PKG_MIRROR_HASH:=9cfae78dc8380e6ec035bb109e6250f0e5b9839500319b58f8c699ac4ec991af

PKG_LICENSE:=GPL-2.0-only
PKG_LICENSE_FILES:=LICENSE
PKG_MAINTAINER:=John Crispin <john@phrozen.org>
PKG_BUILD_PARALLEL:=1
PKG_BUILD_DEPENDS:=mxl-datapath

include $(INCLUDE_DIR)/package.mk

MXL_DATAPATH_INCLUDE:=$(STAGING_DIR)/usr/include/mxl-datapath
MXL_DATAPATH_CFLAGS:= \
	-I$(MXL_DATAPATH_INCLUDE) \
	-I$(MXL_DATAPATH_INCLUDE)/uapi \
	-include $(MXL_DATAPATH_INCLUDE)/mxl-datapath-config.h

define KernelPackage/mxl-dpl
  SUBMENU:=Network Devices
  TITLE:=MaxLinear DoS protection layer
  DEPENDS:=@TARGET_mxl +kmod-mxl-ppv4 +kmod-mxl-dpm-api \
	   +kmod-mxl-packet-learn +kmod-mxl-gwdpa-dpm \
	   +kmod-mxl-pp-net-adapter
  FILES:=$(PKG_BUILD_DIR)/dpl.ko
  AUTOLOAD:=$(call AutoLoad,99,dpl)
endef

define KernelPackage/mxl-dpl/description
  DoS protection layer of the MaxLinear Lightning Mountain (LGM)
  datapath (dpl 1.0.32 from github.com/maxlinear). It builds the host
  QoS tree of the CPU ports and protects the host from packet floods.
  The PPA calls it for each WAN interface.
endef

define Build/Compile
	$(KERNEL_MAKE) M="$(PKG_BUILD_DIR)" \
		NOSTDINC_FLAGS="$(KERNEL_NOSTDINC_FLAGS) $(MXL_DATAPATH_CFLAGS)" \
		modules
endef

$(eval $(call KernelPackage,mxl-dpl))

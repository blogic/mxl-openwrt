# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=mxl-mcast-helper
PKG_VERSION:=3.4.1.19
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/mcast_helper.git
PKG_SOURCE_VERSION:=e39c8541ad1685e1fb6767d5a45cf46b33a0ffcf
PKG_MIRROR_HASH:=be315898a6554187eddbb5053230e5875373109be61af0780c62fb38d3c29f30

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

define KernelPackage/mxl-mcast-helper
  SUBMENU:=Network Devices
  TITLE:=MaxLinear multicast helper
  DEPENDS:=@TARGET_mxl +kmod-mxl-mcast-helper-reg
  FILES:=$(PKG_BUILD_DIR)/mcast_helper.ko
  AUTOLOAD:=$(call AutoLoad,99,mcast_helper)
endef

define KernelPackage/mxl-mcast-helper/description
  Multicast helper of the MaxLinear Lightning Mountain (LGM) datapath
  (mcast_helper 3.4.1.19 from github.com/maxlinear). It learns the
  multicast streams and their member hosts from the bridge and tells
  the PPA and the WLAN driver about them.
endef

define Build/Compile
	$(KERNEL_MAKE) M="$(PKG_BUILD_DIR)" \
		NOSTDINC_FLAGS="$(KERNEL_NOSTDINC_FLAGS) $(MXL_DATAPATH_CFLAGS)" \
		modules
endef

$(eval $(call KernelPackage,mxl-mcast-helper))

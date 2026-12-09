# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=mxl-directconnect-dp
PKG_VERSION:=1.5.23
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/dc_dp_drv.git
PKG_SOURCE_VERSION:=a913bf8d4952982956bd7285c0f9510113dadd6b
PKG_MIRROR_HASH:=c1cdc5b710489103d7fab6778a9d49ccb7af574e1e1687d5cdcf7b44eb5c5dff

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

MXL_DC_DP_CFLAGS:= \
	-I$(PKG_BUILD_DIR)/include \
	-DCONFIG_DIRECTCONNECT_DP_DBG \
	-DHAVE_DATAPATH_EXT_API \
	-DHAVE_DATAPATH_MULTI_PORT

define KernelPackage/mxl-mth-macdb
  SUBMENU:=Network Devices
  TITLE:=MaxLinear MAC table helper
  DEPENDS:=@TARGET_mxl +kmod-mxl-ppa-hook
  FILES:=$(PKG_BUILD_DIR)/mth/mth_macdb.ko
  AUTOLOAD:=$(call AutoLoad,57,mth_macdb)
endef

define KernelPackage/mxl-mth-macdb/description
  MAC table helper of the MaxLinear DirectConnect datapath (dc_dp_drv
  1.5.23 from github.com/maxlinear). It follows the neighbour events
  and tells its users when a station moves or leaves.
endef

define KernelPackage/mxl-directconnect-dp
  SUBMENU:=Network Devices
  TITLE:=MaxLinear DirectConnect datapath
  DEPENDS:=@TARGET_mxl +kmod-mxl-mth-macdb +kmod-mxl-soc-lgm \
	   +kmod-mxl-dpm-api +kmod-mxl-ppv4 +kmod-mxl-gwdpa-dpm \
	   +kmod-mxl-mcast-helper-reg +kmod-mxl-ppa-hook
  FILES:= \
	$(PKG_BUILD_DIR)/common/directconnect_datapath.ko \
	$(PKG_BUILD_DIR)/dc_mode/dc_mode-hw.ko
  AUTOLOAD:=$(call AutoLoad,57,directconnect_datapath dc_mode-hw)
endef

define KernelPackage/mxl-directconnect-dp/description
  DirectConnect datapath of the MaxLinear Lightning Mountain (LGM) SoC
  family (dc_dp_drv 1.5.23 from github.com/maxlinear), with the
  hardware mode for LGM. A wireless driver registers its fastpath
  interfaces with it.
endef

define Build/Compile
	$(KERNEL_MAKE) M="$(PKG_BUILD_DIR)" \
		NOSTDINC_FLAGS="$(KERNEL_NOSTDINC_FLAGS) $(MXL_DATAPATH_CFLAGS) $(MXL_DC_DP_CFLAGS)" \
		CONFIG_DIRECTCONNECT_DP=y \
		CONFIG_DIRECTCONNECT_DP_LGM=y \
		CONFIG_MTH_MACDB=y \
		modules
endef

define Build/InstallDev
	$(INSTALL_DIR) $(1)/usr/include/mxl-directconnect-dp
	$(CP) $(PKG_BUILD_DIR)/include/*.h $(1)/usr/include/mxl-directconnect-dp/
	$(CP) $(PKG_BUILD_DIR)/mth/mth_macdb.h $(1)/usr/include/mxl-directconnect-dp/
endef

$(eval $(call KernelPackage,mxl-mth-macdb))
$(eval $(call KernelPackage,mxl-directconnect-dp))

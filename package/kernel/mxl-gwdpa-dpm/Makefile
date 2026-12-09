# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=mxl-gwdpa-dpm
PKG_VERSION:=1.0.0.228.2
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/gwdpa-dpm.git
PKG_SOURCE_VERSION:=0f1b0fead33481973818f80a80b08bac245f1683
PKG_MIRROR_HASH:=09f50df0e6602756633d272c7ea8c9a232f0751811faac62c48381f0a7b21fe3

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

define KernelPackage/mxl-gwdpa-dpm
  SUBMENU:=Network Devices
  TITLE:=MaxLinear datapath manager (DPM)
  DEPENDS:=@TARGET_mxl +kmod-mxl-dpm-api +kmod-mxl-gswip +kmod-mxl-cqm \
	   +kmod-mxl-ppv4
  FILES:=$(PKG_BUILD_DIR)/gwdpa-dpm.ko
  AUTOLOAD:=$(call AutoLoad,56,gwdpa-dpm)
endef

define KernelPackage/mxl-gwdpa-dpm/description
  Datapath manager of the MaxLinear Lightning Mountain (LGM) SoC family
  (gwdpa-dpm 1.0.0.228.2 from github.com/maxlinear). It connects the
  network devices to CQM, the GSWIP switch and the PPv4 QoS engine.
endef

define Build/Compile
	$(KERNEL_MAKE) M="$(PKG_BUILD_DIR)" \
		NOSTDINC_FLAGS="$(KERNEL_NOSTDINC_FLAGS) $(MXL_DATAPATH_CFLAGS)" \
		CONFIG_DPM_DATAPATH=m \
		modules
endef

$(eval $(call KernelPackage,mxl-gwdpa-dpm))

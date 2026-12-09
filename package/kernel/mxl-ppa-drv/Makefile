# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=mxl-ppa-drv
PKG_VERSION:=4.2.3.121.7
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/ppa_drv.git
PKG_SOURCE_VERSION:=4c1b4a57f747a20ed4ba21c312370c8463b4fd83
PKG_MIRROR_HASH:=01eba1b30e1176434ff80ef30bd50f5633ff3e9b6bafe422bfd1bee9aacb26a6

PKG_LICENSE:=GPL-2.0-only OR BSD-2-Clause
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

MXL_PPA_CFLAGS:=-DWMM_QOS_CONFIG=1

define KernelPackage/mxl-ppa-drv/Default
  SUBMENU:=Network Devices
  DEPENDS:=@TARGET_mxl
endef

define KernelPackage/mxl-ppa-stack-al
  $(call KernelPackage/mxl-ppa-drv/Default)
  TITLE:=MaxLinear PPA stack adaptation layer
  DEPENDS+=+kmod-nf-conntrack +kmod-mxl-ppa-hook +kmod-mxl-dpm-api \
	   +kmod-gre +kmod-gre6 +kmod-ip6-tunnel +kmod-sit
  FILES:=$(PKG_BUILD_DIR)/src/ppa_api/ppa_drv_stack_al.ko
  AUTOLOAD:=$(call AutoLoad,99,ppa_drv_stack_al)
endef

define KernelPackage/mxl-ppa-stack-al/description
  Stack adaptation layer of the MaxLinear Protocol Processing
  Accelerator (ppa_drv 4.2.3.121.7 from github.com/maxlinear): the access
  of the PPA to the network stack of the kernel.
endef

define KernelPackage/mxl-ppa-lgm-hal
  $(call KernelPackage/mxl-ppa-drv/Default)
  TITLE:=MaxLinear PPA hardware abstraction for LGM
  DEPENDS+=+kmod-mxl-ppa-stack-al +kmod-mxl-ppa-hook +kmod-mxl-ppv4 \
	   +kmod-mxl-dpm-api +kmod-mxl-gwdpa-dpm +kmod-mxl-packet-learn \
	   +kmod-mxl-pp-net-adapter +kmod-mxl-toe
  FILES:=$(PKG_BUILD_DIR)/src/platform/lgm/lgm_pp_hal_drv.ko
  AUTOLOAD:=$(call AutoLoad,99,lgm_pp_hal_drv)
endef

define KernelPackage/mxl-ppa-lgm-hal/description
  Hardware abstraction of the MaxLinear PPA for the Lightning Mountain
  (LGM) packet processor, with the hardware litepath and the LRO part
  for the TCP offload engine. It creates the sessions in the packet
  processor.
endef

define KernelPackage/mxl-ppa-api
  $(call KernelPackage/mxl-ppa-drv/Default)
  TITLE:=MaxLinear PPA
  DEPENDS+=+kmod-mxl-ppa-stack-al +kmod-mxl-ppa-lgm-hal \
	   +kmod-mxl-ppa-hook +kmod-mxl-mcast-helper-reg +kmod-mxl-ppv4 \
	   +kmod-mxl-dpm-api +kmod-mxl-gswip +kmod-mxl-gwdpa-dpm \
	   +kmod-mxl-packet-learn +kmod-mxl-qos-tc +kmod-mxl-dpl
  FILES:=$(PKG_BUILD_DIR)/src/ppa_api/ppa_api.ko
  AUTOLOAD:=$(call AutoLoad,99,ppa_api)
endef

define KernelPackage/mxl-ppa-api/description
  Session and interface management of the MaxLinear Protocol
  Processing Accelerator. It learns the flows from the packet parser
  and offloads them through the hardware abstraction. The ppacmd tool
  controls it.
endef

define KernelPackage/mxl-ppa-sw-accel
  $(call KernelPackage/mxl-ppa-drv/Default)
  TITLE:=MaxLinear PPA software acceleration
  DEPENDS+=+kmod-mxl-ppa-api
  FILES:=$(PKG_BUILD_DIR)/src/ppa_api/ppa_api_sw_accel_mod.ko
  AUTOLOAD:=$(call AutoLoad,99,ppa_api_sw_accel_mod)
endef

define KernelPackage/mxl-ppa-sw-accel/description
  Software fastpath and litepath of the MaxLinear Protocol Processing
  Accelerator.
endef

define Build/Compile
	$(KERNEL_MAKE) M="$(PKG_BUILD_DIR)/src" \
		NOSTDINC_FLAGS="$(KERNEL_NOSTDINC_FLAGS) $(MXL_DATAPATH_CFLAGS) $(MXL_PPA_CFLAGS)" \
		CONFIG_PPA_ACCEL=m \
		CONFIG_QOS_TC=m \
		CONFIG_LGM_TOE=m \
		modules
endef

$(eval $(call KernelPackage,mxl-ppa-stack-al))
$(eval $(call KernelPackage,mxl-ppa-lgm-hal))
$(eval $(call KernelPackage,mxl-ppa-api))
$(eval $(call KernelPackage,mxl-ppa-sw-accel))

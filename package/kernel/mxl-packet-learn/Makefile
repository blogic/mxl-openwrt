# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=mxl-packet-learn
PKG_VERSION:=1.0.37
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/packet_learn.git
PKG_SOURCE_VERSION:=2d62161e8a74529098913f1b6859f0a1a3bae8ec
PKG_MIRROR_HASH:=0d5992d3c009ac106317e318ae34e3d8f519348c6866f2218ea2efd7d4dbb354

PKG_LICENSE:=GPL-2.0-only
PKG_MAINTAINER:=John Crispin <john@phrozen.org>
PKG_BUILD_PARALLEL:=1
PKG_BUILD_DEPENDS:=mxl-datapath

include $(INCLUDE_DIR)/package.mk

MXL_DATAPATH_INCLUDE:=$(STAGING_DIR)/usr/include/mxl-datapath
MXL_DATAPATH_CFLAGS:= \
	-I$(MXL_DATAPATH_INCLUDE) \
	-I$(MXL_DATAPATH_INCLUDE)/uapi \
	-include $(MXL_DATAPATH_INCLUDE)/mxl-datapath-config.h

define KernelPackage/mxl-packet-learn
  SUBMENU:=Network Devices
  TITLE:=MaxLinear packet parser (learning)
  DEPENDS:=@TARGET_mxl +kmod-l2tp +kmod-mxl-soc-lgm
  FILES:=$(PKG_BUILD_DIR)/learning.ko
  AUTOLOAD:=$(call AutoLoad,50,learning)
endef

define KernelPackage/mxl-packet-learn/description
  Packet parser of the MaxLinear Lightning Mountain (LGM) datapath
  (packet_learn 1.0.37 from github.com/maxlinear). It parses the
  headers of received and transmitted frames for the session learning.
endef

define Build/Compile
	$(KERNEL_MAKE) M="$(PKG_BUILD_DIR)" \
		NOSTDINC_FLAGS="$(KERNEL_NOSTDINC_FLAGS) $(MXL_DATAPATH_CFLAGS)" \
		modules
endef

$(eval $(call KernelPackage,mxl-packet-learn))

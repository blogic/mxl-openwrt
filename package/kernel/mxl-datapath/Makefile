# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=mxl-datapath
PKG_VERSION:=9.2.12
PKG_RELEASE:=1

PKG_SOURCE_PROTO:=git
PKG_SOURCE_URL:=https://github.com/maxlinear/linux.git
PKG_SOURCE_VERSION:=423ea5e03946349450a0de9ac4eef976883cc69f
PKG_MIRROR_HASH:=d52e77500b495e442babdaa2584874ef389a04cb26dcfa287d84a76bd4111ea7

PKG_LICENSE:=GPL-2.0-only
PKG_MAINTAINER:=John Crispin <john@phrozen.org>
PKG_BUILD_PARALLEL:=1

include $(INCLUDE_DIR)/package.mk


define KernelPackage/mxl-datapath/Default
  SUBMENU:=Network Devices
  DEPENDS:=@TARGET_mxl
endef

define KernelPackage/mxl-soc-lgm
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear Lightning Mountain SoC helpers
  FILES:= \
	$(PKG_BUILD_DIR)/drivers/soc/mxl/mxl_skb_ext.ko \
	$(PKG_BUILD_DIR)/drivers/soc/mxl/lgm_fw_download.ko
  AUTOLOAD:=$(call AutoLoad,40,mxl_skb_ext lgm_fw_download)
endef

define KernelPackage/mxl-soc-lgm/description
  SoC helpers of the MaxLinear Lightning Mountain (LGM) datapath: the
  skb extension and the firmware download into the protected memory
  pool.
endef

define KernelPackage/mxl-mcpy
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear Lightning Mountain memory copy engine
  FILES:=$(PKG_BUILD_DIR)/drivers/dma/lgm/mcpy.ko
  AUTOLOAD:=$(call AutoLoad,40,mcpy)
endef

define KernelPackage/mxl-mcpy/description
  Hardware memory copy engine of the MaxLinear Lightning Mountain (LGM)
  SoC family. CQM uses it to copy frame buffers.
endef

define KernelPackage/mxl-epu
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear Lightning Mountain EPU and ADP level
  FILES:= \
	$(PKG_BUILD_DIR)/drivers/platform/x86/mxl_epu.ko \
	$(PKG_BUILD_DIR)/drivers/misc/intel_adp_reset.ko
  AUTOLOAD:=$(call AutoLoad,39,mxl_epu intel_adp_reset)
endef

define KernelPackage/mxl-epu/description
  Energy processing unit (EPU) of the MaxLinear Lightning Mountain
  (LGM) SoC family, and the driver that sets the frequency level of
  the datapath cluster (ADP) to high before the datapath drivers load.
  The EPU driver gives the sysfs files of the ADP level and reports a
  new level to the packet processor.
endef

define KernelPackage/mxl-ppv4
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear PPv4 packet processor
  DEPENDS+=+kmod-mxl-soc-lgm +kmod-mxl-epu
  FILES:=$(PKG_BUILD_DIR)/drivers/net/ppv4/pp_drv.ko
  AUTOLOAD:=$(call AutoLoad,41,pp_drv)
endef

define KernelPackage/mxl-ppv4/description
  PPv4 packet processor of the MaxLinear Lightning Mountain (LGM) SoC
  family: buffer manager, QoS engine and session manager, with the
  cuckoo hash library.
endef

define KernelPackage/mxl-dpm-api
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear datapath API
  FILES:= \
	$(PKG_BUILD_DIR)/drivers/net/datapath/dpm/datapath_api_fn.ko \
	$(PKG_BUILD_DIR)/drivers/net/datapath/dpm/datapath_api_others.ko \
	$(PKG_BUILD_DIR)/drivers/net/datapath/qos_notify/qos_notifier_main.ko \
	$(PKG_BUILD_DIR)/drivers/net/datapath/directpath/directpath_hook.ko \
	$(PKG_BUILD_DIR)/drivers/net/datapath/datapath_wa/dp_tx_hook.ko
  AUTOLOAD:=$(call AutoLoad,42,datapath_api_fn datapath_api_others qos_notifier_main directpath_hook dp_tx_hook)
endef

define KernelPackage/mxl-dpm-api/description
  Datapath API of the MaxLinear Lightning Mountain (LGM) SoC family.
  The drivers call it, and the datapath manager (gwdpa-dpm) provides
  the functions behind it. It includes the QoS event notifier, the
  directpath hooks and the UDP checksum transmit hook.
endef

define KernelPackage/mxl-gswip
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear GSWIP 3.2 switch
  FILES:=$(PKG_BUILD_DIR)/drivers/net/datapath/gswip/mxl_gswip.ko
  AUTOLOAD:=$(call AutoLoad,43,mxl_gswip)
endef

define KernelPackage/mxl-gswip/description
  GSWIP 3.2 switch of the MaxLinear Lightning Mountain (LGM) SoC
  family: the device driver, the switch core and the MAC driver.
endef

define KernelPackage/mxl-cqm
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear CQM queue and buffer manager
  DEPENDS+=+kmod-mxl-ppv4 +kmod-mxl-dpm-api +kmod-mxl-gswip +kmod-mxl-mcpy
  FILES:=$(PKG_BUILD_DIR)/drivers/net/datapath/cqm/mxl_cqm.ko
  AUTOLOAD:=$(call AutoLoad,44,mxl_cqm)
endef

define KernelPackage/mxl-cqm/description
  CQM queue and buffer manager of the MaxLinear Lightning Mountain
  (LGM) SoC family. It is the CPU port of the datapath.
endef

define KernelPackage/mxl-umt
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear user message transfer
  DEPENDS+=+kmod-mxl-dpm-api
  FILES:=$(PKG_BUILD_DIR)/drivers/net/datapath/umt/umt.ko
  AUTOLOAD:=$(call AutoLoad,45,umt)
endef

define KernelPackage/mxl-umt/description
  User message transfer (UMT) driver of the MaxLinear Lightning
  Mountain (LGM) SoC family.
endef

define KernelPackage/mxl-mib-counters
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear datapath MIB counters
  DEPENDS+=+kmod-mxl-dpm-api +kmod-mxl-gswip
  FILES:=$(PKG_BUILD_DIR)/drivers/net/datapath/mib_counters/dp_mib_counters.ko
  AUTOLOAD:=$(call AutoLoad,46,dp_mib_counters)
endef

define KernelPackage/mxl-mib-counters/description
  MIB counters of the MaxLinear Lightning Mountain (LGM) datapath with
  overflow handling, for the ethtool statistics.
endef

define KernelPackage/mxl-wan-xpcs-phy
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear Lightning Mountain WAN XPCS PHY
  FILES:=$(PKG_BUILD_DIR)/drivers/phy/intel/phy-wan-xpcs.ko
  AUTOLOAD:=$(call AutoLoad,93,phy-wan-xpcs)
endef

define KernelPackage/mxl-wan-xpcs-phy/description
  SerDes PHY of the WAN XPCS of the MaxLinear Lightning Mountain (LGM)
  SoC family.
endef

define KernelPackage/mxl-xpcs
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear Lightning Mountain XPCS
  DEPENDS+=+kmod-mxl-wan-xpcs-phy
  FILES:=$(PKG_BUILD_DIR)/drivers/net/datapath/xpcs/mxl_xpcs.ko
  AUTOLOAD:=$(call AutoLoad,94,mxl_xpcs)
endef

define KernelPackage/mxl-xpcs/description
  Synopsys XPCS of the MaxLinear Lightning Mountain (LGM) SoC family
  for the SerDes Ethernet ports.
endef

define KernelPackage/mxl-p34x-fwdl
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear P34x quad GPHY set-up
  DEPENDS+=+kmod-mxl-xpcs +kmod-phy-maxlinear +kmod-hwmon-core \
	   +mxl-gphy-fw-lgm
  FILES:=$(PKG_BUILD_DIR)/drivers/net/datapath/p34x/p34x_phy_fwdl.ko
  AUTOLOAD:=$(call AutoLoad,94,p34x_phy_fwdl)
endef

define KernelPackage/mxl-p34x-fwdl/description
  Firmware download, PTP and LAN XPCS set-up for the P34x quad GPHY of
  the MaxLinear Lightning Mountain (LGM) SoC family.
endef

define KernelPackage/mxl-eth
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear Lightning Mountain Ethernet
  DEPENDS+=+kmod-phylink +kmod-sfp +kmod-mxl-xpcs +kmod-mxl-dpm-api \
	   +kmod-mxl-gswip
  FILES:=$(PKG_BUILD_DIR)/drivers/net/ethernet/mxl/mxl_eth_drv.ko
  AUTOLOAD:=$(call AutoLoad,98,mxl_eth_drv)
endef

define KernelPackage/mxl-eth/description
  Ethernet network devices of the MaxLinear Lightning Mountain (LGM)
  SoC family. The frames go through the datapath manager, CQM and the
  GSWIP switch.
endef

define KernelPackage/mxl-mcast-helper-reg
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear multicast helper registration
  FILES:=$(PKG_BUILD_DIR)/net/mcast_helper/mcast_helper_reg.ko
  AUTOLOAD:=$(call AutoLoad,45,mcast_helper_reg)
endef

define KernelPackage/mxl-mcast-helper-reg/description
  Registration interface of the MaxLinear multicast helper. The PPA
  and the DirectConnect datapath register their callbacks for
  multicast streams with it.
endef

define KernelPackage/mxl-ppa-hook
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear PPA hook layer
  DEPENDS+=+kmod-nf-conntrack +kmod-mxl-soc-lgm
  FILES:=$(PKG_BUILD_DIR)/drivers/net/ppa/mxl_ppa_hook.ko
  AUTOLOAD:=$(call AutoLoad,45,mxl_ppa_hook)
endef

define KernelPackage/mxl-ppa-hook/description
  Hook layer of the MaxLinear Protocol Processing Accelerator (PPA):
  the hook pointers between the PPA modules, the wrappers of the
  hardware abstraction and the netfilter hooks of the PPA. The
  MaxLinear kernel has this code built in.
endef

define KernelPackage/mxl-qos-tc
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear QoS tc offload
  DEPENDS+=+kmod-mxl-dpm-api +kmod-mxl-gswip \
	   +kmod-sched-core +kmod-sched-act-colmark \
	   +kmod-sched-act-police +kmod-sched-act-vlan +kmod-sched-drr \
	   +kmod-sched-flower +kmod-sched-prio +kmod-sched-red
  FILES:=$(PKG_BUILD_DIR)/drivers/net/datapath/qos_tc/qos_tc.ko
  AUTOLOAD:=$(call AutoLoad,99,qos_tc)
endef

define KernelPackage/mxl-qos-tc/description
  tc offload driver of the MaxLinear Lightning Mountain (LGM)
  datapath. It maps the qdiscs, classifiers and actions of tc to the
  queues and schedulers of the packet processor and to the switch.
endef

define KernelPackage/mxl-toe
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear TCP offload engine
  DEPENDS+=+kmod-mxl-cqm +kmod-mxl-dpm-api
  FILES:=$(PKG_BUILD_DIR)/drivers/net/datapath/toe/toe.ko
  AUTOLOAD:=$(call AutoLoad,90,toe)
endef

define KernelPackage/mxl-toe/description
  TCP offload engine of the MaxLinear Lightning Mountain (LGM) SoC
  family: TCP segmentation offload and large receive offload in
  hardware.
endef

define KernelPackage/mxl-vpn
  $(call KernelPackage/mxl-datapath/Default)
  TITLE:=MaxLinear VPN firmware driver
  DEPENDS+=+kmod-mxl-soc-lgm +kmod-mxl-dpm-api +kmod-mxl-cqm \
	   +kmod-mxl-umt +kmod-mxl-ppa-hook +mxl-vpn-firmware
  FILES:=$(PKG_BUILD_DIR)/drivers/net/datapath/vpn/mxl_vpn.ko
  AUTOLOAD:=$(call AutoLoad,90,mxl_vpn)
endef

define KernelPackage/mxl-vpn/description
  Driver of the VPN firmware on the ARC EM6 core of the MaxLinear
  Lightning Mountain (LGM) SoC family. The firmware sends the UMT
  counters to DirectConnect devices on the B-step SoC. With
  CONFIG_XFRM_OFFLOAD in the kernel the driver also offloads IPsec
  states to the firmware and the EIP197 engine.
endef

define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
	sed 's|^|$(PKG_SOURCE_SUBDIR)/|' ./files/vendor-files > \
		$(PKG_BUILD_DIR)/.vendor-files
	$(DECOMPRESS_CMD) $(TAR) -C $(PKG_BUILD_DIR) --strip-components=1 \
		-xf - -T $(PKG_BUILD_DIR)/.vendor-files
	$(Build/Patch)
	$(CP) ./files/Kbuild $(PKG_BUILD_DIR)/Kbuild
	$(CP) ./files/mxl-datapath-config.h $(PKG_BUILD_DIR)/include/
endef

define Build/Compile
	$(KERNEL_MAKE) M="$(PKG_BUILD_DIR)" modules
endef

define Build/InstallDev
	$(INSTALL_DIR) $(1)/usr/include/mxl-datapath
	$(CP) $(PKG_BUILD_DIR)/include/* $(1)/usr/include/mxl-datapath/
endef

$(eval $(call KernelPackage,mxl-soc-lgm))
$(eval $(call KernelPackage,mxl-mcpy))
$(eval $(call KernelPackage,mxl-epu))
$(eval $(call KernelPackage,mxl-ppv4))
$(eval $(call KernelPackage,mxl-dpm-api))
$(eval $(call KernelPackage,mxl-gswip))
$(eval $(call KernelPackage,mxl-cqm))
$(eval $(call KernelPackage,mxl-umt))
$(eval $(call KernelPackage,mxl-mib-counters))
$(eval $(call KernelPackage,mxl-wan-xpcs-phy))
$(eval $(call KernelPackage,mxl-xpcs))
$(eval $(call KernelPackage,mxl-p34x-fwdl))
$(eval $(call KernelPackage,mxl-eth))
$(eval $(call KernelPackage,mxl-mcast-helper-reg))
$(eval $(call KernelPackage,mxl-ppa-hook))
$(eval $(call KernelPackage,mxl-qos-tc))
$(eval $(call KernelPackage,mxl-toe))
$(eval $(call KernelPackage,mxl-vpn))

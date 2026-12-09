# SPDX-License-Identifier: GPL-2.0-only

define KernelPackage/dsa-tag-mxl-pmac
  SUBMENU:=$(NETWORK_DEVICES_MENU)
  TITLE:=DSA tag driver of the MaxLinear GSWIP 3.2 PMAC CPU port
  HIDDEN:=1
  DEPENDS:=@TARGET_mxl +kmod-dsa
  KCONFIG:=CONFIG_NET_DSA_TAG_MXL_PMAC
  FILES:=$(LINUX_DIR)/net/dsa/tag_mxl_pmac.ko
  AUTOLOAD:=$(call AutoLoad,30,tag_mxl_pmac)
endef

define KernelPackage/dsa-tag-mxl-pmac/description
  DSA tag driver of the CPU port of the GSWIP 3.2 Ethernet switch of the
  MaxLinear Lightning Mountain (LGM) SoC family. The tag carries the
  egress port to the mxl-lgm-eth driver, which writes it into the DMA
  descriptor.
endef

$(eval $(call KernelPackage,dsa-tag-mxl-pmac))

define KernelPackage/phy-lgm-usb
  SUBMENU:=$(USB_MENU)
  TITLE:=MaxLinear Lightning Mountain USB PHY
  DEPENDS:=@TARGET_mxl
  KCONFIG:= \
	CONFIG_USB_PHY=y \
	CONFIG_USB_LGM_PHY
  FILES:=$(LINUX_DIR)/drivers/phy/phy-lgm-usb.ko
  AUTOLOAD:=$(call AutoLoad,52,phy-lgm-usb,1)
endef

define KernelPackage/phy-lgm-usb/description
  USB 2.0 and USB 3.x PHY of the Intel / MaxLinear Lightning
  Mountain (LGM) SoC family, used by the DWC3 controller.
endef

$(eval $(call KernelPackage,phy-lgm-usb))
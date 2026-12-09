# SPDX-License-Identifier: GPL-2.0-only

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
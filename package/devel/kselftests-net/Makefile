# SPDX-License-Identifier: GPL-2.0-only

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=kselftests-net
PKG_VERSION:=$(LINUX_VERSION)
PKG_RELEASE:=1
PKG_LICENSE:=GPL-2.0-only
PKG_MAINTAINER:=John Crispin <john@phrozen.org>

PKG_FLAGS:=nonshared

include $(INCLUDE_DIR)/package.mk

define Package/kselftests-net
  SECTION:=devel
  CATEGORY:=Development
  DEPENDS:= @!IN_SDK \
	+bash +coreutils-timeout +dc +ethtool-full +ip-bridge +ip-full \
	+iputils-arping +iputils-ping +jq +mausezahn +ncat +net-mtools \
	+perl +perlbase-io +tc-full \
	+kmod-macvlan +kmod-sched-act-vlan +kmod-sched-core \
	+kmod-sched-flower +kmod-veth +kmod-vrf
  TITLE:=Linux Kernel Selftests (DSA and forwarding)
  URL:=https://www.kernel.org
endef

define Package/kselftests-net/description
  The kernel selftests drivers/net/dsa and net/forwarding with the
  library scripts they source. Installed in /usr/libexec/kselftests-net.
  The tests use the ports in net/forwarding/forwarding.config:
  p1 is cabled to p2, p3 to p4.
endef

KSELFTEST_TARGETS:=drivers/net/dsa net/forwarding

define Build/Compile
	+$(MAKE) -C $(LINUX_DIR)/tools/testing/selftests \
		ARCH="$(LINUX_KARCH)" \
		CROSS_COMPILE="$(TARGET_CROSS)" \
		O="$(PKG_BUILD_DIR)/build" \
		TARGETS="$(KSELFTEST_TARGETS)" \
		INSTALL_PATH="$(PKG_BUILD_DIR)/install" \
		install
	$(call PatchDir,$(PKG_BUILD_DIR)/install,./patches-install,)
endef

define Package/kselftests-net/install
	$(INSTALL_DIR) $(1)/usr/libexec/$(PKG_NAME)
	$(CP) $(PKG_BUILD_DIR)/install/. $(1)/usr/libexec/$(PKG_NAME)/
	$(INSTALL_DATA) ./files/forwarding.config \
		$(1)/usr/libexec/$(PKG_NAME)/net/forwarding/forwarding.config
	$(INSTALL_DIR) $(1)/usr/sbin
	$(INSTALL_BIN) ./files/kselftest-net-prepare $(1)/usr/sbin/
endef

$(eval $(call BuildPackage,kselftests-net))

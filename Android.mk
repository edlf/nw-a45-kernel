#
# Copyright (C) 2009-2011 The Android-x86 Open Source Project
# Copyright (C) 2015-2017 MediaTek Inc.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
ifneq ($(strip $(TARGET_NO_KERNEL)),true)
ifeq ($(KERNELRELEASE),kernel)
KERNEL_DIR := $(call my-dir)
ROOTDIR := $(abspath $(TOP))

ifndef INSTALLED_KERNEL_TARGET
INSTALLED_KERNEL_TARGET := $(PRODUCT_OUT)/kernel
endif
KERNEL_OUT := $(TARGET_OUT_INTERMEDIATES)/KERNEL_OBJ
ifeq ($(TARGET_ARCH),arm)
TARGET_PREBUILT_KERNEL := $(KERNEL_OUT)/arch/arm/boot/zImage
endif
ifeq ($(TARGET_ARCH),arm64)
TARGET_PREBUILT_KERNEL := $(KERNEL_OUT)/arch/arm64/boot/Image
endif

TARGET_PREBUILT_KERNEL_BIN := $(KERNEL_OUT)/arch/$(TARGET_ARCH)/boot/zImage.bin
TARGET_KERNEL_CONFIG := $(KERNEL_OUT)/.config
KERNEL_MODULES_BUILT := $(KERNEL_OUT)/.kernel_modules_built
KERNEL_HEADERS_INSTALL := $(KERNEL_OUT)/usr
KERNEL_MODULES_OUT := $(TARGET_OUT)/lib/modules
KERNEL_MODULES_SYMBOLS_OUT := $(PRODUCT_OUT)/symbols/system/lib/modules

ifneq ($(TARGET_BUILD_VARIANT),user)
KERNEL_DEFCONFIG ?= $(TARGET_DEVICE)_debug_defconfig
else
KERNEL_DEFCONFIG ?= $(TARGET_DEVICE)_defconfig
endif

KERNEL_DEFCONFIG_PATH_NAME := $(KERNEL_DIR)/arch/$(TARGET_ARCH)/configs/$(KERNEL_DEFCONFIG)

ifeq ($(KERNEL_CROSS_COMPILE),)
ifeq ($(TARGET_ARCH),arm)
KERNEL_CROSS_COMPILE := $(abspath $(TOPDIR)prebuilts/gcc/$(HOST_PREBUILT_TAG)/arm/arm-eabi-$(TARGET_GCC_VERSION)/bin/arm-eabi-)
endif
ifeq ($(TARGET_ARCH),arm64)
KERNEL_CROSS_COMPILE := $(abspath $(TARGET_TOOLS_PREFIX))
endif
endif

KERNEL_MAKEFLAGS := -C $(KERNEL_DIR) O=$(ROOTDIR)/$(KERNEL_OUT) ARCH=$(TARGET_ARCH) CROSS_COMPILE=$(KERNEL_CROSS_COMPILE)
ifneq ($(strip $(SHOW_COMMANDS)),)
KERNEL_MAKEFLAGS += V=1
endif
ifneq ($(CC_WRAPPER),)
ifneq ($(filter /%,$(CC_WRAPPER)),)
KERNEL_MAKEFLAGS += CC_WRAPPER=$(CC_WRAPPER)
else
KERNEL_MAKEFLAGS += CC_WRAPPER=$(ROOTDIR)/$(CC_WRAPPER)
endif
endif

# install kernel header before building android
header_install := $(shell mkdir -p $(ROOTDIR)/$(KERNEL_OUT) && make $(KERNEL_MAKEFLAGS) headers_install)

define mv-modules
mdpath=`find $(1) -type f -name modules.dep`;\
if [ "$$mdpath" != "" ];then\
mpath=`dirname $$mdpath`;\
ko=`find $$mpath/kernel -type f -name *.ko`;\
for i in $$ko; do mv $$i $(1)/; done;\
fi
endef



define clean-module-folder
rm -rf $(1)/lib
endef

$(KERNEL_OUT):
	mkdir -p $@

$(KERNEL_MODULES_OUT):
	mkdir -p $@

.PHONY: kernel kernel-defconfig kernel-menuconfig kernel-modules clean-kernel
kernel-menuconfig: | $(KERNEL_OUT)
	$(MAKE) $(KERNEL_MAKEFLAGS) menuconfig

kernel-savedefconfig: | $(KERNEL_OUT)
	$(MAKE) $(KERNEL_MAKEFLAGS) savedefconfig
	cp $(KERNEL_OUT)/defconfig $(KERNEL_DIR)/arch/$(TARGET_ARCH)/configs/$(KERNEL_DEFCONFIG)

kernel: $(INSTALLED_KERNEL_TARGET)

kernel-defconfig: $(TARGET_KERNEL_CONFIG)

$(TARGET_KERNEL_CONFIG): $(KERNEL_DEFCONFIG_PATH_NAME) | $(KERNEL_OUT)
	$(MAKE) $(KERNEL_MAKEFLAGS) $(KERNEL_DEFCONFIG)
	$(MAKE) $(KERNEL_MAKEFLAGS) oldconfig

$(KERNEL_HEADERS_INSTALL): $(TARGET_KERNEL_CONFIG) | $(KERNEL_OUT)
	$(MAKE) $(KERNEL_MAKEFLAGS) headers_install

$(TARGET_PREBUILT_KERNEL): ptgen $(TARGET_KERNEL_CONFIG) FORCE | $(KERNEL_OUT)
	$(MAKE) $(KERNEL_MAKEFLAGS)
$(TARGET_PREBUILT_KERNEL_BIN): $(TARGET_PREBUILT_KERNEL) | $(HOST_OUT_EXECUTABLES)/mkimage
	$(HOST_OUT_EXECUTABLES)/mkimage $< KERNEL 0xffffffff > $@ 	

kernel-modules: $(KERNEL_MODULES_BUILT)

$(KERNEL_MODULES_BUILT): $(TARGET_PREBUILT_KERNEL_BIN) | $(KERNEL_MODULES_OUT)
	$(MAKE) $(KERNEL_MAKEFLAGS) modules
	$(MAKE) $(KERNEL_MAKEFLAGS) INSTALL_MOD_PATH=$(ROOTDIR)/$(KERNEL_MODULES_SYMBOLS_OUT) modules_install
	$(call mv-modules,$(ROOTDIR)/$(KERNEL_MODULES_SYMBOLS_OUT))
	$(call clean-module-folder,$(ROOTDIR)/$(KERNEL_MODULES_SYMBOLS_OUT))
	$(MAKE) $(KERNEL_MAKEFLAGS) INSTALL_MOD_PATH=$(ROOTDIR)/$(KERNEL_MODULES_OUT) INSTALL_MOD_STRIP=1 modules_install
	$(call mv-modules,$(ROOTDIR)/$(KERNEL_MODULES_OUT))
	$(call clean-module-folder,$(ROOTDIR)/$(KERNEL_MODULES_OUT))
	touch $@

$(INSTALLED_KERNEL_TARGET): $(KERNEL_MODULES_BUILT)
$(INSTALLED_KERNEL_TARGET): $(TARGET_PREBUILT_KERNEL_BIN) | $(ACP)
	$(copy-file-to-target)	
#QW }
#QW {
#$(INSTALLED_KERNEL_TARGET): $(TARGET_PREBUILT_KERNEL) | $(ACP)
#	$(copy-file-to-target)
#QW }

#droidcore all_modules systemimage: kernel-modules
ifeq ($(BUILD_CAST_AUDIO),true)
ifeq ($(TARGET_PRODUCT),full_BBDMP2_linux)
FULL_SYSTEMIMAGE_DEPS += kernel-modules
else
ifeq ($(TARGET_PRODUCT),full_BBDMP3_linux)
FULL_SYSTEMIMAGE_DEPS += kernel-modules
else
ifeq ($(TARGET_PRODUCT),full_BBDMP4_linux)
FULL_SYSTEMIMAGE_DEPS += kernel-modules
else
ifeq ($(TARGET_PRODUCT),full_BBDMP5_linux)
FULL_SYSTEMIMAGE_DEPS += kernel-modules
else
ifeq ($(TARGET_PRODUCT),full_BBBAR1_linux)
ifeq ($(strip $(TARGET_MODEL)), SOZ_2040)
FULL_SYSTEMIMAGE_DEPS += kernel-modules
else
FULL_SYSTEMIMAGE_DEPS += backports kernel-modules
endif
else
FULL_SYSTEMIMAGE_DEPS += backports kernel-modules
endif
endif
endif
endif
endif
endif

clean-kernel:
	@rm -rf $(KERNEL_OUT)
	@rm -rf $(KERNEL_MODULES_OUT)

endif #KERNELRELEASE
endif #TARGET_NO_KERNEL

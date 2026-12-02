export THEOS_PACKAGE_SCHEME = rootless
export ARCHS = arm64e
export TARGET := iphone:clang:16.5:15.0

include $(THEOS)/makefiles/common.mk

TOOL_NAME = hapticdiagscan
hapticdiagscan_FILES = scan.m
hapticdiagscan_FRAMEWORKS = Foundation
hapticdiagscan_INSTALL_PATH = /usr/bin

include $(THEOS_MAKE_PATH)/tool.mk
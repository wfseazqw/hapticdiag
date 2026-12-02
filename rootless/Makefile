export THEOS_PACKAGE_SCHEME = rootless
export ARCHS = arm64e
export TARGET := iphone:clang:16.5:15.0
INSTALL_TARGET_PROCESSES = SpringBoard

include $(THEOS)/makefiles/common.mk

TWEAK_NAME = HapticDiagXR
HapticDiagXR_FILES = HapticDiag.x
HapticDiagXR_FRAMEWORKS = UIKit Foundation CoreHaptics AudioToolbox
HapticDiagXR_INSTALL_PATH = /Library/MobileSubstrate/DynamicLibraries

include $(THEOS_MAKE_PATH)/tweak.mk

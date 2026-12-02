export THEOS_PACKAGE_SCHEME = roothide
export ARCHS = arm64e
export TARGET := iphone:clang:16.5:15.0
INSTALL_TARGET_PROCESSES = SpringBoard

include $(THEOS)/makefiles/common.mk

TWEAK_NAME = HapticDiag
HapticDiag_FILES = HapticDiag.x
HapticDiag_FRAMEWORKS = UIKit Foundation CoreHaptics AudioToolbox
HapticDiag_INSTALL_PATH = /usr/lib/TweakInject

include $(THEOS_MAKE_PATH)/tweak.mk


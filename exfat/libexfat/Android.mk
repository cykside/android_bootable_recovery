LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)

# Synced with relan/exfat master (a3ce7891c6: v1.4.0 + post-release fixes).
# Upstream master takes configuration from compiler flags (see upstream
# Android.bp) instead of including config.h. FUSE_USE_VERSION must match
# libfusetwrp (FUSE 2.6) across all exFAT modules to keep ABI/layouts identical.
LOCAL_MODULE := libexfat_twrp
LOCAL_MODULE_TAGS := optional
LOCAL_CFLAGS = -D_FILE_OFFSET_BITS=64 \
	-DPACKAGE=\"exfat\" \
	-DVERSION=\"1.4.0\" \
	-DFUSE_USE_VERSION=26 \
	-Wno-sign-compare \
	-Wno-address-of-packed-member \
	-Wno-missing-field-initializers
LOCAL_SRC_FILES = cluster.c io.c log.c lookup.c mount.c node.c repair.c time.c utf.c utils.c
LOCAL_C_INCLUDES += $(LOCAL_PATH)
LOCAL_EXPORT_C_INCLUDE_DIRS := $(LOCAL_PATH)
LOCAL_SHARED_LIBRARIES += libc liblog

include $(BUILD_SHARED_LIBRARY)

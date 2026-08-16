# Locate the NVIDIA RTX Video SDK without redistributing it.
# RTX Video SDK 1.1 Windows packages use:
#   include/*.h
#   lib/Windows/x64/*.lib
find_path(RTXVideoSDK_INCLUDE_DIR
  NAMES nvsdk_ngx.h nvsdk_ngx_defs_vsr.h nvsdk_ngx_helpers_truehdr.h
  HINTS "${RTX_VIDEO_SDK_DIR}"
  PATH_SUFFIXES include Include
)

find_library(RTXVideoSDK_LIBRARY
  NAMES nvsdk_ngx_s nvsdk_ngx_d nvsdk_ngx
  HINTS "${RTX_VIDEO_SDK_DIR}"
  PATH_SUFFIXES lib/Windows/x64
)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(RTXVideoSDK
  REQUIRED_VARS RTXVideoSDK_INCLUDE_DIR RTXVideoSDK_LIBRARY
)

if(RTXVideoSDK_FOUND)
  message(STATUS "RTX Video SDK include: ${RTXVideoSDK_INCLUDE_DIR}")
  message(STATUS "RTX Video SDK library: ${RTXVideoSDK_LIBRARY}")
endif()

mark_as_advanced(RTXVideoSDK_INCLUDE_DIR RTXVideoSDK_LIBRARY)

cmake_minimum_required(VERSION 3.25)
project(HereClarity VERSION 0.5.0 LANGUAGES CXX)
set(HCLR_DISPLAY_VERSION "0.5.0-alpha")

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "HereClarity currently targets 64-bit Windows only.")
endif()

option(HCLR_WITH_NVIDIA_SDK "Build the NVIDIA RTX Video backend" OFF)
option(HCLR_FETCH_MINHOOK "Fetch MinHook automatically" ON)
option(HCLR_FETCH_FIDELITYFX "Fetch AMD FidelityFX CAS/FSR 1 sources" ON)
set(RTX_VIDEO_SDK_DIR "${CMAKE_SOURCE_DIR}/third_party/RTXVideoSDK" CACHE PATH "NVIDIA RTX Video SDK root")
set(HCLR_FSR_SOURCE_DIR "" CACHE PATH "Optional local FidelityFX-FSR checkout")
set(HCLR_CAS_SOURCE_DIR "" CACHE PATH "Optional local FidelityFX-CAS checkout")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# NVIDIA's x64 release NGX static client library (nvsdk_ngx_s.lib) is built
# against the static MSVC runtime (/MT). Apply the same runtime choice at the
# project level *before* FetchContent so HereClarity and static dependencies
# such as MinHook cannot end up with /MD vs /MT LNK2038 mismatches.
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

include(FetchContent)
if(HCLR_FETCH_MINHOOK)
  FetchContent_Declare(
    minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.4
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(minhook)
else()
  find_package(minhook CONFIG REQUIRED)
endif()

# FidelityFX FSR 1 and CAS are permissively licensed and are fetched from
# AMD's official GPUOpen repositories. They are compiled into the universal
# backend and copied beside the runtime HLSL wrappers for D3DCompileFromFile.
if(HCLR_FETCH_FIDELITYFX)
  FetchContent_Declare(
    fidelityfx_fsr
    GIT_REPOSITORY https://github.com/GPUOpen-Effects/FidelityFX-FSR.git
    GIT_TAG a21ffb8f6c13233ba336352bdff293894c706575
    SOURCE_SUBDIR __hclr_no_cmake__
  )
  FetchContent_Declare(
    fidelityfx_cas
    GIT_REPOSITORY https://github.com/GPUOpen-Effects/FidelityFX-CAS.git
    GIT_TAG 9fabcc9a2c45f958aff55ddfda337e74ef894b7f
    SOURCE_SUBDIR __hclr_no_cmake__
  )
  FetchContent_MakeAvailable(fidelityfx_fsr fidelityfx_cas)
  set(HCLR_FSR_SOURCE_DIR "${fidelityfx_fsr_SOURCE_DIR}")
  set(HCLR_CAS_SOURCE_DIR "${fidelityfx_cas_SOURCE_DIR}")
endif()

if(NOT EXISTS "${HCLR_FSR_SOURCE_DIR}/ffx-fsr/ffx_a.h" OR
   NOT EXISTS "${HCLR_FSR_SOURCE_DIR}/ffx-fsr/ffx_fsr1.h")
  message(FATAL_ERROR "FidelityFX FSR 1 headers not found. Enable HCLR_FETCH_FIDELITYFX or set HCLR_FSR_SOURCE_DIR.")
endif()
if(NOT EXISTS "${HCLR_CAS_SOURCE_DIR}/ffx-cas/ffx_cas.h")
  message(FATAL_ERROR "FidelityFX CAS header not found. Enable HCLR_FETCH_FIDELITYFX or set HCLR_CAS_SOURCE_DIR.")
endif()

set(HCLR_MOD_SOURCES
  src/mod/BuildProfile.cpp
  src/mod/Config.cpp
  src/mod/D3D11Hooks.cpp
  src/mod/EnhancementPipeline.cpp
  src/mod/FidelityFxBackend.cpp
  src/mod/GpuProfiler.cpp
  src/mod/Hash.cpp
  src/mod/Hotkeys.cpp
  src/mod/IATHook.cpp
  src/mod/Log.cpp
  src/mod/MediaHook.cpp
  src/mod/MediaTextureTracker.cpp
  src/mod/Mod.cpp
  src/mod/PatternScan.cpp
  src/mod/RtxVideoBackend.cpp
  src/mod/ShaderCompiler.cpp
  src/mod/Status.cpp
  src/mod/XInputProxy.cpp
)

add_library(HereClarity SHARED ${HCLR_MOD_SOURCES} src/mod/xinput1_3.def src/mod/resource.rc)
set_target_properties(HereClarity PROPERTIES
  OUTPUT_NAME "xinput1_3"
  PREFIX ""
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
target_include_directories(HereClarity PRIVATE
  src/mod
  "${HCLR_FSR_SOURCE_DIR}/ffx-fsr"
  "${HCLR_CAS_SOURCE_DIR}/ffx-cas"
)
target_compile_definitions(HereClarity PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  HCLR_VERSION="${HCLR_DISPLAY_VERSION}"
  $<$<BOOL:${HCLR_WITH_NVIDIA_SDK}>:HCLR_WITH_NVIDIA_SDK=1>
)
target_compile_options(HereClarity PRIVATE /W4 /permissive- /EHsc /utf-8)
target_link_libraries(HereClarity PRIVATE
  minhook d3d11 dxgi d3dcompiler bcrypt shlwapi shell32 user32 ole32
)

if(HCLR_WITH_NVIDIA_SDK)
  list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
  find_package(RTXVideoSDK REQUIRED)
  target_include_directories(HereClarity PRIVATE "${RTXVideoSDK_INCLUDE_DIR}")
  target_link_libraries(HereClarity PRIVATE "${RTXVideoSDK_LIBRARY}")
endif()

add_executable(HereClarityConfig WIN32 src/config/main.cpp src/config/resource.rc)
set_target_properties(HereClarityConfig PROPERTIES
  OUTPUT_NAME "HereClarityConfig"
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
target_compile_definitions(HereClarityConfig PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX HCLR_VERSION="${HCLR_DISPLAY_VERSION}"
)
target_compile_options(HereClarityConfig PRIVATE /W4 /permissive- /EHsc /utf-8)
target_link_libraries(HereClarityConfig PRIVATE
  comctl32 dwmapi gdiplus msimg32 shell32 shlwapi uxtheme
)

set(HCLR_SHADER_OUTPUT "$<TARGET_FILE_DIR:HereClarity>/HereClarity.shaders")
add_custom_command(TARGET HereClarity POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${HCLR_SHADER_OUTPUT}"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CMAKE_SOURCE_DIR}/shaders" "${HCLR_SHADER_OUTPUT}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${HCLR_FSR_SOURCE_DIR}/ffx-fsr/ffx_a.h"
          "${HCLR_SHADER_OUTPUT}/ffx_a.h"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${HCLR_FSR_SOURCE_DIR}/ffx-fsr/ffx_fsr1.h"
          "${HCLR_SHADER_OUTPUT}/ffx_fsr1.h"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${HCLR_CAS_SOURCE_DIR}/ffx-cas/ffx_cas.h"
          "${HCLR_SHADER_OUTPUT}/ffx_cas.h"
  COMMENT "Copying universal video-enhancement shaders"
)

install(TARGETS HereClarity HereClarityConfig
        RUNTIME DESTINATION . LIBRARY DESTINATION .)
install(FILES config/HereClarity.ini DESTINATION .)
install(DIRECTORY signatures/ DESTINATION HereClarity.signatures FILES_MATCHING PATTERN "*.sig")
install(DIRECTORY shaders/ DESTINATION HereClarity.shaders FILES_MATCHING PATTERN "*.hlsl")
install(FILES
  "${HCLR_FSR_SOURCE_DIR}/ffx-fsr/ffx_a.h"
  "${HCLR_FSR_SOURCE_DIR}/ffx-fsr/ffx_fsr1.h"
  "${HCLR_CAS_SOURCE_DIR}/ffx-cas/ffx_cas.h"
  DESTINATION HereClarity.shaders
)

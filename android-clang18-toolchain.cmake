# Custom Android toolchain using standalone Clang with an NDK sysroot.
#
# Include BEFORE project() in CMakeLists.txt, or pass with
#   -DCMAKE_TOOLCHAIN_FILE=/path/to/android-clang18-toolchain.cmake
#
# No developer-machine paths are hardcoded: every root is resolved from the
# environment, from -D, or from the NDK itself, so the same file works on any
# host. When CLANG_18_ROOT is not set/valid the NDK's own clang is used (r26
# ships Clang 17; pass CLANG_18_ROOT for a standalone Clang 18).
#
# Override points:
#   CLANG_18_ROOT        directory containing bin/clang and bin/clang++
#   ANDROID_NDK_HOME     NDK root (preferred)
#   ANDROID_NDK          NDK root (alternative name)
#   ANDROID_NDK_SYSROOT  explicit sysroot (highest priority)
#   ANDROID_PLATFORM     API level, e.g. 24 or android-24 (default: 24)

# --- Platform / API ----------------------------------------------------------
set(ANDROID_PLATFORM "$ENV{ANDROID_PLATFORM}" CACHE STRING "Android API level")
if(NOT ANDROID_PLATFORM)
    set(ANDROID_PLATFORM "24" CACHE STRING "Android API level" FORCE)
endif()
if(ANDROID_PLATFORM MATCHES "^android-(.+)$")
    set(_mcla_api_num "${CMAKE_MATCH_1}")
else()
    set(_mcla_api_num "${ANDROID_PLATFORM}")
endif()
set(_mcla_api_level "android-${_mcla_api_num}")

# --- NDK root ----------------------------------------------------------------
set(_mcla_ndk_root "" CACHE PATH "NDK root")
if(NOT _mcla_ndk_root AND DEFINED CMAKE_ANDROID_NDK)
    set(_mcla_ndk_root "${CMAKE_ANDROID_NDK}")
endif()
if(NOT _mcla_ndk_root)
    set(_mcla_ndk_root "$ENV{ANDROID_NDK_HOME}")
endif()
if(NOT _mcla_ndk_root AND DEFINED ANDROID_NDK)
    set(_mcla_ndk_root "${ANDROID_NDK}")
endif()
if(NOT _mcla_ndk_root AND DEFINED ANDROID_NDK_HOME)
    set(_mcla_ndk_root "${ANDROID_NDK_HOME}")
endif()

# --- NDK sysroot -------------------------------------------------------------
if(DEFINED ANDROID_NDK_SYSROOT AND NOT "${ANDROID_NDK_SYSROOT}" STREQUAL "")
    # Explicit sysroot from -D: keep it.
elseif(_mcla_ndk_root AND EXISTS "${_mcla_ndk_root}/toolchains/llvm/prebuilt/linux-x86_64/sysroot")
    set(ANDROID_NDK_SYSROOT "${_mcla_ndk_root}/toolchains/llvm/prebuilt/linux-x86_64/sysroot")
elseif(_mcla_ndk_root)
    # NDK installed with a different host triple: derive the sysroot.
    file(GLOB _mcla_host_sysroots "${_mcla_ndk_root}/toolchains/llvm/prebuilt/*/sysroot")
    if(_mcla_host_sysroots)
        list(GET _mcla_host_sysroots 0 ANDROID_NDK_SYSROOT)
    endif()
endif()

if(NOT DEFINED ANDROID_NDK_SYSROOT OR NOT EXISTS "${ANDROID_NDK_SYSROOT}")
    message(FATAL_ERROR
        "Android NDK sysroot not found. Set ANDROID_NDK_HOME (or ANDROID_NDK) "
        "to an NDK installation, or pass -DANDROID_NDK_SYSROOT=/path/to/sysroot.")
endif()

# Tell CMake where the NDK is (used by Android-Determine.cmake for platform checks)
if(_mcla_ndk_root)
    set(CMAKE_ANDROID_NDK "${_mcla_ndk_root}" CACHE PATH "Android NDK")
endif()

# --- Compiler ----------------------------------------------------------------
# Prefer an explicit Clang 18; otherwise use the NDK's clang (always matching
# the sysroot above, which is what actually matters for a working build).
set(CLANG_18_ROOT "$ENV{CLANG_18_ROOT}" CACHE PATH "Directory containing bin/clang and bin/clang++")

if(NOT CLANG_18_ROOT OR NOT EXISTS "${CLANG_18_ROOT}/bin/clang++")
    if(_mcla_ndk_root AND EXISTS "${_mcla_ndk_root}/toolchains/llvm/prebuilt/linux-x86_64/bin/clang++")
        set(CLANG_18_ROOT "${_mcla_ndk_root}/toolchains/llvm/prebuilt/linux-x86_64")
        message(STATUS "Using the NDK bundled clang: ${CLANG_18_ROOT}/bin/clang++")
    else()
        find_program(_mcla_clangxx NAMES clang++-18 clang++ clang)
        if(NOT _mcla_clangxx)
            message(FATAL_ERROR
                "No Clang found. Set -DCLANG_18_ROOT=/path/to/clang-18 or "
                "export CLANG_18_ROOT, or provide ANDROID_NDK_HOME.")
        endif()
        get_filename_component(CLANG_18_ROOT "${_mcla_clangxx}" DIRECTORY)
        message(STATUS "Using ${CLANG_18_ROOT}/bin/clang++")
    endif()
endif()

set(CMAKE_C_COMPILER "${CLANG_18_ROOT}/bin/clang" CACHE FILEPATH "C compiler" FORCE)
set(CMAKE_CXX_COMPILER "${CLANG_18_ROOT}/bin/clang++" CACHE FILEPATH "C++ compiler" FORCE)

# Propagate the resolved NDK paths into CMake's compiler-ABI try_compile,
# which re-includes this file in a scratch project with an empty cache.
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
    ${CMAKE_TRY_COMPILE_PLATFORM_VARIABLES}
    ANDROID_NDK_SYSROOT
    ANDROID_NDK_HOME
    CLANG_18_ROOT)

# --- Target flags -------------------------------------------------------------
set(ANDROID_TARGET_FLAGS "--target=aarch64-linux-android${_mcla_api_num} --sysroot=${ANDROID_NDK_SYSROOT}")

# Add target flags to all compiler flags
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${ANDROID_TARGET_FLAGS}" CACHE STRING "" FORCE)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${ANDROID_TARGET_FLAGS}" CACHE STRING "" FORCE)
set(CMAKE_ASM_FLAGS "${CMAKE_ASM_FLAGS} ${ANDROID_TARGET_FLAGS}" CACHE STRING "" FORCE)

# Linker flags
set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} ${ANDROID_TARGET_FLAGS}" CACHE STRING "" FORCE)
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${ANDROID_TARGET_FLAGS}" CACHE STRING "" FORCE)
set(CMAKE_MODULE_LINKER_FLAGS "${CMAKE_MODULE_LINKER_FLAGS} ${ANDROID_TARGET_FLAGS}" CACHE STRING "" FORCE)

# Cross-compilation settings
set(CMAKE_SYSTEM_NAME Android)
set(CMAKE_SYSTEM_VERSION 24)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

# Find libraries in NDK sysroot
set(CMAKE_FIND_ROOT_PATH "${ANDROID_NDK_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Android specific settings
set(CMAKE_ANDROID_ARCH_ABI arm64-v8a)
set(CMAKE_ANDROID_NDK_TOOLCHAIN_VERSION clang)
set(ANDROID_ABI arm64-v8a)

# Disable tests
set(BUILD_TESTING OFF)
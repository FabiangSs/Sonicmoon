# Sonicmoon LV2 host — standalone CMake project (stage 2)
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This subproject can be built standalone for tests or included optionally by the
# app CMake project when a pinned ARM64 dependency prefix is supplied. The app
# bridge connects the host to JamesDSPProcess only in that configured ARM64 build.
#
# Android (GitHub Actions):
#   cmake -S app/src/main/cpp/lv2 -B build/lv2-android -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake \
#     -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 \
#     -DSONICMOON_ENABLE_LV2=ON \
#     -DSONICMOON_LV2_DEPS_PREFIX=<prefix from build-deps.sh>
#
# Desktop (host tests):
#   cmake -S app/src/main/cpp/lv2 -B build/lv2-native -G Ninja \
#     -DSONICMOON_ENABLE_LV2=ON -DSONICMOON_LV2_DEPS_PREFIX=<native prefix>

cmake_minimum_required(VERSION 3.22.1)

project(sonicmoon_lv2 VERSION 0.1.0 LANGUAGES C)

option(SONICMOON_ENABLE_LV2 "Build the Sonicmoon LV2 host (isolated module)" OFF)
option(SONICMOON_LV2_BUILD_TESTS "Build the native LV2 host tests (desktop only)" ON)
option(SONICMOON_LV2_BUILD_GAIN_PLUGIN "Build the test gain plugin bundle" ON)
set(SONICMOON_LV2_DEPS_PREFIX "" CACHE PATH "Install prefix of the pinned LV2 dependencies")
set(SONICMOON_LV2_API_LEVEL 29 CACHE STRING "Android API level used for the LV2 build")

if(NOT SONICMOON_ENABLE_LV2)
  message(STATUS "Sonicmoon LV2: disabled. Pass -DSONICMOON_ENABLE_LV2=ON to build the module.")
  return()
endif()

# Only arm64-v8a is supported for the Android app integration at this stage.
if(ANDROID_ABI AND NOT ANDROID_ABI STREQUAL "arm64-v8a")
  message(FATAL_ERROR
    "Sonicmoon LV2 supports only arm64-v8a at this stage (ANDROID_ABI=${ANDROID_ABI}). "
    "The module is not linked into the app, so other ABIs must not request it.")
endif()

if(ANDROID_PLATFORM AND ANDROID_PLATFORM MATCHES "^android-([0-9]+)$")
  if(CMAKE_MATCH_1 LESS ${SONICMOON_LV2_API_LEVEL})
    message(FATAL_ERROR
      "Sonicmoon LV2 needs Android API level ${SONICMOON_LV2_API_LEVEL} or newer "
      "(got ${ANDROID_PLATFORM}).")
  endif()
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
# Pinned dependencies (built by dependencies/build-deps.sh, never by Gradle)
# ---------------------------------------------------------------------------

set(_lv2_hints "")
if(SONICMOON_LV2_DEPS_PREFIX)
  list(APPEND _lv2_hints "${SONICMOON_LV2_DEPS_PREFIX}")
endif()

# Upstream installs versioned header directories:
#   include/lilv-0/lilv/lilv.h, include/serd-0/serd/serd.h, include/zix-0/zix/zix.h, ...
#   include/lv2/core/lv2.h
find_path(SONICMOON_LV2_LILV_INCLUDE_DIR
  NAMES lilv/lilv.h
  HINTS ${_lv2_hints}
  PATH_SUFFIXES include/lilv-0 include
  NO_CMAKE_FIND_ROOT_PATH)
find_path(SONICMOON_LV2_LV2_INCLUDE_DIR
  NAMES lv2/core/lv2.h
  HINTS ${_lv2_hints}
  PATH_SUFFIXES include include/lv2-0
  NO_CMAKE_FIND_ROOT_PATH)
find_path(SONICMOON_LV2_ZIX_INCLUDE_DIR
  NAMES zix/zix.h
  HINTS ${_lv2_hints}
  PATH_SUFFIXES include/zix-0 include
  NO_CMAKE_FIND_ROOT_PATH)
find_path(SONICMOON_LV2_SERD_INCLUDE_DIR
  NAMES serd/serd.h
  HINTS ${_lv2_hints}
  PATH_SUFFIXES include/serd-0 include
  NO_CMAKE_FIND_ROOT_PATH)
find_path(SONICMOON_LV2_SORD_INCLUDE_DIR
  NAMES sord/sord.h
  HINTS ${_lv2_hints}
  PATH_SUFFIXES include/sord-0 include
  NO_CMAKE_FIND_ROOT_PATH)
find_path(SONICMOON_LV2_SRATOM_INCLUDE_DIR
  NAMES sratom/sratom.h
  HINTS ${_lv2_hints}
  PATH_SUFFIXES include/sratom-0 include
  NO_CMAKE_FIND_ROOT_PATH)

find_library(SONICMOON_LV2_LILV_LIBRARY NAMES lilv-0 lilv
  HINTS ${_lv2_hints} PATH_SUFFIXES lib
  NO_CMAKE_FIND_ROOT_PATH)
find_library(SONICMOON_LV2_ZIX_LIBRARY NAMES zix-0 zix
  HINTS ${_lv2_hints} PATH_SUFFIXES lib
  NO_CMAKE_FIND_ROOT_PATH)
find_library(SONICMOON_LV2_SERD_LIBRARY NAMES serd-0 serd
  HINTS ${_lv2_hints} PATH_SUFFIXES lib
  NO_CMAKE_FIND_ROOT_PATH)
find_library(SONICMOON_LV2_SORD_LIBRARY NAMES sord-0 sord
  HINTS ${_lv2_hints} PATH_SUFFIXES lib
  NO_CMAKE_FIND_ROOT_PATH)
find_library(SONICMOON_LV2_SRATOM_LIBRARY NAMES sratom-0 sratom
  HINTS ${_lv2_hints} PATH_SUFFIXES lib
  NO_CMAKE_FIND_ROOT_PATH)

set(_lv2_required_var "")
foreach(_var
    SONICMOON_LV2_LILV_INCLUDE_DIR
    SONICMOON_LV2_LV2_INCLUDE_DIR
    SONICMOON_LV2_ZIX_INCLUDE_DIR
    SONICMOON_LV2_SERD_INCLUDE_DIR
    SONICMOON_LV2_SORD_INCLUDE_DIR
    SONICMOON_LV2_SRATOM_INCLUDE_DIR
    SONICMOON_LV2_LILV_LIBRARY
    SONICMOON_LV2_ZIX_LIBRARY
    SONICMOON_LV2_SERD_LIBRARY
    SONICMOON_LV2_SORD_LIBRARY
    SONICMOON_LV2_SRATOM_LIBRARY)
  if(NOT ${_var})
    set(_lv2_required_var "${_var}")
    break()
  endif()
endforeach()

if(_lv2_required_var)
  message(FATAL_ERROR
    "Sonicmoon LV2: ${_lv2_required_var} was not found.\n"
    "Run dependencies/build-deps.sh and pass -DSONICMOON_LV2_DEPS_PREFIX=<prefix>.")
endif()

set(SONICMOON_LV2_DEP_INCLUDE_DIRS
  ${SONICMOON_LV2_LILV_INCLUDE_DIR}
  ${SONICMOON_LV2_LV2_INCLUDE_DIR}
  ${SONICMOON_LV2_ZIX_INCLUDE_DIR}
  ${SONICMOON_LV2_SERD_INCLUDE_DIR}
  ${SONICMOON_LV2_SORD_INCLUDE_DIR}
  ${SONICMOON_LV2_SRATOM_INCLUDE_DIR})

# Static link order matters: lilv depends on sord, sratom, serd and zix.
set(SONICMOON_LV2_DEP_LIBRARIES
  ${SONICMOON_LV2_LILV_LIBRARY}
  ${SONICMOON_LV2_SORD_LIBRARY}
  ${SONICMOON_LV2_SRATOM_LIBRARY}
  ${SONICMOON_LV2_SERD_LIBRARY}
  ${SONICMOON_LV2_ZIX_LIBRARY})

message(STATUS "Sonicmoon LV2: deps prefix      = ${SONICMOON_LV2_DEPS_PREFIX}")
message(STATUS "Sonicmoon LV2: ABI/platform     = ${ANDROID_ABI} ${ANDROID_PLATFORM}")
message(STATUS "Sonicmoon LV2: lilv headers     = ${SONICMOON_LV2_LILV_INCLUDE_DIR}")
message(STATUS "Sonicmoon LV2: lilv library     = ${SONICMOON_LV2_LILV_LIBRARY}")

# ---------------------------------------------------------------------------
# Host library
# ---------------------------------------------------------------------------

add_library(sonicmoon_lv2_host STATIC
  host/lv2_host.c
  host/lv2_ports.c
  host/lv2_instance.c
  host/lv2_urid.c
  host/lv2_features.c)

target_include_directories(sonicmoon_lv2_host
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/host>
    ${SONICMOON_LV2_DEP_INCLUDE_DIRS})

target_compile_features(sonicmoon_lv2_host PUBLIC c_std_11)
target_compile_options(sonicmoon_lv2_host PRIVATE -Wall -Wextra)
target_link_libraries(sonicmoon_lv2_host PUBLIC ${SONICMOON_LV2_DEP_LIBRARIES})

if(ANDROID)
  find_library(SONICMOON_LV2_ANDROID_LOG_LIBRARY log)
  target_link_libraries(sonicmoon_lv2_host PUBLIC ${SONICMOON_LV2_ANDROID_LOG_LIBRARY} dl m)
  target_compile_definitions(sonicmoon_lv2_host PUBLIC SONICMOON_LV2_ANDROID=1)
else()
  target_link_libraries(sonicmoon_lv2_host PUBLIC m ${CMAKE_DL_LIBS} pthread)
endif()

# ---------------------------------------------------------------------------
# Runtime chain (realtime-safe wrapper around loaded instances)
# ---------------------------------------------------------------------------

add_library(sonicmoon_lv2_runtime STATIC
  runtime/lv2_chain.c
  runtime/lv2_buffers.c)

target_include_directories(sonicmoon_lv2_runtime
  PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/runtime>)
target_link_libraries(sonicmoon_lv2_runtime PUBLIC sonicmoon_lv2_host)
target_compile_options(sonicmoon_lv2_runtime PRIVATE -Wall -Wextra)

# ---------------------------------------------------------------------------
# Test gain plugin (LV2 bundle: manifest.ttl + gain.ttl + gain.so)
# ---------------------------------------------------------------------------

if(SONICMOON_LV2_BUILD_GAIN_PLUGIN)
  add_library(sonicmoon_lv2_gain MODULE plugins/gain/gain.c)
  set_target_properties(sonicmoon_lv2_gain PROPERTIES
    PREFIX ""
    OUTPUT_NAME "gain")
  target_include_directories(sonicmoon_lv2_gain PRIVATE ${SONICMOON_LV2_LV2_INCLUDE_DIR})
  target_compile_options(sonicmoon_lv2_gain PRIVATE -Wall -Wextra)

  set(SONICMOON_LV2_GAIN_BUNDLE_DIR "${CMAKE_BINARY_DIR}/bundle/sonicmoon-gain.lv2")

  add_custom_command(TARGET sonicmoon_lv2_gain POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${SONICMOON_LV2_GAIN_BUNDLE_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:sonicmoon_lv2_gain>"
            "${SONICMOON_LV2_GAIN_BUNDLE_DIR}/gain.so"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/plugins/gain/manifest.ttl"
            "${SONICMOON_LV2_GAIN_BUNDLE_DIR}/manifest.ttl"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/plugins/gain/gain.ttl"
            "${SONICMOON_LV2_GAIN_BUNDLE_DIR}/gain.ttl"
    COMMENT "Staging LV2 bundle at ${SONICMOON_LV2_GAIN_BUNDLE_DIR}")
endif()

# ---------------------------------------------------------------------------
# Native tests (desktop only; Android binaries cannot run on the CI runner)
# ---------------------------------------------------------------------------

if(SONICMOON_LV2_BUILD_TESTS AND NOT ANDROID AND SONICMOON_LV2_BUILD_GAIN_PLUGIN)
  enable_testing()

  add_executable(sonicmoon_lv2_tests tests/test_lv2_host.c)
  target_link_libraries(sonicmoon_lv2_tests PRIVATE
    sonicmoon_lv2_runtime
    sonicmoon_lv2_host)
  target_compile_options(sonicmoon_lv2_tests PRIVATE -Wall -Wextra)
  add_dependencies(sonicmoon_lv2_tests sonicmoon_lv2_gain)

  add_test(NAME sonicmoon_lv2_host_discovery
    COMMAND sonicmoon_lv2_tests "${SONICMOON_LV2_GAIN_BUNDLE_DIR}")
endif()

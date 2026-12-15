# For more information about using CMake with Android Studio, read the
# documentation: https://d.android.com/studio/projects/add-native-code.html

# Sets the minimum version of CMake required to build the native library.

cmake_minimum_required(VERSION 3.22.1)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -ffunction-sections -fdata-sections -Ofast -ftree-vectorize -DDEBUG")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -ffunction-sections -fdata-sections -Ofast -ftree-vectorize -DDEBUG")

# Declares and names the project.
project(jamesdsp LANGUAGES C)
project(jamesdsp-wrapper LANGUAGES CXX)

include(libcrashlytics-connector/CMakeLists.txt)
include(libjdspimptoolbox/CMakeLists.txt)
include(libjamesdsp-wrapper/CMakeLists.txt)

file(GLOB_RECURSE LIBJAMESDSP_SOURCE_FILES CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_LIST_DIR}/libjamesdsp/jni/jamesdsp/jdsp/*.c
        ${CMAKE_CURRENT_LIST_DIR}/libjamesdsp/jni/jamesdsp/jdsp/*.h)

add_library( # Sets the name of the library.
        jamesdsp

        # Sets the library as a shared library.
        SHARED

        # Provides a relative path to your source file(s).
        ${LIBJAMESDSP_SOURCE_FILES}
        EELStdOutExtension.c
        EELStdOutExtension.h)

target_compile_options(jamesdsp PRIVATE -O2)
target_compile_options(jamesdsp PRIVATE -std=gnu11)
target_include_directories(jamesdsp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/libjamesdsp/jni/jamesdsp/jdsp/)

# Optional LV2 host integration. It is enabled only when GitHub Actions supplies
# the prebuilt dependency prefix and only for ARM64; other ABIs keep the old build.
set(SONICMOON_LV2_DEPS_PREFIX "" CACHE PATH "Prebuilt LV2 dependency prefix")
if(ANDROID AND ANDROID_ABI STREQUAL "arm64-v8a" AND SONICMOON_LV2_DEPS_PREFIX)
    set(SONICMOON_ENABLE_LV2 ON CACHE BOOL "Enable LV2 in Sonicmoon" FORCE)
    add_subdirectory(lv2)
    target_include_directories(jamesdsp PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/lv2/host)
    target_link_libraries(jamesdsp PUBLIC sonicmoon_lv2_host)
    target_compile_definitions(jamesdsp PRIVATE SONICMOON_ENABLE_LV2=1)
else()
    message(STATUS "Sonicmoon LV2 integration disabled (requires ARM64 and SONICMOON_LV2_DEPS_PREFIX)")
endif()


find_library( # Sets the name of the path variable.
        log-lib

        # Specifies the name of the NDK library that
        # you want CMake to locate.
        log)

target_link_libraries( # Specifies the target library.
        jamesdsp

        # Links the target library to the log library
        # included in the NDK.
        ${log-lib})

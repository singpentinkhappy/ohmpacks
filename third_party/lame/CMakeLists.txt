# LAME 3.100 MP3 encoder (LGPL-2.0, see COPYING), unmodified sources from
# https://lame.sourceforge.io (lame-3.100.tar.gz, sha256
# ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e).
# Built as a separate shared library that OHMPACKS loads at run time, so it can be
# replaced by any other build of libmp3lame (LGPL section 6).
# It also builds on its own, as the Android CI does with the NDK toolchain:
#   cmake -S third_party/lame -B build-lame -DCMAKE_TOOLCHAIN_FILE=.../android.toolchain.cmake -DANDROID_ABI=arm64-v8a
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.22)
    project(mp3lame VERSION 3.100 LANGUAGES C)
endif()
file(GLOB OHM_LAME_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/libmp3lame/*.c")
add_library(mp3lame SHARED ${OHM_LAME_SOURCES})
target_include_directories(mp3lame PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/libmp3lame")
target_compile_definitions(mp3lame PRIVATE HAVE_CONFIG_H _CRT_SECURE_NO_WARNINGS)
set_target_properties(mp3lame PROPERTIES
    C_STANDARD 99
    PREFIX "lib"                       # libmp3lame.dll / .dylib / .so everywhere
    WINDOWS_EXPORT_ALL_SYMBOLS ON
    C_VISIBILITY_PRESET default)
if(NOT MSVC)
    target_compile_options(mp3lame PRIVATE -w)   # third-party code: keep the build log clean
    target_link_libraries(mp3lame PRIVATE m)
endif()
if(MSVC)
    target_compile_options(mp3lame PRIVATE /w)
endif()
if(ANDROID)
    # 16 KB pages (Android 15 devices) as well as 4 KB.
    target_link_options(mp3lame PRIVATE "-Wl,-z,max-page-size=16384")
endif()
if(IOS)
    # iOS apps carry their own dynamic libraries only as frameworks:
    # OHMPACKS.app/Frameworks/mp3lame.framework/mp3lame, embedded by app/CMakeLists.txt.
    set_target_properties(mp3lame PROPERTIES
        FRAMEWORK TRUE
        PREFIX ""
        OUTPUT_NAME mp3lame
        MACOSX_FRAMEWORK_IDENTIFIER com.ohmpacks.mp3lame
        MACOSX_FRAMEWORK_SHORT_VERSION_STRING 3.100
        MACOSX_FRAMEWORK_BUNDLE_VERSION 3.100
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER com.ohmpacks.mp3lame
        XCODE_ATTRIBUTE_INSTALL_PATH "@rpath"
        XCODE_ATTRIBUTE_SKIP_INSTALL YES)
endif()

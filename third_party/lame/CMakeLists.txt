# LAME 3.100 MP3 encoder (LGPL-2.0, see COPYING), unmodified sources from
# https://lame.sourceforge.io (lame-3.100.tar.gz, sha256
# ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e).
# Built as a separate shared library that OHMPACKS loads at run time, so it can be
# replaced by any other build of libmp3lame (LGPL section 6).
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

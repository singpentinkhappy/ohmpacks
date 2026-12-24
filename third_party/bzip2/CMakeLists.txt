# libbzip2 1.0.8 (BSD-style license, see LICENSE), unmodified sources from
# https://gitlab.com/bzip2/bzip2 (tag bzip2-1.0.8). Used to unpack the natural
# voices download (app/Source/NaturalVoices.cpp).
add_library(ohm_bzip2 STATIC blocksort.c bzlib.c compress.c crctable.c decompress.c huffman.c randtable.c internal_error.c)
target_include_directories(ohm_bzip2 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(ohm_bzip2 PRIVATE _CRT_SECURE_NO_WARNINGS PUBLIC BZ_NO_STDIO)
if(WIN32)
    # Declare the functions of this static library instead of pointers into a DLL.
    target_compile_definitions(ohm_bzip2 PUBLIC BZ_EXPORT)
endif()
if(MSVC)
    target_compile_options(ohm_bzip2 PRIVATE /w)
else()
    target_compile_options(ohm_bzip2 PRIVATE -w)   # third-party code: keep the build log clean
endif()

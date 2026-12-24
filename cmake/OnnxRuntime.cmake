# ONNX Runtime 1.32.0 (MIT) for the natural voices: static builds of the unmodified
# sources from https://github.com/csukuangfj/onnxruntime-libs (the ones sherpa-onnx
# uses), pinned by checksum. Linked into the app, so there is no extra library to
# ship or sign, and on Windows it uses the same static C++ runtime as the app.
# Defines the target ohm_onnxruntime, or nothing where no build is available.
set(ohm_ort_base "https://github.com/csukuangfj/onnxruntime-libs/releases/download/v1.32.0")
set(ohm_ort_file "")
if(APPLE AND NOT IOS)
    set(ohm_ort_file "onnxruntime-osx-universal2-static_lib-1.32.0.zip")
    set(ohm_ort_hash "21ceb37b9740d8b7d0c5988b19aafb49637b8ff1cb8a311268dd6490257d7a7e")
elseif(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64")
    set(ohm_ort_file "onnxruntime-win-x64-static_lib-MT-Release-1.32.0.tar.bz2")
    set(ohm_ort_hash "f4405f6b18ac08b20f16da437053c6edefb42b655a66cfe803d318de36c75e90")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    set(ohm_ort_file "onnxruntime-linux-x64-static_lib-1.32.0-glibc2_17.zip")
    set(ohm_ort_hash "2b2b1aad4189e1aa4a8843802d808f74f3b5e184064714d76c7af3375376bca0")
endif()

if(ohm_ort_file)
    include(FetchContent)
    FetchContent_Declare(onnxruntime URL "${ohm_ort_base}/${ohm_ort_file}" URL_HASH "SHA256=${ohm_ort_hash}")
    FetchContent_MakeAvailable(onnxruntime) # no CMakeLists.txt inside: it only unpacks
    add_library(ohm_onnxruntime INTERFACE)
    # SYSTEM: third-party headers, no warnings from them.
    target_include_directories(ohm_onnxruntime SYSTEM INTERFACE "${onnxruntime_SOURCE_DIR}/include")
    if(MSVC)
        # A Release library: Debug builds of the app go without the natural voices.
        target_link_libraries(ohm_onnxruntime INTERFACE "$<$<NOT:$<CONFIG:Debug>>:${onnxruntime_SOURCE_DIR}/lib/onnxruntime.lib>")
        target_compile_definitions(ohm_onnxruntime INTERFACE "OHM_NATURAL_VOICES=$<IF:$<CONFIG:Debug>,0,1>")
    else()
        target_link_libraries(ohm_onnxruntime INTERFACE "${onnxruntime_SOURCE_DIR}/lib/libonnxruntime.a")
        target_compile_definitions(ohm_onnxruntime INTERFACE OHM_NATURAL_VOICES=1)
        if(APPLE)
            target_link_libraries(ohm_onnxruntime INTERFACE "-framework Foundation")
        else()
            find_package(Threads REQUIRED)
            target_link_libraries(ohm_onnxruntime INTERFACE Threads::Threads ${CMAKE_DL_LIBS})
        endif()
    endif()
else()
    message(STATUS "Natural voices: no ONNX Runtime build for this platform, building without them")
endif()

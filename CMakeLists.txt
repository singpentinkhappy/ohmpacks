cmake_minimum_required(VERSION 3.22)
project(OHMPACKS VERSION 0.9.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

# Windows: link the C++ runtime statically so the app starts on PCs without the
# Visual C++ Redistributable (otherwise "VCRUNTIME140.dll was not found").
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(OHM_BUILD_APP   "Build the OHMPACKS desktop app (needs JUCE)" ON)
option(OHM_NATURAL_VOICES "Natural (neural) voices in Speak Text: downloads ONNX Runtime (desktop)" ON)
option(OHM_BUILD_TESTS "Build the core unit tests" ON)

# Real-time safe, JUCE-free core: tuning systems, DSP blocks, project model.
add_subdirectory(core)

if(OHM_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(OHM_BUILD_APP)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
    # LAME for MP3 export: a separate shared library next to the desktop app, and
    # an embedded framework in the iPhone/iPad app (Android builds it in CI, see build.yml).
    if(NOT ANDROID)
        add_subdirectory(third_party/lame)
    endif()
    if(OHM_NATURAL_VOICES AND NOT IOS AND NOT ANDROID)
        include(cmake/OnnxRuntime.cmake)
        add_subdirectory(third_party/bzip2) # unpacks the voices download
    endif()
    add_subdirectory(app)
endif()

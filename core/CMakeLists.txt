add_library(ohm_core STATIC
    src/Tuning.cpp
    src/Json.cpp
    src/Update.cpp
    src/Project.cpp
    src/Instruments.cpp
    src/SoundPacks.cpp
    src/Synth.cpp
    src/Wavetables.cpp
    src/Engine.cpp
    src/Editing.cpp
    src/Arrange.cpp
    src/Ensemble.cpp
    src/Capture.cpp
    src/Vocal.cpp
    src/Singing.cpp
    src/Languages.cpp
    src/Speech.cpp
    src/NaturalText.cpp
    src/AmpCapture.cpp
    src/Sync.cpp
    src/Delta.cpp
    src/Takes.cpp
    src/Cleanup.cpp
    src/Effects.cpp
    src/MixEffects.cpp
    src/Loudness.cpp
    src/Convolver.cpp
    src/IrEffects.cpp
    src/Tuner.cpp
    src/Composer.cpp
    src/Assist.cpp
    src/Touch.cpp
    src/Export.cpp
    src/Interop.cpp)

target_include_directories(ohm_core PUBLIC include)
target_compile_features(ohm_core PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(ohm_core PRIVATE /W4)
else()
    target_compile_options(ohm_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# The delta update tool CI runs on each release (desktop only).
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT ANDROID)
    add_executable(ohm_delta tools/ohm_delta.cpp)
    target_link_libraries(ohm_delta PRIVATE ohm_core)
endif()

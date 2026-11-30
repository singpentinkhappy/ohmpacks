add_library(ohm_core STATIC
    src/Tuning.cpp
    src/Project.cpp)

target_include_directories(ohm_core PUBLIC include)
target_compile_features(ohm_core PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(ohm_core PRIVATE /W4)
else()
    target_compile_options(ohm_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

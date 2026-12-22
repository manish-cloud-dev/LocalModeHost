cmake_minimum_required(VERSION 3.22.1)

project(local_model_host LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Keep the Android cross-build from compiling for the build machine's CPU.
set(GGML_NATIVE OFF CACHE BOOL "Disable native CPU tuning" FORCE)
set(GGML_OPENMP OFF CACHE BOOL "Disable OpenMP" FORCE)
set(GGML_LLAMAFILE OFF CACHE BOOL "Disable llamafile support" FORCE)

# Apply the requested optimization flags to Release builds, including
# llama.cpp targets created below.
string(APPEND CMAKE_C_FLAGS_RELEASE " -O3 -ffast-math")
string(APPEND CMAKE_CXX_FLAGS_RELEASE " -O3 -ffast-math")

# llama.cpp is kept inside this directory as a submodule.
add_subdirectory(llama.cpp)

# JNI bridge; we will create native_bridge.cpp in a later step.
add_library(native_bridge SHARED
    native_bridge.cpp
)

find_library(android-lib android)
find_library(log-lib log)

target_link_libraries(native_bridge
    PRIVATE
    llama
    ${android-lib}
    ${log-lib}
)

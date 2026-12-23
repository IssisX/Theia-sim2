# Host build of the engine: the same C++ and the same SPIR-V the app ships, run on any
# Vulkan 1.3 driver (Mesa lavapipe on CI).
cmake_minimum_required(VERSION 3.22)
project(theia_native_tests LANGUAGES C CXX)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
add_subdirectory(../app/src/main/cpp engine)
enable_testing()

# Host build of the engine: the same C++ and the same SPIR-V the app ships, run on any
# Vulkan 1.3 driver (Mesa lavapipe on CI).
cmake_minimum_required(VERSION 3.22)
project(theia_native_tests LANGUAGES C CXX)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_subdirectory(../app/src/main/cpp engine)
enable_testing()

# A test-only shader that moves data in and out of GPU-only storage buffers.
find_program(GLSLC glslc REQUIRED)
set(COPY_INC "${CMAKE_CURRENT_BINARY_DIR}/test_copy.comp.inc")
add_custom_command(OUTPUT "${COPY_INC}"
    COMMAND ${GLSLC} --target-env=vulkan1.3 -O -Werror -mfmt=num -o "${COPY_INC}"
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/test_copy.comp"
    DEPENDS shaders/test_copy.comp VERBATIM)

set(GROUPS log eos planet crust orbit device sort solver cooling snapshot analysis recorder runs blasts governor pacer camera engine)
set(SOURCES src/main.cpp "${COPY_INC}")
foreach(g ${GROUPS})
    list(APPEND SOURCES src/test_${g}.cpp)
endforeach()
add_executable(theia_tests ${SOURCES})
target_include_directories(theia_tests PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(theia_tests PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_link_libraries(theia_tests PRIVATE theia_engine)
foreach(g ${GROUPS})
    add_test(NAME ${g} COMMAND theia_tests ${g}/)
    set_tests_properties(${g} PROPERTIES TIMEOUT 600)
endforeach()

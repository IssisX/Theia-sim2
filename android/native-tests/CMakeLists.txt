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

# Test-only shaders: one moves data in and out of GPU-only storage buffers, the others ask functions of the app's shaders directly.
find_program(GLSLC glslc REQUIRED)
set(APP "${CMAKE_CURRENT_SOURCE_DIR}/../app/src/main")
set(TEST_SPIRV)
foreach(s copy rain lens)
    set(inc "${CMAKE_CURRENT_BINARY_DIR}/test_${s}.comp.inc")
    add_custom_command(OUTPUT "${inc}"
        COMMAND ${GLSLC} --target-env=vulkan1.3 -O -Werror -mfmt=num "-I${APP}/shaders" "-I${APP}/cpp/shared" -o "${inc}"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/test_${s}.comp"
        DEPENDS shaders/test_${s}.comp "${APP}/shaders/particle.glsl" "${APP}/shaders/render_common.glsl"
                "${APP}/shaders/front.glsl" "${APP}/shaders/rain.glsl" "${APP}/shaders/lens.glsl" "${APP}/cpp/shared/render_types.h" VERBATIM)
    list(APPEND TEST_SPIRV "${inc}")
endforeach()

set(GROUPS log eos rock planet crust orbit motion bench device sort solver small cooling snapshot analysis recorder runs scenes discs blasts governor budget moments pacer camera rain space galaxies engine)
set(SOURCES src/main.cpp ${TEST_SPIRV})
foreach(g ${GROUPS})
    list(APPEND SOURCES src/test_${g}.cpp)
endforeach()
add_executable(theia_tests ${SOURCES})
target_include_directories(theia_tests PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(theia_tests PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_link_libraries(theia_tests PRIVATE theia_engine)
foreach(g ${GROUPS})
    set(shares 1)
    if(g STREQUAL engine)  # as many cases as all the others together
        set(shares 6)
    elseif(g STREQUAL space)
        set(shares 2)
    endif()
    math(EXPR last "${shares} - 1")
    foreach(share RANGE ${last})
        set(name ${g})
        if(shares GREATER 1)
            set(name ${g}-${share})
        endif()
        add_test(NAME ${name} COMMAND theia_tests ${g}/ ${share} ${shares})
        set_tests_properties(${name} PROPERTIES TIMEOUT 600)
    endforeach()
endforeach()

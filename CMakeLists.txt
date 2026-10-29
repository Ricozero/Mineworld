cmake_minimum_required(VERSION 3.25)
project(mineworld)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC AND CMAKE_GENERATOR MATCHES "^Ninja")
    set(mineworld_msvc_command_args /d /c chcp 65001 >nul && set VSLANG=1033&&)
    string(JOIN " " mineworld_msvc_command_prefix ${mineworld_msvc_command_args})
    set(mineworld_msvc_command_prefix "\"$ENV{ComSpec}\" ${mineworld_msvc_command_prefix} ")

    set_property(DIRECTORY PROPERTY RULE_LAUNCH_COMPILE "${mineworld_msvc_command_prefix}")

    execute_process(
        COMMAND "$ENV{ComSpec}" ${mineworld_msvc_command_args} "${CMAKE_CXX_COMPILER}" /nologo /TP /std:c++20 /utf-8 /showIncludes /Zs "${CMAKE_ROOT}/Modules/CMakeCXXCompilerABI.cpp"
        RESULT_VARIABLE mineworld_showincludes_result
        OUTPUT_VARIABLE mineworld_showincludes_output
        ERROR_VARIABLE mineworld_showincludes_error
        ENCODING UTF-8
    )

    if(NOT mineworld_showincludes_result EQUAL 0)
        message(FATAL_ERROR "Cannot detect MSVC /showIncludes prefix: ${mineworld_showincludes_output}${mineworld_showincludes_error}")
    endif()

    string(REGEX MATCH "(^|\n)([^\r\n]+: +)[A-Za-z]:[/\\\\][^\r\n]*CMakeCompilerABI\\.h" mineworld_showincludes_match "${mineworld_showincludes_output}")

    if(NOT mineworld_showincludes_match)
        message(FATAL_ERROR "Cannot parse MSVC /showIncludes prefix: ${mineworld_showincludes_output}")
    endif()

    set(CMAKE_CL_SHOWINCLUDES_PREFIX "${CMAKE_MATCH_2}")
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)

foreach(OUTPUT_CONFIG Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER ${OUTPUT_CONFIG} OUTPUT_CONFIG_UPPER)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${OUTPUT_CONFIG_UPPER} ${CMAKE_SOURCE_DIR}/bin)
endforeach()

find_package(EnTT REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(spdlog REQUIRED)
find_package(asio REQUIRED)
find_package(kcp CONFIG REQUIRED)
find_package(flatbuffers CONFIG REQUIRED)
find_package(glfw3 CONFIG REQUIRED)
find_package(bgfx CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(Tracy CONFIG REQUIRED)
find_package(lz4 CONFIG REQUIRED)

add_subdirectory(src)

option(MINEWORLD_BUILD_TESTS "Build Mineworld unit tests" OFF)

if(MINEWORLD_BUILD_TESTS)
    find_package(GTest CONFIG REQUIRED)
    enable_testing()
    add_subdirectory(tests)
endif()

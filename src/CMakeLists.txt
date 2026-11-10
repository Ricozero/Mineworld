file(GLOB_RECURSE MINEWORLD_CORE_SOURCE CONFIGURE_DEPENDS *.cpp)
list(REMOVE_ITEM MINEWORLD_CORE_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/main.cpp)

add_library(mineworld_core STATIC ${MINEWORLD_CORE_SOURCE})
add_executable(mineworld main.cpp)
target_link_libraries(mineworld PRIVATE mineworld_core)

# Copy config template to bin
configure_file(${CMAKE_SOURCE_DIR}/config.ini ${CMAKE_SOURCE_DIR}/bin/config.ini COPYONLY)

# Package the runtime shader compiler
get_target_property(MINEWORLD_SHADERC_LOCATION bgfx::shaderc IMPORTED_LOCATION)

if(NOT MINEWORLD_SHADERC_LOCATION)
    get_target_property(MINEWORLD_SHADERC_CONFIGS bgfx::shaderc IMPORTED_CONFIGURATIONS)

    foreach(config ${MINEWORLD_SHADERC_CONFIGS})
        get_target_property(MINEWORLD_SHADERC_LOCATION bgfx::shaderc IMPORTED_LOCATION_${config})

        if(MINEWORLD_SHADERC_LOCATION)
            break()
        endif()
    endforeach()
endif()

if(NOT MINEWORLD_SHADERC_LOCATION)
    message(FATAL_ERROR "Cannot locate the runtime shader compiler")
endif()

get_filename_component(MINEWORLD_SHADER_TOOL_DIR "${MINEWORLD_SHADERC_LOCATION}" DIRECTORY)
file(GLOB MINEWORLD_SHADER_TOOL_DLLS CONFIGURE_DEPENDS "${MINEWORLD_SHADER_TOOL_DIR}/*.dll")
file(GLOB MINEWORLD_SHADER_HEADERS CONFIGURE_DEPENDS "${BGFX_SHADER_INCLUDE_PATH}/*.sh")

if(NOT MINEWORLD_SHADER_HEADERS)
    message(FATAL_ERROR "Cannot locate bgfx shader headers in ${BGFX_SHADER_INCLUDE_PATH}")
endif()

add_custom_target(mineworld_shader_tools
    COMMAND ${CMAKE_COMMAND} -E make_directory
    "$<TARGET_FILE_DIR:mineworld>/tools/bgfx"
    "${CMAKE_SOURCE_DIR}/shaders/include/bgfx"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "$<TARGET_FILE:bgfx::shaderc>" ${MINEWORLD_SHADER_TOOL_DLLS}
    "$<TARGET_FILE_DIR:mineworld>/tools/bgfx"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${MINEWORLD_SHADER_HEADERS} "${CMAKE_SOURCE_DIR}/shaders/include/bgfx"
    VERBATIM
)
add_dependencies(mineworld mineworld_shader_tools)

# Generate FlatBuffers code
set(MINEWORLD_FBS_SCHEMA ${CMAKE_CURRENT_SOURCE_DIR}/net/net_protocol.fbs)
set(MINEWORLD_FBS_GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(MINEWORLD_FBS_GEN_HEADER ${MINEWORLD_FBS_GEN_DIR}/net_protocol_generated.h)

set(MINEWORLD_FLATC "")

if(TARGET flatbuffers::flatc)
    set(MINEWORLD_FLATC $<TARGET_FILE:flatbuffers::flatc>)
else()
    message(FATAL_ERROR "flatc not found")
endif()

add_custom_command(
    OUTPUT ${MINEWORLD_FBS_GEN_HEADER}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${MINEWORLD_FBS_GEN_DIR}
    COMMAND ${MINEWORLD_FLATC} --cpp --scoped-enums -o ${MINEWORLD_FBS_GEN_DIR} ${MINEWORLD_FBS_SCHEMA}
    DEPENDS ${MINEWORLD_FBS_SCHEMA}
    COMMENT "Generating FlatBuffers schema ${MINEWORLD_FBS_SCHEMA}"
    VERBATIM
)

add_custom_target(mineworld_fbs DEPENDS ${MINEWORLD_FBS_GEN_HEADER})
add_dependencies(mineworld_core mineworld_fbs)
target_include_directories(mineworld_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${MINEWORLD_FBS_GEN_DIR}
)

# Compile and link
target_link_libraries(mineworld_core PUBLIC
    EnTT::EnTT
    glm::glm
    spdlog::spdlog
    asio::asio
    kcp::kcp
    flatbuffers::flatbuffers
    glfw
    bgfx::bgfx
    bgfx::bimg_decode
    imgui::imgui
    Tracy::TracyClient
    lz4::lz4
)

target_compile_definitions(mineworld_core PUBLIC
    GLM_ENABLE_EXPERIMENTAL
)

if(WIN32)
    target_compile_definitions(mineworld_core PUBLIC
        _WIN32_WINNT=0x0A00
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )
    target_compile_definitions(mineworld_core PRIVATE GLFW_EXPOSE_NATIVE_WIN32)
elseif(LINUX)
    target_compile_definitions(mineworld_core PRIVATE GLFW_EXPOSE_NATIVE_X11)
else()
    message(FATAL_ERROR "Mineworld supports Windows and Linux.")
endif()

if(MSVC)
    target_compile_options(mineworld_core PUBLIC
        /utf-8
        /Zc:__cplusplus
        /Zc:preprocessor
    )
endif()

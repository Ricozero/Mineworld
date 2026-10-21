file(GLOB_RECURSE MINEWORLD_TEST_SOURCE CONFIGURE_DEPENDS *.cpp)

add_executable(mineworld_tests ${MINEWORLD_TEST_SOURCE})
add_dependencies(mineworld_tests mineworld_fbs)
add_dependencies(mineworld_tests mineworld_shader_tools)
target_compile_definitions(mineworld_tests PRIVATE
    MINEWORLD_TEST_ROOT="${CMAKE_SOURCE_DIR}"
    MINEWORLD_SHADER_TOOL_DIR="$<TARGET_FILE_DIR:mineworld>"
)
target_link_libraries(mineworld_tests PRIVATE mineworld_core GTest::gtest_main)
foreach(config Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER ${config} config_upper)
    set_target_properties(mineworld_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY_${config_upper} "${CMAKE_CURRENT_BINARY_DIR}/${config}")
endforeach()

include(GoogleTest)
gtest_discover_tests(mineworld_tests
    DISCOVERY_TIMEOUT 30
    PROPERTIES TIMEOUT 120
)

# Build examples

add_executable(example_parser EXCLUDE_FROM_ALL example_parser.cpp)
target_link_libraries(example_parser PRIVATE ${PROJECT_NAME})

add_custom_target(examples
    DEPENDS example_parser)

if(KVIC_BUILD_TESTS)
    add_dependencies(test_kvic examples)
    add_test(NAME example_lookup COMMAND example_parser -f "${PROJECT_SOURCE_DIR}/example.cfg" this)
    set_tests_properties(example_lookup PROPERTIES PASS_REGULAR_EXPRESSION "this: 321")
    add_test(NAME example_missing COMMAND example_parser -f "${PROJECT_SOURCE_DIR}/example.cfg" absent)
    set_tests_properties(example_missing PROPERTIES WILL_FAIL TRUE)
endif()

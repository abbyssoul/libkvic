# Build examples

add_executable(example_parser EXCLUDE_FROM_ALL example_parser.cpp)
target_link_libraries(example_parser PRIVATE ${PROJECT_NAME})

add_custom_target(examples
    DEPENDS example_parser)

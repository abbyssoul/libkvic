add_library(${PROJECT_NAME} parser.cpp)
if(KVIC_WITH_POSIX)
    target_sources(${PROJECT_NAME} PRIVATE file_parser.cpp)
else()
    target_compile_definitions(${PROJECT_NAME} PUBLIC KVIC_NO_POSIX)
endif()
target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_17)
target_include_directories(${PROJECT_NAME} PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
# Private headers shared between library sources (not installed).
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(${PROJECT_NAME} PUBLIC libsolace::libsolace libtextparse::libtextparse)

set_target_properties(${PROJECT_NAME} PROPERTIES EXPORT_NAME libkvic)
install(TARGETS ${PROJECT_NAME} EXPORT libkvicTargets
        PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})

set(config_dir "${CMAKE_INSTALL_LIBDIR}/cmake/libkvic")
install(EXPORT libkvicTargets NAMESPACE libkvic:: DESTINATION "${config_dir}")
install(FILES "${PROJECT_SOURCE_DIR}/cmake/libkvicConfig.cmake" DESTINATION "${config_dir}")

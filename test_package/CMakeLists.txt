cmake_minimum_required(VERSION 3.15)
project(PackageTest CXX)

find_package(libkvic REQUIRED CONFIG)

add_executable(example example.cpp)

# libkvic requires at least C++23
target_compile_features(example PRIVATE cxx_std_23)
target_link_libraries(example PRIVATE libkvic::libkvic)

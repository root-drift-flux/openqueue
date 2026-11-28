cmake_minimum_required(VERSION 3.16)
project(openqueue_consumer LANGUAGES C CXX)

find_package(openqueue 2.0 CONFIG REQUIRED)

add_executable(openqueue_c_consumer main.c)
target_compile_features(openqueue_c_consumer PRIVATE c_std_11)
target_link_libraries(openqueue_c_consumer PRIVATE openqueue::openqueue)

add_executable(openqueue_cpp_consumer main.cpp)
target_compile_features(openqueue_cpp_consumer PRIVATE cxx_std_11)
target_link_libraries(openqueue_cpp_consumer PRIVATE openqueue::openqueue)

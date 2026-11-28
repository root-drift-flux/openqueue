cmake_minimum_required(VERSION 3.16)

project(openqueue VERSION 2.0.0 LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(OPENQUEUE_BUILD_TESTS_DEFAULT ON)
else()
    set(OPENQUEUE_BUILD_TESTS_DEFAULT OFF)
endif()

option(OPENQUEUE_BUILD_TESTS "Build the openqueue test suite" ${OPENQUEUE_BUILD_TESTS_DEFAULT})
option(OPENQUEUE_BUILD_STRESS "Build the threaded stress harness" OFF)
option(OPENQUEUE_BUILD_BENCHMARKS "Build the benchmark runner" OFF)
option(OPENQUEUE_BUILD_FUZZER "Build the libFuzzer harness (requires Clang)" OFF)
option(OPENQUEUE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

function(openqueue_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
        if(OPENQUEUE_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        if(OPENQUEUE_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

add_library(openqueue STATIC openqueue.c)
add_library(openqueue::openqueue ALIAS openqueue)
target_compile_features(openqueue PUBLIC c_std_11)
target_include_directories(openqueue
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
set_target_properties(openqueue PROPERTIES
    PUBLIC_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/openqueue.h"
)
openqueue_enable_warnings(openqueue)

if(OPENQUEUE_BUILD_TESTS)
    enable_testing()

    add_executable(test_openqueue tests/test_openqueue.c openqueue.c)
    target_compile_features(test_openqueue PRIVATE c_std_11)
    target_compile_definitions(test_openqueue PRIVATE OPENQUEUE_TESTING)
    target_include_directories(test_openqueue PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    openqueue_enable_warnings(test_openqueue)
    add_test(NAME openqueue_unit COMMAND test_openqueue)

    if(OPENQUEUE_BUILD_STRESS)
        find_package(Threads REQUIRED)
        add_executable(stress_openqueue tests/stress_openqueue.c platform_thread.c)
        target_compile_features(stress_openqueue PRIVATE c_std_11)
        target_include_directories(stress_openqueue PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
        target_link_libraries(stress_openqueue PRIVATE openqueue Threads::Threads)
        openqueue_enable_warnings(stress_openqueue)
        add_test(NAME openqueue_stress COMMAND stress_openqueue 0x9e3779b9 100000)
        set_tests_properties(openqueue_stress PROPERTIES TIMEOUT 120)
        add_test(NAME openqueue_stress_alt_seed
                 COMMAND stress_openqueue 0x6d2b79f5 100000)
        set_tests_properties(openqueue_stress_alt_seed PROPERTIES TIMEOUT 120)
    endif()
endif()

if(OPENQUEUE_BUILD_BENCHMARKS)
    find_package(Threads REQUIRED)
    add_executable(openqueue_bench bench/bench_openqueue.c platform_thread.c)
    target_compile_features(openqueue_bench PRIVATE c_std_11)
    target_include_directories(openqueue_bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(openqueue_bench PRIVATE openqueue Threads::Threads)
    openqueue_enable_warnings(openqueue_bench)
    if(OPENQUEUE_BUILD_TESTS)
        add_test(NAME openqueue_bench_smoke COMMAND openqueue_bench 1)
        set_tests_properties(openqueue_bench_smoke PROPERTIES TIMEOUT 60)
    endif()
endif()

if(OPENQUEUE_BUILD_FUZZER)
    if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "OPENQUEUE_BUILD_FUZZER requires Clang")
    endif()
    add_executable(fuzz_openqueue fuzz/fuzz_openqueue.c openqueue.c)
    target_compile_features(fuzz_openqueue PRIVATE c_std_11)
    target_include_directories(fuzz_openqueue PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(fuzz_openqueue PRIVATE
        -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer
    )
    target_link_options(fuzz_openqueue PRIVATE
        -fsanitize=fuzzer,address,undefined
    )
    openqueue_enable_warnings(fuzz_openqueue)
endif()

install(TARGETS openqueue
    EXPORT openqueueTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

set(OPENQUEUE_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/openqueue")

install(EXPORT openqueueTargets
    FILE openqueueTargets.cmake
    NAMESPACE openqueue::
    DESTINATION ${OPENQUEUE_CMAKE_INSTALL_DIR}
)

configure_package_config_file(
    cmake/openqueueConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/openqueueConfig.cmake"
    INSTALL_DESTINATION ${OPENQUEUE_CMAKE_INSTALL_DIR}
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/openqueueConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/openqueueConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/openqueueConfigVersion.cmake"
    DESTINATION ${OPENQUEUE_CMAKE_INSTALL_DIR}
)

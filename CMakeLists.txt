cmake_minimum_required(VERSION 3.16)

project(mini_cache VERSION 0.1.0 LANGUAGES CXX)

include(GNUInstallDirs)

option(MINI_CACHE_BUILD_TESTS "Build the mini-cache test suite" ON)
option(MINI_CACHE_BUILD_EXAMPLES "Build mini-cache examples" ON)
option(MINI_CACHE_BUILD_BENCHMARKS "Build mini-cache benchmarks" ON)
option(MINI_CACHE_ENABLE_ASAN_UBSAN "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(MINI_CACHE_ENABLE_TSAN "Enable ThreadSanitizer" OFF)

if(MINI_CACHE_ENABLE_ASAN_UBSAN AND MINI_CACHE_ENABLE_TSAN)
    message(FATAL_ERROR "ASan/UBSan and TSan must be configured in separate builds")
endif()

if(MSVC AND (MINI_CACHE_ENABLE_ASAN_UBSAN OR MINI_CACHE_ENABLE_TSAN))
    message(FATAL_ERROR "Sanitizer configurations currently require GCC or Clang")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(mini_cache
    src/cache.cpp
    src/eviction.cpp
    src/expiry.cpp
    src/storage.cpp
    src/types.cpp
)

add_library(mini_cache::mini_cache ALIAS mini_cache)

target_include_directories(mini_cache
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(MSVC)
    target_compile_options(mini_cache PRIVATE /W4 /permissive-)
else()
    target_compile_options(mini_cache PRIVATE -Wall -Wextra -Wpedantic)
endif()

function(mini_cache_enable_sanitizers target)
    if(MINI_CACHE_ENABLE_ASAN_UBSAN)
        target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    elseif(MINI_CACHE_ENABLE_TSAN)
        target_compile_options(${target} PRIVATE -fsanitize=thread -fno-omit-frame-pointer -fno-pie)
        target_link_options(${target} PRIVATE -fsanitize=thread -no-pie)
    endif()
endfunction()

mini_cache_enable_sanitizers(mini_cache)

if(MINI_CACHE_BUILD_TESTS)
    include(CTest)
    if(BUILD_TESTING)
        add_executable(mini_cache_tests
            tests/cache_test.cpp
            tests/ttl_test.cpp
            tests/eviction_test.cpp
            tests/concurrency_test.cpp
            tests/memory_test.cpp
        )
        target_link_libraries(mini_cache_tests PRIVATE mini_cache::mini_cache)
        target_include_directories(mini_cache_tests PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests
            ${CMAKE_CURRENT_SOURCE_DIR}/src
        )
        if(MSVC)
            target_compile_options(mini_cache_tests PRIVATE /W4 /permissive-)
        else()
            target_compile_options(mini_cache_tests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        mini_cache_enable_sanitizers(mini_cache_tests)
        add_test(NAME mini_cache_tests COMMAND mini_cache_tests)
    endif()
endif()

if(MINI_CACHE_BUILD_EXAMPLES)
    add_executable(mini_cache_basic_usage examples/basic_usage.cpp)
    target_link_libraries(mini_cache_basic_usage PRIVATE mini_cache::mini_cache)
    mini_cache_enable_sanitizers(mini_cache_basic_usage)
endif()

if(MINI_CACHE_BUILD_BENCHMARKS)
    add_executable(mini_cache_benchmark benchmarks/cache_benchmark.cpp)
    target_link_libraries(mini_cache_benchmark PRIVATE mini_cache::mini_cache)
    mini_cache_enable_sanitizers(mini_cache_benchmark)
endif()

install(TARGETS mini_cache
    EXPORT mini_cache_targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT mini_cache_targets
    FILE mini_cache_targets.cmake
    NAMESPACE mini_cache::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/mini_cache
)

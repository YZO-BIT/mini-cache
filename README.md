# mini-cache

A small, thread-safe, in-memory C++17 cache library with per-entry TTL, capacity and approximate memory limits, LRU/LFU/FIFO eviction, and single-flight `get_or_set()` loading.

## Requirements

- A C++17 compiler (GCC 9+, Clang 10+, or MSVC 2019+)
- CMake 3.16 or newer
- A sanitizer-capable GCC or Clang toolchain if you want ASan/UBSan or TSan builds

The core library has no external dependencies.

## Build and test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

For a release build:

```bash
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --parallel
```

On Windows with a multi-config generator (Visual Studio):

```powershell
cmake -S . -B build
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

## Run the example

```bash
./build/mini_cache_basic_usage
```

With a multi-config generator:

```powershell
.\build\Debug\mini_cache_basic_usage.exe
```

## Run the benchmark

Build in Release for meaningful numbers:

```bash
./build-release/mini_cache_benchmark
```

The benchmark prints CSV rows with operations per second and latency percentiles.

## Basic usage

```cpp
#include "cache.h"

#include <chrono>

mini_cache::CacheConfig config;
config.max_capacity = 1024;
config.max_memory_bytes = 1U << 20; // 0 means unlimited
config.default_ttl = std::chrono::seconds{60};
config.eviction_policy = mini_cache::EvictionPolicyKind::Lru;

mini_cache::Cache cache(config);

cache.put("key", "value");
cache.put("short-lived", "value", std::chrono::seconds{5});
cache.put("persistent", "value", mini_cache::Ttl{}); // no expiration

if (const auto value = cache.get("key"); value.has_value()) {
    // use *value
}

const auto value = cache.get_or_set(
    "expensive",
    [] { return std::string("computed"); },
    std::chrono::seconds{30});
```

Include the public headers with:

```cmake
target_include_directories(your_target PRIVATE path/to/mini-cache/include)
target_link_libraries(your_target PRIVATE path/to/mini-cache/build/libmini_cache.a)
```

or link the CMake target when adding this project as a subdirectory:

```cmake
add_subdirectory(mini-cache)
target_link_libraries(your_target PRIVATE mini_cache::mini_cache)
```

## Build options

| Option | Default | Description |
|---|---:|---|
| `MINI_CACHE_BUILD_TESTS` | `ON` | Build the test suite and register it with CTest |
| `MINI_CACHE_BUILD_EXAMPLES` | `ON` | Build the example executable |
| `MINI_CACHE_BUILD_BENCHMARKS` | `ON` | Build the benchmark executable |
| `MINI_CACHE_ENABLE_ASAN_UBSAN` | `OFF` | Enable AddressSanitizer and UndefinedBehaviorSanitizer (GCC/Clang) |
| `MINI_CACHE_ENABLE_TSAN` | `OFF` | Enable ThreadSanitizer (GCC/Clang, separate build directory) |

Core-library-only build:

```bash
cmake -S . -B build-core \
  -DMINI_CACHE_BUILD_TESTS=OFF \
  -DMINI_CACHE_BUILD_EXAMPLES=OFF \
  -DMINI_CACHE_BUILD_BENCHMARKS=OFF
cmake --build build-core --parallel
```

## Sanitizer builds

ASan and UBSan:

```bash
cmake -S . -B build-asan \
  -DCMAKE_BUILD_TYPE=Debug \
  -DMINI_CACHE_ENABLE_ASAN_UBSAN=ON
cmake --build build-asan --parallel
ctest --test-dir build-asan --output-on-failure
```

TSan must use a separate build directory:

```bash
cmake -S . -B build-tsan \
  -DCMAKE_BUILD_TYPE=Debug \
  -DMINI_CACHE_ENABLE_TSAN=ON
cmake --build build-tsan --parallel
ctest --test-dir build-tsan --output-on-failure
```

## Install

```bash
cmake --install build-release --prefix /path/to/install
```

This installs the public headers, the static library, and the exported CMake target files.

## Project layout

```text
include/      Public headers (cache.h, types.h)
src/          Implementation (storage, eviction, expiry, cache coordinator)
tests/        Dependency-free test suite
benchmarks/   Standalone benchmark executable
examples/     Basic usage example
CMakeLists.txt
```

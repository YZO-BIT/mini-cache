#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace mini_cache {

using Key = std::string;
using Value = std::string;
using Ttl = std::optional<std::chrono::seconds>;
using Loader = std::function<Value()>;
using TimePoint = std::chrono::steady_clock::time_point;
using ClockNow = std::function<TimePoint()>;

enum class EvictionPolicyKind {
    Lru,
    Lfu,
    Fifo,
};

struct CacheConfig {
    // A zero capacity is valid and creates a disabled cache.
    std::size_t max_capacity{1024};

    // Zero means unlimited. Accounting includes key and value bytes only.
    std::size_t max_memory_bytes{0};

    // Nullopt means no expiration. A zero duration expires immediately.
    Ttl default_ttl{};

    // LRU remains the default for backward compatibility.
    EvictionPolicyKind eviction_policy{EvictionPolicyKind::Lru};

    // Empty means production steady_clock::now(). Tests may inject a clock.
    ClockNow clock_now{};
};

struct CacheStats {
    // These counters are cumulative for the lifetime of the Cache object.
    std::uint64_t hits{0};
    std::uint64_t misses{0};
    std::uint64_t evictions{0};
    std::uint64_t expired_entries{0};

    // These fields describe the current live cache state.
    std::size_t current_size{0};
    std::size_t current_memory_bytes{0};
};

} // namespace mini_cache

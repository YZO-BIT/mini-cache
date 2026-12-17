#include "cache.h"
#include "test_framework.h"

#include <chrono>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

using mini_cache::Cache;
using mini_cache::CacheConfig;
using mini_cache::Ttl;

MINI_CACHE_TEST(basic_insert_and_retrieve) {
    Cache cache(CacheConfig{4, 0, std::nullopt});
    cache.put("answer", "42");

    const auto result = cache.get("answer");
    REQUIRE(result.has_value());
    REQUIRE(*result == "42");
    REQUIRE(cache.contains("answer"));
    REQUIRE(cache.size() == 1);
}

MINI_CACHE_TEST(missing_key_and_stats) {
    Cache cache(CacheConfig{4, 0, std::nullopt});
    REQUIRE(!cache.get("missing").has_value());

    const auto stats = cache.stats();
    REQUIRE(stats.hits == 0);
    REQUIRE(stats.misses == 1);
}

MINI_CACHE_TEST(update_existing_key_without_duplicate) {
    Cache cache(CacheConfig{2, 0, std::nullopt});
    cache.put("key", "old");
    cache.put("key", "new");

    REQUIRE(cache.size() == 1);
    REQUIRE(cache.get("key") == std::optional<std::string>("new"));
}

MINI_CACHE_TEST(erase_and_clear) {
    Cache cache(CacheConfig{4, 0, std::nullopt});
    cache.put("one", "1");
    cache.put("two", "2");

    REQUIRE(cache.erase("one"));
    REQUIRE(!cache.erase("one"));
    REQUIRE(cache.size() == 1);

    cache.clear();
    REQUIRE(cache.size() == 0);
    REQUIRE(cache.stats().current_memory_bytes == 0);
}

MINI_CACHE_TEST(empty_key_and_value_are_supported) {
    Cache cache(CacheConfig{2, 0, std::nullopt});
    cache.put("", "");

    REQUIRE(cache.contains(""));
    REQUIRE(cache.get("") == std::optional<std::string>(""));
    REQUIRE(cache.stats().current_memory_bytes == 0);
}

MINI_CACHE_TEST(zero_capacity_rejects_entries) {
    Cache cache(CacheConfig{0, 0, std::nullopt});
    bool threw = false;
    try {
        cache.put("key", "value");
    } catch (const std::length_error&) {
        threw = true;
    }
    REQUIRE(threw);
    REQUIRE(cache.size() == 0);
}

MINI_CACHE_TEST(negative_default_ttl_is_invalid) {
    bool threw = false;
    try {
        Cache cache(CacheConfig{4, 0, std::chrono::seconds{-1}});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    REQUIRE(threw);
}

MINI_CACHE_TEST(explicit_no_expiration_overrides_default) {
    Cache cache(CacheConfig{4, 0, std::chrono::seconds{0}});
    cache.put("key", "value", Ttl{});
    REQUIRE(cache.get("key") == std::optional<std::string>("value"));
}

MINI_CACHE_TEST(moved_from_cache_rejects_operations_without_undefined_behavior) {
    Cache original(CacheConfig{2, 0, std::nullopt});
    original.put("key", "value");
    Cache moved(std::move(original));

    bool threw = false;
    try {
        (void)original.size();
    } catch (const std::logic_error&) {
        threw = true;
    }
    REQUIRE(threw);
    REQUIRE(moved.get("key") == std::optional<std::string>("value"));
}

MINI_CACHE_TEST(get_or_set_loads_and_caches_value_with_ttl) {
    Cache cache(CacheConfig{4, 0, std::nullopt});
    int loader_calls = 0;

    const auto first = cache.get_or_set(
        "computed",
        [&loader_calls] {
            ++loader_calls;
            return std::string("result");
        },
        std::chrono::seconds{30});
    const auto second = cache.get_or_set(
        "computed",
        [&loader_calls] {
            ++loader_calls;
            return std::string("different");
        },
        std::chrono::seconds{30});

    REQUIRE(first == "result");
    REQUIRE(second == "result");
    REQUIRE(loader_calls == 1);
}

MINI_CACHE_TEST(get_or_set_loader_exception_is_not_cached) {
    Cache cache(CacheConfig{4, 0, std::nullopt});
    int loader_calls = 0;
    bool first_threw = false;
    try {
        (void)cache.get_or_set("failed", [&loader_calls] {
            ++loader_calls;
            throw std::runtime_error("loader failed");
            return std::string{};
        });
    } catch (const std::runtime_error&) {
        first_threw = true;
    }

    REQUIRE(first_threw);
    REQUIRE(!cache.contains("failed"));
    REQUIRE(loader_calls == 1);
}

MINI_CACHE_TEST(get_or_set_rejects_empty_loader) {
    Cache cache(CacheConfig{4, 0, std::nullopt});
    bool threw = false;
    try {
        (void)cache.get_or_set("key", mini_cache::Loader{});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    REQUIRE(threw);
}

int main() {
    return mini_cache_test::run_all();
}

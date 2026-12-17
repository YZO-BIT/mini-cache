#include "cache.h"
#include "test_framework.h"

#include <chrono>

using mini_cache::Cache;
using mini_cache::CacheConfig;

MINI_CACHE_TEST(memory_accounting_after_insert_and_update) {
    Cache cache(CacheConfig{4, 100, std::nullopt});
    cache.put("key", "value");
    REQUIRE(cache.stats().current_memory_bytes == 8);

    cache.put("key", "longer-value");
    REQUIRE(cache.stats().current_memory_bytes == 15);
}

MINI_CACHE_TEST(memory_accounting_after_delete_and_clear) {
    Cache cache(CacheConfig{4, 100, std::nullopt});
    cache.put("a", "123");
    cache.put("b", "45");
    REQUIRE(cache.stats().current_memory_bytes == 7);

    REQUIRE(cache.erase("a"));
    REQUIRE(cache.stats().current_memory_bytes == 3);

    cache.clear();
    REQUIRE(cache.stats().current_memory_bytes == 0);
    REQUIRE(cache.stats().current_size == 0);
}

MINI_CACHE_TEST(memory_accounting_after_expiration) {
    Cache cache(CacheConfig{4, 100, std::nullopt});
    cache.put("a", "123", std::chrono::seconds{0});

    REQUIRE(cache.stats().current_memory_bytes == 0);
    REQUIRE(cache.stats().current_size == 0);
}

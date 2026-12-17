#include "cache.h"
#include "test_framework.h"

#include <chrono>
#include <stdexcept>

using mini_cache::Cache;
using mini_cache::CacheConfig;
using mini_cache::EvictionPolicyKind;

MINI_CACHE_TEST(lru_evicts_least_recently_used_entry) {
    Cache cache(CacheConfig{2, 0, std::nullopt});
    cache.put("a", "A");
    cache.put("b", "B");
    REQUIRE(cache.get("a") == std::optional<std::string>("A"));

    cache.put("c", "C");

    REQUIRE(cache.contains("a"));
    REQUIRE(!cache.contains("b"));
    REQUIRE(cache.contains("c"));
    REQUIRE(cache.stats().evictions == 1);
}

MINI_CACHE_TEST(updating_entry_does_not_create_duplicate) {
    Cache cache(CacheConfig{2, 0, std::nullopt});
    cache.put("a", "old");
    cache.put("b", "B");
    cache.put("a", "new");
    cache.put("c", "C");

    REQUIRE(cache.size() == 2);
    REQUIRE(cache.get("a") == std::optional<std::string>("new"));
    REQUIRE(!cache.contains("b"));
}

MINI_CACHE_TEST(memory_limit_evicts_oldest_entry) {
    Cache cache(CacheConfig{10, 6, std::nullopt});
    cache.put("a", "12"); // 3 accounted bytes.
    cache.put("b", "34"); // 6 accounted bytes total.
    cache.put("c", "x");  // Evicts a; b + c uses 5 bytes.

    REQUIRE(!cache.contains("a"));
    REQUIRE(cache.contains("b"));
    REQUIRE(cache.contains("c"));
    REQUIRE(cache.stats().current_memory_bytes == 5);
    REQUIRE(cache.stats().evictions == 1);
}

MINI_CACHE_TEST(oversized_entry_is_rejected_without_corrupting_state) {
    Cache cache(CacheConfig{4, 4, std::nullopt});
    cache.put("a", "b");

    bool threw = false;
    try {
        cache.put("large", "value");
    } catch (const std::length_error&) {
        threw = true;
    }

    REQUIRE(threw);
    REQUIRE(cache.get("a") == std::optional<std::string>("b"));
    REQUIRE(cache.size() == 1);
}

MINI_CACHE_TEST(update_can_evict_other_entries_for_memory) {
    Cache cache(CacheConfig{4, 7, std::nullopt});
    cache.put("a", "1"); // 2 bytes.
    cache.put("b", "2"); // 4 bytes.
    cache.put("a", "12345"); // Requires 6 bytes after replacing a; evicts b.

    REQUIRE(cache.get("a") == std::optional<std::string>("12345"));
    REQUIRE(!cache.contains("b"));
    REQUIRE(cache.stats().current_memory_bytes == 6);
}

MINI_CACHE_TEST(fifo_evicts_oldest_insertion_even_after_access) {
    CacheConfig config{2, 0, std::nullopt};
    config.eviction_policy = EvictionPolicyKind::Fifo;
    Cache cache(config);
    cache.put("a", "A");
    cache.put("b", "B");
    REQUIRE(cache.get("a") == std::optional<std::string>("A"));

    cache.put("c", "C");

    REQUIRE(!cache.contains("a"));
    REQUIRE(cache.contains("b"));
    REQUIRE(cache.contains("c"));
}

MINI_CACHE_TEST(fifo_update_does_not_change_insertion_order) {
    CacheConfig config{2, 0, std::nullopt};
    config.eviction_policy = EvictionPolicyKind::Fifo;
    Cache cache(config);
    cache.put("a", "old");
    cache.put("b", "B");
    cache.put("a", "new");
    cache.put("c", "C");

    REQUIRE(!cache.contains("a"));
    REQUIRE(cache.contains("b"));
    REQUIRE(cache.contains("c"));
}

MINI_CACHE_TEST(lfu_evicts_lowest_frequency) {
    CacheConfig config{3, 0, std::nullopt};
    config.eviction_policy = EvictionPolicyKind::Lfu;
    Cache cache(config);
    cache.put("a", "A");
    cache.put("b", "B");
    cache.put("c", "C");
    REQUIRE(cache.get("a").has_value());
    REQUIRE(cache.get("a").has_value());
    REQUIRE(cache.get("b").has_value());

    cache.put("d", "D");

    REQUIRE(cache.contains("a"));
    REQUIRE(cache.contains("b"));
    REQUIRE(!cache.contains("c"));
    REQUIRE(cache.contains("d"));
}

MINI_CACHE_TEST(lfu_tie_breaks_by_oldest_entry_in_frequency_bucket) {
    CacheConfig config{2, 0, std::nullopt};
    config.eviction_policy = EvictionPolicyKind::Lfu;
    Cache cache(config);
    cache.put("a", "A");
    cache.put("b", "B");
    cache.put("c", "C");

    REQUIRE(!cache.contains("a"));
    REQUIRE(cache.contains("b"));
    REQUIRE(cache.contains("c"));
}

MINI_CACHE_TEST(lfu_erase_and_reinsert_does_not_leave_stale_metadata) {
    CacheConfig config{2, 0, std::nullopt};
    config.eviction_policy = EvictionPolicyKind::Lfu;
    Cache cache(config);
    cache.put("a", "A");
    REQUIRE(cache.get("a").has_value());
    REQUIRE(cache.erase("a"));
    cache.put("b", "B");
    cache.put("a", "A2");
    cache.put("c", "C");

    REQUIRE(cache.contains("a"));
    REQUIRE(cache.contains("c"));
    REQUIRE(!cache.contains("b"));
}

MINI_CACHE_TEST(unknown_policy_is_rejected) {
    CacheConfig config{2, 0, std::nullopt};
    config.eviction_policy = static_cast<EvictionPolicyKind>(99);
    bool threw = false;
    try {
        Cache cache(config);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    REQUIRE(threw);
}

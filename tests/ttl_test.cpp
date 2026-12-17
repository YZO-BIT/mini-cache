#include "cache.h"
#include "expiry.h"
#include "test_framework.h"

#include <chrono>
#include <memory>

using mini_cache::Cache;
using mini_cache::CacheConfig;
using mini_cache::Ttl;

namespace {

struct ManualClock {
    mini_cache::TimePoint current{};

    mini_cache::TimePoint now() const noexcept {
        return current;
    }

    void advance(std::chrono::seconds duration) {
        current += duration;
    }
};

Cache make_cache(const std::shared_ptr<ManualClock>& clock, mini_cache::Ttl default_ttl = std::nullopt) {
    mini_cache::CacheConfig config;
    config.max_capacity = 8;
    config.default_ttl = default_ttl;
    config.clock_now = [clock] { return clock->now(); };
    return Cache(std::move(config));
}

} // namespace

MINI_CACHE_TEST(default_ttl_expires_entry) {
    const auto clock = std::make_shared<ManualClock>();
    Cache cache = make_cache(clock, std::chrono::seconds{10});
    cache.put("default", "value");

    REQUIRE(cache.contains("default"));
    clock->advance(std::chrono::seconds{9});
    REQUIRE(cache.contains("default"));
    clock->advance(std::chrono::seconds{1});
    REQUIRE(!cache.contains("default"));
    REQUIRE(cache.stats().expired_entries == 1);
}

MINI_CACHE_TEST(custom_ttl_expires_entry) {
    const auto clock = std::make_shared<ManualClock>();
    Cache cache = make_cache(clock);
    cache.put("custom", "value", std::chrono::seconds{10});

    clock->advance(std::chrono::seconds{10});
    REQUIRE(!cache.get("custom").has_value());
}

MINI_CACHE_TEST(expired_entries_are_not_returned) {
    const auto clock = std::make_shared<ManualClock>();
    Cache cache = make_cache(clock);
    cache.put("expired", "value", std::chrono::seconds{10});
    clock->advance(std::chrono::seconds{10});

    REQUIRE(!cache.contains("expired"));
    REQUIRE(!cache.get("expired").has_value());
    REQUIRE(cache.size() == 0);
}

MINI_CACHE_TEST(zero_ttl_replaces_existing_value_with_no_value) {
    const auto clock = std::make_shared<ManualClock>();
    Cache cache = make_cache(clock);
    cache.put("key", "old");
    cache.put("key", "new", std::chrono::seconds{0});

    REQUIRE(!cache.contains("key"));
    REQUIRE(cache.size() == 0);
}

MINI_CACHE_TEST(nullopt_ttl_never_expires) {
    const auto clock = std::make_shared<ManualClock>();
    Cache cache = make_cache(clock, std::chrono::seconds{0});
    cache.put("persistent", "value", Ttl{});

    clock->advance(std::chrono::seconds{100});
    REQUIRE(cache.get("persistent") == std::optional<std::string>("value"));
    REQUIRE(cache.stats().expired_entries == 0);
}

MINI_CACHE_TEST(expiration_removes_lru_tracking) {
    const auto clock = std::make_shared<ManualClock>();
    Cache cache = make_cache(clock);
    cache.put("expired", "value", std::chrono::seconds{10});
    clock->advance(std::chrono::seconds{10});
    REQUIRE(!cache.contains("expired"));

    cache.put("live", "value");
    REQUIRE(cache.get("live") == std::optional<std::string>("value"));
    REQUIRE(cache.stats().evictions == 0);
}

MINI_CACHE_TEST(expiration_is_exact_at_boundary) {
    const auto clock = std::make_shared<ManualClock>();
    Cache cache = make_cache(clock);
    cache.put("key", "value", std::chrono::seconds{10});

    clock->advance(std::chrono::seconds{9});
    REQUIRE(cache.get("key") == std::optional<std::string>("value"));
    clock->advance(std::chrono::seconds{1});
    REQUIRE(!cache.get("key").has_value());
}

MINI_CACHE_TEST(entries_with_identical_expiration_are_all_removed) {
    const auto clock = std::make_shared<ManualClock>();
    Cache cache = make_cache(clock);
    cache.put("first", "1", std::chrono::seconds{10});
    cache.put("second", "2", std::chrono::seconds{10});
    cache.put("third", "3", std::chrono::seconds{10});

    clock->advance(std::chrono::seconds{10});
    REQUIRE(cache.size() == 0);
    REQUIRE(cache.stats().expired_entries == 3);
}

MINI_CACHE_TEST(updating_entry_replaces_expiry_record) {
    const auto clock = std::make_shared<ManualClock>();
    Cache cache = make_cache(clock);
    cache.put("key", "old", std::chrono::seconds{10});
    clock->advance(std::chrono::seconds{5});
    cache.put("key", "new", std::chrono::seconds{10});

    clock->advance(std::chrono::seconds{5});
    REQUIRE(cache.get("key") == std::optional<std::string>("new"));
    clock->advance(std::chrono::seconds{5});
    REQUIRE(!cache.get("key").has_value());
}

MINI_CACHE_TEST(expiry_manager_discards_old_record_on_update) {
    mini_cache::detail::ExpiryManager manager;
    const auto initial = mini_cache::TimePoint{};
    const auto first_expiry = initial + std::chrono::seconds{10};
    const auto second_expiry = initial + std::chrono::seconds{20};

    manager.track("key", first_expiry);
    manager.track("key", second_expiry);
    REQUIRE(!manager.take_expired(initial + std::chrono::seconds{15}).has_value());
    REQUIRE(manager.take_expired(second_expiry).value() == "key");
}

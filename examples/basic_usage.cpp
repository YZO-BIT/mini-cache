#include "cache.h"

#include <chrono>
#include <iostream>

int main() {
    mini_cache::CacheConfig config;
    config.max_capacity = 3;
    config.max_memory_bytes = 1024;
    config.default_ttl = std::chrono::seconds{30};

    mini_cache::Cache cache(config);
    cache.put("user:1", "Ada Lovelace");
    cache.put("session:1", "active", std::chrono::seconds{5});

    if (const auto value = cache.get("user:1"); value.has_value()) {
        std::cout << "user:1 = " << *value << '\n';
    }

    // A null optional explicitly disables expiration for this entry.
    cache.put("configuration", "stable", mini_cache::Ttl{});

    const auto stats = cache.stats();
    std::cout << "entries=" << stats.current_size
              << ", memory_bytes=" << stats.current_memory_bytes
              << ", hits=" << stats.hits
              << ", misses=" << stats.misses << '\n';
}

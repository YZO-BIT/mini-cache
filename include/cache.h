#pragma once

#include "types.h"

#include <chrono>
#include <memory>
#include <optional>

namespace mini_cache {

class Cache {
public:
    explicit Cache(CacheConfig config);
    ~Cache();

    Cache(const Cache&) = delete;
    Cache& operator=(const Cache&) = delete;
    Cache(Cache&&) noexcept;
    Cache& operator=(Cache&&) noexcept;

    void put(Key key, Value value);
    void put(Key key, Value value, std::chrono::seconds ttl);
    void put(Key key, Value value, Ttl ttl);

    // The loader runs outside the cache mutex. Concurrent misses for the same
    // key share one in-flight loader; loader exceptions are propagated to all
    // waiters and the failed result is not cached.
    Value get_or_set(Key key, Loader loader);
    Value get_or_set(Key key, Loader loader, std::chrono::seconds ttl);
    Value get_or_set(Key key, Loader loader, Ttl ttl);

    std::optional<Value> get(const Key& key);
    bool contains(const Key& key) const;
    bool erase(const Key& key);
    void clear();

    std::size_t size() const;
    CacheStats stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    Impl& require_impl();
    const Impl& require_impl() const;
};

} // namespace mini_cache

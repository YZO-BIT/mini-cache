#pragma once

#include "types.h"

#include <optional>
#include <unordered_map>

namespace mini_cache::detail {

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;

struct StoredEntry {
    Value value;
    std::optional<TimePoint> expires_at;
    std::size_t memory_bytes{0};
};

class Storage {
public:
    using Map = std::unordered_map<Key, StoredEntry>;
    using iterator = Map::iterator;
    using const_iterator = Map::const_iterator;

    struct UpsertResult {
        iterator position;
        bool inserted{false};
    };

    explicit Storage(std::size_t reserve_capacity);

    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;

    UpsertResult upsert(Key key, Value value, std::optional<TimePoint> expires_at);

    // The caller must have already found the key. This operation only swaps
    // existing string state and updates accounting, so it is non-throwing.
    bool update_existing(
        const Key& key,
        Value value,
        std::optional<TimePoint> expires_at,
        std::size_t new_memory_bytes) noexcept;

    StoredEntry* find(const Key& key) noexcept;
    const StoredEntry* find(const Key& key) const noexcept;

    bool erase(const Key& key) noexcept;
    iterator erase(iterator position) noexcept;
    void clear() noexcept;

    std::size_t size() const noexcept;
    std::size_t memory_bytes() const noexcept;

    iterator begin() noexcept;
    iterator end() noexcept;
    const_iterator begin() const noexcept;
    const_iterator end() const noexcept;

    static std::size_t memory_bytes_for(const Key& key, const Value& value);

private:
    Map entries_;
    std::size_t memory_bytes_{0};
};

} // namespace mini_cache::detail

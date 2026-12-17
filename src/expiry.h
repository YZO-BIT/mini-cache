#pragma once

#include "types.h"

#include <chrono>
#include <optional>
#include <set>
#include <unordered_map>

namespace mini_cache::detail {

using Clock = std::chrono::steady_clock;
using TimePoint = mini_cache::TimePoint;

class ExpiryManager {
public:
    using Expiry = std::optional<TimePoint>;

    void track(const Key& key, Expiry expires_at);
    void erase(const Key& key) noexcept;
    std::optional<Key> take_expired(TimePoint now);
    void clear() noexcept;

    static std::optional<TimePoint> expiry_from_ttl(
        const std::optional<std::chrono::seconds>& ttl,
        TimePoint now);

    static bool is_expired(
        const std::optional<TimePoint>& expires_at,
        TimePoint now) noexcept;

private:
    struct Record {
        TimePoint expires_at;
        Key key;
    };

    struct RecordCompare {
        bool operator()(const Record& left, const Record& right) const noexcept;
    };

    using Index = std::set<Record, RecordCompare>;
    using IndexIterator = Index::iterator;

    Index index_;
    std::unordered_map<Key, IndexIterator> positions_;
};

} // namespace mini_cache::detail

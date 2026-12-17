#include "expiry.h"

#include <stdexcept>
#include <utility>

namespace mini_cache::detail {

void ExpiryManager::track(const Key& key, Expiry expires_at) {
    const auto existing = positions_.find(key);

    if (!expires_at.has_value()) {
        if (existing != positions_.end()) {
            index_.erase(existing->second);
            positions_.erase(existing);
        }
        return;
    }

    if (existing != positions_.end() && existing->second->expires_at == *expires_at) {
        return;
    }

    auto inserted = index_.insert(Record{*expires_at, key});
    if (!inserted.second) {
        return;
    }

    if (existing == positions_.end()) {
        try {
            positions_.emplace(key, inserted.first);
        } catch (...) {
            index_.erase(inserted.first);
            throw;
        }
    } else {
        const auto old_index_position = existing->second;
        existing->second = inserted.first;
        index_.erase(old_index_position);
    }
}

void ExpiryManager::erase(const Key& key) noexcept {
    const auto position = positions_.find(key);
    if (position == positions_.end()) {
        return;
    }
    index_.erase(position->second);
    positions_.erase(position);
}

std::optional<Key> ExpiryManager::take_expired(TimePoint now) {
    if (index_.empty() || index_.begin()->expires_at > now) {
        return std::nullopt;
    }

    const auto position = index_.begin();
    Key key = position->key;
    const auto map_position = positions_.find(key);
    if (map_position != positions_.end() && map_position->second == position) {
        positions_.erase(map_position);
    }
    index_.erase(position);
    return key;
}

void ExpiryManager::clear() noexcept {
    index_.clear();
    positions_.clear();
}

bool ExpiryManager::RecordCompare::operator()(
    const Record& left,
    const Record& right) const noexcept {
    if (left.expires_at != right.expires_at) {
        return left.expires_at < right.expires_at;
    }
    return left.key < right.key;
}

std::optional<TimePoint> ExpiryManager::expiry_from_ttl(
    const std::optional<std::chrono::seconds>& ttl,
    TimePoint now) {
    if (!ttl.has_value()) {
        return std::nullopt;
    }
    if (ttl->count() < 0) {
        throw std::invalid_argument("cache TTL cannot be negative");
    }
    if (ttl->count() == 0) {
        return now;
    }

    const auto remaining = Clock::duration::max() - now.time_since_epoch();
    const auto max_seconds = std::chrono::duration_cast<std::chrono::seconds>(remaining);
    if (*ttl > max_seconds) {
        return TimePoint::max();
    }

    return now + std::chrono::duration_cast<Clock::duration>(*ttl);
}

bool ExpiryManager::is_expired(
    const std::optional<TimePoint>& expires_at,
    TimePoint now) noexcept {
    return expires_at.has_value() && now >= *expires_at;
}

} // namespace mini_cache::detail

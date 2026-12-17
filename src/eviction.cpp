#include "eviction.h"

#include <iterator>
#include <limits>
#include <stdexcept>
#include <utility>

namespace mini_cache::detail {

namespace {

template <typename Order, typename Positions>
std::optional<Key> evict_from_order(
    Order& order,
    Positions& positions,
    const Key* protected_key) {
    for (auto reverse = order.rbegin(); reverse != order.rend(); ++reverse) {
        if (protected_key != nullptr && *reverse == *protected_key) {
            continue;
        }

        const auto position = std::prev(reverse.base());
        const auto map_position = positions.find(*position);
        if (map_position == positions.end()) {
            throw std::logic_error("eviction order and position map diverged");
        }

        positions.erase(map_position);
        Key victim(std::move(*position));
        order.erase(position);
        return victim;
    }
    return std::nullopt;
}

template <typename Order, typename Positions>
void erase_from_order(Order& order, Positions& positions, const Key& key) noexcept {
    const auto position = positions.find(key);
    if (position == positions.end()) {
        return;
    }
    order.erase(position->second);
    positions.erase(position);
}

} // namespace

LruEvictionPolicy::LruEvictionPolicy(std::size_t reserve_capacity) {
    if (reserve_capacity != 0) {
        positions_.reserve(reserve_capacity);
    }
}

void LruEvictionPolicy::on_insert(const Key& key) {
    const auto existing = positions_.find(key);
    if (existing != positions_.end()) {
        on_access(key);
        return;
    }

    order_.push_front(key);
    try {
        positions_.emplace(order_.front(), order_.begin());
    } catch (...) {
        order_.pop_front();
        throw;
    }
}

void LruEvictionPolicy::on_access(const Key& key) {
    const auto position = positions_.find(key);
    if (position == positions_.end() || position->second == order_.begin()) {
        return;
    }
    order_.splice(order_.begin(), order_, position->second);
}

void LruEvictionPolicy::on_erase(const Key& key) noexcept {
    erase_from_order(order_, positions_, key);
}

std::optional<Key> LruEvictionPolicy::evict(const Key* protected_key) {
    return evict_from_order(order_, positions_, protected_key);
}

void LruEvictionPolicy::clear() noexcept {
    order_.clear();
    positions_.clear();
}

std::size_t LruEvictionPolicy::size() const noexcept {
    return order_.size();
}

FifoEvictionPolicy::FifoEvictionPolicy(std::size_t reserve_capacity) {
    if (reserve_capacity != 0) {
        positions_.reserve(reserve_capacity);
    }
}

void FifoEvictionPolicy::on_insert(const Key& key) {
    const auto existing = positions_.find(key);
    if (existing != positions_.end()) {
        return;
    }

    order_.push_back(key);
    try {
        positions_.emplace(order_.back(), std::prev(order_.end()));
    } catch (...) {
        order_.pop_back();
        throw;
    }
}

void FifoEvictionPolicy::on_access(const Key&) {
    // FIFO order is intentionally unaffected by reads and updates.
}

void FifoEvictionPolicy::on_erase(const Key& key) noexcept {
    erase_from_order(order_, positions_, key);
}

std::optional<Key> FifoEvictionPolicy::evict(const Key* protected_key) {
    for (auto position = order_.begin(); position != order_.end(); ++position) {
        if (protected_key != nullptr && *position == *protected_key) {
            continue;
        }

        const auto map_position = positions_.find(*position);
        if (map_position == positions_.end()) {
            throw std::logic_error("FIFO order and position map diverged");
        }

        positions_.erase(map_position);
        Key victim(std::move(*position));
        order_.erase(position);
        return victim;
    }
    return std::nullopt;
}

void FifoEvictionPolicy::clear() noexcept {
    order_.clear();
    positions_.clear();
}

std::size_t FifoEvictionPolicy::size() const noexcept {
    return order_.size();
}

LfuEvictionPolicy::LfuEvictionPolicy(std::size_t reserve_capacity) {
    if (reserve_capacity != 0) {
        positions_.reserve(reserve_capacity);
    }
}

void LfuEvictionPolicy::on_insert(const Key& key) {
    if (positions_.find(key) != positions_.end()) {
        on_access(key);
        return;
    }

    auto& bucket = buckets_[1];
    bucket.push_back(key);
    try {
        positions_.emplace(key, Position{1, std::prev(bucket.end())});
    } catch (...) {
        bucket.pop_back();
        if (bucket.empty()) {
            buckets_.erase(1);
        }
        throw;
    }
}

void LfuEvictionPolicy::on_access(const Key& key) {
    const auto position = positions_.find(key);
    if (position == positions_.end()) {
        return;
    }
    if (position->second.frequency == std::numeric_limits<std::size_t>::max()) {
        return;
    }

    const std::size_t old_frequency = position->second.frequency;
    const std::size_t new_frequency = old_frequency + 1;
    auto& old_bucket = buckets_.find(old_frequency)->second;
    auto& new_bucket = buckets_[new_frequency];
    new_bucket.splice(new_bucket.end(), old_bucket, position->second.iterator);
    position->second.frequency = new_frequency;
    position->second.iterator = std::prev(new_bucket.end());
    if (old_bucket.empty()) {
        buckets_.erase(old_frequency);
    }
}

void LfuEvictionPolicy::on_erase(const Key& key) noexcept {
    const auto position = positions_.find(key);
    if (position == positions_.end()) {
        return;
    }

    const auto frequency = position->second.frequency;
    auto bucket = buckets_.find(frequency);
    if (bucket != buckets_.end()) {
        bucket->second.erase(position->second.iterator);
        if (bucket->second.empty()) {
            buckets_.erase(bucket);
        }
    }
    positions_.erase(position);
}

std::optional<Key> LfuEvictionPolicy::evict(const Key* protected_key) {
    for (auto bucket = buckets_.begin(); bucket != buckets_.end(); ++bucket) {
        for (auto position = bucket->second.begin(); position != bucket->second.end(); ++position) {
            if (protected_key != nullptr && *position == *protected_key) {
                continue;
            }

            const auto map_position = positions_.find(*position);
            if (map_position == positions_.end()) {
                throw std::logic_error("LFU buckets and position map diverged");
            }

            positions_.erase(map_position);
            Key victim(std::move(*position));
            bucket->second.erase(position);
            if (bucket->second.empty()) {
                buckets_.erase(bucket);
            }
            return victim;
        }
    }
    return std::nullopt;
}

void LfuEvictionPolicy::clear() noexcept {
    buckets_.clear();
    positions_.clear();
}

std::size_t LfuEvictionPolicy::size() const noexcept {
    return positions_.size();
}

std::unique_ptr<EvictionPolicy> make_policy(
    EvictionPolicyKind kind,
    std::size_t reserve_capacity) {
    switch (kind) {
    case EvictionPolicyKind::Lru:
        return std::make_unique<LruEvictionPolicy>(reserve_capacity);
    case EvictionPolicyKind::Lfu:
        return std::make_unique<LfuEvictionPolicy>(reserve_capacity);
    case EvictionPolicyKind::Fifo:
        return std::make_unique<FifoEvictionPolicy>(reserve_capacity);
    }
    throw std::invalid_argument("unknown eviction policy");
}

} // namespace mini_cache::detail

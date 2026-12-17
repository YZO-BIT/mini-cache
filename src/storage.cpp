#include "storage.h"

#include <limits>
#include <stdexcept>
#include <utility>

namespace mini_cache::detail {

Storage::Storage(std::size_t reserve_capacity) {
    if (reserve_capacity != 0) {
        entries_.reserve(reserve_capacity);
    }
}

std::size_t Storage::memory_bytes_for(const Key& key, const Value& value) {
    if (key.size() > std::numeric_limits<std::size_t>::max() - value.size()) {
        throw std::length_error("cache key and value size overflow");
    }
    return key.size() + value.size();
}

Storage::UpsertResult Storage::upsert(
    Key key,
    Value value,
    std::optional<TimePoint> expires_at) {
    const std::size_t new_memory_bytes = memory_bytes_for(key, value);
    const auto existing = entries_.find(key);

    if (existing != entries_.end()) {
        const std::size_t old_memory_bytes = existing->second.memory_bytes;
        if (new_memory_bytes > old_memory_bytes) {
            const std::size_t increase = new_memory_bytes - old_memory_bytes;
            if (memory_bytes_ > std::numeric_limits<std::size_t>::max() - increase) {
                throw std::length_error("cache memory accounting overflow");
            }
        }

        Value replacement(std::move(value));
        existing->second.value.swap(replacement);
        existing->second.expires_at = expires_at;
        existing->second.memory_bytes = new_memory_bytes;

        if (new_memory_bytes > old_memory_bytes) {
            memory_bytes_ += new_memory_bytes - old_memory_bytes;
        } else {
            memory_bytes_ -= old_memory_bytes - new_memory_bytes;
        }

        return UpsertResult{existing, false};
    }

    if (memory_bytes_ > std::numeric_limits<std::size_t>::max() - new_memory_bytes) {
        throw std::length_error("cache memory accounting overflow");
    }

    StoredEntry entry{std::move(value), expires_at, new_memory_bytes};
    auto result = entries_.emplace(std::move(key), std::move(entry));
    if (!result.second) {
        throw std::logic_error("cache storage insertion state changed unexpectedly");
    }

    memory_bytes_ += new_memory_bytes;
    return UpsertResult{result.first, true};
}

bool Storage::update_existing(
    const Key& key,
    Value value,
    std::optional<TimePoint> expires_at,
    std::size_t new_memory_bytes) noexcept {
    const auto position = entries_.find(key);
    if (position == entries_.end()) {
        return false;
    }

    const std::size_t old_memory_bytes = position->second.memory_bytes;
    position->second.value.swap(value);
    position->second.expires_at = expires_at;
    position->second.memory_bytes = new_memory_bytes;

    if (new_memory_bytes > old_memory_bytes) {
        memory_bytes_ += new_memory_bytes - old_memory_bytes;
    } else {
        memory_bytes_ -= old_memory_bytes - new_memory_bytes;
    }
    return true;
}

StoredEntry* Storage::find(const Key& key) noexcept {
    const auto position = entries_.find(key);
    return position == entries_.end() ? nullptr : &position->second;
}

const StoredEntry* Storage::find(const Key& key) const noexcept {
    const auto position = entries_.find(key);
    return position == entries_.end() ? nullptr : &position->second;
}

bool Storage::erase(const Key& key) noexcept {
    const auto position = entries_.find(key);
    if (position == entries_.end()) {
        return false;
    }
    erase(position);
    return true;
}

Storage::iterator Storage::erase(iterator position) noexcept {
    memory_bytes_ -= position->second.memory_bytes;
    return entries_.erase(position);
}

void Storage::clear() noexcept {
    entries_.clear();
    memory_bytes_ = 0;
}

std::size_t Storage::size() const noexcept {
    return entries_.size();
}

std::size_t Storage::memory_bytes() const noexcept {
    return memory_bytes_;
}

Storage::iterator Storage::begin() noexcept {
    return entries_.begin();
}

Storage::iterator Storage::end() noexcept {
    return entries_.end();
}

Storage::const_iterator Storage::begin() const noexcept {
    return entries_.begin();
}

Storage::const_iterator Storage::end() const noexcept {
    return entries_.end();
}

} // namespace mini_cache::detail

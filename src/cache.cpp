#include "cache.h"

#include "eviction.h"
#include "expiry.h"
#include "storage.h"

#include <limits>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace mini_cache {

namespace {

using Clock = detail::Clock;
using TimePoint = detail::TimePoint;

CacheConfig validate_config(CacheConfig config) {
    if (config.default_ttl.has_value() && config.default_ttl->count() < 0) {
        throw std::invalid_argument("cache default TTL cannot be negative");
    }
    return config;
}

void saturating_increment(std::uint64_t& counter) noexcept {
    if (counter != std::numeric_limits<std::uint64_t>::max()) {
        ++counter;
    }
}

bool memory_would_exceed(
    std::size_t base,
    std::size_t additional,
    std::size_t limit) noexcept {
    if (base > std::numeric_limits<std::size_t>::max() - additional) {
        return true;
    }
    return limit != 0 && base + additional > limit;
}

} // namespace

struct Cache::Impl {
    struct LoadState {
        std::mutex mutex;
        std::condition_variable condition;
        bool done{false};
        std::optional<Value> value;
        std::exception_ptr error;
    };

    explicit Impl(CacheConfig config)
        : config_(validate_config(std::move(config))),
          storage_(config_.max_capacity),
          eviction_(detail::make_policy(config_.eviction_policy, config_.max_capacity)) {}

    void put(Key key, Value value, Ttl ttl) {
        std::unique_lock lock(mutex_);
        const TimePoint now = current_time();
        const auto expires_at = detail::ExpiryManager::expiry_from_ttl(ttl, now);
        cleanup_expired_locked(now);

        // A zero TTL is an immediate, non-stored value. When replacing a key,
        // removing the old value is the only observable effect.
        if (ttl.has_value() && ttl->count() == 0) {
            remove_locked(key);
            return;
        }

        const std::size_t new_memory_bytes = detail::Storage::memory_bytes_for(key, value);
        const auto* existing = storage_.find(key);

        if (existing != nullptr) {
            if (config_.max_memory_bytes != 0 && new_memory_bytes > config_.max_memory_bytes) {
                throw std::length_error("cache entry exceeds the configured memory limit");
            }

            expiry_.track(key, expires_at);
            if (!storage_.update_existing(key, std::move(value), expires_at, new_memory_bytes)) {
                throw std::logic_error("cache entry disappeared during update");
            }
            eviction_->on_access(key);
            enforce_memory_limit_locked(&key);
            return;
        }

        if (config_.max_capacity == 0) {
            throw std::length_error("cache capacity is zero; entry cannot be stored");
        }
        if (config_.max_memory_bytes != 0 && new_memory_bytes > config_.max_memory_bytes) {
            throw std::length_error("cache entry exceeds the configured memory limit");
        }

        const auto result = storage_.upsert(std::move(key), std::move(value), expires_at);
        try {
            eviction_->on_insert(result.position->first);
            expiry_.track(result.position->first, expires_at);
        } catch (...) {
            expiry_.erase(result.position->first);
            eviction_->on_erase(result.position->first);
            storage_.erase(result.position);
            throw;
        }

        try {
            enforce_limits_locked(&result.position->first);
        } catch (...) {
            expiry_.erase(result.position->first);
            eviction_->on_erase(result.position->first);
            storage_.erase(result.position);
            throw;
        }
    }

    void put_with_default_ttl(Key key, Value value) {
        put(std::move(key), std::move(value), config_.default_ttl);
    }

    Value get_or_set_with_ttl(Key key, Loader loader, Ttl ttl) {
        if (!loader) {
            throw std::invalid_argument("get_or_set requires a non-empty loader");
        }
        if (ttl.has_value() && ttl->count() < 0) {
            throw std::invalid_argument("cache TTL cannot be negative");
        }

        std::shared_ptr<LoadState> state;
        bool is_loader = false;
        {
            std::unique_lock lock(mutex_);
            cleanup_expired_locked(current_time());

            if (auto* entry = storage_.find(key); entry != nullptr) {
                eviction_->on_access(key);
                Value result = entry->value;
                saturating_increment(stats_.hits);
                return result;
            }

            saturating_increment(stats_.misses);
            const auto existing = in_flight_.find(key);
            if (existing != in_flight_.end()) {
                state = existing->second;
            } else {
                state = std::make_shared<LoadState>();
                in_flight_.emplace(key, state);
                is_loader = true;
            }
        }

        if (!is_loader) {
            std::unique_lock state_lock(state->mutex);
            state->condition.wait(state_lock, [&state] { return state->done; });
            if (state->error) {
                std::rethrow_exception(state->error);
            }
            return *state->value;
        }

        try {
            // The loader is deliberately outside mutex_ to avoid blocking all
            // cache operations during expensive user work.
            Value loaded = loader();
            put(key, loaded, ttl);
            complete_load(key, state, std::move(loaded), nullptr);
            return *state->value;
        } catch (...) {
            const auto error = std::current_exception();
            complete_load(key, state, std::nullopt, error);
            std::rethrow_exception(error);
        }
    }

    Value get_or_set_with_default_ttl(Key key, Loader loader) {
        return get_or_set_with_ttl(std::move(key), std::move(loader), config_.default_ttl);
    }

    void complete_load(
        const Key& key,
        const std::shared_ptr<LoadState>& state,
        std::optional<Value> value,
        std::exception_ptr error) noexcept {
        {
            std::lock_guard state_lock(state->mutex);
            state->value = std::move(value);
            state->error = error;
            state->done = true;
        }
        state->condition.notify_all();

        std::lock_guard cache_lock(mutex_);
        const auto in_flight = in_flight_.find(key);
        if (in_flight != in_flight_.end() && in_flight->second == state) {
            in_flight_.erase(in_flight);
        }
    }

    TimePoint current_time() const {
        return config_.clock_now ? config_.clock_now() : Clock::now();
    }

    std::optional<Value> get(const Key& key) {
        std::unique_lock lock(mutex_);
        cleanup_expired_locked(current_time());

        auto* entry = storage_.find(key);
        if (entry == nullptr) {
            saturating_increment(stats_.misses);
            return std::nullopt;
        }

        eviction_->on_access(key);
        Value result = entry->value;
        saturating_increment(stats_.hits);
        return result;
    }

    bool contains(const Key& key) const {
        std::unique_lock lock(mutex_);
        cleanup_expired_locked(current_time());
        return storage_.find(key) != nullptr;
    }

    bool erase(const Key& key) {
        std::unique_lock lock(mutex_);
        cleanup_expired_locked(current_time());
        return remove_locked(key);
    }

    void clear() {
        std::unique_lock lock(mutex_);
        storage_.clear();
        eviction_->clear();
        expiry_.clear();
    }

    std::size_t size() const {
        std::unique_lock lock(mutex_);
        cleanup_expired_locked(current_time());
        return storage_.size();
    }

    CacheStats stats() const {
        std::unique_lock lock(mutex_);
        cleanup_expired_locked(current_time());

        CacheStats snapshot = stats_;
        snapshot.current_size = storage_.size();
        snapshot.current_memory_bytes = storage_.memory_bytes();
        return snapshot;
    }

private:
    void cleanup_expired_locked(TimePoint now) const {
        while (const auto key = expiry_.take_expired(now)) {
            const auto* entry = storage_.find(*key);
            if (entry == nullptr || !detail::ExpiryManager::is_expired(entry->expires_at, now)) {
                continue;
            }

            eviction_->on_erase(*key);
            storage_.erase(*key);
            saturating_increment(stats_.expired_entries);
        }
    }

    bool remove_locked(const Key& key) {
        const auto* entry = storage_.find(key);
        if (entry == nullptr) {
            return false;
        }
        expiry_.erase(key);
        eviction_->on_erase(key);
        storage_.erase(key);
        return true;
    }

    bool evict_one_locked(const Key* protected_key) {
        auto victim = eviction_->evict(protected_key);
        if (!victim.has_value()) {
            return false;
        }
        expiry_.erase(*victim);
        if (!storage_.erase(*victim)) {
            throw std::logic_error("cache storage and eviction policy diverged");
        }
        saturating_increment(stats_.evictions);
        return true;
    }

    void enforce_memory_limit_locked(const Key* protected_key) {
        while (memory_would_exceed(storage_.memory_bytes(), 0, config_.max_memory_bytes)) {
            if (!evict_one_locked(protected_key)) {
                throw std::length_error("cache entry cannot fit within configured memory limit");
            }
        }
    }

    void enforce_limits_locked(const Key* protected_key) {
        while (storage_.size() > config_.max_capacity ||
               memory_would_exceed(storage_.memory_bytes(), 0, config_.max_memory_bytes)) {
            if (!evict_one_locked(protected_key)) {
                throw std::length_error("cache entry cannot fit within configured limits");
            }
        }
    }

    CacheConfig config_;
    mutable std::mutex mutex_;
    mutable detail::Storage storage_;
    mutable detail::ExpiryManager expiry_;
    std::unique_ptr<detail::EvictionPolicy> eviction_;
    mutable CacheStats stats_;
    std::unordered_map<Key, std::shared_ptr<LoadState>> in_flight_;
};

Cache::Cache(CacheConfig config)
    : impl_(std::make_unique<Impl>(std::move(config))) {}

Cache::~Cache() = default;

Cache::Cache(Cache&&) noexcept = default;
Cache& Cache::operator=(Cache&&) noexcept = default;

void Cache::put(Key key, Value value) {
    require_impl().put_with_default_ttl(std::move(key), std::move(value));
}

void Cache::put(Key key, Value value, std::chrono::seconds ttl) {
    require_impl().put(std::move(key), std::move(value), Ttl{ttl});
}

void Cache::put(Key key, Value value, Ttl ttl) {
    require_impl().put(std::move(key), std::move(value), std::move(ttl));
}

Value Cache::get_or_set(Key key, Loader loader) {
    return require_impl().get_or_set_with_default_ttl(std::move(key), std::move(loader));
}

Value Cache::get_or_set(Key key, Loader loader, std::chrono::seconds ttl) {
    return require_impl().get_or_set_with_ttl(
        std::move(key), std::move(loader), Ttl{ttl});
}

Value Cache::get_or_set(Key key, Loader loader, Ttl ttl) {
    return require_impl().get_or_set_with_ttl(
        std::move(key), std::move(loader), std::move(ttl));
}

std::optional<Value> Cache::get(const Key& key) {
    return require_impl().get(key);
}

bool Cache::contains(const Key& key) const {
    return require_impl().contains(key);
}

bool Cache::erase(const Key& key) {
    return require_impl().erase(key);
}

void Cache::clear() {
    require_impl().clear();
}

std::size_t Cache::size() const {
    return require_impl().size();
}

CacheStats Cache::stats() const {
    return require_impl().stats();
}

Cache::Impl& Cache::require_impl() {
    if (!impl_) {
        throw std::logic_error("cache operation on moved-from object");
    }
    return *impl_;
}

const Cache::Impl& Cache::require_impl() const {
    if (!impl_) {
        throw std::logic_error("cache operation on moved-from object");
    }
    return *impl_;
}

} // namespace mini_cache

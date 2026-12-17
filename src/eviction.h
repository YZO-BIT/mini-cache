#pragma once

#include "types.h"

#include <list>
#include <map>
#include <memory>
#include <optional>
#include <unordered_map>

namespace mini_cache::detail {

class EvictionPolicy {
public:
    virtual ~EvictionPolicy() = default;

    virtual void on_insert(const Key& key) = 0;
    virtual void on_access(const Key& key) = 0;
    virtual void on_erase(const Key& key) noexcept = 0;

    // Removes and returns a victim. An optional protected key is excluded.
    virtual std::optional<Key> evict(const Key* protected_key) = 0;
    virtual void clear() noexcept = 0;
    virtual std::size_t size() const noexcept = 0;
};

class LruEvictionPolicy final : public EvictionPolicy {
public:
    explicit LruEvictionPolicy(std::size_t reserve_capacity);

    void on_insert(const Key& key) override;
    void on_access(const Key& key) override;
    void on_erase(const Key& key) noexcept override;
    std::optional<Key> evict(const Key* protected_key) override;
    void clear() noexcept override;
    std::size_t size() const noexcept override;

private:
    using Order = std::list<Key>;
    using Iterator = Order::iterator;

    Order order_;
    std::unordered_map<Key, Iterator> positions_;
};

class FifoEvictionPolicy final : public EvictionPolicy {
public:
    explicit FifoEvictionPolicy(std::size_t reserve_capacity);

    void on_insert(const Key& key) override;
    void on_access(const Key& key) override;
    void on_erase(const Key& key) noexcept override;
    std::optional<Key> evict(const Key* protected_key) override;
    void clear() noexcept override;
    std::size_t size() const noexcept override;

private:
    using Order = std::list<Key>;
    using Iterator = Order::iterator;

    Order order_;
    std::unordered_map<Key, Iterator> positions_;
};

class LfuEvictionPolicy final : public EvictionPolicy {
public:
    explicit LfuEvictionPolicy(std::size_t reserve_capacity);

    void on_insert(const Key& key) override;
    void on_access(const Key& key) override;
    void on_erase(const Key& key) noexcept override;
    std::optional<Key> evict(const Key* protected_key) override;
    void clear() noexcept override;
    std::size_t size() const noexcept override;

private:
    using Bucket = std::list<Key>;
    using BucketIterator = Bucket::iterator;

    struct Position {
        std::size_t frequency;
        BucketIterator iterator;
    };

    using Buckets = std::map<std::size_t, Bucket>;

    Buckets buckets_;
    std::unordered_map<Key, Position> positions_;
};

std::unique_ptr<EvictionPolicy> make_policy(
    EvictionPolicyKind kind,
    std::size_t reserve_capacity);

} // namespace mini_cache::detail

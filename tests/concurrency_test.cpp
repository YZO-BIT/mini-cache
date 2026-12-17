#include "cache.h"
#include "test_framework.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using mini_cache::Cache;
using mini_cache::CacheConfig;

namespace {

struct ManualClock {
    mini_cache::TimePoint current{};
    std::mutex mutex;

    mini_cache::TimePoint now() {
        std::lock_guard lock(mutex);
        return current;
    }

    void advance(std::chrono::seconds duration) {
        std::lock_guard lock(mutex);
        current += duration;
    }
};

} // namespace

MINI_CACHE_TEST(concurrent_readers_and_writers_are_safe) {
    Cache cache(CacheConfig{128, 0, std::nullopt});
    std::atomic<bool> failed{false};
    std::vector<std::thread> workers;

    for (int worker = 0; worker < 8; ++worker) {
        workers.emplace_back([&cache, &failed, worker] {
            try {
                for (int iteration = 0; iteration < 1000; ++iteration) {
                    const std::string key = "key-" + std::to_string((worker + iteration) % 64);
                    if (worker % 2 == 0) {
                        cache.put(key, std::to_string(iteration));
                    } else {
                        (void)cache.get(key);
                        (void)cache.contains(key);
                    }
                    if (iteration % 97 == 0) {
                        (void)cache.erase(key);
                    }
                }
            } catch (...) {
                failed.store(true, std::memory_order_relaxed);
            }
        });
    }

    for (auto& worker : workers) {
        worker.join();
    }

    REQUIRE(!failed.load(std::memory_order_relaxed));
    REQUIRE(cache.size() <= 128);
    REQUIRE(cache.stats().current_size <= 128);
}

MINI_CACHE_TEST(concurrent_expiration_and_eviction_are_safe) {
    const auto clock = std::make_shared<ManualClock>();
    CacheConfig config{16, 64, std::nullopt};
    config.clock_now = [clock] { return clock->now(); };
    Cache cache(config);
    std::vector<std::thread> workers;

    for (int worker = 0; worker < 4; ++worker) {
        workers.emplace_back([&cache, worker] {
            for (int iteration = 0; iteration < 250; ++iteration) {
                const std::string key = "expiring-" + std::to_string((worker + iteration) % 32);
                cache.put(key, "value", std::chrono::seconds{10});
                (void)cache.get(key);
            }
        });
    }

    for (auto& worker : workers) {
        worker.join();
    }

    clock->advance(std::chrono::seconds{10});
    REQUIRE(cache.size() <= 16);
    REQUIRE(cache.stats().current_memory_bytes <= 64);
}

MINI_CACHE_TEST(concurrent_get_or_set_runs_one_loader) {
    Cache cache(CacheConfig{16, 0, std::nullopt});
    constexpr int worker_count = 8;
    std::atomic<int> entered{0};
    std::atomic<int> loader_calls{0};
    std::mutex gate_mutex;
    std::condition_variable gate;
    std::atomic<bool> start{false};
    std::vector<std::thread> workers;
    std::vector<std::string> results(worker_count);
    std::atomic<bool> failed{false};

    for (int worker = 0; worker < worker_count; ++worker) {
        workers.emplace_back([&, worker] {
            while (!start.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            entered.fetch_add(1, std::memory_order_release);
            gate.notify_all();
            try {
                results[worker] = cache.get_or_set("shared", [&] {
                    loader_calls.fetch_add(1, std::memory_order_relaxed);
                    std::unique_lock lock(gate_mutex);
                    gate.wait(lock, [&] {
                        return entered.load(std::memory_order_acquire) == worker_count;
                    });
                    return std::string("loaded");
                });
            } catch (...) {
                failed.store(true, std::memory_order_relaxed);
            }
        });
    }

    start.store(true, std::memory_order_release);
    gate.notify_all();
    for (auto& worker : workers) {
        worker.join();
    }

    REQUIRE(!failed.load(std::memory_order_relaxed));
    REQUIRE(loader_calls.load(std::memory_order_relaxed) == 1);
    for (const auto& result : results) {
        REQUIRE(result == "loaded");
    }
}

MINI_CACHE_TEST(concurrent_get_or_set_propagates_loader_exception) {
    Cache cache(CacheConfig{16, 0, std::nullopt});
    constexpr int worker_count = 4;
    std::atomic<int> entered{0};
    std::atomic<int> loader_calls{0};
    std::mutex gate_mutex;
    std::condition_variable gate;
    std::atomic<bool> start{false};
    std::vector<std::thread> workers;
    std::atomic<int> failures{0};

    for (int worker = 0; worker < worker_count; ++worker) {
        workers.emplace_back([&] {
            while (!start.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            entered.fetch_add(1, std::memory_order_release);
            gate.notify_all();
            try {
                (void)cache.get_or_set("failed", [&] {
                    loader_calls.fetch_add(1, std::memory_order_relaxed);
                    std::unique_lock lock(gate_mutex);
                    gate.wait(lock, [&] {
                        return entered.load(std::memory_order_acquire) == worker_count;
                    });
                    throw std::runtime_error("expected loader error");
                    return std::string{};
                });
            } catch (const std::runtime_error&) {
                failures.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    start.store(true, std::memory_order_release);
    gate.notify_all();
    for (auto& worker : workers) {
        worker.join();
    }

    REQUIRE(failures.load(std::memory_order_relaxed) == worker_count);
    REQUIRE(loader_calls.load(std::memory_order_relaxed) == 1);
    REQUIRE(!cache.contains("failed"));
}

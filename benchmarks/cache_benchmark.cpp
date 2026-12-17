#include "cache.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
using Micros = std::chrono::duration<double, std::micro>;

enum class Workload {
    Get,
    Put,
    Mixed,
};

struct Metrics {
    double operations_per_second{0.0};
    double average_microseconds{0.0};
    double p50_microseconds{0.0};
    double p95_microseconds{0.0};
    double p99_microseconds{0.0};
    double hit_ratio{0.0};
    double miss_ratio{0.0};
};

const char* policy_name(mini_cache::EvictionPolicyKind policy) {
    switch (policy) {
    case mini_cache::EvictionPolicyKind::Lru:
        return "lru";
    case mini_cache::EvictionPolicyKind::Lfu:
        return "lfu";
    case mini_cache::EvictionPolicyKind::Fifo:
        return "fifo";
    }
    return "unknown";
}

const char* workload_name(Workload workload) {
    switch (workload) {
    case Workload::Get:
        return "get";
    case Workload::Put:
        return "put";
    case Workload::Mixed:
        return "mixed";
    }
    return "unknown";
}

std::string make_key(std::size_t size, std::size_t index) {
    const std::string suffix = std::to_string(index);
    if (suffix.size() >= size) {
        return suffix;
    }
    return std::string(size - suffix.size(), static_cast<char>('a' + index % 26)) + suffix;
}

std::string make_value(std::size_t size, char seed) {
    return std::string(size, seed);
}

std::vector<std::string> make_keys(std::size_t count, std::size_t key_size) {
    std::vector<std::string> keys;
    keys.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        keys.push_back(make_key(key_size, index));
    }
    return keys;
}

double percentile(std::vector<double>& samples, double fraction) {
    if (samples.empty()) {
        return 0.0;
    }
    std::sort(samples.begin(), samples.end());
    const auto index = static_cast<std::size_t>(fraction * static_cast<double>(samples.size() - 1));
    return samples[index];
}

Metrics finalize_metrics(
    std::size_t operations,
    double elapsed_seconds,
    std::vector<double> latencies,
    const mini_cache::CacheStats& stats) {
    double total_latency = 0.0;
    for (const double latency : latencies) {
        total_latency += latency;
    }

    const double lookups = static_cast<double>(stats.hits + stats.misses);
    Metrics result;
    result.operations_per_second = elapsed_seconds == 0.0
        ? 0.0
        : static_cast<double>(operations) / elapsed_seconds;
    result.average_microseconds = latencies.empty() ? 0.0 : total_latency / latencies.size();
    result.p50_microseconds = percentile(latencies, 0.50);
    result.p95_microseconds = percentile(latencies, 0.95);
    result.p99_microseconds = percentile(latencies, 0.99);
    result.hit_ratio = lookups == 0.0 ? 0.0 : static_cast<double>(stats.hits) / lookups;
    result.miss_ratio = lookups == 0.0 ? 0.0 : static_cast<double>(stats.misses) / lookups;
    return result;
}

void prepare_cache(
    mini_cache::Cache& cache,
    const std::vector<std::string>& keys,
    std::size_t value_size) {
    for (const auto& key : keys) {
        cache.put(key, make_value(value_size, 'v'));
    }
}

Metrics run_single_thread(
    mini_cache::EvictionPolicyKind policy,
    std::size_t capacity,
    std::size_t key_size,
    std::size_t value_size,
    Workload workload,
    std::size_t operations) {
    mini_cache::CacheConfig config;
    config.max_capacity = capacity;
    config.eviction_policy = policy;
    mini_cache::Cache cache(config);
    const auto keys = make_keys(std::min<std::size_t>(capacity, 256), key_size);
    prepare_cache(cache, keys, value_size);
    const std::string missing_key = make_key(key_size, capacity + 100'000);

    std::vector<double> latencies;
    latencies.reserve(operations);
    volatile std::size_t sink = 0;
    const auto begin = Clock::now();
    for (std::size_t index = 0; index < operations; ++index) {
        const auto operation_begin = Clock::now();
        if (workload == Workload::Get || (workload == Workload::Mixed && index % 2 == 0)) {
            const auto& key = workload == Workload::Mixed && index % 4 == 0
                ? missing_key
                : keys[index % keys.size()];
            const auto value = cache.get(key);
            if (value.has_value()) {
                sink += value->size();
            }
        } else {
            const auto& key = keys[index % keys.size()];
            cache.put(key, make_value(value_size, 'p'));
        }
        latencies.push_back(Micros(Clock::now() - operation_begin).count());
    }
    const double elapsed = std::chrono::duration<double>(Clock::now() - begin).count();
    (void)sink;
    return finalize_metrics(operations, elapsed, std::move(latencies), cache.stats());
}

Metrics run_multi_thread(
    mini_cache::EvictionPolicyKind policy,
    std::size_t capacity,
    std::size_t key_size,
    std::size_t value_size,
    Workload workload,
    std::size_t thread_count,
    std::size_t operations_per_thread) {
    mini_cache::CacheConfig config;
    config.max_capacity = capacity;
    config.eviction_policy = policy;
    mini_cache::Cache cache(config);
    const auto keys = make_keys(std::min<std::size_t>(capacity, 256), key_size);
    prepare_cache(cache, keys, value_size);
    const std::string missing_key = make_key(key_size, capacity + 100'000);

    std::vector<std::vector<double>> latencies(thread_count);
    std::vector<std::thread> workers;
    workers.reserve(thread_count);
    std::atomic<bool> start{false};
    for (std::size_t worker = 0; worker < thread_count; ++worker) {
        latencies[worker].reserve(operations_per_thread);
        workers.emplace_back([&, worker] {
            while (!start.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            volatile std::size_t sink = 0;
            for (std::size_t index = 0; index < operations_per_thread; ++index) {
                const auto operation_begin = Clock::now();
                if (workload == Workload::Get ||
                    (workload == Workload::Mixed && index % 2 == 0)) {
                    const auto& key = workload == Workload::Mixed && index % 4 == 0
                        ? missing_key
                        : keys[(index + worker) % keys.size()];
                    const auto value = cache.get(key);
                    if (value.has_value()) {
                        sink += value->size();
                    }
                } else {
                    const auto& key = keys[(index + worker) % keys.size()];
                    cache.put(key, make_value(value_size, 'p'));
                }
                latencies[worker].push_back(Micros(Clock::now() - operation_begin).count());
            }
            (void)sink;
        });
    }

    const auto begin = Clock::now();
    start.store(true, std::memory_order_release);
    for (auto& worker : workers) {
        worker.join();
    }
    const double elapsed = std::chrono::duration<double>(Clock::now() - begin).count();

    std::vector<double> all_latencies;
    all_latencies.reserve(thread_count * operations_per_thread);
    for (auto& worker_latencies : latencies) {
        all_latencies.insert(
            all_latencies.end(),
            std::make_move_iterator(worker_latencies.begin()),
            std::make_move_iterator(worker_latencies.end()));
    }
    return finalize_metrics(
        thread_count * operations_per_thread,
        elapsed,
        std::move(all_latencies),
        cache.stats());
}

void print_header() {
    std::cout << "mode,policy,threads,capacity,key_size,value_size,workload,"
                 "ops_per_sec,avg_us,p50_us,p95_us,p99_us,hit_ratio,miss_ratio\n";
}

void print_result(
    const char* mode,
    mini_cache::EvictionPolicyKind policy,
    std::size_t threads,
    std::size_t capacity,
    std::size_t key_size,
    std::size_t value_size,
    Workload workload,
    const Metrics& metrics) {
    std::cout << mode << ',' << policy_name(policy) << ',' << threads << ',' << capacity << ','
              << key_size << ',' << value_size << ',' << workload_name(workload) << ','
              << std::fixed << std::setprecision(2)
              << metrics.operations_per_second << ',' << metrics.average_microseconds << ','
              << metrics.p50_microseconds << ',' << metrics.p95_microseconds << ','
              << metrics.p99_microseconds << ',' << metrics.hit_ratio << ','
              << metrics.miss_ratio << '\n';
}

} // namespace

int main() {
    constexpr std::size_t single_thread_operations = 20'000;
    constexpr std::size_t multi_thread_operations = 10'000;

    std::cout << "# compiler=" << __VERSION__ << '\n';
    std::cout << "# clock=steady_clock, build=Release recommended, latency=per-operation wall time\n";
    std::cout << "# multi-thread scaling is the lock-contention proxy; mutex wait time is not instrumented\n";
    print_header();

    for (const auto policy : {mini_cache::EvictionPolicyKind::Lru,
                              mini_cache::EvictionPolicyKind::Lfu,
                              mini_cache::EvictionPolicyKind::Fifo}) {
        for (const std::size_t capacity : {64U, 1024U}) {
            for (const std::size_t key_size : {8U, 32U}) {
                for (const std::size_t value_size : {16U, 256U}) {
                    for (const auto workload : {Workload::Get, Workload::Put, Workload::Mixed}) {
                        print_result(
                            "single",
                            policy,
                            1,
                            capacity,
                            key_size,
                            value_size,
                            workload,
                            run_single_thread(
                                policy,
                                capacity,
                                key_size,
                                value_size,
                                workload,
                                single_thread_operations));
                    }
                }
            }
        }
    }

    for (const auto policy : {mini_cache::EvictionPolicyKind::Lru,
                              mini_cache::EvictionPolicyKind::Lfu,
                              mini_cache::EvictionPolicyKind::Fifo}) {
        for (const std::size_t threads : {1U, 2U, 4U, 8U, 16U}) {
            for (const auto workload : {Workload::Get, Workload::Put, Workload::Mixed}) {
                print_result(
                    "multi",
                    policy,
                    threads,
                    1024,
                    16,
                    64,
                    workload,
                    run_multi_thread(
                        policy,
                        1024,
                        16,
                        64,
                        workload,
                        threads,
                        multi_thread_operations));
            }
        }
    }
}

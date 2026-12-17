#pragma once

#include <exception>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace mini_cache_test {

class Failure final : public std::runtime_error {
public:
    explicit Failure(const std::string& message)
        : std::runtime_error(message) {}
};

struct TestCase {
    const char* name;
    void (*function)();
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

class Registrar {
public:
    Registrar(const char* name, void (*function)()) {
        registry().push_back(TestCase{name, function});
    }
};

inline void require(bool condition, const char* expression, const char* file, int line) {
    if (!condition) {
        std::ostringstream message;
        message << file << ':' << line << ": requirement failed: " << expression;
        throw Failure(message.str());
    }
}

inline int run_all() {
    std::size_t passed = 0;
    for (const auto& test : registry()) {
        try {
            test.function();
            ++passed;
            std::cout << "[PASS] " << test.name << '\n';
        } catch (const std::exception& error) {
            std::cerr << "[FAIL] " << test.name << ": " << error.what() << '\n';
        } catch (...) {
            std::cerr << "[FAIL] " << test.name << ": unknown exception\n";
        }
    }

    std::cout << passed << '/' << registry().size() << " tests passed\n";
    return passed == registry().size() ? 0 : 1;
}

} // namespace mini_cache_test

#define MINI_CACHE_TEST(name) \
    void name(); \
    static ::mini_cache_test::Registrar registrar_##name(#name, &name); \
    void name()

#define REQUIRE(expression) \
    ::mini_cache_test::require(static_cast<bool>(expression), #expression, __FILE__, __LINE__)

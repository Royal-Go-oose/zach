#pragma once
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace testing {
using test = std::pair<std::string, void (*)()>;
inline std::vector<test>& suite() {
    static std::vector<test> all;
    return all;
}
struct registration {
    registration(const char* name, void (*fn)()) { suite().emplace_back(name, fn); }
};
struct temp_dir {
    std::filesystem::path path;
    temp_dir() {
        std::random_device rd;
        do {
            path = std::filesystem::temp_directory_path() /
                   ("v3-" + std::to_string(rd()) + "-" + std::to_string(rd()));
        } while (!std::filesystem::create_directory(path));
    }
    temp_dir(const temp_dir&) = delete;
    ~temp_dir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};
template <class E, class F> E expect(F call) {
    try {
        call();
    } catch (const E& e) {
        return e;
    }
    throw std::runtime_error("Expected exception was not thrown");
}
} // namespace testing
#define TEST(name)                                                                                 \
    static void name();                                                                            \
    static testing::registration reg_##name(#name, name);                                          \
    static void name()
#define CHECK(...)                                                                                 \
    do {                                                                                           \
        if (!(__VA_ARGS__))                                                                        \
            throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +      \
                                     " " #__VA_ARGS__);                                            \
    } while (false)
#define THROWS(type, ...) testing::expect<type>([&] { (void)(__VA_ARGS__); })

int main(int argc, char** argv) {
    int done = 0, failed = 0;
    for (const auto& [name, fn] : testing::suite()) {
        if (argc > 1 && name != argv[1])
            continue;
        ++done;
        try {
            fn();
        } catch (const std::exception& e) {
            ++failed;
            std::cerr << name << ": " << e.what() << '\n';
        }
    }
    std::cout << done << " tests, " << failed << " failures\n";
    return !done || failed;
}

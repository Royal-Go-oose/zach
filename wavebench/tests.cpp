#include "check.hpp"
#include "scheme.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <latch>
#include <numbers>
#include <thread>

using namespace wavebench;
using testing::temp_dir;
constexpr double pi = std::numbers::pi;
static double sine(double x, double y) {
    return 0.1 * std::sin(pi * x) * std::sin(pi * y);
}
static config setup(std::size_t w = 16, std::size_t h = 12) {
    config c;
    c.grid_w = w;
    c.grid_h = h;
    c.initial = sine;
    c.frame_dir.reset();
    return c;
}
static bool same(const field_t& a, const field_t& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * 8) == 0;
}
// Standalone serial oracle. Three buffers and independent neighbor indexing.
static field_t serial(const config& c, std::size_t steps) {
    int w = c.grid_w, h = c.grid_h;
    bool wrap = c.boundary == edge::periodic;
    field_t a(w * h), b(w * h), out(w * h);
    auto fixed = [&](int i, int j) {
        return c.boundary == edge::fixed && (i == 0 || j == 0 || i == w - 1 || j == h - 1);
    };
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            if (fixed(i, j))
                continue;
            double x = double(i) / (wrap ? w : w - 1), y = double(j) / (wrap ? h : h - 1);
            a[j * w + i] = c.initial(x, y);
            b[j * w + i] = c.initial_prev ? c.initial_prev(x, y) : a[j * w + i];
        }
    auto index = [&](int i, int n) {
        if (wrap)
            return (i + n) % n;
        return i < 0 ? 1 : i == n ? n - 2 : i;
    };
    auto get = [&](int i, int j) { return a[index(j, h) * w + index(i, w)]; };
    while (steps--) {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) {
                if (fixed(i, j))
                    continue;
                int k = j * w + i;
                double u = a[k];
                double lap = get(i + 1, j) + get(i - 1, j) + get(i, j + 1) + get(i, j - 1) - 4 * u;
                out[k] = 2 * u - b[k] + c.rho * c.rho * lap - c.gamma * c.rho * (u - b[k]);
            }
        b.swap(a);
        a.swap(out);
    }
    return a;
}
TEST(config_validation) {
    auto c = setup();
    c.rho = 0.71;
    THROWS(config_error, bench{c});
    c = setup(2, 8);
    THROWS(config_error, bench{c});
    c = setup();
    c.initial = {};
    THROWS(config_error, bench{c});
    c = setup();
    c.threads = 0;
    THROWS(config_error, bench{c});
    c = setup();
    c.regions = 0;
    THROWS(config_error, bench{c});
}
TEST(cfl_boundary) {
    auto c = setup();
    c.rho = std::numbers::sqrt2 / 2;
    CHECK(bench(c).field().size() == 192);
}
TEST(rectangles) {
    for (auto count : {1, 3, 7, 16, 23, 113}) {
        auto c = setup(11, 7);
        c.regions = count;
        std::vector<int> seen(77);
        auto blocks = detail::partition(c);
        CHECK(blocks.size() == c.regions);
        for (auto r : blocks)
            for (auto y = r.y0; y < r.y1; ++y)
                for (auto x = r.x0; x < r.x1; ++x)
                    ++seen.at(11 * y + x);
        CHECK(std::all_of(seen.begin(), seen.end(), [](int n) { return n == 1; }));
    }
}
TEST(initial_frame) {
    auto c = setup();
    bench b(c);
    CHECK(same(b.field(), serial(c, 0)));
    CHECK(b.steps_done() == 0);
}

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

TEST(control_run) {
    auto c = setup(12, 9);
    bench b(c);
    for (double expected : {0.09321012448061647, 0.08200267316220067}) {
        b.run(1);
        const auto a = b.field();
        CHECK(std::abs(a[4 * 12 + 5] - expected) < 2e-15);
        CHECK(a[4 * 12] == 0);
    }
}
TEST(serial_50) {
    auto c = setup();
    c.threads = 1;
    bench b(c);
    b.run(50);
    CHECK(same(b.field(), serial(c, 50)));
}
TEST(parallel_200) {
    auto c = setup(256, 256);
    auto golden = serial(c, 200);
    for (int n : {2, 4, 7}) {
        c.threads = n;
        bench b(c);
        b.run(200);
        CHECK(same(b.field(), golden));
    }
}
TEST(two_layers) {
    auto c = setup();
    c.initial_prev = [](double x, double y) { return 0.6 * sine(x, y); };
    bench b(c);
    b.run(3);
    CHECK(same(b.field(), serial(c, 3)));
    CHECK(!same(b.field(), serial(setup(), 3)));
}
TEST(damping_difference) {
    auto c = setup();
    c.gamma = 0.1;
    bench b(c);
    b.run(1);
    CHECK(same(b.field(), serial(setup(), 1)));
    b.run(1);
    CHECK(same(b.field(), serial(c, 2)));
    CHECK(!same(b.field(), serial(setup(), 2)));
}
TEST(fixed_edge) {
    auto c = setup(9, 9);
    c.initial = [](double x, double y) { return x < 0.2 && y == 0.5 ? 1. : 0.; };
    bench b(c);
    CHECK(b.field()[36] == 0);
    b.run(1);
    CHECK(b.field()[36] == 0);
    CHECK(b.field()[38] == 0.25);
}
TEST(mirror_edge) {
    auto c = setup(9, 9);
    c.boundary = edge::mirror;
    c.initial = [](double x, double y) { return x == 0.125 && y == 0.5 ? 1. : 0.; };
    bench b(c);
    b.run(1);
    CHECK(b.field()[36] == 0.5);
    b.run(5);
    auto a = b.field();
    CHECK(same(a, serial(c, 6)));
    for (int i = 0; i < 9; ++i)
        CHECK(a[3 * 9 + i] == a[5 * 9 + i]);
}
TEST(periodic_edge) {
    auto c = setup(8, 8);
    c.boundary = edge::periodic;
    c.initial = [](double x, double y) { return x == 0.875 && y == 0.5 ? 1. : 0.; };
    bench b(c);
    b.run(1);
    CHECK(b.field()[32] == 0.25);
    CHECK(same(b.field(), serial(c, 1)));
}
TEST(symmetry) {
    auto c = setup(65, 49);
    bench b(c);
    b.run(100);
    auto u = b.field();
    for (int y = 0; y < 49; ++y)
        for (int x = 0; x < 65; ++x) {
            CHECK(std::abs(u[65 * y + x] - u[65 * y + 64 - x]) <= 1e-12);
            CHECK(std::abs(u[65 * y + x] - u[65 * (48 - y) + x]) <= 1e-12);
        }
}
TEST(standing_wave_order) {
    auto l2 = [](int n) {
        auto c = setup(n + 1, n + 1);
        double omega = pi * std::sqrt(2.);
        c.initial_prev = [=](double x, double y) {
            return sine(x, y) * std::cos(omega * c.rho / n);
        };
        bench b(c);
        b.run(n);
        auto a = b.field();
        double sum = 0;
        for (int y = 1; y < n; ++y)
            for (int x = 1; x < n; ++x) {
                double exact = sine(double(x) / n, double(y) / n) * std::cos(omega * 0.5);
                double diff = a[y * (n + 1) + x] - exact;
                sum += diff * diff;
            }
        return std::sqrt(sum) / n;
    };
    auto ratio = l2(32) / l2(64);
    std::cout << "L2 ratio " << ratio << '\n';
    CHECK(ratio > 3.9 && ratio < 4.1);
}
TEST(energy_1000) {
    // Orthogonal degenerate modes in quadrature. Their squared amplitudes sum to one.
    auto c = setup(65, 65);
    auto p = [](double x, double y) { return std::sin(pi * x) * std::sin(2 * pi * y); };
    auto q = [](double x, double y) { return std::sin(2 * pi * x) * std::sin(pi * y); };
    double theta = std::acos(1 + c.rho * c.rho * (std::cos(pi / 64) + std::cos(2 * pi / 64) - 2));
    c.initial = p;
    c.initial_prev = [=](double x, double y) {
        return p(x, y) * std::cos(theta) - q(x, y) * std::sin(theta);
    };
    bench b(c);
    double e0 = b.energy();
    CHECK(e0 > 0);
    double max_delta = 0;
    for (int i = 0; i < 10; ++i) {
        b.run(100);
        max_delta = std::max(max_delta, std::abs(b.energy() / e0 - 1));
    }
    std::cout << "quadrature max " << max_delta << '\n';
    CHECK(max_delta <= 1e-6);
    auto generic = setup(65, 65);
    bench a(generic);
    auto initial = a.energy();
    a.run(1000);
    std::cout << "standing drift " << std::abs(a.energy() / initial - 1) << '\n';
    CHECK(same(a.field(), serial(generic, 1000)));
}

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

TEST(early_stop) {
    auto c = setup();
    c.gamma = 0.1;
    c.epsilon = 0.02;
    bench b(c);
    b.run(500);
    CHECK(b.steps_done() > 1 && b.steps_done() < 500);
    CHECK(same(b.field(), serial(c, b.steps_done())));
    for (double v : b.field())
        CHECK(std::abs(v) < *c.epsilon);
}
TEST(limit_only) {
    auto c = setup();
    c.initial = [](double, double) { return 0.; };
    bench b(c);
    b.run(50);
    CHECK(b.steps_done() == 50);
}
TEST(external_stop) {
    auto c = setup();
    std::latch ready(1), proceed(1);
    c.on_step = [&](auto n) {
        if (n == 7) {
            ready.count_down();
            proceed.wait();
        }
    };
    bench b(c);
    std::jthread signal([&] {
        ready.wait();
        b.stop();
        proceed.count_down();
    });
    b.run(300);
    CHECK(b.steps_done() == 7);
    CHECK(same(b.field(), serial(c, 7)));
}
TEST(busy_access) {
    auto c = setup();
    bench* running = nullptr;
    temp_dir d;
    c.on_step = [&](auto) {
        THROWS(error, running->field());
        THROWS(error, running->snapshot(d.path / "busy.bin"));
        THROWS(error, running->run(1));
    };
    bench b(c);
    running = &b;
    b.run(2);
    CHECK(!std::filesystem::exists(d.path / "busy.bin"));
    CHECK(b.field().size() == 192);
}
TEST(numerics_failure) {
    auto c = setup();
    c.inject_nan = injection{3, 5, 4};
    bench b(c);
    auto e = THROWS(numerics_error, b.run(30));
    CHECK(e.step == 3 && e.region == 5 && e.i == 5 && e.j == 4);
    CHECK(b.steps_done() == 2);
    CHECK(same(b.field(), serial(c, 2)));
    THROWS(error, b.run(1));
}
TEST(uneven_work) {
    auto c = setup(23, 17);
    for (auto [threads, regions] : {std::pair{8, 1}, {2, 23}, {1, 1}, {5, 7}, {3, 500}}) {
        c.regions = regions;
        c.threads = threads;
        bench b(c);
        b.run(40);
        CHECK(same(b.field(), serial(c, 40)));
    }
}
TEST(resume) {
    auto c = setup();
    bench continuous(c);
    continuous.run(50);
    bench* runner = nullptr;
    c.on_step = [&](auto n) {
        if (n == 17)
            runner->stop();
    };
    bench b(c);
    runner = &b;
    b.run(50);
    CHECK(b.steps_done() == 17);
    b.run(33);
    CHECK(same(b.field(), continuous.field()));
    CHECK(same(b.field(), serial(c, 50)));
}
TEST(frame_roundtrip) {
    temp_dir d;
    auto path = d.path / "probe.bin";
    auto c = setup();
    bench b(c);
    b.run(5);
    b.snapshot(path);
    auto f = read_frame(path);
    CHECK(f.width == 16 && f.height == 12 && f.step == 5);
    CHECK(same(f.data, b.field()));
    CHECK(std::filesystem::file_size(path) == 20 + 16 * 12 * 8);
    std::ifstream in(path, std::ios::binary);
    std::string h(20, 0);
    in.read(h.data(), 20);
    CHECK(h == std::string("WBCH\x01\0\0\0\x10\0\0\0\x0c\0\0\0\x05\0\0\0", 20));
}
TEST(frame_version) {
    temp_dir d;
    auto path = d.path / "probe.bin";
    bench b(setup());
    b.snapshot(path);
    {
        std::fstream out(path, std::ios::binary | std::ios::in | std::ios::out);
        out.seekp(4);
        out.put(2);
    }
    THROWS(error, read_frame(path));
}
TEST(snapshot_frequency) {
    temp_dir d;
    auto c = setup();
    c.frame_dir = d.path;
    std::vector<std::size_t> written;
    auto caller = std::this_thread::get_id();
    c.on_snapshot = [&](auto n) {
        CHECK(std::this_thread::get_id() == caller);
        written.push_back(n);
    };
    bench b(c);
    b.run(31);
    CHECK(std::filesystem::is_empty(d.path));
    b.run(34);
    CHECK(written == std::vector<std::size_t>{32, 64});
    auto first = read_frame(d.path / "frame_0032.bin"),
         second = read_frame(d.path / "frame_0064.bin");
    CHECK(same(first.data, serial(c, 32)));
    CHECK(same(second.data, serial(c, 64)));
}
TEST(snapshot_failure) {
    temp_dir d;
    auto c = setup();
    c.frame_dir = d.path / "missing";
    bench b(c);
    THROWS(error, b.run(40));
    CHECK(b.steps_done() == 32);
    b.run(1);
    CHECK(same(b.field(), serial(c, 33)));
}
TEST(metrics) {
    auto c = setup();
    bench b(c);
    b.run(0);
    CHECK(!b.stats().steps);
    b.run(3);
    b.run(7);
    CHECK(b.stats().steps == 10);
    CHECK(b.steps_done() == 10);
    CHECK(b.stats().threads == 4);
    CHECK(b.stats().regions == 16);
}
TEST(stress) {
    auto c = setup(512, 512);
    c.threads = 8;
    bench b(c);
    b.run(2000);
    CHECK(b.stats().steps == 2000);
    auto a = b.field();
    CHECK(a.size() == 512 * 512);
    CHECK(std::all_of(a.begin(), a.end(), [](double x) { return std::isfinite(x); }));
    CHECK(std::abs(a[256 * 512 + 256]) > 1e-10);
}

// Energy at a half step for the undamped fixed-edge stencil.
static long double discrete_energy(const field_t& a, const field_t& b, const config& c) {
    long double sum = 0;
    for (std::size_t k = 0; k < a.size(); ++k) {
        long double v = (a[k] - b[k]) / c.rho;
        sum += v * v;
        if (k % c.grid_w != 0)
            sum += (a[k] - a[k - 1]) * (b[k] - b[k - 1]);
        if (k >= c.grid_w)
            sum += (a[k] - a[k - c.grid_w]) * (b[k] - b[k - c.grid_w]);
    }
    return sum / 2;
}
TEST(discrete_invariant) {
    auto c = setup(65, 65);
    bench b(c);
    auto a = b.field();
    auto e0 = discrete_energy(a, a, c);
    CHECK(e0 > 0);
    b.run(999);
    auto before = b.field();
    b.run(1);
    auto e1 = discrete_energy(b.field(), before, c);
    auto drift = std::abs(e1 / e0 - 1);
    std::cout << "half-step drift " << drift << '\n';
    CHECK(drift < 1e-12L);
}

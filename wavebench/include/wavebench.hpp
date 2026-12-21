#pragma once
#include <atomic>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <vector>

namespace wavebench {
struct error : std::runtime_error {
    using runtime_error::runtime_error;
};
struct config_error : error {
    using error::error;
};
struct numerics_error : error {
    std::size_t region, step, i, j;
    numerics_error(std::size_t region, std::size_t step, std::size_t i, std::size_t j);
};
enum class edge { fixed, mirror, periodic };
using field_fn = std::function<double(double, double)>;
using field_t = std::vector<double>;
struct injection {
    std::size_t step, i, j;
};
struct config {
    std::size_t grid_w = 256, grid_h = 256;
    double rho = 0.5, gamma = 0;
    field_fn initial, initial_prev;
    edge boundary = edge::fixed;
    std::size_t threads = 4, regions = 16;
    std::optional<double> epsilon;
    std::optional<std::filesystem::path> frame_dir = ".";
    std::optional<injection> inject_nan;
    std::function<void(std::size_t)> on_step;
    std::function<void(std::size_t)> on_snapshot;
};
struct frame {
    std::size_t width, height, step;
    field_t data;
};
frame read_frame(const std::filesystem::path& path);
class bench {
    config cfg;
    field_t current, previous;
    mutable std::mutex guard;
    bool running = false, poisoned = false;
    std::atomic<bool> stop_requested{false};
    std::atomic<std::size_t> completed{0};
    void require_idle() const;
    void execute(std::size_t count);

  public:
    static constexpr std::size_t frame_period = 32;
    explicit bench(config cfg);
    void run(std::size_t max_steps);
    void stop() noexcept { stop_requested.store(true); }
    void snapshot(const std::filesystem::path& path) const;
    field_t field() const;
    double energy() const;
    std::size_t steps_done() const { return completed.load(); }
    struct metrics {
        std::size_t steps, threads, regions;
    };
    metrics stats() const { return {steps_done(), cfg.threads, cfg.regions}; }
};
} // namespace wavebench

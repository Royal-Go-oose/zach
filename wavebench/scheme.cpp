#include "scheme.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace wavebench {
numerics_error::numerics_error(std::size_t r, std::size_t s, std::size_t x, std::size_t y)
    : error("nonfinite value in region " + std::to_string(r) + ", step " + std::to_string(s) +
            ", node (" + std::to_string(x) + "," + std::to_string(y) + ")"),
      region(r), step(s), i(x), j(y) {
}
bench::bench(config c) : cfg(std::move(c)) {
    const auto w = cfg.grid_w, h = cfg.grid_h;
    if (w < 3 || h < 3 || w > UINT32_MAX || h > UINT32_MAX || w > current.max_size() / h)
        throw config_error("invalid grid");
    if (!cfg.initial || !cfg.threads || !cfg.regions)
        throw config_error("missing profile or workers");
    if (!(cfg.rho > 0 && cfg.rho <= std::numbers::sqrt2 / 2) || !(cfg.gamma >= 0) ||
        !std::isfinite(cfg.gamma))
        throw config_error("invalid CFL or damping");
    if (cfg.epsilon && (!std::isfinite(*cfg.epsilon) || *cfg.epsilon < 0))
        throw config_error("invalid threshold");
    current.resize(w * h);
    previous.resize(w * h);
    bool periodic = cfg.boundary == edge::periodic;
    for (std::size_t j = 0; j < h; ++j)
        for (std::size_t i = 0; i < w; ++i) {
            if (detail::fixed(cfg, i, j))
                continue;
            double x = double(i) / (periodic ? w : w - 1), y = double(j) / (periodic ? h : h - 1);
            auto k = j * w + i;
            current[k] = cfg.initial(x, y);
            previous[k] = cfg.initial_prev ? cfg.initial_prev(x, y) : current[k];
            if (!std::isfinite(current[k]) || !std::isfinite(previous[k]))
                throw config_error("nonfinite profile");
        }
}
void bench::require_idle() const {
    if (running)
        throw error("run in progress");
}
field_t bench::field() const {
    std::lock_guard lock(guard);
    require_idle();
    return current;
}
double bench::energy() const {
    std::lock_guard lock(guard);
    require_idle();
    if (poisoned)
        throw error("invalid previous layer");
    long double sum = 0;
    for (std::size_t j = 0; j < cfg.grid_h; ++j)
        for (std::size_t i = 0; i < cfg.grid_w; ++i) {
            const auto n = detail::around(cfg, current, i, j);
            const auto old = previous[j * cfg.grid_w + i];
            const double v = (detail::next(cfg, current, old, i, j) - old) / (2 * cfg.rho);
            double dx = n.right - n.left, dy = n.down - n.up;
            sum += 0.5 * v * v + 0.125 * (dx * dx + dy * dy);
        }
    return static_cast<double>(sum);
}
namespace detail {
std::vector<block> partition(const config& c) {
    const auto rows = std::min(c.grid_h, static_cast<std::size_t>(std::sqrt(c.regions)));
    std::vector<block> blocks;
    blocks.reserve(c.regions);
    for (std::size_t y = 0; y < rows; ++y) {
        auto cols = c.regions / rows + (y < c.regions % rows);
        for (std::size_t x = 0; x < cols; ++x)
            blocks.push_back({x * c.grid_w / cols, (x + 1) * c.grid_w / cols, y * c.grid_h / rows,
                              (y + 1) * c.grid_h / rows});
    }
    return blocks;
}
} // namespace detail
} // namespace wavebench

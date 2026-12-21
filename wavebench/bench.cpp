#include "scheme.hpp"
#include <algorithm>
#include <barrier>
#include <cmath>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <latch>
#include <limits>
#include <sstream>
#include <thread>

namespace wavebench {
namespace {
struct report {
    double amplitude = 0;
    std::optional<std::size_t> bad_node;
};
std::string filename(std::size_t step) {
    std::ostringstream s;
    s << "frame_" << std::setfill('0') << std::setw(4) << step << ".bin";
    return s.str();
}
} // namespace
void bench::run(std::size_t count) {
    {
        std::lock_guard lock(guard);
        require_idle();
        if (poisoned)
            throw error("cannot resume after numerical failure");
        if (count > UINT32_MAX - steps_done())
            throw config_error("step exceeds frame format");
        if (!count)
            return;
        stop_requested = false;
        running = true;
    }
    try {
        execute(count);
    } catch (...) {
        std::lock_guard lock(guard);
        running = false;
        throw;
    }
    std::lock_guard lock(guard);
    running = false;
}
void bench::execute(std::size_t count) {
    const auto blocks = detail::partition(cfg);
    std::vector<report> reports(blocks.size());
    if (cfg.threads >= std::size_t(std::barrier<>::max()))
        throw config_error("too many workers");
    std::barrier sync(cfg.threads + 1);
    std::latch start(1);
    bool finished = false;
    const auto w = cfg.grid_w;
    auto worker = [&](std::size_t id) noexcept {
        start.wait();
        if (finished)
            return;
        for (;;) {
            const auto step = completed.load() + 1;
            for (std::size_t r = id; r < blocks.size(); r += cfg.threads) {
                const auto block = blocks[r];
                auto& report = reports[r];
                report = {};
                for (auto y = block.y0; y < block.y1; ++y)
                    for (auto x = block.x0; x < block.x1; ++x) {
                        const auto k = y * w + x;
                        // The old layer is only read at k. All neighbor reads use current.
                        auto v = detail::next(cfg, current, previous[k], x, y);
                        if (cfg.inject_nan && cfg.inject_nan->step == step &&
                            cfg.inject_nan->i == x && cfg.inject_nan->j == y)
                            v = std::numeric_limits<double>::quiet_NaN();
                        previous[k] = v;
                        if (!std::isfinite(v)) {
                            if (!report.bad_node)
                                report.bad_node = k;
                        } else
                            report.amplitude = std::max(report.amplitude, std::abs(v));
                    }
            }
            sync.arrive_and_wait(); // Layer complete, controller now owns both buffers.
            sync.arrive_and_wait(); // Publish the swap or the stop decision.
            if (finished)
                return;
        }
    };
    std::vector<std::jthread> workers;
    workers.reserve(cfg.threads);
    try {
        for (std::size_t id = 0; id < cfg.threads; ++id)
            workers.emplace_back(worker, id);
    } catch (...) {
        // No worker may enter a barrier with a missing participant.
        finished = true;
        start.count_down();
        throw;
    }
    start.count_down();
    for (std::size_t i = 0; i < count; ++i) {
        sync.arrive_and_wait();
        try {
            const auto step = steps_done() + 1;
            double amplitude = 0;
            for (std::size_t r = 0; r < reports.size(); ++r) {
                if (auto bad = reports[r].bad_node) {
                    poisoned = true;
                    throw numerics_error(r, step, *bad % w, *bad / w);
                }
                amplitude = std::max(amplitude, reports[r].amplitude);
            }
            current.swap(previous);
            completed.store(step);
            if (cfg.frame_dir && step % frame_period == 0) {
                detail::save_frame(*cfg.frame_dir / filename(step), cfg, step, current);
                if (cfg.on_snapshot)
                    cfg.on_snapshot(step);
            }
            if (cfg.on_step)
                cfg.on_step(step);
            finished = i + 1 == count || stop_requested.load() ||
                       (cfg.epsilon && amplitude < *cfg.epsilon);
        } catch (...) {
            finished = true;
            sync.arrive_and_wait();
            throw;
        }
        sync.arrive_and_wait();
        if (finished)
            break;
    }
    // jthread destructors join all workers before sync and reports are destroyed.
}
} // namespace wavebench

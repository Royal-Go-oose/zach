#pragma once
#include "wavebench.hpp"

namespace wavebench::detail {
struct block {
    std::size_t x0, x1, y0, y1;
};
std::vector<block> partition(const config& c);
void save_frame(const std::filesystem::path& path, const config& c, std::size_t step,
                const field_t& field);
inline bool fixed(const config& c, std::size_t x, std::size_t y) {
    return c.boundary == edge::fixed && (!x || !y || x + 1 == c.grid_w || y + 1 == c.grid_h);
}
struct neighbors {
    double right, left, down, up;
};
inline neighbors around(const config& c, const field_t& a, std::size_t x, std::size_t y) {
    const auto w = c.grid_w, h = c.grid_h, k = y * w + x;
    const bool wrap = c.boundary == edge::periodic;
    // Odd extension at fixed edges is used only for the energy gradient.
    const double sign = c.boundary == edge::fixed ? -1 : 1;
    return {x + 1 < w ? a[k + 1]
            : wrap    ? a[k + 1 - w]
                      : sign * a[k - 1],
            x      ? a[k - 1]
            : wrap ? a[k + w - 1]
                   : sign * a[k + 1],
            y + 1 < h ? a[k + w]
            : wrap    ? a[x]
                      : sign * a[k - w],
            y      ? a[k - w]
            : wrap ? a[k + (h - 1) * w]
                   : sign * a[k + w]};
}
inline double next(const config& c, const field_t& a, double old, std::size_t x, std::size_t y) {
    if (fixed(c, x, y))
        return 0;
    const double u = a[y * c.grid_w + x];
    const auto n = around(c, a, x, y);
    return 2 * u - old + c.rho * c.rho * (n.right + n.left + n.down + n.up - 4 * u) -
           c.gamma * c.rho * (u - old);
}
} // namespace wavebench::detail

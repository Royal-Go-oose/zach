#include "scheme.hpp"
#include <bit>
#include <cstdint>
#include <fstream>

namespace wavebench {
namespace {
template <class UInt> void put(std::ostream& out, UInt n) {
    for (std::size_t j = 0; j < sizeof(UInt); ++j)
        out.put(char((n >> (8 * j)) & 255));
}
template <class UInt> UInt get(std::istream& in) {
    UInt n = 0;
    for (std::size_t j = 0; j < sizeof(UInt); ++j) {
        int b = in.get();
        if (b < 0)
            throw error("truncated frame");
        n |= UInt(b) << (8 * j);
    }
    return n;
}
} // namespace
void detail::save_frame(const std::filesystem::path& path, const config& c, std::size_t step,
                        const field_t& a) {
    std::ofstream out(path, std::ios::binary);
    out.write("WBCH", 4);
    put(out, std::uint32_t(1));
    put(out, std::uint32_t(c.grid_w));
    put(out, std::uint32_t(c.grid_h));
    put(out, std::uint32_t(step));
    if constexpr (std::endian::native == std::endian::little)
        out.write(reinterpret_cast<const char*>(a.data()), a.size() * 8);
    else
        for (double d : a)
            put(out, std::bit_cast<std::uint64_t>(d));
    out.close();
    if (!out)
        throw error("cannot save frame");
}
void bench::snapshot(const std::filesystem::path& path) const {
    std::lock_guard lock(guard);
    require_idle();
    detail::save_frame(path, cfg, steps_done(), current);
}
frame read_frame(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    auto length = in.tellg();
    if (length < 20)
        throw error("missing or short frame");
    in.seekg(0);
    if (get<std::uint32_t>(in) != 0x48434257)
        throw error("bad frame magic");
    if (get<std::uint32_t>(in) != 1)
        throw error("unknown frame version");
    frame f{get<std::uint32_t>(in), get<std::uint32_t>(in), get<std::uint32_t>(in), {}};
    if (!f.height || !f.width || f.width > f.data.max_size() / f.height ||
        std::uint64_t(length) != 20 + 8 * f.width * f.height)
        throw error("bad frame dimensions");
    f.data.resize(f.width * f.height);
    for (auto& d : f.data)
        d = std::bit_cast<double>(get<std::uint64_t>(in));
    return f;
}
} // namespace wavebench

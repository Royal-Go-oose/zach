#include "jilog.hpp"
#include <array>
#include <charconv>
#include <cmath>
#include <ostream>

namespace jilog {
namespace {
void real(std::string& out, double x) {
    if (std::signbit(x)) {
        out += '-';
        x = -x;
    }
    std::array<char, 48> buf;
    auto r = std::to_chars(buf.data(), buf.data() + buf.size(), x, std::chars_format::scientific);
    if (r.ec != std::errc{})
        throw type_error("cannot format double");
    std::string digits(buf.data(), r.ptr);
    auto e = digits.find('e');
    int point = 1 + std::stoi(digits.substr(e + 1));
    digits.resize(e);
    if (digits.size() > 1)
        digits.erase(1, 1);
    if (point <= 0) {
        out += "0.";
        out.append(-point, '0');
        out += digits;
    } else if (static_cast<std::size_t>(point) >= digits.size()) {
        out += digits;
        out.append(point - digits.size(), '0');
        out += ".0";
    } else {
        digits.insert(point, 1, '.');
        out += digits;
    }
}
void quote(std::string& out, const std::string& s) {
    constexpr char hex[] = "0123456789abcdef";
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 32) {
                out += "\\u00";
                out += hex[c >> 4];
                out += hex[c & 15];
            } else
                out += char(c);
        }
    }
    out += '"';
}
void emit(std::string& out, const node& n, writer::options opt, std::size_t level) {
    using enum node::kind;
    switch (n.get_kind()) {
    case blank:
        out += "null";
        return;
    case flag:
        out += n.as_flag() ? "true" : "false";
        return;
    case text:
        quote(out, n.as_text());
        return;
    case number:
        if (n.is_integer())
            out += std::to_string(n.as_integer());
        else
            real(out, n.as_real());
        return;
    default:
        break;
    }
    auto newline = [&](std::size_t depth) {
        if (opt.pretty) {
            out += '\n';
            out.append(depth * opt.indent, ' ');
        }
    };
    bool object = n.get_kind() == table;
    out += object ? '{' : '[';
    for (std::size_t i = 0; i < n.size(); ++i) {
        if (i)
            out += ',';
        newline(level + 1);
        if (object) {
            const auto& key = n.keys()[i];
            quote(out, key);
            out += opt.pretty ? ": " : ":";
            emit(out, n[key], opt, level + 1);
        } else
            emit(out, n[i], opt, level + 1);
    }
    if (n.size())
        newline(level);
    out += object ? '}' : ']';
}
} // namespace
std::string writer::dump(const node& n) const {
    std::string out;
    emit(out, n, opts, 0);
    if (opts.pretty)
        out += '\n';
    return out;
}
std::ostream& operator<<(std::ostream& out, const node& n) {
    return out << writer().dump(n);
}
} // namespace jilog

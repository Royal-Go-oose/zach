#include "jilog.hpp"
#include <charconv>
#include <istream>
#include <iterator>

namespace jilog {
namespace {
bool digit(char c) {
    return c >= '0' && c <= '9';
}
void encode(std::string& out, unsigned cp) {
    if (cp < 128) {
        out += char(cp);
        return;
    }
    unsigned count = cp < 2048 ? 1 : cp < 65536 ? 2 : 3;
    out += char((count == 1 ? 0xc0 : count == 2 ? 0xe0 : 0xf0) | (cp >> (6 * count)));
    while (count) {
        --count;
        out += char(0x80 | ((cp >> (6 * count)) & 63));
    }
}
class parser {
    std::string_view s;
    std::size_t limit, i = 0;
    position pos;
    bool eof() const { return i == s.size(); }
    char peek() const { return eof() ? '\0' : s[i]; }
    // Called only for a known ASCII byte.
    void advance() {
        const char c = s[i++];
        if (c == '\n') {
            ++pos.line;
            pos.column = 1;
        } else if (c != '\r')
            ++pos.column;
    }
    bool take(char c) {
        if (peek() != c)
            return false;
        advance();
        return true;
    }
    [[noreturn]] void fail(const char* reason) const { throw syntax_error(pos, reason); }
    void utf8() {
        auto c = static_cast<unsigned char>(peek());
        unsigned n = c < 0xc2 ? 0 : c <= 0xdf ? 2 : c <= 0xef ? 3 : c <= 0xf4 ? 4 : 0;
        if (!n || s.size() - i < n)
            fail("недопустим символ UTF-8");
        for (unsigned j = 1; j < n; ++j) {
            auto b = static_cast<unsigned char>(s[i + j]);
            if ((b & 0xc0) != 0x80 ||
                (j == 1 && ((c == 0xe0 && b < 0xa0) || (c == 0xed && b >= 0xa0) ||
                            (c == 0xf0 && b < 0x90) || (c == 0xf4 && b >= 0x90))))
                fail("недопустим символ UTF-8");
        }
        i += n;
        ++pos.column;
    }
    void space() {
        for (;;) {
            while (take(' ') || take('\n') || take('\t') || take('\r')) {
            }
            if (!s.substr(i).starts_with("//"))
                break;
            while (!eof() && peek() != '\n' && peek() != '\r') {
                if (static_cast<unsigned char>(peek()) >= 128)
                    utf8();
                else
                    advance();
            }
        }
        if (static_cast<unsigned char>(peek()) >= 128)
            fail("недопустим символ вне строки");
    }
    unsigned hex4() {
        unsigned n = 0;
        for (int j = 0; j < 4; ++j) {
            char c = peek();
            unsigned d;
            if (digit(c))
                d = c - '0';
            else if (c >= 'a' && c <= 'f')
                d = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F')
                d = c - 'A' + 10;
            else
                fail("ожидался шестнадцатеричный знак");
            n = n * 16 + d;
            advance();
        }
        return n;
    }
    void escape(std::string& out) {
        auto start = pos;
        advance();
        if (eof())
            fail("ожидался код эскейпа");
        char c = peek();
        advance();
        constexpr std::string_view letters = "\"\\/bfnrt";
        constexpr std::string_view values = "\"\\/\b\f\n\r\t";
        auto at = letters.find(c);
        if (at != letters.npos) {
            out += values[at];
            return;
        }
        if (c != 'u')
            throw syntax_error(start, "недопустим эскейп");
        unsigned cp = hex4();
        if (cp >= 0xd800 && cp <= 0xdbff) {
            if (!take('\\') || !take('u'))
                throw syntax_error(start, "недопустим старший суррогат");
            unsigned lo = hex4();
            if (lo < 0xdc00 || lo > 0xdfff)
                throw syntax_error(start, "недопустим суррогат");
            cp = 65536 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
        } else if (cp >= 0xdc00 && cp <= 0xdfff)
            throw syntax_error(start, "недопустим младший суррогат");
        encode(out, cp);
    }
    std::string quoted() {
        if (!take('"'))
            fail("ожидался ключ в кавычках");
        std::string out;
        while (!take('"')) {
            if (eof())
                fail("ожидался конец строки");
            auto c = static_cast<unsigned char>(peek());
            if (c < 32)
                fail("недопустим управляющий символ");
            if (c == '\\')
                escape(out);
            else if (c < 128) {
                out += peek();
                advance();
            } else {
                auto first = i;
                utf8();
                out += s.substr(first, i - first);
            }
        }
        return out;
    }
    void digits() {
        if (!digit(peek()))
            fail("ожидался разряд числа");
        while (digit(peek()))
            advance();
    }
    node number() {
        auto start = pos;
        auto begin = i;
        bool neg = take('-');
        auto magnitude = i;
        if (take('0')) {
            if (digit(peek()))
                fail("недопустим ведущий ноль");
        } else
            digits();
        auto whole = i - magnitude;
        bool fraction = take('.');
        if (fraction)
            digits();
        auto mantissa = s.substr(magnitude, i - magnitude);
        bool exponential = take('e') || take('E');
        std::int64_t exponent = 0;
        if (exponential) {
            bool minus = take('-');
            if (!minus)
                take('+');
            auto from = i;
            digits();
            for (auto c : s.substr(from, i - from)) {
                if (exponent < 10000000000LL)
                    exponent = 10 * exponent + (c - '0');
            }
            if (minus)
                exponent = -exponent;
        }
        auto first = s.data() + begin, last = s.data() + i;
        if (!fraction && !exponential) {
            std::int64_t v;
            if (std::from_chars(first, last, v).ec == std::errc{})
                return node(v);
        }
        // Compare decimal magnitudes before binary rounding, including very long exponents.
        std::string significant;
        for (char c : mantissa)
            if (c != '.')
                significant += c;
        auto nonzero = significant.find_first_not_of('0');
        if (nonzero == significant.npos)
            return node(neg ? -0.0 : 0.0);
        exponent += static_cast<std::int64_t>(whole) - static_cast<std::int64_t>(nonzero) - 1;
        significant.erase(0, nonzero);
        while (significant.back() == '0')
            significant.pop_back();
        if (exponent < -308 || (exponent == -308 && significant < "22"))
            return node(0.0);
        double value{};
        if (exponent > 308 || (exponent == 308 && significant > "17976931348623157") ||
            std::from_chars(first, last, value).ec != std::errc{})
            throw syntax_error(start, "недопустим литерал числа вне диапазона");
        return node(value);
    }
    node literal(std::string_view name, node n) {
        for (char c : name)
            if (!take(c))
                fail("ожидался символ литерала");
        return n;
    }
    node value(std::size_t depth) {
        space();
        switch (peek()) {
        case 'n':
            return literal("null", node{});
        case 't':
            return literal("true", node(true));
        case 'f':
            return literal("false", node(false));
        case '"':
            return node(quoted());
        case '[':
        case '{':
            break;
        default:
            if (peek() == '-' || digit(peek()))
                return number();
            fail("ожидался узел");
        }
        if (depth > limit)
            fail("недопустим уровень контейнера");
        bool table = peek() == '{';
        advance();
        space();
        char end = table ? '}' : ']';
        auto n = table ? node::table() : node::list();
        if (take(end))
            return n;
        for (;;) {
            if (table) {
                auto key = quoted();
                space();
                if (!take(':'))
                    fail("ожидался разделитель ':'");
                // Even a duplicate must have a well-formed value.
                n.insert(std::move(key), value(depth + 1));
            } else {
                if (peek() == ']' || eof())
                    fail("ожидался элемент списка");
                n.append(value(depth + 1));
            }
            space();
            if (take(end))
                return n;
            if (!take(','))
                fail("ожидался разделитель или конец контейнера");
            space();
        }
    }

  public:
    parser(std::string_view in, std::size_t depth) : s(in), limit(depth) {}
    node document() {
        auto n = value(1);
        space();
        if (!eof())
            fail("недопустим хвост документа");
        return n;
    }
};
} // namespace
node reader::parse(std::string_view in) const {
    return parser(in, opts.max_depth).document();
}
node reader::parse_stream(std::istream& in) const {
    std::string text;
    try {
        text.assign(std::istreambuf_iterator<char>(in), {});
    } catch (const std::ios_base::failure&) {
        throw syntax_error({}, "недопустим поток ввода");
    }
    if (in.bad())
        throw syntax_error({}, "недопустим поток ввода");
    return parse(text);
}
} // namespace jilog

#pragma once
#include <cstdint>
#include <iosfwd>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace jilog {
struct position {
    std::size_t line = 1, column = 1;
    bool operator==(const position&) const = default;
};
struct error : std::runtime_error {
    using runtime_error::runtime_error;
};
struct type_error : error {
    using error::error;
};
struct syntax_error : error {
    position where;
    syntax_error(position p, const std::string& reason);
};
class node {
    struct table_data {
        std::vector<std::string> keys;
        std::vector<node> values;
        std::map<std::string, std::size_t, std::less<>> index;
        bool operator==(const table_data& other) const;
    };
    using list_data = std::vector<node>;
    std::variant<std::monostate, bool, std::int64_t, double, std::string, list_data, table_data>
        data;
    template <class T> const T& get() const {
        auto p = std::get_if<T>(&data);
        if (!p)
            throw type_error("wrong node type");
        return *p;
    }
    template <class T> T& get() { return const_cast<T&>(std::as_const(*this).get<T>()); }

  public:
    enum class kind { blank, flag, number, text, list, table };
    node() = default;
    explicit node(bool b) : data(b) {}
    explicit node(std::int64_t n) : data(n) {}
    explicit node(int n) : data(std::int64_t(n)) {}
    explicit node(double d);
    explicit node(std::string s) : data(std::move(s)) {}
    explicit node(const char* s) : data(std::string(s)) {}
    node(const node&) = default;
    node(node&& other) noexcept;
    node& operator=(node other) noexcept;
    static node list();
    static node table();
    void append(node value);
    bool insert(std::string key, node value);
    kind get_kind() const;
    bool is_integer() const { return std::holds_alternative<std::int64_t>(data); }
    std::int64_t as_integer() const { return get<std::int64_t>(); }
    double as_real() const { return get<double>(); }
    bool as_flag() const { return get<bool>(); }
    const std::string& as_text() const { return get<std::string>(); }
    std::size_t size() const;
    const std::vector<std::string>& keys() const { return get<table_data>().keys; }
    const node& operator[](std::size_t i) const;
    const node& operator[](std::string_view key) const;
    node& operator[](std::size_t i) { return const_cast<node&>(std::as_const(*this)[i]); }
    node& operator[](std::string_view key) { return const_cast<node&>(std::as_const(*this)[key]); }
    bool operator==(const node& other) const;
};
class reader {
  public:
    struct options {
        std::size_t max_depth = 192;
    };
    reader() = default;
    explicit reader(options o) : opts(o) {}
    node parse(std::string_view text) const;
    node parse_stream(std::istream& in) const;

  private:
    options opts;
};
class writer {
  public:
    struct options {
        bool pretty = false;
        std::size_t indent = 2;
    };
    writer() = default;
    explicit writer(options o) : opts(o) {}
    std::string dump(const node& n) const;

  private:
    options opts;
};
std::ostream& operator<<(std::ostream&, const node&);
} // namespace jilog

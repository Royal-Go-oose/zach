#include "check.hpp"
#include "jilog.hpp"
#include <bit>
#include <cmath>
#include <sstream>
using namespace jilog;

TEST(deep_copy) {
    auto a = node::table();
    a.insert("k", node::list());
    a["k"].append(node(1));
    auto b = a;
    b["k"][0] = node(2);
    CHECK(a["k"][0].as_integer() == 1);
    CHECK(b != a);
}
TEST(move_leaves_blank) {
    auto a = node::list();
    a.append(node(17));
    auto b = std::move(a);
    CHECK(a == node{});
    a = std::move(b);
    CHECK(b == node{});
    CHECK(a[0] == node(17));
}
TEST(access_errors) {
    THROWS(type_error, node::table()["absent"]);
    THROWS(type_error, node::list()[0]);
    THROWS(type_error, node(1).as_flag());
}
TEST(ordered_equality) {
    auto a = node::table(), b = node::table();
    a.insert("a", node(1));
    a.insert("b", node(2));
    b.insert("b", node(2));
    b.insert("a", node(1));
    CHECK(a == node(a));
    CHECK(a != b);
    CHECK(node(1) != node(1.0));
}
TEST(index_100000) {
    auto t = node::table();
    for (int i = 0; i < 100000; ++i)
        CHECK(t.insert(std::to_string(i), node(i)));
    for (int i = 99999; i >= 0; --i)
        CHECK(t[std::to_string(i)].as_integer() == i);
}

static node parse(std::string_view s) {
    return reader{}.parse(s);
}
static std::string dump(std::string_view s, bool pretty = false) {
    return writer({pretty}).dump(parse(s));
}
static void bad(std::string_view s, std::size_t line, std::size_t col) {
    auto e = THROWS(syntax_error, parse(s));
    auto prefix =
        "ЖИ-1: строка " + std::to_string(line) + ", столбец " + std::to_string(col) + ": ";
    if (e.where != position{line, col})
        throw std::runtime_error(prefix + "got " + e.what());
    CHECK(std::string_view(e.what()).starts_with(prefix));
}
constexpr auto kd1 = R"({
  "sensor" : "t-04" ,
  "readings" : [ 1 , 2.50e1 , -0 ] ,
  "meta" : { "unit" : "\u00b0C" , "unit" : "\u00b0K" } ,
  "ok" : true
})";
TEST(control_doc_1) {
    CHECK(dump(kd1, true) == R"({
  "sensor": "t-04",
  "readings": [
    1,
    25.0,
    0
  ],
  "meta": {
    "unit": "°C"
  },
  "ok": true
}
)");
}
TEST(control_doc_2) {
    auto e = THROWS(syntax_error, parse("[\n  1, 2, // три\n]"));
    CHECK(e.where == position{3, 1});
    CHECK(std::string(e.what()) == "ЖИ-1: строка 3, столбец 1: ожидался элемент списка");
}
TEST(top_kinds) {
    int i = 0;
    for (auto s : {"null", "true", "1", "\"a\"", "[]", "{}"}) {
        CHECK(int(parse(s).get_kind()) == i);
        ++i;
    }
}
TEST(numbers) {
    CHECK(dump("[0,-0,123,-123,0.5,1e10,1E-10,1e+3,2.50e1]") ==
          "[0,0,123,-123,0.5,10000000000.0,0.0000000001,1000.0,25.0]");
    CHECK(parse("-9223372036854775808").as_integer() == INT64_MIN);
    CHECK(!parse("9223372036854775808").is_integer());
}
TEST(small_containers) {
    CHECK(parse("[]").size() == 0);
    CHECK(parse("{}").size() == 0);
    CHECK(parse("[1]")[0] == node(1));
}
TEST(escapes) {
    CHECK(parse(R"("\b\f\n\r\t\"\\\/")").as_text() == "\b\f\n\r\t\"\\/");
}
TEST(unicode) {
    CHECK(parse(R"("\u0041\uD83D\uDE00")").as_text() == "A😀");
    bad(R"("\uDE00\uD83D")", 1, 2);
    bad(R"("\uD83D")", 1, 2);
    bad("\"\\u12", 1, 6);
    bad(R"("\x41")", 1, 2);
}
TEST(embedded_null) {
    CHECK(parse(R"("\u0000\n")").as_text() == std::string("\0\n", 2));
    CHECK(dump(R"("\u0000\n")") == R"("\u0000\n")");
}
TEST(depth) {
    for (int n : {191, 192})
        CHECK(parse(std::string(n, '[') + std::string(n, ']')).size() == 1);
    bad(std::string(193, '['), 1, 193);
}
TEST(whitespace_stream) {
    std::istringstream input("\r\n \t[ true,\r\n false ] ");
    CHECK(reader{}.parse_stream(input) == parse("[true,false]"));
}
TEST(incomplete) {
    bad("", 1, 1);
    bad("{", 1, 2);
    bad("[1,", 1, 4);
    bad(R"({"a" 1})", 1, 6);
    bad("[1,]", 1, 4);
    bad(R"({"a":1,})", 1, 8);
}
TEST(invalid_numbers) {
    bad("01", 1, 2);
    bad("1.", 1, 3);
    bad(".5", 1, 1);
    bad("1e", 1, 3);
    bad("+1", 1, 1);
    bad("NaN", 1, 1);
    bad("Infinity", 1, 1);
    bad("-", 1, 2);
}
TEST(range_limits) {
    bad("1e400", 1, 1);
    CHECK(parse("1e-400").as_real() == 0);
    CHECK(parse("2.19e-308").as_real() == 0);
    CHECK(parse("2.2e-308").as_real() > 0);
    bad("1.7976931348623158e308", 1, 1);
}
TEST(truncated_utf8) {
    bad("\"\xc3", 1, 2);
    bad("\xf0\x90", 1, 1);
}
TEST(table_syntax) {
    bad(R"({"a":})", 1, 6);
    bad(R"({"a"::1})", 1, 6);
    bad(R"({"a":{x:1}})", 1, 7);
}
TEST(trailing_text) {
    bad("true false", 1, 6);
}
TEST(diagnostic_prefix) {
    bad("\r\n\t\r?", 2, 2);
}
TEST(first_duplicate) {
    CHECK(dump(R"({"a":1,"a":2,"b":3})") == R"({"a":1,"b":3})");
    CHECK(dump(R"({"a":{"x":1,"x":2}})") == R"({"a":{"x":1}})");
    bad(R"({"a":1,"a":[1,]})", 1, 15);
}
TEST(rule_two_types) {
    CHECK(parse("25").is_integer());
    CHECK(!parse("25.0").is_integer());
}
TEST(rule_signed_zero) {
    CHECK(dump("-0") == "0");
    CHECK(dump("-0.0") == "-0.0");
}
TEST(rule_columns) {
    bad("[\"é😀\",!]", 1, 7);
}
TEST(rule_normalization) {
    CHECK(dump("1.25000e2") == "125.0");
}
TEST(rule_insertion_order) {
    CHECK(dump(R"({"z":1,"a":0})") == R"({"z":1,"a":0})");
}
TEST(rule_slash) {
    CHECK(dump(R"("\/")") == R"("/")");
}
TEST(rule_surrogate) {
    bad(R"("\uD83D")", 1, 2);
}
TEST(rule_overflow) {
    bad(" 1e400", 1, 2);
}
TEST(rule_comments) {
    CHECK(dump("[1//x\n]") == "[1]");
    bad("[1,]", 1, 4);
    bad("{k:3}", 1, 2);
}
TEST(rule_object_depth) {
    auto e = THROWS(syntax_error, reader({1}).parse("[{}]"));
    CHECK(e.where == position{1, 2});
}
TEST(g1) {
    CHECK(dump("null") == "null");
}
TEST(g2) {
    CHECK(dump("true") == "true");
}
TEST(g3) {
    CHECK(dump("[]") == "[]");
    CHECK(dump("{}") == "{}");
}
TEST(g4) {
    CHECK(dump(R"({"a":[1,2],"b":null})", true) ==
          "{\n  \"a\": [\n    1,\n    2\n  ],\n  \"b\": null\n}\n");
}
TEST(g5) {
    CHECK(dump(R"("A\n\\")") == R"("A\n\\")");
}
TEST(g6) {
    CHECK(dump(R"("\/")") == R"("/")");
}
TEST(g7) {
    CHECK(dump("-12") == "-12");
}
TEST(pretty) {
    CHECK(dump("[[],{}]", true) == "[\n  [],\n  {}\n]\n");
}
TEST(round_trip) {
    for (auto s : {"null", "false", "1", "1.0", "-0", "-0.0", "1e-300", "1.7976931348623157e308",
                   "2.2e-308", R"("\u0000\n\uD83D\uDE00")", "[]", "[1]", "{}", "//x\ntrue", kd1}) {
        auto n = parse(s);
        auto copy = n;
        std::ostringstream o;
        o << n;
        CHECK(n == copy);
        CHECK(parse(o.str()) == n);
        CHECK(parse(dump(s, true)) == n);
    }
}
TEST(control_chars) {
    CHECK(dump(R"("\u001F\u007Fé")") == "\"\\u001f\x7f\xc3\xa9\"");
}
TEST(canonical_numbers) {
    CHECK(dump("[25,25.0,2.5e+1]") == "[25,25.0,25.0]");
}

TEST(byte_oracle) {
    struct pair {
        const char* in;
        const char* out;
    };
    const pair examples[] = {{R"("\u0041")", "\x22\x41\x22"},
                             {R"("\u00e9")", "\x22\xc3\xa9\x22"},
                             {R"("\u0416")", "\x22\xd0\x96\x22"},
                             {R"("\u20ac")", "\x22\xe2\x82\xac\x22"},
                             {R"("\uD83D\uDE00")", "\x22\xf0\x9f\x98\x80\x22"},
                             {R"("\uD800\uDC00")", "\x22\xf0\x90\x80\x80\x22"},
                             {R"("\uDBFF\uDFFF")", "\x22\xf4\x8f\xbf\xbf\x22"},
                             {R"("\u0009")", "\x22\x5c\x74\x22"},
                             {R"("\u0000")", "\x22\x5c\x75\x30\x30\x30\x30\x22"},
                             {R"("\u000F")", "\x22\x5c\x75\x30\x30\x30\x66\x22"},
                             {R"("\u002F")", "\x22\x2f\x22"},
                             {R"("\u0022")", "\x22\x5c\x22\x22"}};
    for (auto [in, out] : examples)
        CHECK(dump(in) == out);
    struct failure {
        const char* in;
        std::size_t row, col;
    };
    const failure errors[] = {{"\"\xc0\x80\"", 1, 2},     {"\"\xed\xa0\x80\"", 1, 2},
                              {"\"\xe0\x80\x80\"", 1, 2}, {"\"\xf4\x90\x80\x80\"", 1, 2},
                              {"\"\x80\"", 1, 2},         {"\"\xc3\xa9\xff\"", 1, 3},
                              {"\"\n\"", 1, 2},           {"\n\t\"\xc3\"", 2, 3},
                              {"//\xf0\x90", 1, 3},       {"[\"\xe2\x82\xac\" ?]", 1, 6}};
    for (auto [in, row, col] : errors)
        bad(in, row, col);
}
TEST(mutations_10000) {
    std::mt19937 rng(31);
    unsigned accepted = 0, rejected = 0;
    for (int k = 0; k < 10000; ++k) {
        std::string in = kd1;
        auto at = rng() % in.size();
        switch (k % 4) {
        case 0:
            in.erase(at, 1);
            break;
        case 1:
            in.insert(at, 1, char(rng() % 256));
            break;
        case 2:
            in.insert(at, in.substr(at, 1 + rng() % 17));
            break;
        default:
            in.resize(at);
            break;
        }
        node n;
        try {
            n = parse(in);
        } catch (const syntax_error& e) {
            ++rejected;
            CHECK(e.where.line > 0 && e.where.column > 0);
            continue;
        }
        ++accepted;
        CHECK(parse(writer{}.dump(n)) == n);
    }
    CHECK(accepted > 0 && rejected > 0 && accepted + rejected == 10000);
}

TEST(mixed_depth_coordinates) {
    auto r = reader({2});
    CHECK(r.parse(R"({"a":[1]})")["a"][0] == node(1));
    auto e = THROWS(syntax_error, r.parse("{\"a\": [\n\t{}]}"));
    CHECK(e.where == position{2, 2});
}
TEST(escaped_duplicate_keys) {
    auto s = R"({"a":1,"\u0061":2,"A":3})";
    auto n = parse(s);
    CHECK(n.size() == 2);
    CHECK(n["a"].as_integer() == 1);
    CHECK(writer{}.dump(n) == R"({"a":1,"A":3})");
}
TEST(stream_ownership) {
    std::string source = R"({"meta":"value//x"})";
    auto n = parse(source);
    source.assign(source.size(), '!');
    CHECK(n["meta"].as_text() == "value//x");
    CHECK(dump("// header\r\ntrue//tail") == "true");
}
TEST(decimal_roundtrip) {
    std::mt19937_64 rng(2026);
    for (int i = 0; i < 2000; ++i) {
        auto x = std::bit_cast<double>(rng());
        if (!std::isfinite(x) || std::abs(x) < 2.2e-308)
            continue;
        auto out = writer{}.dump(node(x));
        CHECK(out.find('.') != out.npos);
        CHECK(out.find_first_of("eE") == out.npos);
        CHECK(parse(out).as_real() == x);
    }
}

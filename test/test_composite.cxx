#include "helpers.hxx"

#include "pqxx/composite"
#include "pqxx/transaction"

namespace
{
constexpr pqxx::conversion_context make_context(
  pqxx::encoding_group enc = pqxx::encoding_group::ascii_safe,
  pqxx::sl loc = pqxx::sl::current())
{
  return pqxx::conversion_context{enc, loc};
}


void test_composite(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  tx.exec("CREATE TYPE pqxxfoo AS (a integer, b text)").no_rows();
  auto const f{tx.exec("SELECT '(5,hello)'::pqxxfoo").one_field()};

  int a{};
  std::string b;
  pqxx::parse_composite(make_context(), f.view(), a, b);

  PQXX_CHECK_EQUAL(a, 5);
  PQXX_CHECK_EQUAL(b, "hello");
}


void test_composite_parser_refuses_sjis(pqxx::test::context &)
{
  auto const sjis{make_context(pqxx::encoding_group::sjis)},
    sjis2004{make_context(pqxx::encoding_group::shift_jis_2004)};

  std::string_view const input{"(1,one)"};
  int a{};
  std::string b;

#ifdef PQXX_ENABLE_SJIS
  pqxx::parse_composite(sjis, input, a, b);
  PQXX_CHECK_EQUAL(a, 1);
  PQXX_CHECK_EQUAL(b, "one");

  a = 0;
  b = "zero";

  pqxx::parse_composite(sjis2004, input, a, b);
  PQXX_CHECK_EQUAL(a, 1);
  PQXX_CHECK_EQUAL(b, "one");
#else
  PQXX_CHECK_THROWS(
    pqxx::parse_composite(sjis, input, a, b), pqxx::usage_error);
  PQXX_CHECK_THROWS(
    pqxx::parse_composite(sjis2004, input, a, b), pqxx::usage_error);
#endif
}


void test_composite_escapes(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  tx.exec("CREATE TYPE pqxxsingle AS (x text)").no_rows();
  std::string s;

  pqxx::row r;
  r = tx.exec(R"--(SELECT '("a""b")'::pqxxsingle)--").one_row();
  pqxx::parse_composite(make_context(), r[0].view(), s);
  PQXX_CHECK_EQUAL(s, "a\"b");

  r = tx.exec(R"--(SELECT '("a\"b")'::pqxxsingle)--").one_row();
  pqxx::parse_composite(make_context(), r[0].view(), s);
  PQXX_CHECK_EQUAL(s, "a\"b");
}


void test_composite_handles_nulls(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  pqxx::row r;

  tx.exec("CREATE TYPE pqxxnull AS (a integer)").no_rows();
  int nonnull{};
  r = tx.exec("SELECT '()'::pqxxnull").one_row();
  PQXX_CHECK_THROWS(
    pqxx::parse_composite(make_context(), r[0].view(), nonnull),
    pqxx::conversion_error);
  std::optional<int> nullable{5};
  pqxx::parse_composite(make_context(), r[0].view(), nullable);
  PQXX_CHECK(not nullable.has_value());

  tx.exec("CREATE TYPE pqxxnulls AS (a integer, b integer)").no_rows();
  std::optional<int> a{2}, b{4};
  r = tx.exec("SELECT '(,)'::pqxxnulls").one_row();
  pqxx::parse_composite(make_context(), r[0].view(), a, b);
  PQXX_CHECK(not a.has_value());
  PQXX_CHECK(not b.has_value());
}


void test_composite_renders_to_string(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  char buf[1000];

  PQXX_CHECK_EQUAL(
    pqxx::composite_into_buf(make_context(), buf, 355, "foo", "b\na\\r"),
    "(355,\"foo\",\"b\na\\\\r\")");

  tx.exec("CREATE TYPE pqxxcomp AS (a integer, b text, c text)").no_rows();
  auto const f{
    tx.exec("SELECT '" + std::string{std::data(buf)} + "'::pqxxcomp")
      .one_field()};

  int a{};
  std::string b, c;
  bool const nonnull{f.composite_to(a, b, c)};
  PQXX_CHECK(nonnull);
  PQXX_CHECK_EQUAL(a, 355);
  PQXX_CHECK_EQUAL(b, "foo");
  PQXX_CHECK_EQUAL(c, "b\na\\r");
  PQXX_CHECK_EQUAL(nonnull, f.composite_to(pqxx::sl::current(), a, b, c));
}


void test_composite_can_contain_arrays(pqxx::test::context &)
{
  std::array<char, 100> buf{};
  std::vector<std::string> const strings{"a", "b"};

  auto const text{pqxx::composite_into_buf(make_context(), buf, 123, strings)};
  PQXX_CHECK_EQUAL(text, ("(123,\"{\\\"a\\\",\\\"b\\\"}\")"));
}


/// Render `fields` into the tightest buffer we can.
template<typename... TYPE>
std::string
render_tight(pqxx::conversion_context const &ctx, TYPE const &...fields)
{
  std::size_t const budget{pqxx::composite_size_buffer(fields...)};
  // Allocate a buffer, and fill it with a conspicuous character to make test
  // failures easy to diagnose.
  std::vector<char> buf;
  buf.resize(budget, '!');
  return std::string{pqxx::composite_into_buf(ctx, buf, fields...)};
}


void test_composite_fits_budget(pqxx::test::context &)
{
  using namespace std::literals;
  static constexpr int lowest{std::numeric_limits<int>::lowest()};

  PQXX_CHECK_EQUAL(
    render_tight(make_context(), lowest), std::format("({})", lowest));

  // TODO: Use raw string once MSVC handles backslashes properly.
  PQXX_CHECK_EQUAL(render_tight(make_context(), "\""s), "(\"\\\"\")"s);
  PQXX_CHECK_EQUAL(render_tight(make_context(), ""s, ""s), R"--(("",""))--");
  PQXX_CHECK_EQUAL(
    render_tight(make_context(), "a"s, "b"s), R"--(("a","b"))--");
  // TODO: Use raw string once MSVC handles backslashes properly.
  PQXX_CHECK_EQUAL(
    render_tight(make_context(), "\"\"\""s, "\\\\\\"s),
    "(\"\\\"\\\"\\\"\",\"\\\\\\\\\\\\\")");

  PQXX_CHECK_EQUAL(
    render_tight(make_context(), lowest, lowest),
    std::format("({},{})", lowest, lowest));

  // SQL arrays inside composites require quoting and escaping, so their
  // composite buffer budget must cover quotes and worst-case escaping.
  PQXX_CHECK_EQUAL(
    render_tight(make_context(), std::vector<int>{}), "(\"{}\")");
  PQXX_CHECK_EQUAL(
    render_tight(make_context(), std::array<int, 2>{1, 2}), "(\"{1,2}\")");
  std::vector<std::string> const strings{"a", "b"};
  PQXX_CHECK_EQUAL(
    render_tight(make_context(), 123, strings),
    "(123,\"{\\\"a\\\",\\\"b\\\"}\")");
  // NOLINTNEXTLINE(modernize-raw-string-literal)
  std::vector<std::string> const quotes_and_slashes{"\"\"\"\"", "\\\\\\\\"};
  PQXX_CHECK_EQUAL(
    render_tight(make_context(), quotes_and_slashes),
    "(\"{\\\"\\\\\\\"\\\\\\\"\\\\\\\"\\\\\\\"\\\","
    "\\\"\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\"}\")");
  std::vector<std::string> const many_quotes(8, std::string(8, '"'));
  auto const rendered_quotes{render_tight(make_context(), many_quotes)};
  std::string parsed_quotes;
  pqxx::parse_composite(make_context(), rendered_quotes, parsed_quotes);
  PQXX_CHECK_EQUAL(
    parsed_quotes, pqxx::to_string(many_quotes, make_context()));

  std::optional<std::vector<int>> const opt_ints{std::vector<int>{1, 2}};
  std::optional<std::vector<int>> const empty_opt_ints{};
  PQXX_CHECK_EQUAL(
    render_tight(make_context(), 1, opt_ints, empty_opt_ints),
    "(1,\"{1,2}\",)");
  std::variant<int, std::vector<int>> const var_ints{std::vector<int>{1, 2}};
  PQXX_CHECK_EQUAL(render_tight(make_context(), var_ints), "(\"{1,2}\")");
}


void test_composite_into_buf_handles_null_fields(pqxx::test::context &)
{
  std::array<char, 60> buf{};

  // A null field in a composite is blank.
  PQXX_CHECK_EQUAL(
    pqxx::composite_into_buf(make_context(), buf, 9, std::optional<int>{}, 0),
    "(9,,0)");

  // An empty string in a composite field gets quoted.
  PQXX_CHECK_EQUAL(
    pqxx::composite_into_buf(make_context(), buf, 1, "", 3), "(1,\"\",3)");
}


/// Escape composite, possibly at compile time; compare to expectation.
template<typename... TYPES>
consteval bool consteval_test_composite_escaping(
  std::string_view expected, pqxx::encoding_group enc, TYPES... elements)
{
  std::array<char, 100> cbuf{};

  return std::string_view{pqxx::composite_into_buf(
           make_context(enc), cbuf, elements...)} == expected;
}


// In these encodings, a multibyte character can contain a byte that happens
// to have the same value as an ASCII backslash.  It's not a backslash, and we
// don't escape it.
static_assert(consteval_test_composite_escaping(
  "(\"\xa5\\\",\"x\")", pqxx::encoding_group::two_tier, "\xa5\\", "x"));
static_assert(consteval_test_composite_escaping(
  "(\"\x95\\\",\"x\")", pqxx::encoding_group::gb18030, "\x95\\", "x"));

#ifdef PQXX_ENABLE_SJIS
static_assert(consteval_test_composite_escaping(
  "(\"\x95\\\",\"x\")", pqxx::encoding_group::sjis, "\x95\\", "x"));
static_assert(consteval_test_composite_escaping(
  "(\"\x95\\\",\"x\")", pqxx::encoding_group::shift_jis_2004, "\x95\\", "x"));

// We do of course escape real quotes and backslashes.
static_assert(consteval_test_composite_escaping(
  "(\"\x95\\\\\\\\\"\",\"1\")", pqxx::encoding_group::sjis, "\x95\\\\\"",
  "1"));
#endif

// We do of course escape real quotes and backslashes.
static_assert(consteval_test_composite_escaping(
  "(\"\x95\\\\\\\\\"\",\"1\")", pqxx::encoding_group::two_tier, "\x95\\\\\"",
  "1"));


void test_composite_escaping_respects_encoding(pqxx::test::context &)
{
  using encg = pqxx::encoding_group;
  std::array<char, 100> buf{};

  // A string can't "swallow up" the closing quote by including a truncated
  // multibyte character that looks like the closing quote belongs inside it.
  // That's a malformed string and it causes an exception.
  PQXX_CHECK_THROWS(
    pqxx::composite_into_buf(make_context(encg::gb18030), buf, "\x95"),
    pqxx::argument_error);

  // We can't escape text safely without knowing its encoding.
  PQXX_CHECK_THROWS(
    pqxx::composite_into_buf(make_context(encg::unknown), buf, "hello"),
    pqxx::argument_error);

#ifndef PQXX_ENABLE_SJIS
  // The composites decoding mechanism won't work for Shift-JIS encodings, due
  // to a maddening ambiguity between the Yen symbol and the backslash.
  PQXX_CHECK_THROWS(
    pqxx::composite_into_buf(make_context(encg::sjis), buf, "hi"),
    pqxx::usage_error);
  PQXX_CHECK_THROWS(
    pqxx::composite_into_buf(make_context(encg::shift_jis_2004), buf, "hi"),
    pqxx::usage_error);
#endif
}


void test_composite_quotes_wrapped_array(pqxx::test::context &)
{
  using strings = std::vector<std::string>;

  pqxx::connection cx;
  pqxx::work tx{cx};
  tx.exec("CREATE TYPE pg_temp.pqxxtagged AS (tags text[], name text)")
    .no_rows();

  auto const check{[&tx](auto const &field, std::string const &expected) {
    auto const text{render_tight(make_context(), field, "user")};
    auto const [size, elt, name]{
      tx.exec(
          "SELECT cardinality((x).tags), (x).tags[1], (x).name "
          "FROM (SELECT $1::pg_temp.pqxxtagged AS x) AS q",
          pqxx::params{text})
        .one_row()
        .as<int, std::optional<std::string>, std::string>()};
    PQXX_CHECK_EQUAL(size, 1);
    PQXX_CHECK(elt.has_value());
    PQXX_CHECK_EQUAL(elt.value_or("(null)"), expected);
    PQXX_CHECK_EQUAL(name, "user");
  }};

  for (std::string const value : {"x,admin", "NULL", "a\"b\\c", "{x}", ""})
  {
    strings const array{value};
    check(array, value);
    check(std::optional<strings>{array}, value);
    check(std::make_shared<strings>(array), value);
    check(std::variant<int, strings>{array}, value);
  }
}


PQXX_REGISTER_TEST(test_composite);
PQXX_REGISTER_TEST(test_composite_parser_refuses_sjis);
PQXX_REGISTER_TEST(test_composite_escapes);
PQXX_REGISTER_TEST(test_composite_handles_nulls);
PQXX_REGISTER_TEST(test_composite_renders_to_string);
PQXX_REGISTER_TEST(test_composite_can_contain_arrays);
PQXX_REGISTER_TEST(test_composite_fits_budget);
PQXX_REGISTER_TEST(test_composite_into_buf_handles_null_fields);
PQXX_REGISTER_TEST(test_composite_escaping_respects_encoding);
PQXX_REGISTER_TEST(test_composite_quotes_wrapped_array);
} // namespace

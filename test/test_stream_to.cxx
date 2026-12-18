#include <optional>

#include <pqxx/nontransaction>
#include <pqxx/stream_to>
#include <pqxx/transaction>

#include "helpers.hxx"
#include "sample_types.hxx"

namespace
{
using namespace std::literals;


void test_stream_to_nonoptionals(pqxx::connection &cx)
{
  pqxx::work tx{cx};
  auto inserter{pqxx::stream_to::table(tx, {"stream_to_test"})};
  PQXX_CHECK(inserter);

  // Japanese "konichiwa" encoded in UTF-8.
  auto const nonascii{
    "\xe3\x81\x93\xe3\x82\x93\xe3\x81\xab\xe3\x81\xa1\xe3\x82\x8f"};
  bytea const binary{'\x00', '\x01', '\x02'},
    text{'f', 'o', 'o', ' ', 'b', 'a', 'r', '\0'};

  inserter << std::make_tuple(
    1234, "now", 4321, ipv4{8, 8, 4, 4}, "hello nonoptional world", binary);
  inserter << std::make_tuple(
    5678, "2018-11-17 21:23:00", nullptr, nullptr, nonascii, text);
  inserter << std::make_tuple(910, nullptr, nullptr, nullptr, "\\N", bytea{});

  inserter.complete();

  auto const r1{
    tx.exec("SELECT * FROM stream_to_test WHERE number0 = 1234").one_row()};
  PQXX_CHECK_EQUAL(r1[0].as<int>(), 1234);
  PQXX_CHECK_EQUAL(r1[4].as<std::string>(), "hello nonoptional world");
  PQXX_CHECK_EQUAL(r1[3].as<ipv4>(), ipv4(8, 8, 4, 4));
  PQXX_CHECK_EQUAL(r1[5].as<bytea>(), binary);

  auto const r2{
    tx.exec("SELECT * FROM stream_to_test WHERE number0 = 5678").one_row()};
  PQXX_CHECK_EQUAL(r2[0].as<int>(), 5678);
  PQXX_CHECK(r2[2].is_null());
  PQXX_CHECK(r2[3].is_null());
  PQXX_CHECK_EQUAL(r2[4].as<std::string>(), nonascii);
  tx.commit();
}


void test_nonoptionals_fold(pqxx::connection &connection)
{
  pqxx::work tx{connection};
  auto inserter{pqxx::stream_to::table(tx, {"stream_to_test"})};
  PQXX_CHECK(inserter);

  auto const nonascii{
    "\xe3\x81\x93\xe3\x82\x93\xe3\x81\xab\xe3\x81\xa1\xe3\x82\x8f"};
  bytea const binary{'\x00', '\x01', '\x02'},
    text{'f', 'o', 'o', ' ', 'b', 'a', 'r', '\0'};

  inserter.write_values(
    1234, "now", 4321, ipv4{8, 8, 4, 4}, "hello nonoptional world", binary);
  inserter.write_values(
    5678, "2018-11-17 21:23:00", nullptr, nullptr, nonascii, text);
  inserter.write_values(910, nullptr, nullptr, nullptr, "\\N", bytea{});

  inserter.complete();

  auto const r1{
    tx.exec("SELECT * FROM stream_to_test WHERE number0 = 1234").one_row()};
  PQXX_CHECK_EQUAL(r1[0].as<int>(), 1234);
  PQXX_CHECK_EQUAL(r1[4].as<std::string>(), "hello nonoptional world");
  PQXX_CHECK_EQUAL(r1[3].as<ipv4>(), ipv4(8, 8, 4, 4));
  PQXX_CHECK_EQUAL(r1[5].as<bytea>(), binary);

  auto const r2{
    tx.exec("SELECT * FROM stream_to_test WHERE number0 = 5678").one_row()};
  PQXX_CHECK_EQUAL(r2[0].as<int>(), 5678);
  PQXX_CHECK(r2[2].is_null());
  PQXX_CHECK(r2[3].is_null());
  PQXX_CHECK_EQUAL(r2[4].as<std::string>(), nonascii);
  tx.commit();
}


/// Try to violate stream_to_test's not-null constraint using a stream_to.
void insert_bad_null_tuple(pqxx::stream_to &inserter)
{
  inserter << std::make_tuple(
    nullptr, "now", 4321, ipv4{8, 8, 8, 8}, "hello world",
    bytea{'\x00', '\x01', '\x02'});
  inserter.complete();
}


void test_bad_null(pqxx::connection &connection)
{
  pqxx::work tx{connection};
  auto inserter{pqxx::stream_to::table(tx, {"stream_to_test"})};
  PQXX_CHECK(inserter);
  PQXX_CHECK_THROWS(
    insert_bad_null_tuple(inserter), pqxx::not_null_violation,
    "Did not detect insertion of a bad null into stream_to.");
}


/// Try to violate stream_to_test's not-null construct using a stream_to.
void insert_bad_null_write(pqxx::stream_to &inserter)
{
  inserter.write_values(
    nullptr, "now", 4321, ipv4{8, 8, 8, 8}, "hello world",
    bytea{'\x00', '\x01', '\x02'});
  inserter.complete();
}


void test_bad_null_fold(pqxx::connection &connection)
{
  pqxx::work tx{connection};
  auto inserter{pqxx::stream_to::table(tx, {"stream_to_test"})};
  PQXX_CHECK(inserter);
  PQXX_CHECK_THROWS(
    insert_bad_null_write(inserter), pqxx::not_null_violation,
    "Did not detect insertion of a bad null into stream_to.");
}


/// An example IPv4 address (actually belonging to example.com).
constexpr ipv4 example_ip{104, 20, 23, 154};


/// Return `error`'s `what()` message.
std::function<std::string(pqxx::sql_error const &)> const get_sql_error_what{
  [](pqxx::sql_error const &error) { return error.what(); }};


void test_too_few_fields(pqxx::connection &connection)
{
  pqxx::work tx{connection};
  auto inserter{pqxx::stream_to::table(tx, {"stream_to_test"})};
  PQXX_CHECK(inserter);

  auto const insert_too_few_fields{[&tx, &inserter] {
    inserter << std::make_tuple(1234, "now", 4321, example_ip);
    inserter.complete();
    tx.commit();
  }};

  std::string const what{pqxx::test::check_throws(
    insert_too_few_fields, "insert_too_few_fields()",
    "Didn't get expected sql_error from stream_to.", pqxx::sl::current(),
    get_sql_error_what)};
  PQXX_CHECK(pqxx::str_contains(what, "missing data for column"));
}


void test_too_few_fields_fold(pqxx::connection &connection)
{
  pqxx::work tx{connection};
  auto inserter{pqxx::stream_to::table(tx, {"stream_to_test"})};
  PQXX_CHECK(inserter);

  // This will throw an sql_error somewhere along the line.
  auto const insert_too_few_fields{[&tx, &inserter] {
    inserter.write_values(1234, "now", 4321, example_ip);
    inserter.complete();
    tx.commit();
  }};
  std::string const what{pqxx::test::check_throws(
    insert_too_few_fields, "insert_too_few_fields()",
    "Didn't get expected sql_errr from stream_to.", pqxx::sl::current(),
    get_sql_error_what)};
  PQXX_CHECK(pqxx::str_contains(what, "missing data for column"));
}


void test_too_many_fields(pqxx::connection &connection)
{
  pqxx::work tx{connection};
  auto inserter{pqxx::stream_to::table(tx, {"stream_to_test"})};
  PQXX_CHECK(inserter);

  // This will throw an sql_error somewhere along the line.
  auto const insert_too_many_fields{[&tx, &inserter] {
    inserter << std::make_tuple(
      1234, "now", 4321, example_ip, "hello world",
      bytea{'\x00', '\x01', '\x02'}, 5678);
    inserter.complete();
    tx.commit();
  }};

  std::string const what{pqxx::test::check_throws(
    insert_too_many_fields, "insert_too_many_fields()",
    "Didn't get expected sql_error from stream_to.", pqxx::sl::current(),
    get_sql_error_what)};
  PQXX_CHECK(pqxx::str_contains(what, "extra data"));
}


void test_too_many_fields_fold(pqxx::connection &connection)
{
  pqxx::work tx{connection};
  auto inserter{pqxx::stream_to::table(tx, {"stream_to_test"})};
  PQXX_CHECK(inserter);

  // This will throw an sql_error somewhere along the line.
  auto const insert_too_many_fields{[&tx, &inserter] {
    inserter.write_values(
      1234, "now", 4321, ipv4{8, 8, 8, 8}, "hello world",
      bytea{'\x00', '\x01', '\x02'}, 5678);
    inserter.complete();
    tx.commit();
  }};

  std::string const what{pqxx::test::check_throws(
    insert_too_many_fields, "insert_too_many_fields(...)",
    "Didn't get expected sql_error from stream_to.", pqxx::sl::current(),
    get_sql_error_what)};

  PQXX_CHECK(pqxx::str_contains(what, "extra data"));
}


void test_stream_to_does_nonnull_optional(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  tx.exec("CREATE TEMP TABLE foo(x integer, y text)").no_rows();
  auto inserter{pqxx::stream_to::table(tx, {"foo"})};
  inserter.write_values(
    std::optional<int>{368}, std::optional<std::string>{"Text"});
  inserter.complete();
  auto const row{tx.exec("SELECT x, y FROM foo").one_row()};
  PQXX_CHECK_EQUAL(row[0].as<std::string>(), "368");
  PQXX_CHECK_EQUAL(row[1].as<std::string>(), "Text");
}


template<template<typename...> class O>
void test_stream_to_optional(pqxx::connection &connection)
{
  pqxx::work tx{connection};
  auto inserter{pqxx::stream_to::table(tx, {"stream_to_test"})};
  PQXX_CHECK(inserter);

  inserter << std::make_tuple(
    910, O<std::string>{pqxx::nullness<O<std::string>>::null()},
    O<int>{pqxx::nullness<O<int>>::null()},
    O<ipv4>{pqxx::nullness<O<ipv4>>::null()}, "\\N", bytea{});

  inserter.complete();
  tx.commit();
}

template<template<typename...> class O>
void test_stream_to_optional_fold(pqxx::connection &connection)
{
  pqxx::work tx{connection};
  auto inserter{pqxx::stream_to::table(tx, {"stream_to_test"})};
  PQXX_CHECK(inserter);

  inserter.write_values(
    910, O<std::string>{pqxx::nullness<O<std::string>>::null()},
    O<int>{pqxx::nullness<O<int>>::null()},
    O<ipv4>{pqxx::nullness<O<ipv4>>::null()}, "\\N", bytea{});

  inserter.complete();
  tx.commit();
}


// As an alternative to a tuple, you can also insert a container.
void test_container_stream_to(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  tx.exec("CREATE TEMP TABLE test_container(a integer, b integer)").no_rows();

  auto inserter{pqxx::stream_to::table(tx, {"test_container"})};

  inserter << std::vector{112, 244};
  inserter.complete();

  auto const read{tx.exec("SELECT * FROM test_container").one_row()};
  PQXX_CHECK_EQUAL(read[0].as<int>(), 112);
  PQXX_CHECK_EQUAL(read[1].as<int>(), 244);
  tx.commit();
}

void test_variant_fold(pqxx::connection &cx)
{
  pqxx::work tx{cx};
  auto inserter{pqxx::stream_to::table(tx, {"stream_to_test"})};
  PQXX_CHECK(inserter);

  inserter.write_values(
    std::variant<std::string, int>{1234},
    std::variant<float, std::string>{"now"}, 4321, ipv4{8, 8, 8, 8},
    "hello world", bytea{'\x00', '\x01', '\x02'});
  inserter.write_values(
    5678, "2018-11-17 21:23:00", nullptr, nullptr,
    "\xe3\x81\x93\xe3\x82\x93\xe3\x81\xab\xe3\x81\xa1\xe3\x82\x8f",
    bytea{'f', 'o', 'o', ' ', 'b', 'a', 'r', '\0'});
  inserter.write_values(910, nullptr, nullptr, nullptr, "\\N", bytea{});

  inserter.complete();
  tx.commit();
}

void clear_table(pqxx::connection &cx)
{
  pqxx::work tx{cx};
  tx.exec("DELETE FROM stream_to_test").no_rows();
  tx.commit();
}


void test_stream_to(pqxx::test::context &)
{
  pqxx::connection cx;
  cx.set_client_encoding("UTF8");
  pqxx::work tx{cx};

  tx.exec(
      "CREATE TEMP TABLE stream_to_test ("
      "number0 INT NOT NULL,"
      "ts1     TIMESTAMP NULL,"
      "number2 INT NULL,"
      "addr3   INET NULL,"
      "txt4    TEXT NULL,"
      "bin5    BYTEA NOT NULL"
      ")")
    .no_rows();
  tx.commit();

  test_stream_to_nonoptionals(cx);
  clear_table(cx);
  test_nonoptionals_fold(cx);
  clear_table(cx);
  test_bad_null(cx);
  clear_table(cx);
  test_bad_null_fold(cx);
  clear_table(cx);
  test_too_few_fields(cx);
  clear_table(cx);
  test_too_few_fields_fold(cx);
  clear_table(cx);
  test_too_many_fields(cx);
  clear_table(cx);
  test_too_many_fields_fold(cx);
  clear_table(cx);
  test_stream_to_optional<std::unique_ptr>(cx);
  clear_table(cx);
  test_stream_to_optional_fold<std::unique_ptr>(cx);
  clear_table(cx);
  test_stream_to_optional<std::optional>(cx);
  clear_table(cx);
  test_stream_to_optional_fold<std::optional>(cx);
  clear_table(cx);
  test_variant_fold(cx);
}


void test_stream_to_factory_with_static_columns(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  tx.exec("CREATE TEMP TABLE pqxx_stream_to(a integer, b varchar)").no_rows();

  auto stream{pqxx::stream_to::table(tx, {"pqxx_stream_to"}, {"a", "b"})};
  stream.write_values(3, "three");
  stream.complete();

  auto const r{tx.exec("SELECT a, b FROM pqxx_stream_to").one_row()};
  PQXX_CHECK_EQUAL(r[0].as<int>(), 3);
  PQXX_CHECK_EQUAL(r[1].as<std::string>(), "three");
}


void test_stream_to_factory_with_dynamic_columns(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  tx.exec("CREATE TEMP TABLE pqxx_stream_to(a integer, b varchar)").no_rows();

  std::vector<std::string_view> const columns{"a", "b"};
  auto stream{pqxx::stream_to::table(tx, {"pqxx_stream_to"}, columns)};
  stream.write_values(4, "four");
  stream.complete();

  auto const r{tx.exec("SELECT a, b FROM pqxx_stream_to").one_row()};
  PQXX_CHECK_EQUAL(r[0].as<int>(), 4);
  PQXX_CHECK_EQUAL(r[1].as<std::string>(), "four");
}


void test_stream_to_quotes_arguments(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  std::string const table{R"--(pqxx_Stream"'x)--"}, column{R"--(a'"b)--"};

  tx.exec(
      "CREATE TEMP TABLE " + tx.quote_name(table) + "(" +
      tx.quote_name(column) + " integer)")
    .no_rows();
  auto write{pqxx::stream_to::table(tx, {table}, {column})};
  write.write_values<int>(12);
  write.complete();

  PQXX_CHECK_EQUAL(
    tx.query_value<int>(
      "SELECT " + tx.quote_name(column) + " FROM " + tx.quote_name(table)),
    12);
}


void test_stream_to_optionals(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  tx.exec("CREATE TEMP TABLE pqxx_strings(key integer, value varchar)")
    .no_rows();

  auto stream{pqxx::stream_to::table(tx, {"pqxx_strings"}, {"key", "value"})};
  stream.write_values(1, std::optional<std::string>{});
  stream.write_values(2, std::optional<std::string_view>{});
  stream.write_values(3, std::optional<pqxx::zview>{});
  stream.write_values(4, std::optional<std::string>{"Opt str."});
  stream.write_values(5, std::optional<std::string_view>{"Opt sv."});
  stream.write_values(6, std::optional<pqxx::zview>{"Opt zv."});

  stream.write_values(7, std::shared_ptr<std::string>{});
  stream.write_values(8, std::shared_ptr<std::string_view>{});
  stream.write_values(9, std::shared_ptr<pqxx::zview>{});
  stream.write_values(10, std::make_shared<std::string>("Shared str."));
  stream.write_values(11, std::make_shared<std::string_view>("Shared sv."));
  stream.write_values(12, std::make_shared<pqxx::zview>("Shared zv."));

  stream.write_values(13, std::unique_ptr<std::string>{});
  stream.write_values(14, std::unique_ptr<std::string_view>{});
  stream.write_values(15, std::unique_ptr<pqxx::zview>{});
  stream.write_values(16, std::make_unique<std::string>("Uq str."));
  stream.write_values(17, std::make_unique<std::string_view>("Uq sv."));
  stream.write_values(18, std::make_unique<pqxx::zview>("Uq zv."));
  stream.complete();

  // clang-tidy rule bug:
  // NOLINTNEXTLINE(misc-const-correctness)
  std::string nulls;
  for (auto [key] : tx.query<int>(
         "SELECT key FROM pqxx_strings WHERE value IS NULL ORDER BY key"))
    nulls += pqxx::to_string(key) + '.';
  PQXX_CHECK_EQUAL(nulls, "1.2.3.7.8.9.13.14.15.");

  // clang-tidy rule bug:
  // NOLINTNEXTLINE(misc-const-correctness)
  std::string values;
  for (auto const &[value] :
       tx.query<std::string>("SELECT value FROM pqxx_strings WHERE value IS "
                             "NOT NULL ORDER BY key"))
    values += value;
  PQXX_CHECK_EQUAL(
    values,
    "Opt str.Opt sv.Opt zv.Shared str.Shared sv.Shared zv.Uq str.Uq sv.Uq "
    "zv.");
}


void test_stream_to_escaping(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  tx.exec("CREATE TEMP TABLE foo (i integer, t varchar)").no_rows();

  // We'll check that streaming these strings to the database and querying them
  // back reproduces them faithfully.

  // TODO: Use raw strings once Visual Studio copes with backslashes there.

  // NOLINTBEGIN(modernize-raw-string-literal)
  std::array<std::string_view, 8> const inputs = {
    ""sv,      "hello"sv,    "a\tb"sv, "a\nb"sv,
    "don't"sv, "\\\\\\''"sv, "\\N"sv,  "\\Nfoo"sv,
  };
  // NOLINTEND(modernize-raw-string-literal)

  // Stream the input strings into the database.
  pqxx::stream_to out{pqxx::stream_to::table(tx, {"foo"}, {"i", "t"})};
  std::size_t i{0};
  for (auto const &value : inputs)
  {
    out.write_values(i, value);
    ++i;
  }
  out.complete();

  // Verify.
  auto const outputs{tx.exec("SELECT i, t FROM foo ORDER BY i")};
  PQXX_CHECK_EQUAL(
    static_cast<std::size_t>(std::size(outputs)), std::size(inputs));
  for (i = 0; i < std::size(inputs); ++i)
  {
    int const idx{static_cast<int>(i)};
    PQXX_CHECK_EQUAL(outputs[idx][0].as<std::size_t>(), i);
    PQXX_CHECK_EQUAL(outputs[idx][1].as<std::string_view>(), inputs.at(i));
  }
}


void test_stream_to_moves_into_optional(pqxx::test::context &)
{
  pqxx::connection cx;
  // clang-tidy rule bug:
  // NOLINTNEXTLINE(misc-const-correctness)
  pqxx::transaction tx{cx};
  tx.exec("CREATE TEMP TABLE foo (a integer)").no_rows();
  std::optional<pqxx::stream_to> org{
    std::in_place, pqxx::stream_to::table(tx, {"foo"}, {"a"})};
  org->write_values(1);
  auto copy{std::move(org)};
  // Shut up "possibly uninitialised" warning from g++ 15.2.0.
  assert(copy.has_value());
  copy->write_values(2);
  copy->complete();
  auto const values{tx.exec("SELECT a FROM foo ORDER BY a").expect_rows(2)};
  PQXX_CHECK_EQUAL(values[0][0].as<int>(), 1);
  PQXX_CHECK_EQUAL(values[1][0].as<int>(), 2);
}


void test_stream_to_empty_strings(pqxx::test::context &)
{
  // Reproduce #816: Streaming an array of 4 or more empty strings to a table
  // using stream_to crashes.
  pqxx::connection cx;
  // clang-tidy rule bug:
  // NOLINTNEXTLINE(misc-const-correctness)
  pqxx::transaction tx{cx};
  tx.exec("CREATE TEMP TABLE strs (list text[])").no_rows();
  std::vector<std::string> empties{"", "", "", ""};
  auto stream{pqxx::stream_to::table(tx, {"strs"})};
  stream.write_values(std::variant<std::vector<std::string>>{empties});
  stream.complete();
  tx.commit();
}


/// One encoding name for every encoding group.
/** There can actually be many encodings in one encoding group.  We pick one.
 */
template<pqxx::encoding_group> constexpr pqxx::zview encoding_name;
template<>
constexpr pqxx::zview encoding_name<pqxx::encoding_group::ascii_safe>{"UTF8"};
template<>
constexpr pqxx::zview encoding_name<pqxx::encoding_group::two_tier>{"BIG5"};
template<>
constexpr pqxx::zview encoding_name<pqxx::encoding_group::gb18030>{"gb18030"};
template<>
constexpr pqxx::zview encoding_name<pqxx::encoding_group::sjis>{"SJIS"};
template<>
constexpr pqxx::zview encoding_name<pqxx::encoding_group::shift_jis_2004>{
  "SHIFT_JIS_2004"};


/// A Japanese greeting in various encodings.
template<pqxx::encoding_group> constexpr std::string_view hello;
template<>
constexpr std::string_view hello<pqxx::encoding_group::ascii_safe>{
  "\xe3\x81\x93\xe3\x82\x93\xe3\x81\xab\xe3\x81\xa1\xe3\x82\x8f"};
template<>
constexpr std::string_view hello<pqxx::encoding_group::two_tier>{
  "\xc6\xb7\xc6\xf7\xc6\xcf\xc6\xc5\xc6\xf3"};
template<>
constexpr std::string_view hello<pqxx::encoding_group::gb18030>{
  "\xa4\xb3\xa4\xf3\xa4\xcb\xa4\xc1\xa4\xef"};

#ifdef PQXX_ENABLE_SJIS
template<>
constexpr std::string_view hello<pqxx::encoding_group::sjis>{
  "\x82\xb1\x82\xf1\x82\xc9\x82\xbf\x82\xed"};
template<>
constexpr std::string_view hello<pqxx::encoding_group::shift_jis_2004>{
  hello<pqxx::encoding_group::sjis>};
#endif


/// Test streaming Japanese text to a table in `ENC`.  Reset to UTF-8.
template<pqxx::encoding_group ENC>
void check_stream_to_encodes(pqxx::connection &cx)
{
  cx.set_client_encoding(encoding_name<ENC>);

  {
    pqxx::work tx1{cx};
    tx1.exec("DELETE FROM greeting").no_rows();

    auto stream{pqxx::stream_to::table(tx1, {"greeting"}, {"hi"})};
    stream.write_values(hello<ENC>);
    stream.complete();
    tx1.commit();
  }

  cx.set_client_encoding("UTF8");

  {
    pqxx::work tx2{cx};
    auto const out{tx2.query_value<std::string>("SELECT * FROM greeting")};
    PQXX_CHECK_EQUAL(out, hello<pqxx::encoding_group::ascii_safe>);
  }
}


void test_stream_to_transcodes(pqxx::test::context &)
{
  pqxx::connection cx;
  {
    pqxx::nontransaction tx{cx};
    tx.exec("CREATE TEMP TABLE greeting (hi varchar)").no_rows();
  }

  check_stream_to_encodes<pqxx::encoding_group::ascii_safe>(cx);
  check_stream_to_encodes<pqxx::encoding_group::two_tier>(cx);
  check_stream_to_encodes<pqxx::encoding_group::gb18030>(cx);

#ifdef PQXX_ENABLE_SJIS
  check_stream_to_encodes<pqxx::encoding_group::sjis>(cx);
  check_stream_to_encodes<pqxx::encoding_group::shift_jis_2004>(cx);
#else
  PQXX_CHECK_THROWS(
    check_stream_to_encodes<pqxx::encoding_group::sjis>(cx),
    pqxx::usage_error);
  PQXX_CHECK_THROWS(
    check_stream_to_encodes<pqxx::encoding_group::shift_jis_2004>(cx),
    pqxx::usage_error);
#endif
}


/// In each unsafe encoding, a string embedding fake special ASCII characters.
/** This is for testing how resilient the streams are to bytes embedded inside
 * multibyte characters that happen to have the same numeric value as any of
 * the special characters: tab, newline, backslash.
 *
 * By definition, there are no such characters in the ASCII-safe encodings.
 * Same for UHC actually: it's actually ASCII-safe for characters other than
 * the ASCII letters (A-Z and a-z).  So for these encodings, the strings are
 * empty.
 *
 * The other supported encodings are only slightly less safe: they can embed a
 * backslash byte, but not a tab or newline byte.
 */
template<pqxx::encoding_group> constexpr std::string_view attack;
template<>
constexpr std::string_view attack<pqxx::encoding_group::two_tier>{"\xa5\\"};
template<>
constexpr std::string_view attack<pqxx::encoding_group::gb18030>{"\x95\\"};

#ifdef PQXX_ENABLE_SJIS
template<>
constexpr std::string_view attack<pqxx::encoding_group::sjis>{"\x95\\"};
template<>
constexpr std::string_view attack<pqxx::encoding_group::shift_jis_2004>{
  "\x95\\"};
#endif


/// The respective attack strings, but encoded in UTF-8.
template<pqxx::encoding_group> constexpr std::string_view safe_attack;
template<>
constexpr std::string_view safe_attack<pqxx::encoding_group::two_tier>{
  "\xe5\x8a\x9f"};
template<>
constexpr std::string_view safe_attack<pqxx::encoding_group::gb18030>{
  "\xe6\x98\x9e"};

#ifdef PQXX_ENABLE_SJIS
template<>
constexpr std::string_view safe_attack<pqxx::encoding_group::sjis>{
  "\xe8\xa1\xa8"};
template<>
constexpr std::string_view safe_attack<pqxx::encoding_group::shift_jis_2004>{
  safe_attack<pqxx::encoding_group::sjis>};
#endif


/// Verify that streaming in ENC is resilient to ASCII embedding attacks.
template<pqxx::encoding_group ENC> void check_attack(pqxx::connection &cx)
{
  // Some extra nastiness we add for good measure.
  constexpr std::string_view extra_nastiness{"\t\r\n\\"};
  // Attack attempt's text body.
  auto const text{std::format("{}{}", attack<ENC>, extra_nastiness)};
  // Same text, correctly encoded in UTF-8.
  auto const utf{std::format("{}{}", safe_attack<ENC>, extra_nastiness)};

  cx.set_client_encoding(encoding_name<ENC>);
  {
    pqxx::nontransaction tx{cx};
    tx.exec("DELETE FROM attack").no_rows();
    auto stream{pqxx::stream_to::table(tx, {"attack"}, {"data"})};
    stream.write_values(text);
    stream.complete();
  }

  // Verify the text that got into the table.
  {
    pqxx::nontransaction tx{cx};
    PQXX_CHECK_EQUAL(
      tx.query_value<std::string>("SELECT * FROM attack"), text);
  }

  // To be sure that it's not just broken in a _consistent_ way, also query the
  // UTF-8 equivalent.
  cx.set_client_encoding("UTF8");
  {
    pqxx::nontransaction tx{cx};
    PQXX_CHECK_EQUAL(tx.query_value<std::string>("SELECT * FROM attack"), utf);
  }
}


void test_stream_to_handles_embedded_special_values(pqxx::test::context &)
{
  pqxx::connection cx;
  {
    pqxx::nontransaction tx{cx};
    tx.exec("CREATE TEMP TABLE attack (data varchar)").no_rows();
  }
  check_attack<pqxx::encoding_group::ascii_safe>(cx);
  check_attack<pqxx::encoding_group::two_tier>(cx);
  check_attack<pqxx::encoding_group::gb18030>(cx);

#ifdef PQXX_ENABLE_SJIS
  check_attack<pqxx::encoding_group::sjis>(cx);
  check_attack<pqxx::encoding_group::shift_jis_2004>(cx);
#endif
}


/// Test that `stream_to` handles special SJIS-2004 backslash correctly.
/** Shift_JIS-2004 has a two-byte character that the server reads as an ASCII
 * backslash.  Make sure we escape it, so it can't swallow the row separator.
 */
void test_stream_to_escapes_shift_jis_2004_backslash(pqxx::test::context &)
{
#ifdef PQXX_ENABLE_SJIS
  // The two-byte character, followed by a newline character.  If we didn't
  // escape that first character, the server would see "\\\n", an escaped
  // newline, and read on into the next row.
  constexpr std::string_view nasty{"\x81\x5f\n"};

  pqxx::connection cx;
  {
    pqxx::nontransaction tx{cx};
    tx.exec("CREATE TEMP TABLE backslash (id serial, data varchar)").no_rows();
  }

  cx.set_client_encoding("SHIFT_JIS_2004");
  {
    pqxx::work tx{cx};
    auto stream{pqxx::stream_to::table(tx, {"backslash"}, {"data"})};
    stream.write_values(nasty);
    stream.write_values("next");
    stream.complete();
    tx.commit();
  }

  cx.set_client_encoding("UTF8");
  {
    pqxx::work tx{cx};
    auto const rows{
      tx.query<std::string>("SELECT data FROM backslash ORDER BY id")};
    std::vector<std::string> out;
    for (auto const &[data] : rows) out.push_back(data);
    PQXX_CHECK_EQUAL(std::size(out), 2u);
    PQXX_CHECK_EQUAL(out.at(0), "\\\n");
    PQXX_CHECK_EQUAL(out.at(1), "next");
  }
#endif
}


void test_stream_to_bool(pqxx::test::context &tctx)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  auto const table{tctx.make_name("pqxx_test_bool")};
  tx.exec(
    std::format(
      "CREATE TEMP TABLE {} (time TEXT, value BOOLEAN)",
      tx.quote_name(table)));
  auto stream{pqxx::stream_to::table(tx, {table}, {"time", "value"})};

  // In #1203, this triggered an assertion failure.
  stream.write_values("2026", true);
  // And in #1229, this one did (because "false" is 1 byte longer).
  stream.write_values("2026", false);
  stream.complete();
}


void test_stream_to_field_gets_entire_budget(pqxx::test::context &tctx)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  std::string const table{tctx.make_name("pqxx")};
  std::string const quoted{tx.quote_name(table)};

  tx.exec(std::format("CREATE TEMP TABLE {} (n bigint)", quoted)).no_rows();

  // Stream a numeric value that takes up its entire string conversion buffer.
  int const value{std::numeric_limits<int>::lowest()};
  auto stream{pqxx::stream_to::table(tx, {table}, {"n"})};
  stream.write_values(value);
  stream.complete();

  PQXX_CHECK_EQUAL(
    tx.query_value<int>(std::format("SELECT n FROM {}", quoted)), value);
}


PQXX_REGISTER_TEST(test_stream_to);
PQXX_REGISTER_TEST(test_container_stream_to);
PQXX_REGISTER_TEST(test_stream_to_does_nonnull_optional);
PQXX_REGISTER_TEST(test_stream_to_factory_with_static_columns);
PQXX_REGISTER_TEST(test_stream_to_factory_with_dynamic_columns);
PQXX_REGISTER_TEST(test_stream_to_quotes_arguments);
PQXX_REGISTER_TEST(test_stream_to_optionals);
PQXX_REGISTER_TEST(test_stream_to_escaping);
PQXX_REGISTER_TEST(test_stream_to_moves_into_optional);
PQXX_REGISTER_TEST(test_stream_to_empty_strings);
PQXX_REGISTER_TEST(test_stream_to_transcodes);
PQXX_REGISTER_TEST(test_stream_to_handles_embedded_special_values);
PQXX_REGISTER_TEST(test_stream_to_escapes_shift_jis_2004_backslash);
PQXX_REGISTER_TEST(test_stream_to_bool);
PQXX_REGISTER_TEST(test_stream_to_field_gets_entire_budget);
} // namespace

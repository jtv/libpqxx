#include <pqxx/blob>
#include <pqxx/transaction>

#include "helpers.hxx"


namespace
{
void test_stream_bin_empty(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  tx.exec("CREATE TEMP TABLE pqxxempty (n integer)").no_rows();
  bool got_rows{false};
  std::int32_t out{0};
  for (auto [n] : tx.stream_binary<std::int32_t>("SELECT * FROM pqxxempty"))
  {
    got_rows = true;
    out = n;
  }
  PQXX_CHECK(not got_rows);
  PQXX_CHECK_EQUAL(out, 0);
}


void test_stream_bin_bool(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  std::string_view const query{
    "SELECT x % 3 = 0 FROM generate_series(1, 5) AS x"};
  std::vector<bool> outputs;

  for (auto [b] : tx.stream_binary<bool>(query)) outputs.push_back(b);

  PQXX_CHECK_EQUAL(std::size(outputs), 5u);
  PQXX_CHECK(not outputs.at(0));
  PQXX_CHECK(not outputs.at(1));
  PQXX_CHECK(outputs.at(2));
  PQXX_CHECK(not outputs.at(3));
  PQXX_CHECK(not outputs.at(4));
}


/// Construct an object of `TYPE`.
template<typename T> [[nodiscard]] T construct()
{
  return T{};
}

/// Specialisation: we can't construct `std::nullopt_t`.
template<> [[nodiscard]] std::nullopt_t construct<std::nullopt_t>()
{
  return std::nullopt;
}


/// Stream query, check that it returns exactly 1 value, return that.
template<pqxx::has_from_bin TYPE>
TYPE stream_one(
  pqxx::transaction_base &tx, std::string_view query,
  pqxx::sl loc = pqxx::sl::current())
  requires(pqxx::not_at_all_borrowed<TYPE> and not std::is_reference_v<TYPE>)
{
  int count{0};
  // C++26: [[indeterminate]]
  TYPE value{construct<TYPE>()};
  for (auto [item] : tx.stream_binary<TYPE>(query, loc))
  {
    ++count;
    value = std::move(item);
  }
  pqxx::test::check_equal(
    count, "count", 1, "1", "Was expecting to stream 1 row.", loc);
  return value;
}


void test_stream_bin_int(pqxx::test::context &tctx)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  std::string_view const query{"SELECT * FROM generate_series(0, 4)"};
  std::vector<std::int32_t> outputs;

  for (auto [i] : tx.stream_binary<std::int32_t>(query)) outputs.push_back(i);

  std::vector<std::int32_t> const expected{0, 1, 2, 3, 4};
  PQXX_CHECK_EQUAL(outputs, expected);

  for (int i{0}; i < 10; ++i)
  {
    int const rd{tctx.make_num()};
    std::int32_t const out{
      stream_one<std::int32_t>(tx, std::format("SELECT {}", rd))};
    PQXX_CHECK_EQUAL(out, rd);
  }
}


void test_stream_bin_string(pqxx::test::context &tctx)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  std::vector<std::string> const expected{{tctx.make_name()}};
  std::vector<std::string> output;

  for (auto [s] : tx.stream_binary<std::string>(
         std::format("SELECT '{}'", expected.at(0))))
    output.push_back(s);

  PQXX_CHECK_EQUAL(output, expected);

  PQXX_CHECK_EQUAL(stream_one<std::string>(tx, "SELECT ''"), "");
}


void test_stream_bin_string_view(pqxx::test::context &tctx)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  std::vector<std::string> const expected{{tctx.make_name()}};

  // We store the value we receive here.  We're querying string_view, but we
  // can't store string_view results for longer than a single iteration, so
  // store as std::string.
  std::vector<std::string> output;

  for (auto [v] : tx.stream_binary<std::string_view>(
         std::format("SELECT '{}'", expected.at(0))))
    output.emplace_back(v);

  PQXX_CHECK_EQUAL(output, expected);
}


void test_stream_bin_bytea(pqxx::test::context &tctx)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  pqxx::bytes const data{tctx.make_bytes(1, 200)};

  tx.exec("CREATE TEMP TABLE pqxxbin(b bytea)").no_rows();
  tx.exec("INSERT INTO pqxxbin(b) VALUES ($1::bytea)", pqxx::params{data});

  pqxx::bytes const got{stream_one<pqxx::bytes>(tx, "SELECT * FROM pqxxbin")};
  PQXX_CHECK_EQUAL(got, data);

  int count{0};
  for (auto const [d] :
       tx.stream_binary<pqxx::bytes_view>("SELECT * FROM pqxxbin"))
  {
    PQXX_CHECK_EQUAL(pqxx::to_string(d), pqxx::to_string(data));
    ++count;
  }
  PQXX_CHECK_EQUAL(count, 1);
}


void test_stream_bin_maybe_type(pqxx::test::context &tctx)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  int const expected{tctx.make_num()};

  PQXX_CHECK_EQUAL(
    stream_one<std::int32_t>(tx, std::format("SELECT {}", expected)),
    expected);
  PQXX_CHECK_EQUAL(
    stream_one<std::optional<std::int32_t>>(
      tx, std::format("SELECT {}", expected)),
    std::optional<std::int32_t>{expected});

  using convoluted_t = std::optional<std::shared_ptr<std::int32_t>>;
  convoluted_t const convoluted{std::make_shared<std::int32_t>(expected)};
  convoluted_t const received{
    stream_one<convoluted_t>(tx, std::format("SELECT {}", expected))};
  PQXX_CHECK(convoluted.has_value());
  PQXX_CHECK(received.has_value());
  // NOLINTBEGIN(bugprone-unchecked-optional-access)
  PQXX_CHECK(bool{convoluted.value()});
  PQXX_CHECK(bool{received.value()});
  PQXX_CHECK_EQUAL(*received.value(), *convoluted.value());
  // NOLINTEND(bugprone-unchecked-optional-access)

  PQXX_CHECK_EQUAL(
    stream_one<pqxx::bytes>(tx, "SELECT ''::bytea"), pqxx::bytes{});
}


void test_stream_bin_null(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  // A null value can stream into a nullable type.
  PQXX_CHECK(not stream_one<std::optional<std::int32_t>>(tx, "SELECT NULL")
                   .has_value());

  // A null value can't stream into a non-nullable type.
  PQXX_CHECK_THROWS(
    stream_one<std::int32_t>(tx, "SELECT NULL"), pqxx::conversion_error);

  // A null value can stream into an always-null type.
  // (We can't test this with std::nullptr_t: Infer issues a false-positive
  // warning about stream_one() returning an address of a local stack
  // variable.)
  std::ignore = stream_one<std::nullopt_t>(tx, "SELECT NULL");

  // A non-null value can't stream into an always-null type.
  PQXX_CHECK_THROWS(
    stream_one<std::nullopt_t>(tx, "SELECT 0"), pqxx::conversion_error);
}


void test_stream_bin_multiple_columns(pqxx::test::context &tctx)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  int const a{tctx.make_num()};
  unsigned const b{static_cast<unsigned>(tctx.make_num())};
  std::string const c{tctx.make_name()};
  bool const d{(tctx.make_num() % 2) == 1};

  tx.exec("CREATE TABLE pqxxmulti(a integer, b integer, c varchar, d bool)");
  tx.exec(
    "INSERT INTO pqxxmulti(a, b, c, d) VALUES ($1, $2, $3, $4)",
    pqxx::params{a, b, c, d});

  int count{0};
  std::int32_t got_a{0};
  std::uint32_t got_b{0u};
  std::string got_c{"none"};
  bool got_d{false};
  for (auto const [xa, xb, xc, xd] :
       tx.stream_binary<std::int32_t, std::uint32_t, std::string, bool>(
         "SELECT * FROM pqxxmulti"))
  {
    ++count;
    got_a = xa;
    got_b = xb;
    got_c = xc;
    got_d = xd;
  }
  PQXX_CHECK_EQUAL(count, 1);
  PQXX_CHECK_EQUAL(got_a, a);
  PQXX_CHECK_EQUAL(got_b, b);
  PQXX_CHECK_EQUAL(got_c, c);
  PQXX_CHECK_EQUAL(got_d, d);
}


void test_stream_bin_integer_types(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  PQXX_CHECK_EQUAL(stream_one<std::uint16_t>(tx, "SELECT 33::int2"), 33u);
  PQXX_CHECK_EQUAL(stream_one<std::int16_t>(tx, "SELECT 33::int2"), 33);
  PQXX_CHECK_EQUAL(stream_one<std::int16_t>(tx, "SELECT -33::int2"), -33);
  PQXX_CHECK_EQUAL(stream_one<std::uint32_t>(tx, "SELECT 66::int4"), 66u);
  PQXX_CHECK_EQUAL(stream_one<std::int32_t>(tx, "SELECT 66::int4"), 66);
  PQXX_CHECK_EQUAL(stream_one<std::int32_t>(tx, "SELECT -66::int4"), -66);
  PQXX_CHECK_EQUAL(stream_one<std::uint64_t>(tx, "SELECT 999::int8"), 999u);
  PQXX_CHECK_EQUAL(stream_one<std::int64_t>(tx, "SELECT 999::int8"), 999);
  PQXX_CHECK_EQUAL(stream_one<std::int64_t>(tx, "SELECT -999::int8"), -999);
  constexpr std::uint64_t big_one{1u};
  constexpr std::uint64_t huge{big_one << 33};
  PQXX_CHECK_EQUAL(
    stream_one<std::uint64_t>(tx, std::format("SELECT {}", huge)), huge);
}


void test_stream_bin_wrong_sizes(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  // Cast a char value to uint32_t.
  constexpr auto ubyte{
    [](char c) { return std::uint32_t{static_cast<unsigned char>(c)}; }};

  // If you try to stream a string value into an integer of the exact same
  // size, there is no error.  You simply get the bit pattern of the string's
  // contents stupidly reinterpreted as the integer type.
  PQXX_CHECK_EQUAL(
    stream_one<std::uint32_t>(tx, "SELECT '0xyz'"),
    (ubyte('0') << 24) | (ubyte('x') << 16) | (ubyte('y') << 8) | ubyte('z'));

  // Likewise you can stream a signed integer into an unsigned integer
  // variable of the same size.  (The converse would work as well, except that
  // postgres doesn't have an unsigned integer type.)
  PQXX_CHECK_EQUAL(stream_one<std::uint32_t>(tx, "SELECT 99"), 99u);

  // If you stream a negative number into an unsigned variable, you get the
  // same bit pattern stupidly reinterpreted as a large unsigned value.
  PQXX_CHECK_EQUAL(stream_one<std::uint32_t>(tx, "SELECT -1"), 0xffffffff);

  // However, streaming an integer value into a type of a different size will
  // fail with an error.
  PQXX_CHECK_THROWS(
    stream_one<std::uint16_t>(tx, "SELECT 12"),
    pqxx::binary_conversion_mismatch);
  PQXX_CHECK_THROWS(
    stream_one<std::uint64_t>(tx, "SELECT 12"),
    pqxx::binary_conversion_mismatch);
}


void test_stream_bin_closes_properly(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  // Create a blob here.  Accessing the blob immediately after streaming is a
  // rare operation that would fail if the stream didn't get closed properly
  // and left the connection in the special COPY state.  (Anything that calls
  // PQexec() instead would apparently reset the state.)
  auto const bid{pqxx::blob::create(tx)};

  // Do some binary streaming.
  std::ignore = stream_one<int32_t>(tx, "SELECT 1");

  // Now try to read a blob.  This does not PQexec(), but it won't work if
  // the connection is still in the COPY state.
  auto blob{pqxx::blob::open_r(tx, bid)};
  pqxx::bytes buf;
  PQXX_CHECK_EQUAL(blob.read(buf, 1), 0u);
}


PQXX_REGISTER_TEST(test_stream_bin_empty);
PQXX_REGISTER_TEST(test_stream_bin_bool);
PQXX_REGISTER_TEST(test_stream_bin_int);
PQXX_REGISTER_TEST(test_stream_bin_string);
PQXX_REGISTER_TEST(test_stream_bin_string_view);
PQXX_REGISTER_TEST(test_stream_bin_bytea);
PQXX_REGISTER_TEST(test_stream_bin_maybe_type);
PQXX_REGISTER_TEST(test_stream_bin_null);
PQXX_REGISTER_TEST(test_stream_bin_multiple_columns);
PQXX_REGISTER_TEST(test_stream_bin_integer_types);
PQXX_REGISTER_TEST(test_stream_bin_wrong_sizes);
PQXX_REGISTER_TEST(test_stream_bin_closes_properly);
} // namespace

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
  int out{0};
  for (auto [n] : tx.stream_binary<int>("SELECT * FROM pqxxempty"))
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


/// Stream query, check that it returns exactly 1 value, return it.
template<pqxx::has_from_bin TYPE>
TYPE stream_one(
  pqxx::transaction_base &tx, std::string_view query,
  pqxx::sl loc = pqxx::sl::current())
{
  int count{0};
  // C++26: [[indeterminate]]
  TYPE value{};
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
  std::vector<int> outputs;

  for (auto [i] : tx.stream_binary<int>(query)) outputs.push_back(i);

  std::vector<int> const expected{0, 1, 2, 3, 4};
  PQXX_CHECK_EQUAL(outputs, expected);

  for (int i{0}; i < 10; ++i)
  {
    int const rd{tctx.make_num()};
    int const out{stream_one<int>(tx, std::format("SELECT {}", rd))};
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
    stream_one<int>(tx, std::format("SELECT {}", expected)), expected);
  PQXX_CHECK_EQUAL(
    stream_one<std::optional<int>>(tx, std::format("SELECT {}", expected)),
    std::optional<int>{expected});

  using convoluted_t = std::optional<std::shared_ptr<int>>;
  convoluted_t const convoluted{std::make_shared<int>(expected)};
  convoluted_t const received{
    stream_one<convoluted_t>(tx, std::format("SELECT {}", expected))};
  PQXX_CHECK(convoluted.has_value());
  PQXX_CHECK(received.has_value());
  PQXX_CHECK(bool{convoluted.value()});
  PQXX_CHECK(bool{received.value()});
  PQXX_CHECK_EQUAL(*received.value(), *convoluted.value());
}


PQXX_REGISTER_TEST(test_stream_bin_empty);
PQXX_REGISTER_TEST(test_stream_bin_bool);
PQXX_REGISTER_TEST(test_stream_bin_int);
PQXX_REGISTER_TEST(test_stream_bin_string);
PQXX_REGISTER_TEST(test_stream_bin_string_view);
PQXX_REGISTER_TEST(test_stream_bin_bytea);
PQXX_REGISTER_TEST(test_stream_bin_maybe_type);
// XXX: Test nulls.
// XXX: Test multi-column results.
// XXX: Test maybe_types.
} // namespace

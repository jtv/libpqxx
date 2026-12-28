#include <pqxx/transaction>

#include "helpers.hxx"


namespace
{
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


void test_stream_bin_int(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};
  std::string_view const query{"SELECT * FROM generate_series(0, 4)"};
  std::vector<int> outputs;

  for (auto [i] : tx.stream_binary<int>(query)) outputs.push_back(i);

  std::vector<int> const expected{0, 1, 2, 3, 4};
  PQXX_CHECK_EQUAL(outputs, expected);
}


PQXX_REGISTER_TEST(test_stream_bin_bool);
PQXX_REGISTER_TEST(test_stream_bin_int);
} // namespace

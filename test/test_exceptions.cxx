#include <pqxx/except>
#include <pqxx/transaction>

#include "helpers.hxx"


namespace
{
void test_exceptions(pqxx::test::context &)
{
  std::string const broken_query{"SELECT HORRIBLE ERROR"},
    err{"Error message"};

  try
  {
    throw pqxx::sql_error{err, broken_query};
  }
  catch (std::exception const &e)
  {
    PQXX_CHECK_EQUAL(e.what(), err);
    auto downcast{dynamic_cast<pqxx::sql_error const *>(&e)};
    PQXX_CHECK(downcast != nullptr);
    PQXX_CHECK_EQUAL(downcast->query(), broken_query);
  }

  std::function<std::string(pqxx::syntax_error const &)> const callback{
    [](pqxx::syntax_error const &e) { return std::string{e.sqlstate()}; }};
  pqxx::connection cx;
  pqxx::work tx{cx};
  std::string const sqlstate{pqxx::test::check_throws(
    [&tx] { tx.exec("INVALID QUERY HERE"); }, "[invalid query]",
    "Invalid query did not throw the expected exception.", pqxx::sl::current(),
    callback)};
  PQXX_CHECK_EQUAL(sqlstate, "42601");
}


void test_check_throws_returns_callback_result(pqxx::test::context &tctx)
{
  std::string const what{tctx.make_name("error")};
  std::function<std::string(pqxx::transaction_rollback const &)> const
    callback{[](pqxx::transaction_rollback const &e) { return e.what(); }};
  auto const return_value{pqxx::test::check_throws<pqxx::transaction_rollback>(
    [&what]() { throw pqxx::transaction_rollback{what}; },
    "throw transaction_rollback{what};", "Not the expected exception.",
    pqxx::sl::current(), callback)};
  PQXX_CHECK_EQUAL(return_value, what);
}


PQXX_REGISTER_TEST(test_exceptions);
PQXX_REGISTER_TEST(test_check_throws_returns_callback_result);
} // namespace

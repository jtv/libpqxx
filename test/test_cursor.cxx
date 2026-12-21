#include <pqxx/cursor>
#include <pqxx/transaction>

#include "helpers.hxx"

namespace
{
void test_stateless_cursor_provides_random_access(pqxx::connection &cx)
{
  pqxx::work tx{cx};
  pqxx::stateless_cursor<
    pqxx::cursor_base::read_only, pqxx::cursor_base::owned>
    c{tx, "SELECT * FROM generate_series(0, 3)", "count", false};

  auto r{c.retrieve(1, 2)};
  PQXX_CHECK_EQUAL(std::size(r), 1);
  PQXX_CHECK_EQUAL(r[0][0].as<int>(), 1);

  r = c.retrieve(3, 10);
  PQXX_CHECK_EQUAL(std::size(r), 1);
  PQXX_CHECK_EQUAL(r[0][0].as<int>(), 3);

  r = c.retrieve(0, 1);
  PQXX_CHECK_EQUAL(std::size(r), 1);
  PQXX_CHECK_EQUAL(r[0][0].as<int>(), 0);
}


void test_stateless_cursor_ignores_trailing_semicolon(pqxx::connection &cx)
{
  pqxx::work tx{cx};
  pqxx::stateless_cursor<
    pqxx::cursor_base::read_only, pqxx::cursor_base::owned>
    c{tx, "SELECT * FROM generate_series(0, 3)  ;; ; \n \t  ", "count", false};

  auto const r{c.retrieve(1, 2)};
  // A trailing semicolon does not confuse retrieve().
  PQXX_CHECK_EQUAL(std::size(r), 1);
}


void test_cursor(pqxx::test::context &)
{
  pqxx::connection cx;
  test_stateless_cursor_provides_random_access(cx);
  test_stateless_cursor_ignores_trailing_semicolon(cx);
}


void test_cursor_constants(pqxx::test::context &tctx)
{
  PQXX_CHECK_GREATER(pqxx::cursor_base::all(), tctx.make_num());
  PQXX_CHECK_LESS(pqxx::cursor_base::backward_all(), -tctx.make_num());
}


void test_icursorstream_tracks_creation_location(pqxx::test::context &)
{
  std::source_location const loc{pqxx::sl::current()};
  pqxx::connection cx;
  pqxx::work tx{cx};
  pqxx::icursorstream const s{
    tx, "SELECT * FROM generate_series(1, 3)", "mycur", 1, loc};
  PQXX_CHECK_EQUAL(
    std::string{s.created_loc().file_name()}, std::string{loc.file_name()});
  PQXX_CHECK_EQUAL(s.created_loc().line(), loc.line());
}


void test_cursor_blocks_connection_move(pqxx::test::context &)
{
  pqxx::connection cx1, cx2;
  pqxx::work tx1{cx1};
  pqxx::stateless_cursor<
    pqxx::cursor_base::read_only, pqxx::cursor_base::owned> const cur{
    tx1, "SELECT * FROM generate_series(1, 1)", "cur", true};

  // This detaches tx1 from the connection, but not cur because it has the
  // "loose" ownership policy.
  tx1.abort();

  // We can't move cx1 because it still has that cursor.
  PQXX_CHECK_THROWS(cx2 = std::move(cx1), pqxx::usage_error);

  // The connections are still good.  The move just didn't happen.
  pqxx::work tx2{cx1};
  PQXX_CHECK_EQUAL(tx2.query_value<int>("SELECT 12"), 12);
  tx2.abort();

  // Another thing we can't do is move another connection into cx1 while it
  // still has that cursor.
  PQXX_CHECK_THROWS(cx2 = std::move(cx1), pqxx::usage_error);
}


PQXX_REGISTER_TEST(test_cursor);
PQXX_REGISTER_TEST(test_cursor_constants);
PQXX_REGISTER_TEST(test_icursorstream_tracks_creation_location);
PQXX_REGISTER_TEST(test_cursor_blocks_connection_move);
} // namespace

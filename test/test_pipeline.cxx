#include <chrono>

#include <pqxx/pipeline>
#include <pqxx/transaction>

#include "helpers.hxx"

namespace
{
void test_pipeline_is_consistent(pqxx::test::context &tctx)
{
  auto const num_queries = tctx.make_num(10) + 1;
  auto const value = tctx.make_num();

  pqxx::connection cx;
  pqxx::work tx{cx};
  pqxx::pipeline pipe{tx};

  PQXX_CHECK(std::empty(pipe));

  auto const query{std::format("SELECT {}", value)};
  for (int i{0}; i < num_queries; ++i) pipe.insert(query);

  for (int i{0}; i < num_queries; ++i)
  {
    PQXX_CHECK(not std::empty(pipe));
    auto const res{pipe.retrieve()};
    PQXX_CHECK_EQUAL(res.second.one_field().as<int>(), value);
  }

  PQXX_CHECK(pipe.empty());
}


void test_pipeline(pqxx::test::context &)
{
  // clang-tidy rule bug:
  // NOLINTNEXTLINE(misc-const-correctness)
  pqxx::connection cx;
  // clang-tidy rule bug:
  // NOLINTNEXTLINE(misc-const-correctness)
  pqxx::work tx{cx};

  // A pipeline grabs transaction focus, blocking regular queries and such.
  // clang-tidy rule bug:
  // NOLINTNEXTLINE(misc-const-correctness)
  pqxx::pipeline pipe(tx, "test_pipeline_detach");
  PQXX_CHECK_THROWS(tx.exec("SELECT 1"), pqxx::usage_error);

  // Flushing a pipeline relinquishes transaction focus.
  pipe.flush();
  auto r{tx.exec("SELECT 2")};
  PQXX_CHECK_EQUAL(std::size(r), 1);
  PQXX_CHECK_EQUAL(r.one_field().as<int>(), 2);

  // Inserting a query makes the pipeline grab transaction focus back.
  auto const q{pipe.insert("SELECT 2")};
  PQXX_CHECK_THROWS(
    tx.exec("SELECT 3"), pqxx::usage_error,
    "Pipeline does not block regular queries");

  // Invoking complete() also detaches the pipeline from the transaction.
  pipe.complete();
  r = tx.exec("SELECT 4");
  PQXX_CHECK_EQUAL(std::size(r), 1);
  PQXX_CHECK_EQUAL(r.one_field().as<int>(), 4);

  // The complete() also received any pending query results from the backend.
  r = pipe.retrieve(q);
  PQXX_CHECK_EQUAL(std::size(r), 1);
  PQXX_CHECK_EQUAL(r.one_field().as<int>(), 2);

  // We can cancel while the pipe is empty, and things will still work.
  pipe.cancel();

  // Issue a query and cancel it.  Measure time to see that we don't really
  // wait.
  using clock = std::chrono::steady_clock;
  auto const start{clock::now()};
  pipe.retain(0);
  pipe.insert("pg_sleep(10)");
  pipe.cancel();
  auto const finish{clock::now()};
  auto const seconds{
    std::chrono::duration_cast<std::chrono::seconds>(finish - start).count()};
  PQXX_CHECK_LESS(seconds, 5);
}


void test_pipeline_batches_queries(pqxx::test::context &tctx)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  std::vector<std::string> expected;
  for (int i{0}; i < 5; ++i)
    expected.push_back(tctx.make_name(std::format("res{}", i)));

  pqxx::pipeline pipe{tx};
  pipe.retain(3);
  for (auto const &v : expected) pipe.insert(std::format("SELECT '{}'", v));

  for (std::size_t i{0}; i < std::size(expected); ++i)
  {
    auto const [qid, res]{pipe.retrieve()};
    PQXX_CHECK_EQUAL(res.at(0).at(0).view(), expected.at(i));
    std::ignore = qid;
  }

  pipe.complete();
}


PQXX_REGISTER_TEST(test_pipeline_is_consistent);
PQXX_REGISTER_TEST(test_pipeline);
PQXX_REGISTER_TEST(test_pipeline_batches_queries);
} // namespace

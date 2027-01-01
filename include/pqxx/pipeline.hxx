/* Definition of the pqxx::pipeline class.
 *
 *   Throughput-optimized mechanism for executing queries.
 *
 * DO NOT INCLUDE THIS FILE DIRECTLY; include pqxx/pipeline instead.
 *
 * Copyright (c) 2000-2026, Jeroen T. Vermeulen.
 *
 * See COPYING for copyright license.  If you did not receive a file called
 * COPYING with this source code, please notify the distributor of this
 * mistake, or contact the author.
 */
#ifndef PQXX_PIPELINE_HXX
#define PQXX_PIPELINE_HXX

#if !defined(PQXX_HEADER_PRE)
#  error "Include libpqxx headers as <pqxx/header>, not <pqxx/header.hxx>."
#endif

#include <limits>
#include <map>
#include <string>

#include "pqxx/transaction_base.hxx"


namespace pqxx
{
// TODO: libpq 14 introduced a similar "pipeline mode."  Replace with that.

/// Non-blocking query execution.
/** A `pipeline` lets you keep doing other work while your queries are
 * executing, without needing a separate thread.  It decouples the time when
 * you request execution of a query from the time when you collect the result.
 * You insert a query "at the front," and later, a result "comes out the back"
 * when you ask for it.  In the meantime your thread stays free to do its other
 * work.  (There may still be a built-in wait if the query is not finished yet
 * by the time you ask for its result.)
 *
 * While a pipeline is active, you cannot execute queries, open streams, etc.
 * on the same transaction.  At any given time, a transaction can have at most
 * one object of a type derived from @ref pqxx::transaction_focus associated
 * with it.
 *
 * You can feed more queries into the pipeline before the previous query is
 * done.  The pipeline wlil just queue the queries up and wait for another
 * opportunity to send them to the server.
 *
 * Because of all this, a query may not start executing until you ask for its
 * result.  There is no background thread managing the pipeline, so the only
 * opportunities for it to send queries to the server or retrieve results is
 * when you call it.
 *
 *
 * ### Batching
 *
 * A pipeline can optionally _batch_ several queries and send them to the
 * server in one go.  If the database is remote, this can help save a few
 * network packet round-trips.
 *
 * The pipeline decides for itself exactly which queries to batch together.
 * All you do is set a limit to how many queries it may send as a single batch.
 * It's only a limit; actual batches may be smaller depending on the
 * circumstances.
 *
 * If you are using the `pipeline` in a @ref nontransaction, then the batches
 * execute like little "sub-transactions": if one query in a batch fails, the
 * whole batch gets rolled back.
 *
 *
 * ### Errors
 *
 * If any of the queries in the pipeline fails, it _generally_ throws an
 * exception when you try to retrieve its result.  But in some cases, such as
 * SQL syntax errors, the error may also "time-travel" and show up as you try
 * to collect an _earlier_ result.  It probably doesn't matter when you're
 * running the pipeline in a @ref dbtransaction, because it will roll back all
 * the queries you executed in the pipeline.
 *
 * Beware of surprising effects when queries fail in a pipeline in a
 * @ref nontransaction, however.  In that situation, you can continue using
 * the pipeline after an error, but things get complicated if you also enable
 * batching of queries by calling @ref retain().  In that situation, an error
 * will _roll back the whole batch_ of queries that it sent to the server at
 * once.  So a query _before_ the one that fails may return success, yet still
 * be rolled back by the later error.  And a query that was already inserted
 * after the failed one may also fail because of the error.  Effectively, if
 * you use batching in a pipeline on a @ref nontransaction, the batches become
 * subtransactions.
 *
 * You can issue your queries in one order and then collect the results in a
 * different order, though of course that can make time-travel effects on
 * errors more confusing.  For example, a query's result may just not become
 * available because a previous query failed... even though you may not have
 * tried to retrieve the previous query's result yet and so haven't seen the
 * error.
 *
 * Once a query in a pipeline has failed, consider the pipeline broken.  Stop
 * inserting new queries into it, and don't attempt to retrieve any further
 * query results.  The exception to this is that if you retrieve results out
 * of order, you can still retrieve the results from earlier queries.  Do so
 * in the order in which you inserted the queries, and stop when you hit the
 * oldest error.
 *
 *
 * ### Recommendations
 *
 * Use this class if you need to issue a lot of fast queries, or if have useful
 * work to complete while waiting for a query's results.
 *
 * Use batching only if it helps performance in your specific case (it mainly
 * depends on communication speed with the server).
 *
 * If you are using a pipeline in a @ref nontransaction, you SHOULD NOT call
 * its @ref retain() function with an argument greater than 1.
 *
 * @warning Do not use SQL comments in a pipeline.  And since you can't pass
 * parameters to the queries, be particularly careful to escape/quote any
 * values you insert into your queries.
 */
class PQXX_LIBEXPORT pipeline final : public transaction_focus
{
public:
  /// Identifying numbers for queries.
  using query_id = long;

  pipeline(pipeline const &) = delete;
  pipeline &operator=(pipeline const &) = delete;
  pipeline(pipeline &&) = delete;
  pipeline &operator=(pipeline &&) = delete;


  /// Start a pipeline.
  explicit pipeline(transaction_base &t, sl loc = sl::current()) :
          transaction_focus{t, s_classname, loc}
  {
    init(loc);
  }
  /// Start a pipeline.  Assign it a name, for more helpful error messages.
  pipeline(
    transaction_base &t, std::string_view tname, sl loc = sl::current()) :
          transaction_focus{t, s_classname, tname, loc}
  {
    init(loc);
  }

  /// Close the pipeline.
  ~pipeline() noexcept;

  /// Add query to the pipeline.
  /** Queries accumulate in the pipeline, which sends them to the backend in a
   * batch separated by semicolons.  The queries you insert must not use this
   * trick themselves, or the pipeline will get hopelessly confused!
   *
   * @return Identifier for this query, unique only within this pipeline.
   */
  query_id insert(std::string_view, sl = sl::current()) &;

  /// Wait for all ongoing or pending operations to complete, and detach.
  /** Detaches from the transaction when done.
   *
   * This does not produce the queries' results, so it may not report any
   * errors which may have occurred in their execution.  To be sure that your
   * statements succeeded, call @ref retrieve until the pipeline is empty.
   */
  void complete(sl = sl::current());

  /// Forget all ongoing or pending operations and retrieved results.
  /** Queries already sent to the backend may still be completed, depending
   * on implementation and timing.
   *
   * Any error state (unless caused by an internal error) will also be cleared.
   * This is mostly useful in a nontransaction, since a backend transaction is
   * aborted automatically when an error occurs.
   *
   * Detaches from the transaction when done.
   */
  void flush(sl = sl::current());

  /// Cancel ongoing query, if any.
  /** May cancel any or all of the queries that have been inserted at this
   * point whose results have not yet been retrieved.  If the pipeline lives in
   * a backend transaction, that transaction may be left in a nonfunctional
   * state in which it can only be aborted.
   *
   * Therefore, either use this function in a nontransaction, or abort the
   * transaction after calling it.
   */
  void cancel(sl = sl::current());

  /// Is result for given query available?
  [[nodiscard]] bool is_finished(query_id) const;

  /// Retrieve result for given query.
  /** If the query failed for whatever reason, this will throw an exception.
   * The function will block if the query has not finished yet.
   * @warning If results are retrieved out-of-order, i.e. in a different order
   * than the one in which their queries were inserted, errors may "propagate"
   * to subsequent queries.
   */
  result retrieve(query_id qid, sl loc = sl::current())
  {
    return retrieve(m_queries.find(qid), loc).second;
  }

  /// Retrieve oldest unretrieved result (possibly wait for one).
  /** @return The query's identifier and its result set. */
  std::pair<query_id, result> retrieve(sl = sl::current());

  [[nodiscard]] bool empty() const noexcept { return std::empty(m_queries); }

  /// Set maximum number of queries to retain before issuing them to backend.
  /** The pipeline will need slightly fewer network packet roundgrips to the
   * database server if you let it ssue multiple queries at the same time.
   *
   * There are drawbacks, however.  Your process will use more memory while
   * retrieving the results from the database.  And if you're using the
   * pipeline in a @ref nontransaction, dealing with errors gets harder.  A
   * single failed query in a batch will cause the whole batch to be rolled
   * back, even though the earlier queries in the batch may return "successful"
   * results.
   *
   * @param retain_max A nonnegative "retention capacity;" passing zero will
   * cause queries to be issued immediately
   * @return Old retention capacity
   */
  int retain(int retain_max = 2) &;

  /// Resume retained query emission.  Harmless when not needed.
  void resume(sl loc = sl::current()) &;

private:
  struct PQXX_PRIVATE Query final
  {
    explicit Query(std::string_view q) :
            query{std::make_shared<std::string>(q)}
    {}

    // NOLINTNEXTLINE(misc-non-private-member-variables-in-classes)
    std::shared_ptr<std::string> query;
    // NOLINTNEXTLINE(misc-non-private-member-variables-in-classes)
    result res;
  };

  using QueryMap = std::map<query_id, Query>;

  void init(sl);
  void attach(sl);
  void detach();

  /// Upper bound to query id's.
  static constexpr query_id qid_limit() noexcept
  {
    // Parenthesise this to work around an eternal Visual C++ problem:
    // Without the extra parentheses, unless NOMINMAX is defined, the
    // preprocessor will mistake this "max" for its annoying built-in macro
    // of the same name.
    return (std::numeric_limits<query_id>::max)();
  }

  /// Create new query_id.
  PQXX_PRIVATE query_id generate_id();

  [[nodiscard]] bool have_pending() const noexcept
  {
    return m_issuedrange.second != m_issuedrange.first;
  }

  PQXX_PRIVATE void issue(sl);

  /// The given query failed; never issue anything beyond that.
  void set_error_at(query_id qid) noexcept
  {
    if (qid < m_error) [[unlikely]]
      m_error = qid;
  }

  /// Throw pqxx::internal_error.
  [[noreturn]] PQXX_PRIVATE void internal_error(std::string const &err, sl);

  /// Get a result from the server, store it in `m_queries`.
  PQXX_PRIVATE bool obtain_result(bool expect_none, sl);

  /// Get the result for the leading "dummy query" in a batch.
  /** Every multi-query batch starts off with the dummy query.  This helps in
   * detecting some kinds of failed batches.
   */
  PQXX_PRIVATE void obtain_dummy(sl);

  PQXX_PRIVATE void get_further_available_results(sl);
  PQXX_PRIVATE void check_end_results();

  /// Receive any results that happen to be available; it's not urgent.
  PQXX_PRIVATE void receive_if_available(sl loc);

  /// Receive results, up to stop if possible.
  PQXX_PRIVATE void receive(pipeline::QueryMap::const_iterator stop, sl);
  std::pair<pipeline::query_id, result>
    retrieve(pipeline::QueryMap::iterator, sl);

  QueryMap m_queries;
  std::pair<QueryMap::iterator, QueryMap::iterator> m_issuedrange;
  int m_retain = 0;
  int m_num_waiting = 0;
  query_id m_q_id = 0;

  /// Is there a "dummy query" pending?
  bool m_dummy_pending = false;

  /// Point at which an error occurred; no results beyond it will be available
  query_id m_error = qid_limit();

  /// Encoding.
  /** We store this in the object to avoid the risk of exceptions at awkward
   * moments.
   */
  encoding_group m_encoding{encoding_group::unknown};

  static constexpr std::string_view s_classname{"pipeline"};
};
} // namespace pqxx
#endif

/** Implementation of the pqxx::robusttransaction class.
 *
 * pqxx::robusttransaction is a slower but safer transaction class.
 *
 * Copyright (c) 2000-2026, Jeroen T. Vermeulen.
 *
 * See COPYING for copyright license.  If you did not receive a file called
 * COPYING with this source code, please notify the distributor of this
 * mistake, or contact the author.
 */
#include "pqxx-source.hxx"

#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <unordered_map>

#include "pqxx/internal/header-pre.hxx"

#include "pqxx/connection.hxx"
#include "pqxx/internal/wait.hxx"
#include "pqxx/nontransaction.hxx"
#include "pqxx/result.hxx"
#include "pqxx/robusttransaction.hxx"

#include "pqxx/internal/header-post.hxx"


using namespace std::literals;

namespace
{
using pqxx::operator""_zv;

/// Statuses in which we may find our transaction.
/** There's also "in the future," but it manifests as an error, not as an
 * actual status.
 */
enum tx_stat
{
  tx_unknown,
  tx_committed,
  tx_aborted,
  tx_in_progress,
};


constexpr auto committed{"committed"_zv}, aborted{"aborted"_zv},
  in_progress{"in progress"_zv};


// LCOV_EXCL_START
/// Parse a nonempty transaction status string.
constexpr tx_stat parse_status(std::string_view text) noexcept
{
  switch (text[0])
  {
  case 'a':
    if (text == aborted) [[likely]]
      return tx_aborted;
    break;
  case 'c':
    if (text == committed) [[likely]]
      return tx_committed;
    break;
  case 'i':
    if (text == in_progress) [[likely]]
      return tx_in_progress;
    break;
  }
  return tx_unknown;
}


#if !defined(NDEBUG)
static_assert(parse_status("aborted") == tx_aborted);
static_assert(parse_status("committed") == tx_committed);
static_assert(parse_status("in progress") == tx_in_progress);
static_assert(parse_status("ABORTED") == tx_unknown);
static_assert(parse_status("Aborted") == tx_unknown);
static_assert(parse_status("COMMITTED") == tx_unknown);
static_assert(parse_status("Committed") == tx_unknown);
static_assert(parse_status("IN PROGRESS") == tx_unknown);
static_assert(parse_status("In Progress") == tx_unknown);
static_assert(parse_status("unknown") == tx_unknown);
static_assert(parse_status("something") == tx_unknown);
#endif
// LCOV_EXCL_STOP


tx_stat query_status(
  std::string const &xid, std::string const &conn_str,
  pqxx::sl loc = pqxx::sl::current())
{
  static constexpr std::string_view name{"robusttxck"sv};

  // The pg_catalog view is normally what we find by default, but some other
  // application could mess with the search path and override it.
  std::string_view const query{"SELECT pg_catalog.txid_status($1)"};
  pqxx::connection cx{conn_str, loc};
  pqxx::nontransaction tx{cx, name};
  auto const status_row{tx.exec(query, pqxx::params{xid}, loc).one_row(loc)};
  auto const status_field{status_row[0]};
  if (std::size(status_field) == 0)
    throw pqxx::internal_error{"Transaction status string is empty.", loc};
  auto const status{parse_status(status_field.view())};
  if (status == tx_unknown)
    throw pqxx::internal_error{
      std::format(
        "Unknown transaction status string: {}",
        static_cast<std::string_view>(status_field.view())),
      loc};
  return status;
}
} // namespace


void pqxx::internal::basic_robusttransaction::init(zview begin_command, sl loc)
{
  // Can't make this a global constant because some application might call
  // this during dynamic initialisation.  There is no defined ordering between
  // initialisations, so they might get a null pointer instead.
  static auto const txid_query{
    std::make_shared<std::string>("SELECT pg_catalog.txid_current()"sv)};

  m_backendpid = conn().backendpid();
  register_transaction(loc);
  direct_exec(begin_command, loc);
  m_xid = direct_exec(txid_query, loc).one_field_ref(loc).as<std::string>(loc);
}


pqxx::internal::basic_robusttransaction::basic_robusttransaction(
  connection &cx, zview begin_command, sl loc) :
        dbtransaction(cx, loc), m_conn_string{cx.connection_string()}
{
  init(begin_command, loc);
}


pqxx::internal::basic_robusttransaction::~basic_robusttransaction() = default;


void pqxx::internal::basic_robusttransaction::do_commit(sl loc)
{
  // Check constraints before sending the COMMIT to the database, so as to
  // minimise our in-doubt window.
  try
  {
    // Allocate this statically to save a bit of work on repeat calls.  Don't
    // do it at dynamic initialisation time though, because an application
    // might run a transaction at that same stage.  There is no defined order
    // between initialisations at that stage.
    static auto const check_constraints_cmd{
      std::make_shared<std::string>("SET CONSTRAINTS ALL IMMEDIATE"sv)};
    direct_exec(check_constraints_cmd, loc);
  }
  catch (std::exception const &)
  {
    do_abort(loc);
    throw;
  }

  // Here comes the in-doubt window.  If we lose our connection here, we'll be
  // left clueless as to what happened on the backend.  It may have received
  // the commit command and completed the transaction, and ended up with a
  // success it could not report back to us.  Or it may have noticed the broken
  // connection and aborted the transaction.  It may even still be executing
  // the commit, only to fail later.
  //
  // All this uncertainty requires some special handling, and that's what makes
  // robusttransaction what it is.
  try
  {
    // Allocate once on first use, re-use on every later call.
    static auto const commit_cmd{std::make_shared<std::string>("COMMIT"sv)};
    direct_exec(commit_cmd, loc);

    // If we make it here, great.  Normal, successful commit.
    return;
  }
  catch (broken_connection const &)
  {
    // Oops, lost connection at the crucial moment.  Fall through to in-doubt
    // handling below.
  }
  catch (std::exception const &)
  {
    if (conn().is_open())
    {
      // Commit failed, for some other reason.
      do_abort(loc);
      throw;
    }
    // Otherwise, fall through to in-doubt handling.
  }

  // If we get here, we're in doubt.  Figure out what happened.

  constexpr int max_attempts{500};
  constexpr unsigned int wait_micros{300u};
  static_assert(max_attempts > 0);

  for (int attempts{0}; attempts < max_attempts;
       ++attempts, pqxx::internal::wait_for(wait_micros))
  {
    try
    {
      switch (query_status(m_xid, m_conn_string, loc))
      {
      case tx_unknown:
        // We were unable to reconnect and query transaction status.
        // Stay in it for another attempt.
        return;
      case tx_committed:
        // Success!  We're done.
        return;
      case tx_aborted:
        // Aborted.  We're done.
        do_abort(loc);
        return;
      case tx_in_progress:
        // The transaction is still running.  Stick around until we know what
        // transpires.
        break;
      default: PQXX_UNREACHABLE;
      }
    }
    catch (pqxx::broken_connection const &)
    {
      // We can expect this to happen before we can get a working
      // connection.  Swallow the error and retry.
    }
  }

  // Okay, this has taken too long.  Give up, report in-doubt state.
  throw in_doubt_error{
    std::format(
      "Transaction {} (with transaction ID {}) lost connection while "
      "committing.  It's impossible to tell whether it committed, or aborted, "
      "or is still running.  Attempts to find out its outcome have failed.  "
      "The backend process on the server had process ID {}.  "
      "You may be able to check what happened to that process.",
      name(), m_xid, m_backendpid),
    loc};
}

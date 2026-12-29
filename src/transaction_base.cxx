/** Common code and definitions for the transaction classes.
 *
 * pqxx::transaction_base defines the interface for any abstract class that
 * represents a database transaction.
 *
 * Copyright (c) 2000-2026, Jeroen T. Vermeulen.
 *
 * See COPYING for copyright license.  If you did not receive a file called
 * COPYING with this source code, please notify the distributor of this
 * mistake, or contact the author.
 */
#include "pqxx-source.hxx"

#include <cstring>
#include <stdexcept>
#include <utility>

#include "pqxx/internal/header-pre.hxx"

#include "pqxx/connection.hxx"
#include "pqxx/internal/encodings.hxx"
#include "pqxx/internal/gates/connection-transaction.hxx"
#include "pqxx/internal/gates/transaction-transaction_focus.hxx"
#include "pqxx/result.hxx"
#include "pqxx/transaction_base.hxx"
#include "pqxx/transaction_focus.hxx"

#include "pqxx/internal/header-post.hxx"


using namespace std::literals;


namespace
{
std::shared_ptr<std::string> const &rollback_cmd()
{
  // Can't define this outside the function and have it initialised at
  // dynamic initialisation time, because an application could create a
  // transaction at that time and run into undefined initialisation order.
  //
  // We can, however, allocate it once and re-use it.
  static auto const cmd{std::make_shared<std::string>("ROLLBACK"sv)};
  return cmd;
}
} // namespace


pqxx::transaction_base::transaction_base(connection &cx, sl loc) :
        m_conn{cx}, m_rollback_cmd{rollback_cmd()}, m_tx_created_loc{loc}
{}


pqxx::transaction_base::transaction_base(
  connection &cx, std::string_view tname, sl loc) :
        m_conn{cx},
        m_name{tname},
        m_rollback_cmd{rollback_cmd()},
        m_tx_created_loc{loc}
{}


pqxx::transaction_base::transaction_base(
  connection &cx, std::string_view tname,
  std::shared_ptr<std::string> rollback_command, sl loc) :
        m_conn{cx},
        m_name{tname},
        m_rollback_cmd{std::move(rollback_command)},
        m_tx_created_loc{loc}
{}


pqxx::transaction_base::~transaction_base()
{
  try
  {
    if (not std::empty(m_pending_error)) [[unlikely]]
      process_notice(std::format("UNPROCESSED ERROR: {}\n", m_pending_error));

    if (m_registered)
    {
      m_conn.process_notice(
        std::format("{} was never closed properly!\n", description()));
      pqxx::internal::gate::connection_transaction{conn()}
        .unregister_transaction(this, tx_created_loc());
    }
  }
  catch (std::exception const &e)
  {
    try
    {
      process_notice(std::format("{}\n", e.what()));
    }
    catch (std::exception const &)
    {
      // TODO: Make at least an attempt to append a newline.
      process_notice(e.what());
    }
  }
}


void pqxx::transaction_base::register_transaction(sl loc)
{
  pqxx::internal::gate::connection_transaction{conn()}.register_transaction(
    this, loc);
  m_registered = true;
}


pqxx::conversion_context pqxx::transaction_base::make_context(sl loc) const
{
  return conversion_context{m_conn.get_encoding_group(loc), loc};
}


void pqxx::transaction_base::commit(sl loc)
{
  check_pending_error(loc);

  // Check previous status code.  Caller should only call this function if
  // we're in "implicit" state, but multiple commits are silently accepted.
  switch (m_status)
  {
  case status::active: // Just fine.  This is what we expect.
    break;

  case status::aborted:
    throw usage_error{
      std::format("Attempt to commit previously aborted {}", description()),
      loc};

  case status::committed:
    // Transaction has been committed already.  This is not exactly proper
    // behaviour, but throwing an exception here would only give the impression
    // that an abort is needed--which would only confuse things further at this
    // stage.
    // Therefore, multiple commits are accepted, though under protest.
    m_conn.process_notice(
      std::format("{} committed more than once.\n", description()));
    return;

  case status::in_doubt:
    // Transaction may or may not have been committed.  The only thing we can
    // really do is keep telling the caller that the transaction is in doubt.
    throw in_doubt_error{
      std::format(
        "{} committed again while in an indeterminate state.", description()),
      loc};

  default: PQXX_UNREACHABLE;
  }

  // Tricky one.  If stream is nested in transaction but inside the same scope,
  // the commit() will come before the stream is closed.  Which means the
  // commit is premature.  Punish this swiftly and without fail to discourage
  // the habit from forming.
  if (m_focus != nullptr)
    throw failure{
      std::format(
        "Attempt to commit {} with {} still open.", description(),
        m_focus->description()),
      loc};

  // Check that we're still connected (as far as we know--this is not an
  // absolute thing!) before trying to commit.  If the connection was broken
  // already, the commit would fail anyway but this way at least we don't
  // remain in-doubt as to whether the backend got the commit order at all.
  if (not m_conn.is_open())
    throw broken_connection{
      "Broken connection to backend; cannot complete transaction.", loc};

  try
  {
    do_commit(loc);
    m_status = status::committed;
  }
  catch (in_doubt_error const &)
  {
    m_status = status::in_doubt;
    throw;
  }
  catch (std::exception const &)
  {
    m_status = status::aborted;
    close(loc);
    throw;
  }

  close(loc);
}


void pqxx::transaction_base::do_abort(sl loc)
{
  // First check for any pending error registered by a transaction_focus,
  // which we could not report as an exception before.
  try
  {
    check_pending_error(loc);
  }
  catch (std::exception const &)
  {
    // An error was indeed pending.  Continue with the abort first, then report
    // the error.
    try
    {
      if (m_rollback_cmd)
      {
        direct_exec(m_rollback_cmd, loc);
        // In this one rare case this function sets m_status: we have
        // successfully aborted the transaction, but we're about to throw a
        // pending error which will stop abort() from setting the status.
        m_status = status::aborted;
      }
    }
    catch (std::exception const &)
    {
      // Error upon error.  But we'll treat the original pending error as the
      // main issue.  This new error is most likely either a consequence of
      // it, or of the same underlying problem that caused it.
    }
    // Now re-throw the original pending error.  (If we're aborting from
    // inside the transaction's destructor, it will not pass the error on.
    // But on the bright side, if we're aborting from inside a destructor,
    // chances are that we're in the cleanup after a failure that is already
    // known to the caller.)
    throw;
  }

  // Okay, no errors reported.  Now continue the abort.
  if (m_rollback_cmd)
    direct_exec(m_rollback_cmd, loc);
}


void pqxx::transaction_base::abort(sl loc)
{
  // Check previous status code.  Quietly accept multiple aborts to
  // simplify emergency bailout code.
  switch (m_status)
  {
  case status::active:
    try
    {
      do_abort(loc);
    }
    catch (std::exception const &e)
    {
      m_conn.process_notice(std::format("{}\n", e.what()));
      // Aborting failed.  There's not much more we can do: retrying is
      // probably just going to give us the same error again.
      //
      // It doesn't _look_ safe to mark the transaction as aborted here, but
      // whatever the caller is going to try to do next is going to fail
      // anyway, reflecting the awkward state of this transaction and
      // connection.
      m_status = status::aborted;

      // The change of status to "aborted" prevents close() from trying to
      // abort() again.
      close(loc);
      throw;
    }
    m_status = status::aborted;
    break;

  case status::aborted: return;

  case status::committed:
    throw usage_error{
      std::format("Attempt to abort previously committed {}.", description()),
      loc};

  case status::in_doubt:
    // Aborting an in-doubt transaction is probably a reasonably sane response
    // to an insane situation.  Log it, but do not fail.
    m_conn.process_notice(
      std::format(
        "Warning: {} aborted after going into indeterminate state; "
        "it may have been executed anyway.\n",
        description()));
    return;

  default: PQXX_UNREACHABLE;
  }
  m_status = status::aborted;
  close(loc);
}


namespace
{
/// Guard command execution against clashes with pipelines and such.
/** A transaction can have only one focus at a time.  Command execution is the
 * most basic example of a transaction focus.
 */
class PQXX_PRIVATE command : pqxx::transaction_focus
{
public:
  command(pqxx::transaction_base &tx, std::string_view oname, pqxx::sl loc) :
          transaction_focus{tx, "command"sv, oname, loc}
  {
    register_me(loc);
  }

  ~command() noexcept { unregister_me(); }

  command() = delete;
  command(command const &) = delete;
  command(command &&) = delete;
  command &operator=(command const &) = delete;
  command &operator=(command &&) = delete;
};
} // namespace

pqxx::result pqxx::transaction_base::exec(std::string_view query, sl loc)
{
  check_pending_error(loc);

  command const cmd{*this, {}, loc};

  switch (m_status)
  {
  case status::active: break;

  case status::committed:
  case status::aborted:
  case status::in_doubt:
    throw usage_error{
      "Could not execute command: transaction is already closed.", loc};

  default: PQXX_UNREACHABLE;
  }

  return direct_exec(query, loc);
}


pqxx::result pqxx::transaction_base::exec(
  std::string_view query, std::string_view desc, sl loc)
{
  check_pending_error(loc);

  command const cmd{*this, desc, loc};

  switch (m_status)
  {
  case status::active: break;

  case status::committed:
  case status::aborted:
  case status::in_doubt: {
    std::string const n{std::empty(desc) ? "" : std::format("'{}' ", desc)};

    throw usage_error{
      std::format(
        "Could not execute command {}: transaction is already closed.", n),
      loc};
  }

  default: PQXX_UNREACHABLE;
  }

  return direct_exec(query, desc, loc);
}


pqxx::result pqxx::transaction_base::exec_n(
  result::size_type rows, std::string_view query, std::string_view desc)
{
#include "pqxx/internal/ignore-deprecated-pre.hxx"
  result r{exec(query, desc)};
#include "pqxx/internal/ignore-deprecated-post.hxx"
  r.expect_rows(rows);
  return r;
}


pqxx::result pqxx::transaction_base::internal_exec_prepared(
  std::string_view statement, internal::c_params const &args, sl loc)
{
  command const cmd{*this, statement, loc};
  return pqxx::internal::gate::connection_transaction{conn()}.exec_prepared(
    statement, args, loc);
}


pqxx::result pqxx::transaction_base::internal_exec_params(
  std::string_view query, internal::c_params const &args, sl loc)
{
  command const cmd{*this, query, loc};
  return pqxx::internal::gate::connection_transaction{conn()}.exec_params(
    query, args, loc);
}


void pqxx::transaction_base::notify(
  std::string_view channel, std::string_view payload, sl loc)
{
  if (std::size(channel) > max_channel_name)
    throw usage_error{
      std::format(
        "Can't notify a channel whose name is more than {} bytes long; got "
        "{}.",
        max_channel_name, std::size(channel)),
      loc};

  // For some reason, NOTIFY does not work as a parameterised statement,
  // even just for the payload (which is supposed to be a normal string).
  // Luckily, pg_notify() does.
  exec(
    "SELECT pg_catalog.pg_notify($1, $2)", params{*this, channel, payload},
    loc)
    .one_row(loc);
}


void pqxx::transaction_base::set_variable(
  std::string_view var, std::string_view value)
{
#include "pqxx/internal/ignore-deprecated-pre.hxx"
  conn().set_variable(var, value);
#include "pqxx/internal/ignore-deprecated-post.hxx"
}


std::string pqxx::transaction_base::get_variable(std::string_view var)
{
#include "pqxx/internal/ignore-deprecated-pre.hxx"
  return conn().get_variable(var);
#include "pqxx/internal/ignore-deprecated-post.hxx"
}


void pqxx::transaction_base::close(sl loc) noexcept
{
  try
  {
    try
    {
      check_pending_error(loc);
    }
    catch (std::exception const &e)
    {
      // TODO: Make at least an attempt to append a newline.
      m_conn.process_notice(e.what());
    }

    if (m_registered)
    {
      m_registered = false;
      pqxx::internal::gate::connection_transaction{conn()}
        .unregister_transaction(this, loc);
    }

    if (m_status != status::active)
      return;

    if (m_focus != nullptr) [[unlikely]]
      m_conn.process_notice(
        std::format(
          "Closing {} with {} still open.\n", description(),
          m_focus->description()));

    try
    {
      abort(loc);
    }
    catch (std::exception const &e)
    {
      // TODO: Make at least an attempt to append a newline.
      m_conn.process_notice(e.what());
    }
  }
  catch (std::exception const &e)
  {
    try
    {
      // TODO: Make at least an attempt to append a newline.
      m_conn.process_notice(e.what());
    }
    catch (std::exception const &)
    {}
  }
}


namespace
{
[[nodiscard]] std::string_view
get_classname(pqxx::transaction_focus const *focus)
{
  return (focus == nullptr) ? ""sv : focus->classname();
}


[[nodiscard]] std::string_view
get_obj_name(pqxx::transaction_focus const *focus)
{
  return (focus == nullptr) ? ""sv : focus->name();
}
} // namespace


void pqxx::transaction_base::register_focus(
  transaction_focus *new_focus, sl loc)
{
  internal::check_unique_register(
    m_focus, get_classname(m_focus), get_obj_name(m_focus), new_focus,
    get_classname(new_focus), get_obj_name(new_focus), loc);
  m_focus = new_focus;
}


void pqxx::transaction_base::unregister_focus(
  transaction_focus *new_focus, sl loc) noexcept
{
  try
  {
    pqxx::internal::check_unique_unregister(
      m_focus, get_classname(m_focus), get_obj_name(m_focus), new_focus,
      get_classname(new_focus), get_obj_name(new_focus), loc);
    m_focus = nullptr;
  }
  catch (std::exception const &e)
  {
    // TODO: Make at least an attempt to append a newline.
    m_conn.process_notice(e.what());
  }
}


pqxx::result pqxx::transaction_base::direct_exec(
  std::string_view cmd, std::string_view desc, sl loc)
{
  check_pending_error(loc);
  return pqxx::internal::gate::connection_transaction{conn()}.exec(
    cmd, desc, loc);
}


// NOLINTBEGIN(performance-unnecessary-value-param)
pqxx::result pqxx::transaction_base::direct_exec(
  std::shared_ptr<std::string> const &cmd, std::string_view desc, sl loc)
{
  check_pending_error(loc);
  return pqxx::internal::gate::connection_transaction{conn()}.exec(
    cmd, desc, loc);
}
// NOLINTEND(performance-unnecessary-value-param)


void pqxx::transaction_base::register_pending_error(zview err, sl loc) noexcept
{
  if (std::empty(m_pending_error) and not std::empty(err))
  {
    try
    {
      m_pending_error = err;
    }
    catch (std::exception const &e)
    {
      try
      {
        [[unlikely]] process_notice(
          std::format("{} UNABLE TO PROCESS ERROR\n", pqxx::source_loc(loc)));
        // TODO: Make at least an attempt to append a newline.
        process_notice(e.what());
        process_notice("ERROR WAS:\n");
        process_notice(err);
      }
      catch (...)
      {}
    }
  }
}


void pqxx::transaction_base::register_pending_error(
  std::string &&err, sl loc) noexcept
{
  if (std::empty(m_pending_error) and not std::empty(err))
  {
    try
    {
      m_pending_error = std::move(err);
    }
    catch (std::exception const &e)
    {
      try
      {
        process_notice(
          std::format("{} UNABLE TO PROCESS ERROR\n", pqxx::source_loc(loc)));
        // TODO: Make at least an attempt to append a newline.
        process_notice(e.what());
        process_notice("ERROR WAS:\n");
        process_notice(err);
      }
      catch (...)
      {}
    }
  }
}


void pqxx::transaction_base::check_pending_error(sl loc)
{
  if (not std::empty(m_pending_error))
  {
    // TODO: Store exceptions, or message + source_location.
    std::string err;
    err.swap(m_pending_error);
    throw failure{err, loc};
  }
}


std::string pqxx::transaction_base::description() const
{
  return internal::describe_object("transaction", name());
}


void pqxx::transaction_focus::register_me(sl loc)
{
  pqxx::internal::gate::transaction_transaction_focus{trans()}.register_focus(
    this, loc);
  m_registered = true;
}


void pqxx::transaction_focus::unregister_me(sl loc) noexcept
{
  pqxx::internal::gate::transaction_transaction_focus{trans()}
    .unregister_focus(this, loc);
  m_registered = false;
}


void pqxx::transaction_focus::unregister_me() noexcept
{
  pqxx::internal::gate::transaction_transaction_focus{trans()}
    .unregister_focus(this, focus_created_loc());
  m_registered = false;
}


void pqxx::transaction_focus::reg_pending_error(
  std::string const &err, sl loc) noexcept
{
  pqxx::internal::gate::transaction_transaction_focus{trans()}
    .register_pending_error(err, loc);
}

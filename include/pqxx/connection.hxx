/* Definition of the connection class.
 *
 * pqxx::connection encapsulates a connection to a database.
 *
 * DO NOT INCLUDE THIS FILE DIRECTLY; include pqxx/connection instead.
 *
 * Copyright (c) 2000-2026, Jeroen T. Vermeulen.
 *
 * See COPYING for copyright license.  If you did not receive a file called
 * COPYING with this source code, please notify the distributor of this
 * mistake, or contact the author.
 */
#ifndef PQXX_CONNECTION_HXX
#define PQXX_CONNECTION_HXX

#if !defined(PQXX_HEADER_PRE)
#  error "Include libpqxx headers as <pqxx/header>, not <pqxx/header.hxx>."
#endif

#include <cstddef>
#include <ctime>
#include <format>
#include <functional>
#include <initializer_list>
#include <list>
#include <map>
#include <memory>
#include <ranges>
#include <string_view>
#include <tuple>
#include <utility>

#include "pqxx/errorhandler.hxx"
#include "pqxx/except.hxx"
#include "pqxx/internal/connection-string.hxx"
#include "pqxx/params.hxx"
#include "pqxx/result.hxx"
#include "pqxx/separated_list.hxx"
#include "pqxx/strconv.hxx"
#include "pqxx/types.hxx"
#include "pqxx/util.hxx"
#include "pqxx/zview.hxx"


/**
 * @addtogroup connections
 *
 * Use of the libpqxx library starts here.
 *
 * Everything that can be done with a database through libpqxx must go through
 * a @ref pqxx::connection object.  It connects to a database when you create
 * it, and it terminates that communication during destruction.
 *
 * Many things come together in this class.  For example, if you want custom
 * handling of error andwarning messages, you control that in the context of a
 * connection.  You also define prepared statements here.  For actually
 * executing SQL, however, you'll also need a transaction object which operates
 * "on top of" the connection.  (See @ref transactions for more about these.)
 *
 * When you connect to a database, you pass a connection string containing any
 * parameters and options, such as the server address and the database name.
 *
 * These are identical to the ones in libpq, the C language binding upon which
 * libpqxx itself is built:
 *
 * https://www.postgresql.org/docs/current/libpq-connect.html#LIBPQ-CONNSTRING
 *
 * There are also environment variables you can set to provide defaults, again
 * as defined by libpq:
 *
 * https://www.postgresql.org/docs/current/libpq-envars.html
 *
 * You can also create a database connection _asynchronously_ using an
 * intermediate @ref pqxx::connecting object.
 */
namespace pqxx::internal
{
class sql_cursor;


/// Control OpenSSL/crypto library initialisation.
/** This is an internal helper.  Unless you're working on libpqxx itself, use
 * @ref pqxx::skip_init_ssl instead.
 *
 * @param flags a bitmask of `1 << flag` for each of the `skip_init` flags.
 *
 * Ignores the `skip_init::nothing` flag.
 */
PQXX_COLD PQXX_LIBEXPORT void skip_init_ssl(int skips) noexcept;
} // namespace pqxx::internal


namespace pqxx::internal::gate
{
class connection_dbtransaction;
class connection_errorhandler;
class connection_largeobject;
class connection_notification_receiver;
class connection_pipeline;
class connection_sql_cursor;
class connection_stream_from;
class connection_stream_to;
class connection_transaction;
class const_connection_largeobject;
} // namespace pqxx::internal::gate


namespace pqxx
{
/// Concept: T is a range of pairs of zero-terminated strings.
/** For example, this could be a `std::map<char const *, std::string>`, or a
 * `std::vector<std::pair<pqxx::zview, char const *>`, or a
 * `std::array<std::array<std::string, 2>, 10>`, etc.
 *
 * The pairs have to be recognisable as pairs _at compile time._  It's not
 * enough to pass a container of `std::vector` and ensure at run time that they
 * each contain 2 elements.
 */
template<typename T>
concept ZKey_ZValues = std::ranges::input_range<T> and requires(T t) {
  { std::get<0>(*std::cbegin(t)) } -> ZString;
  { std::get<1>(*std::cbegin(t)) } -> ZString;
  requires(
    std::tuple_size_v<std::remove_cvref_t<decltype(*std::cbegin(t))>> == 2u);
};


/// Longest supported channel name for notifications.
/** The server truncates channel names to this length, but to prevent
 * misunderstandings, libpqxx disallows longer names outright.
 *
 * This limit is controlled by `NAMEDATALEN` in libpq.  If that value ever
 * changes, we may want to update this value as well.
 */
constexpr std::size_t max_channel_name{63u};


/// An incoming notification.
/** PostgreSQL extends SQL with a "message bus" using the `LISTEN` and `NOTIFY`
 * commands.  In libpqxx you use @ref connection::listen() and (optionally)
 * @ref transaction_base::notify().
 *
 * When you receive a notification for which you have been listening, your
 * handler receives it in the form of a `notification` object.
 *
 * @warning These structs are meant for extremely short lifespans: the fields
 * reference memory that may become invalid as soon as your handler has been
 * called.
 */
struct notification final
{
  // NOLINTBEGIN(cppcoreguidelines-avoid-const-or-ref-data-members)

  /// The connection which received the notification.
  /** There will be no _backend_ transaction active on the connection when your
   * handler gets called, but there may be a @ref nontransaction.  (This is a
   * special transaction type in libpqxx which does not start a transaction on
   * the backend.)
   */
  connection &conn;

  // NOLINTEND(cppcoreguidelines-avoid-const-or-ref-data-members)

  /// Channel name.
  /** The notification logic will only pass the notification to a handler which
   * was registered to listen on this exact name.
   */
  zview channel;

  /// Optional payload text.
  /** If the notification did not carry a payload, the string will be empty.
   */
  zview payload;

  /// Process ID of the backend that sent the notification.
  /** This can be useful in situations where a multiple clients are listening
   * on the same channel, and also send notifications on it.
   *
   * In those situations, it often makes sense for a client to ignore its own
   * incoming notifications, but handle all others on the same channel in some
   * way.
   *
   * To check for that, compare this process ID to the return value of the
   * connection's `backendpid()`.
   */
  int backend_pid = 0;
};


/// Flags for skipping initialisation of SSL-related libraries.
/** When a running process makes its first SSL connection to a database through
 * libpqxx, libpq automatically initialises the OpenSSL and libcrypto
 * libraries.  But there are scenarios in which you may want to suppress that.
 *
 * This enum is a way to express this.  Pass values of this enum to
 * @ref pqxx::skip_init_ssl as template arguments.
 */
enum skip_init : int
{
  /// A do-nothing flag that does not affect anything.
  nothing,

  /// Skip initialisation of OpenSSL library.
  openssl,

  /// Skip initialisation of libcrypto.
  crypto,
};


/// Control initialisation of OpenSSL and libcrypto libraries.
/** By default, libpq initialises the openssl and libcrypto libraries when your
 * process first opens an SSL connection to a database.  But this may not be
 * what you want: perhaps your application (or some other library it uses)
 * already initialises one or both of these libraries.
 *
 * Call this function to stop libpq from initialising one or the other of
 * these. Pass as arguments each of the `skip_init` flags for which of the
 * libraries whose initialisation you want to prevent.
 *
 * @warning Each call to this function _overwrites_ the effects of any previous
 * call.  So if you make one call to skip OpenSSL initialisation, and then
 * another to skip libcrypto initialisation, the first call will do nothing.
 *
 * Examples:
 * * To let libpq initialise libcrypto but not OpenSSL:
 *   `skip_init_ssl<pqxx::skip_init::openssl>();`
 * * To let libpq know that it should not initialise either:
 *   ```cxx
 *   skip_init_ssl<pqxx::skip_init::openssl, pqxx::skip_init::crypto>();
 *   ```
 * * To say explicitly that you want libpq to initialise both:
 *   `skip_init_ssl<pqxx::skip_init::nothing>();`
 */
template<skip_init... SKIP> inline void skip_init_ssl() noexcept
{
  // (Normalise skip flags to one per.)
  pqxx::internal::skip_init_ssl(((1 << SKIP) | ...));
}


/// Representation of a PostgreSQL table path.
/** A "table path" consists of a table name, optionally prefixed by a schema
 * name, which in turn is optionally prefixed by a database name.
 *
 * A minimal example of a table path would be `{mytable}`.  But a table path
 * may also take the forms `{myschema,mytable}` or
 * `{mydb,myschema,mytable}`.
 */
using table_path = std::initializer_list<std::string_view>;


/// Error verbosity levels.
enum class error_verbosity : int
{
  // These values must match those in libpq's PGVerbosity enum.
  terse = 0,
  normal = 1,
  verbose = 2
};


/// Connection to a database.
/** This is the first class to look at when you wish to work with a database
 * through libpqxx.  As per RAII principles, the connection opens during
 * construction, and closes upon destruction.
 *
 * To query or manipulate the database once connected, use one of the
 * _transaction_ classes.  Their API is defined in @ref pqxx::transaction_base.
 *
 * When a connection breaks, or fails to establish itself in the first place,
 * you will typically get a @ref broken_connection exception.  In some cases
 * when a physical network connection disappears, it can take minutes before
 * this happens, as various layers of software try to reconnect.
 *
 * @warning On Unix-like systems, including GNU and BSD systems, your program
 * may receive the SIGPIPE signal when the connection to the backend breaks.
 * By default this signal will abort your program.  Use
 * `signal(SIGPIPE, SIG_IGN)` if you want your program to continue running
 * after a connection fails.
 */
class PQXX_LIBEXPORT connection final
{
public:
  /**
   * @name Connecting to a database
   *
   * You connect to a database by creating a `connection` object.  (Except
   * advanced users can also connect asynchronously using the @ref connecting
   * class; in that case creating the `connection` is only the beginning.  In
   * the normal case, however, creating a `connection` and connecting to a
   * database are the same thing.)
   *
   * If the attempt to connect fails, you will not get a @ref connection
   * object; the constructor will fail with a @ref pqxx::broken_connection
   * exception.
   *
   * You can control each of the details of how to connect (hostname, username,
   * database name, etc.) in up to 4 ways.  All are optional, and you can
   * combine some or all of them:
   *
   * 1. You can pass _connection parameters_ to the constructor.
   * 2. You can pass a _connection string_ to the constructor.
   * 3. There are environment variables you can set: `PGHOST`, `PGUSER`, etc.
   * 4. Each has a built-in _default value._
   *
   * For each individual item, the connection will take the value from the
   * first item in this list that defines it.
   *
   * @note All of the strings that you pass into the constructor must be
   * _zero-terminated,_ i.e. they must end in a byte with value zero, like
   * classic C-style strings.  That's because libpqxx passes them on to the
   * underlying C library, libpq.  A C++ `std::string` is guaranteed to have a
   * terminating zero, so that's fine.  However a `std::string_view` does not,
   * and that's why libpqxx has @ref pqxx::zview.  A `zview` is like a
   * `std::string_view` except you promise that there's a terminating zero.
   *
   * _Connection parameters_ are individual key/value pairs of strings.  You
   * can pass these as a `std::map`, or as a `std::vector` of `std::pair`, or
   * in pretty much any other form that boils down to "a series of pairs of
   * zero-terminated strings."  If you pass the same parameter multiple times
   * with different values in the same series of parameters, the latest value
   * applies.
   *
   * The connection parameters are documented here:
   *
   * https://postgresql.org/docs/current/libpq-connect.html#LIBPQ-PARAMKEYWORDS
   *
   * _Connection strings_ can be in one of two formats: a custom key-value
   * format, or a RFC 3986 Uniform Resource Identifier (URI).  They are
   * documented here:
   *
   * https://postgresql.org/docs/current/libpq-connect.html#LIBPQ-CONNSTRING
   *
   * _Environment variables_ for controlling how you connect are documented
   * here:
   *
   * https://postgresql.org/docs/current/libpq-envars.html
   */
  //@{
  explicit connection(sl loc = sl::current()) :
          connection("", empty_params_t(), loc)
  {}

  /// Connect to a database with both connection string and parameter pairs.
  /** If a parameter is defined both in `connection_string` and in `params`,
   * the value in `params` takes hold.
   *
   * If a parameter is defined more than once in `params`, the last definition
   * takes hold.
   */
  template<pqxx::ZString STRING, ZKey_ZValues MAPPING>
  explicit inline connection(
    STRING const &connection_string, MAPPING &&params = empty_params_t(),
    sl = sl::current());

  /// Connect to a database, passing a connection string.
  /** If a parameter is defined both in `connection_string` and in `params`,
   * the value in `params` takes hold.
   *
   * If a parameter is defined more than once in `params`, the last definition
   * takes hold.
   */
  template<pqxx::ZString STRING>
  explicit connection(
    STRING const &connection_string, sl loc = sl::current()) :
          connection{connection_string, empty_params_t(), loc}
  {}

  /// Connect to a database, passing connection parameters.
  template<ZKey_ZValues MAPPING>
  explicit connection(MAPPING &&params, sl loc = sl::current()) :
          connection{"", params, loc}
  {}
  //@}

  /// Move constructor.
  /** Moving a connection is not allowed if it has a transaction, error
   * handlers, or cursors open; or is listening for notifications.  In those
   * situations, other objects may hold references to the old object which
   * would become invalid and might produce hard-to-diagnose bugs.
   */
  connection(connection &&rhs, sl = sl::current());

  ~connection()
  {
    try
    {
      close(m_created_loc);
    }
    catch (std::exception const &)
    {
      // TODO: Try to report the error.
    }
  }

  // 9.0: Once we drop notification_receiver/errorhandler, move is easier.
  /// Move assignment.
  /** Neither connection can have an open transaction, `errorhandler`, cursor,
   * or `notification_receiver`.
   *
   * If libpqxx needs to throw an exception during this operation, its error
   * message will state the `std::source_location` not for where you call it,
   * since there is no way to pass a `std::source_location` parameter in the
   * assignment operator.  Instead, it will report the location where the
   * current connection was _created._
   */
  connection &operator=(connection &&rhs);

  connection(connection const &) = delete;
  connection &operator=(connection const &) = delete;

  /// Is this connection open at the moment?
  /** @warning Most code does **not** need this function.  Resist the
   * temptation to check your connection after opening it: if the connection
   * attempt failed, the constructor will never even return, throwing a
   * @ref broken_connection exception instead.
   */
  [[nodiscard]] bool is_open() const noexcept;

  /// Invoke notice processor function.  The message should end in newline.
  PQXX_ZARGS void process_notice(char const[]) noexcept;
  /// Invoke notice processor function.  Newline at end is recommended.
  /** The zview variant, with a message ending in newline, is the most
   * efficient way to call process_notice.
   */
  void process_notice(zview) noexcept;

  /// Enable tracing to a given output stream, or nullptr to disable.
  void trace(std::FILE *) noexcept;

  /**
   * @name Connection properties
   *
   * These are probably not of great interest, since most are derived from
   * information supplied by the client program itself, but they are included
   * for completeness.
   *
   * The connection needs to be currently active for these to work.
   */
  //@{
  /// Name of the database to which we're connected, if any.
  /** Returns nullptr when not connected. */
  [[nodiscard]] char const *dbname() const noexcept;

  /// Database user ID under which we are connected, if any.
  /** Returns nullptr when not connected. */
  [[nodiscard]] char const *username() const noexcept;

  /// Database server address, if given.
  /** This may be an IP address, or a hostname, or (for a Unix domain socket)
   * a socket path.  Returns nullptr when not connected.
   */
  [[nodiscard]] PQXX_PURE char const *hostname() const noexcept;

  /// Server port number on which we are connected to the database.
  [[nodiscard, deprecated("Use port_number().")]] PQXX_PURE char const *
  port() const noexcept;

  /// Server port number on which we are connected to the database, if any.
  [[nodiscard]] PQXX_PURE std::optional<int>
  port_number(sl loc = sl::current()) const;

  /// Process ID for backend process, or 0 if inactive.
  [[nodiscard]] PQXX_PURE int backendpid() const & noexcept;

  /// Socket currently used for connection, or -1 for none.
  /** Query the current socket number.  This is intended for event loops based
   * on functions such as select() or poll(), where you're waiting for any of
   * multiple file descriptors to become ready for communication.
   *
   * Please try to stay away from this function.  It is really only meant for
   * event loops that need to wait on more than one file descriptor.  If all
   * you need is to block until a notification arrives, for instance, use
   * await_notification().  If you want to issue queries and retrieve results
   * in nonblocking fashion, check out the pipeline class.
   */
  [[nodiscard]] PQXX_PURE int sock() const & noexcept;

  /// What version of the PostgreSQL protocol is this connection using?
  /** The answer can be 0 (when there is no connection); 3 for protocol 3.0; or
   * possibly higher values as newer protocol versions come into use.
   */
  [[nodiscard]] PQXX_PURE int protocol_version() const noexcept;

  /// What version of the PostgreSQL server are we connected to?
  /** The result is a bit complicated: each of the major, medium, and minor
   * release numbers is written as a two-digit decimal number, and the three
   * are then concatenated.  Thus server version 9.4.2 will be returned as the
   * decimal number 90402.  If there is no connection to the server, this
   * returns zero.
   *
   * @warning When writing version numbers in your code, don't add zero at the
   * beginning!  Numbers beginning with zero are interpreted as octal (base-8)
   * in C++.  Thus, 070402 is not the same as 70402, and 080000 is not a number
   * at all because there is no digit "8" in octal notation.  Use strictly
   * decimal notation when it comes to these version numbers.
   */
  [[nodiscard]] PQXX_PURE int server_version() const noexcept;
  //@}

  /// @name Text encoding
  /**
   * Each connection is governed by a "client encoding," which dictates how
   * strings and other text is represented in bytes.  The database server will
   * send text data to you in this encoding, and you should use it for the
   * queries and data which you send to the server.
   *
   * Search the PostgreSQL documentation for "character set encodings" to find
   * out more about the available encodings, how to extend them, and how to use
   * them.  Not all server-side encodings are compatible with all client-side
   * encodings or vice versa.
   *
   * Encoding names are case-insensitive, so e.g. "UTF8" is equivalent to
   * "utf8".
   *
   * You can change the client encoding, but this may not work when the
   * connection is in a special state, such as when streaming a table.  It's
   * not clear what happens if you change the encoding during a transaction,
   * and then abort the transaction.
   */
  //@{
  /// Get client-side character encoding, by name.
  [[nodiscard]] std::string get_client_encoding(sl loc = sl::current()) const;

  /// Set client-side character encoding, by name.
  /** Can only be used in situations where the connection can execute SQL
   * statements.
   *
   * @param encoding Name of the character set encoding to use.
   */
  void set_client_encoding(zview encoding, sl loc = sl::current()) &
  {
    set_client_encoding(encoding.c_str(), loc);
  }

  /// Set client-side character encoding, by name.
  /** Can only be used in situations where the connection can execute SQL
   * statements.
   *
   * @param encoding Name of the character set encoding to use.
   */
  PQXX_ZARGS void
  set_client_encoding(char const encoding[], sl = sl::current()) &;

  /// Get the connection's encoding, as a PostgreSQL-defined code.
  [[nodiscard]] int encoding_id(sl = sl::current()) const;

  /// Read the current client encoding's @ref pqxx::encoding_group.
  [[nodiscard]] encoding_group get_encoding_group(sl loc = sl::current()) const
  {
    return pqxx::internal::enc_group(this->encoding_id(loc), loc);
  }

  /// Effective encoding group.
  /** This is normally the same thing as the client encoding group, but there
   * is one exception: if the server's character set is `SQL_ASCII`, then
   * special rules apply.  In that situation it will mindlessly (and very
   * efficiently) escape all bytes that look like special characters,
   * regardless of whether they're actual ASCII characters or just embedded
   * ASCII-range byte values that happen to sit inside multi-byte characters.
   */
  [[nodiscard]] encoding_group
  effective_encoding_group(sl loc = sl::current()) const
  {
    return m_server_is_sql_ascii ? encoding_group::ascii_safe :
                                   get_encoding_group(loc);
  }
  //@}

  /// Set one of the session variables to a new value.
  /** This executes SQL, so do not do it while a pipeline or stream is active
   * on the connection.
   *
   * The value you set here will last for the rest of the connection's
   * duration, or until you set a new value.
   *
   * If you set the value while in a @ref dbtransaction (i.e. any transaction
   * that is not a @ref nontransaction), then rolling back the transaction will
   * undo the change.
   *
   * All applies to setting _session_ variables.  You can also set the same
   * variables as _local_ variables, in which case they will always revert to
   * their previous value when the transaction ends (or when you overwrite them
   * of course).  To set a local variable, simply execute an SQL statement
   * along the lines of "`SET LOCAL var = 'value'`" inside your transaction.
   *
   * @param var The variable to set.
   * @param value The new value for the variable.
   * @throw @ref variable_set_to_null if the value is null; this is not
   * allowed.
   */
  template<typename TYPE>
  void set_session_var(
    std::string_view var, TYPE const &value, sl loc = sl::current()) &
  {
    if constexpr (has_null<TYPE>())
    {
      if (is_null(value))
        throw variable_set_to_null{
          std::format("Attempted to set variable {} to null.", var), c.loc};
    }
    exec(
      std::make_shared<std::string>(
        std::format("SET {}={}", quote_name(var), quote(value, c.loc))),
      "", false, c.loc);
  }

  /// Read currently applicable value of a configuration variable.
  /** This function executes an SQL statement, so it won't work while a
   * @ref pipeline, query stream, or other object derived from
   * @ref transaction_focus is active on the connection.
   *
   * @return The variable's current string value (which may be empty).
   */
  std::string get_var(std::string_view var, sl loc = sl::current());

  /// Read currently applicable value of a configuration variable.
  /** This function executes an SQL statement, so it won't work while a
   * @ref pipeline, query stream, or other object derived from
   * @ref transaction_focus is active on the connection.
   *
   * @warning The connection does not store the underlying string anywhere.
   * So if you try to read the variable as a `std::string_view`, a `std::span`,
   * a @ref pqxx::zview, or anything like that... the string value will no
   * longer be valid by the time you receive it!  If you want to read the
   * variable as a string value, use `std::string`.
   */
  template<not_borrowed TYPE>
  TYPE get_var_as(std::string_view var, sl loc = sl::current())
  {
    conversion_context const c{get_encoding_group(), loc};
    return from_string<TYPE>(get_var(var, loc), c);
  }

  /**
   * @name Notifications and Receivers
   *
   * This is PostgreSQL-specific extension that goes beyond standard SQL.  It's
   * a communications mechanism between clients on a database, akin to a
   * transactional message bus.
   *
   * A notification happens on a _channel,_ identified by a name.  You can set
   * a connection to _listen_ for notifications on the channel, using the
   * connection's @ref listen() function.  (Internally this will issue a
   * `LISTEN` SQL command).  Any client on the database can send a
   * notification on that channel by executing a `NOTIFY` SQL command.  The
   * transaction classes implement a convenience function for this, called
   * @ref transaction_base::notify().
   *
   * Notifications can carry an optional _payload_ string.  This is free-form
   * text which carries additional information to the receiver.
   *
   * @warning There are a few pitfalls with the channel names: case sensitivity
   * and encodings.  They are not too hard to avoid, but the safest thing to do
   * is use only lower-case ASCII names.
   *
   *
   * ### Case sensitivity
   *
   * Channel names are _case-sensitive._  By default, however, PostgreSQL does
   * convert the channel name in a `NOTIFY` or `LISTEN` command to lower-case,
   * to give the impression that it is _not_ case-sensitive while keeping the
   * performance cost low.
   *
   * Thus, a `LISTEN Hello` will pick up a notification from `NOTIFY Hello` but
   * also one from `NOTIFY hello`, because the database converts `Hello` into
   * `hello` going in either direction.
   *
   * You can prevent this conversion by putting the name in double quotes, as
   * @ref quote_name() does.  This is what libpqxx's notification functions do.
   * If you use libpqxx to lisen on `Hello` but raw SQL to notify `Hello`, the
   * notification will not arrive because the notification actually uses the
   * string `hello` instead.
   *
   * Confused?  Safest thing to do is to use only lower-case letters in the
   * channel names!
   *
   *
   * ### Transactions
   *
   * Both listening and notifying are _transactional_ in the backend: they
   * only take effect once the back-end transaction in which you do them is
   * committed.
   *
   * For an outgoing notification, this means that the transaction holds on to
   * the outgoing message until you commit.  (A @ref nontransaction does not
   * start a backend transaction, so if that's the transaction type you're
   * using, the message does go out immediately.)
   *
   * For listening to incoming notifications, it gets a bit more complicated.
   * To avoid complicating its internal bookkeeping, libpqxx only lets you
   * start listening while no transaction is open.
   *
   * No notifications will come in while you're in a transaction... again
   * unless it's a @ref nontransaction of course, because that does not open a
   * transaction on the backend.
   *
   *
   * ### Exceptions
   *
   * If your handler throws an exception, that will simply propagate up the
   * call chain to wherever you were when you received it.
   *
   * This is different from the old `notification_receiver` mechanism which
   * logged exceptions but did not propagate them.
   *
   *
   * ### Encoding
   *
   * When a client sends a notification, it does so in its client encoding.  If
   * necessary, the back-end converts them to its internal encoding.  And then
   * when a client receives the notification, the database converts it to the
   * receiver's client encoding.
   *
   * Simple enough, right?
   *
   * However if you should _change_ your connection's client encoding after you
   * start listening on a channel, then any notifications you receive may have
   * different channel names than the ones for which you are listening.
   *
   * If this could be a problem in your scenario, stick to names in pure
   * ASCII.  Those will look the same in all the encodings postgres supports.
   */
  //@{
  /// Check for pending notifications and take appropriate action.
  /** This does not block.  To wait for incoming notifications, either call
   * @ref await_notification() (it calls this function); or wait for incoming
   * data on the connection's socket (i.e. wait to read), and then call this
   * function repeatedly until it returns zero.  After that, there are no more
   * pending notifications so you may want to wait again, or move on and do
   * other work.
   *
   * If any notifications are pending when you call this function, it
   * processes them by checking for a matching notification handler, and if it
   * finds one, invoking it.  If there is no matching handler, nothing happens.
   *
   * If your notification handler throws an exception, `get_notifs()` will just
   * propagate it back to you.  (This is different from the old
   * `notification_receiver` mechanism, which would merely log them.)
   *
   * @return Number of notifications processed.
   */
  int get_notifs(sl = sl::current());

  // TODO: Unify with the other overload.
  /// Wait briefly for a notification to come in.
  /** There are other events that will also cancel the wait, such as the
   * backend failing, or some kinds of signal coming in.  After a while the
   * function just returns anyway.
   *
   * This means that the function can return early, before any notification
   * comes in _or_ the timeout expires.  Your code MUST be ready to handle
   * such early returns.
   *
   * If a notification does come in, this function will immediately process it,
   * along with any other notifications that may have been pending, calling any
   * handlers you may have set for them.  It will then return.
   *
   * To wait for notifications from your own event loop instead, wait until
   * there is incoming data on the connection's socket to be read, then call
   * @ref get_notifs repeatedly until it returns zero.  This allows you to
   * handle other events besides notifications with a single wait point.
   *
   * If your notification handler throws an exception, this function will just
   * propagate it on up to you.  (This is different from the old
   * `notification_receiver` mechanism, which would merely log them.)
   *
   * @return Number of notifications processed.
   */
  int await_notification(sl = sl::current());

  /// Wait for a notification to come in, or for given timeout to pass.
  /** There are other events that will also cancel the wait, such as the
   * backend failing, or some kinds of signal coming in.
   *
   * This means that the function can return early, before any notification
   * comes in _or_ the timeout expires.  Your code MUST be ready to handle
   * such early returns.
   *
   * If a notification does come in, this function will immediately process it,
   * along with any other notifications that may have been pending, calling any
   * handlers you may have set for them.  It will then return.
   *
   * To wait for notifications from your own event loop instead, wait until
   * there is incoming data on the connection's socket to be read, then call
   * @ref get_notifs repeatedly until it returns zero.  This allows you to
   * handle other events besides notifications with a single wait point.
   *
   * If your notification handler throws an exception, this function will just
   * propagate it on up to you.  (This is different from the old
   * `notification_receiver` mechanism, which would merely log them.)
   *
   * @return Number of notifications processed.
   */
  int await_notification(
    std::time_t seconds = 10, long microseconds = 0, sl = sl::current());

  /// A handler callback for incoming notifications on a given channel.
  /** Your callback must accept a @ref notification object.  This object can
   * and will exist only for the duration of the handling of that one incoming
   * notification.
   *
   * The handler can be "empty," i.e. contain no code.  Setting an empty
   * handler on a channel disables listening on that channel.
   */
  using notification_handler = std::function<void(notification)>;

  /// Attach a handler to a notification channel.
  /** Issues a `LISTEN` SQL command for channel `channel`, and stores `handler`
   * as the callback for when a notification comes in on that channel.
   *
   * The connection can call this handler when you call @ref get_notifs() or
   * @ref await_notification() on the connection.  Some internal functions may
   * also call these functions.  The client-side handling is fully synchronous
   * and notifications only come in while the connection is _not_ in a back-end
   * transaction.
   *
   * The handler is a `std::function` (see @ref notification_handler), but you
   * can simply pass in a lambda with the right parameters, or a function, or
   * an object of a type you define that happens to implement the right
   * function call operator.
   *
   * Your handler probably needs to interact with your application's data; the
   * simple way to get that working is to pass a lambda with a closure
   * referencing the data items you need.
   *
   * If the handler is empty (the default), then that stops the connection
   * listening on the channel.  It cancels your subscription, so to speak.
   * You can do that as many times as you like, even when you never started
   * listening to that channel in the first place.
   *
   * A connection can only have one handler per channel, so if you register two
   * different handlers on the same channel, then the second overwrites the
   * first.
   *
   * @warning A handler can itself call `listen()`, but if it does so on its
   * own channel, then this may _immediately_ overwrite the handler,
   * invalidating your handler object.  Also, be aware that the new handler
   * may receive notifications that were sent while the old handler was still
   * active.
   *
   * @note The server limits channel names to @ref max_channel_name bytes,
   * i.e. 63.
   */
  void listen(
    std::string_view channel, notification_handler handler = {},
    sl = sl::current());

  //@}

  /**
   * @name Password encryption
   *
   * Use this when setting a new password for the user if password encryption
   * is enabled.  Inputs are the SQL name for the user for whom you with to
   * encrypt a password; the plaintext password; and the hash algorithm.
   *
   * The algorithm must be one of "md5", "scram-sha-256" (introduced in
   * PostgreSQL 10), or `nullptr`.  If the pointer is null, this will query
   * the `password_encryption setting` from the server, and use the default
   * algorithm as defined there.
   *
   * @return encrypted version of the password, suitable for encrypted
   * PostgreSQL authentication.
   *
   * Thus you can change a user's password with:
   * ```cxx
   * void setpw(transaction_base &t, string const &user, string const &pw)
   * {
   *   t.exec0("ALTER USER " + user + " "
   *       "PASSWORD '" + t.conn().encrypt_password(user,pw) + "'");
   * }
   * ```
   *
   * When building this against a libpq older than version 10, this will use
   * an older function which only supports md5.  In that case, requesting a
   * different algorithm than md5 will result in a @ref feature_not_supported
   * exception.
   */
  //@{
  /// Encrypt a password for a given user.
  [[nodiscard]] std::string
  encrypt_password(zview user, zview password, zview algorithm)
  {
    return encrypt_password(user.c_str(), password.c_str(), algorithm.c_str());
  }
  /// Encrypt a password for a given user.
  [[nodiscard]] PQXX_ZARGS std::string encrypt_password(
    char const user[], char const password[], char const *algorithm = nullptr);
  //@}

  /**
   * @name Prepared statements
   *
   * PostgreSQL supports prepared SQL statements, i.e. statements that you can
   * register under a name you choose, optimized once by the backend, and
   * executed any number of times under the given name.
   *
   * Prepared statement definitions are not sensitive to transaction
   * boundaries. A statement defined inside a transaction will remain defined
   * outside that transaction, even if the transaction itself is subsequently
   * aborted.  Once a statement has been prepared, it will only go away if you
   * close the connection or explicitly "unprepare" the statement.
   *
   * Use the `pqxx::transaction_base::exec_prepared` functions to execute a
   * prepared statement.  See @ref prepared for a full discussion.
   *
   * @warning Using prepared statements can save time, but if your statement
   * takes parameters, it may also make your application significantly slower!
   * The reason is that the server works out a plan for executing the query
   * when you prepare it.  At that time, of course it does not know the values
   * for the parameters that you will pass.  If you execute a query without
   * preparing it, then the server works out the plan on the spot, with full
   * knowledge of the parameter values.
   *
   * A statement's definition can refer to its parameters as `$1`, `$2`, etc.
   * The first parameter you pass to the call provides a value for `$1`, and
   * so on.
   *
   * Here's an example of how to use prepared statements.
   *
   * ```cxx
   * using namespace pqxx;
   * void foo(connection &c)
   * {
   *   c.prepare("findtable", "select * from pg_tables where name=$1");
   *   work tx{c};
   *   result r = tx.exec_prepared("findtable", "mytable");
   *   if (std::empty(r)) throw runtime_error{"mytable not found!"};
   * }
   * ```
   */
  //@{

  /// Define a prepared statement.
  /**
   * @param name unique name for the new prepared statement.
   * @param definition SQL statement to prepare.
   */
  void prepare(zview name, zview definition, sl loc = sl::current()) &
  {
    prepare(name.c_str(), definition.c_str(), loc);
  }

  /// Define a prepared statement.
  /** Extra overload for disambiguation.  It may also help avoid the slightly
   * less efficient `string_view`-based overload.
   *
   * @param name unique name for the new prepared statement.
   * @param definition SQL statement to prepare.
   */
  void prepare(
    std::string const &name, std::string const &definition,
    sl loc = sl::current()) &
  {
    prepare(name.c_str(), definition.c_str(), loc);
  }

  /// Define a prepared statement.
  /**
   * @param name unique name for the new prepared statement.
   * @param definition SQL statement to prepare.
   */
  PQXX_ZARGS void prepare(
    char const name[], char const definition[], sl loc = sl::current()) &;

  /// Define a prepared statement.
  /** This is a convenience overload, slightly less efficient than the versions
   * that take `std::string`, `pqxx::zview` or raw C strings.  The reason is
   * that these functions internally call a C-level function that expects
   * zero-terminated strings.
   *
   * If you cannot guarantee that these strings are zero-terminated, the
   * function will have to create temporary internal copies of these strings in
   * order to ensure the terminating zero.
   *
   * @param name unique name for the new prepared statement.
   * @param definition SQL statement to prepare.
   */
  void prepare(
    std::string_view name, std::string_view definition,
    sl loc = sl::current()) &
  {
    std::string const n{name}, d{definition};
    prepare(n.c_str(), d.c_str(), loc);
  }

  /// Define a nameless prepared statement.
  [[deprecated("Either name your statement, or just parameterise it.")]]
  PQXX_ZARGS void prepare(char const definition[], sl loc = sl::current()) &;
  [[deprecated("Either name your statement, or just parameterise it.")]]
  void prepare(zview definition, sl loc = sl::current()) &
  {
#include "pqxx/internal/ignore-deprecated-pre.hxx"
    prepare(definition.c_str(), loc);
#include "pqxx/internal/ignore-deprecated-post.hxx"
  }

  /// Drop prepared statement.
  void unprepare(std::string_view name, sl loc = sl::current());

  //@}

  /// Suffix unique number to name to make it unique within session context.
  /** Used internally to generate identifiers for SQL objects (such as cursors
   * and nested transactions) based on a given human-readable base name.
   */
  [[nodiscard]] std::string adorn_name(std::string_view);

  /**
   * @defgroup escaping-functions String-escaping functions
   */
  //@{

  /// Escape string for use as SQL string literal on this connection.
  [[nodiscard]] PQXX_ZARGS std::string
  esc(char const text[], sl loc = sl::current()) const
  {
    return esc(std::string_view{text}, loc);
  }

  /// Escape string for use as SQL string literal, into `buffer`.
  /** Use this variant when you want to reuse the same buffer across multiple
   * calls.  If that's not the case, or convenience and simplicity are more
   * important, use the single-argument variant.
   *
   * For every byte in `text`, there must be at least 2 bytes of space in
   * `buffer`; plus there must be one byte of space for a trailing zero.
   * Throws @ref range_error if this space is not available.
   *
   * Returns a reference to the escaped string, which is actually stored in
   * `buffer`.
   */
  [[nodiscard]] std::string_view
  esc(std::string_view text, std::span<char> buffer, sl loc = sl::current())
  {
    auto const size{std::size(text)}, space{std::size(buffer)};
    auto const needed{2 * size + 1};
    if (space < needed)
      throw range_error{
        std::format(
          "Not enough room to escape string of {} byte(s): need {} bytes of "
          "buffer space, but buffer size is {}.",
          size, needed, size),
        loc};
    return {std::data(buffer), esc_to_buf(text, buffer, loc)};
  }

  /// Escape string for use as SQL string literal on this connection.
  /** @warning This is meant for text strings only.  It cannot contain bytes
   * whose value is zero ("nul bytes").
   */
  [[nodiscard]] std::string
  esc(std::string_view text, sl loc = sl::current()) const;

  /// Escape binary string for use as SQL string literal on this connection.
  /** This is identical to `esc_raw(data)`. */
  template<binary DATA> [[nodiscard]] std::string esc(DATA const &data) const
  {
    return esc_raw(data);
  }

  /// Escape binary string for use as SQL string literal, into `buffer`.
  /** Use this variant when you want to reuse the same buffer across multiple
   * calls.  If that's not the case, or convenience and simplicity are more
   * important, use the single-argument variant.
   *
   * For every byte in `data`, there must be at least two bytes of space in
   * `buffer`; plus there must be two bytes of space for a header and one for
   * a trailing zero.  Throws @ref range_error if this space is not available.
   *
   * Returns a reference to the escaped string, which is actually stored in
   * `buffer`.
   */
  template<binary DATA>
  [[nodiscard]] zview
  esc(DATA const &data, std::span<char> buffer, sl loc = sl::current()) const
  {
    auto const size{std::size(data)}, space{std::size(buffer)};
    auto const needed{internal::size_esc_bin(std::size(data))};
    if (space < needed)
      throw range_error{
        std::format(
          "Not enough room to escape binary string of {} byte(s): need {} ",
          " bytes of buffer space, but buffer size is {}.", size, needed,
          space),
        loc};

    bytes_view const view{std::data(data), std::size(data)};
    // Actually, in the modern format, we know beforehand exactly how many
    // bytes we're going to fill.  Just leave out the trailing zero.
    internal::esc_bin(view, buffer);
    return zview{std::data(buffer), needed - 1};
  }

  /// Escape binary string for use as SQL string literal on this connection.
  /** You can also just use @ref esc with a binary string. */
  [[nodiscard]] std::string esc_raw(bytes_view) const;

  /// Escape binary string for use as SQL string literal on this connection.
  /** You can also just use @ref esc with a binary string. */
  template<binary DATA>
  [[nodiscard]] std::string esc_raw(DATA const &data) const
  {
    return esc_raw(bytes_view{std::data(data), std::size(data)});
  }

  /// Escape binary string for use as SQL string literal, into `buffer`.
  template<binary DATA>
  [[nodiscard]] zview esc_raw(DATA const &data, std::span<char> buffer) const
  {
    return this->esc(binary_cast(data), buffer);
  }

  /// Unescape binary data, e.g. from a `bytea` field.
  /** Takes a binary string as escaped by PostgreSQL, and returns a restored
   * copy of the original binary data.
   *
   * (The data must be encoded in PostgreSQL's "hex" format.  The legacy
   * "bytea" escape format, used prior to PostgreSQL 9.0, is no longer
   * supported.)
   *
   * @warning If you need to unescape binary data values repeatedly in a loop,
   * it may be more efficient to re-use a single destination variable and call
   * the overload that takes the destination variable as an argument.
   */
  [[nodiscard]] bytes
  unesc_bin(std::string_view text, sl loc = sl::current()) const
  {
    bytes buf{pqxx::internal::size_unesc_bin(std::size(text))};
    pqxx::internal::unesc_bin(text, buf, loc);
    return buf;
  }

  /// Unescape binary data, e.g. from a `bytea` field.
  /** Takes a binary string as escaped by PostgreSQL, and writes a restored
   * copy of the original binary data into `dest`.
   *
   * (The data must be encoded in PostgreSQL's "hex" format.  The legacy
   * "bytea" escape format, used prior to PostgreSQL 9.0, is no longer
   * supported.)
   */
  void
  unesc_bin(std::string_view text, bytes &dest, sl loc = sl::current()) const
  {
    dest.resize(pqxx::internal::size_unesc_bin(std::size(text)));
    pqxx::internal::unesc_bin(text, dest, loc);
  }

  /// Escape and quote a string of binary data.
  /** You can also just use @ref quote with binary data. */
  [[nodiscard]] std::string quote_raw(bytes_view) const;

  /// Escape and quote a string of binary data.
  /** You can also just use @ref quote with binary data. */
  template<binary DATA>
  [[nodiscard]] std::string quote_raw(DATA const &data) const
  {
    return quote_raw(bytes_view{std::data(data), std::size(data)});
  }

  // TODO: Make "into buffer" variant to eliminate a string allocation.
  /// Escape and quote an SQL identifier for use in a query.
  [[nodiscard]] std::string quote_name(std::string_view identifier) const;

  // TODO: Make "into buffer" variant to eliminate a string allocation.
  /// Escape and quote a table name.
  /** When passing just a table name, this is just another name for
   * @ref quote_name.
   */
  [[nodiscard]] std::string quote_table(std::string_view name) const;

  // TODO: Make "into buffer" variant to eliminate a string allocation.
  /// Escape and quote a table path.
  /** A table path consists of a table name, optionally prefixed by a schema
   * name; and if both are given, they are in turn optionally prefixed by a
   * database name.
   *
   * Each portion of the path (database name, schema name, table name) will be
   * quoted separately, and they will be joined together by dots.  So for
   * example, `myschema.mytable` will become `"myschema"."mytable"`.
   */
  [[nodiscard]] std::string quote_table(table_path) const;

  // TODO: Make "into buffer" variant to eliminate a string allocation.
  /// Quote and comma-separate a series of column names.
  /** Use this to save a bit of work in cases where you repeatedly need to pass
   * the same list of column names, e.g. with @ref stream_to and @ref
   * stream_from. Some functions that need to quote the columns list
   * internally, will have a "raw" alternative which let you do the quoting
   * yourself.  It's a bit of extra work, but it can in rare cases let you
   * eliminate some duplicate work in quoting them repeatedly.
   */
  template<pqxx::char_strings STRINGS>
  inline std::string
  quote_columns(STRINGS const &columns, sl = sl::current()) const;

  // TODO: Make "into buffer" variant to eliminate a string allocation.
  /// Represent object as SQL string, including quoting & escaping.
  /**
   * Recognises nulls and represents them as SQL nulls.  They get no quotes.
   */
  template<typename T>
  [[nodiscard]] inline std::string
  quote(T const &t, sl loc = sl::current()) const;

  /// Escape string for literal LIKE match.
  /** Use this when part of an SQL "LIKE" pattern should match only as a
   * literal string, not as a pattern, even if it contains "%" or "_"
   * characters that would normally act as wildcards.
   *
   * The string does not get string-escaped or quoted.  You do that later.
   *
   * For instance, let's say you have a string `name` entered by the user,
   * and you're searching a `file` column for items that match `name`
   * followed by a dot and three letters.  Even if `name` contains wildcard
   * characters "%" or "_", you only want those to match literally, so "_"
   * only matches "_" and "%" only matches a single "%".
   *
   * You do that by "like-escaping" `name`, appending the wildcard pattern
   * `".___"`, and finally, escaping and quoting the result for inclusion in
   * your query:
   *
   * ```cxx
   *    tx.exec(
   *        "SELECT file FROM item WHERE file LIKE " +
   *        tx.quote(tx.esc_like<>(name) + ".___"));
   * ```
   *
   * The SQL "LIKE" operator also lets you choose your own escape character.
   * This is supported, but must be a single-byte character.
   */
  template<char escape_char = '\\'>
  [[nodiscard]] inline std::string
  esc_like(std::string_view text, sl loc = sl::current()) const;

  [[nodiscard, deprecated("Use templated version of esc_like().")]] std::string
  esc_like(
    std::string_view text, char escape_char = '\\',
    sl loc = sl::current()) const;
  //@}

  /// Attempt to cancel the ongoing query, if any.
  /** You can use this from another thread, and/or while a query is executing
   * in a pipeline, but it's up to you to ensure that you're not canceling the
   * wrong query.  This may involve locking.
   */
  void cancel_query(sl = sl::current());

#if defined(_WIN32) || __has_include(<fcntl.h>)
  /// Set socket to blocking (true) or nonblocking (false).
  /** @warning Do not use this unless you _really_ know what you're doing.
   * @warning This function is available on most systems, but not necessarily
   * all.
   */
  void set_blocking(bool block, sl = sl::current()) &;
#endif // defined(_WIN32) || __has_include(<fcntl.h>)

  /// Set session verbosity.
  /** Set the verbosity of error messages to "terse", "normal" (the default),
   * or "verbose."
   *
   * This affects the notices that the `connection` and its `result` objects
   * will pass to your notice handler.
   *
   *  If "terse", returned messages include severity, primary text, and
   * position only; this will normally fit on a single line. "normal" produces
   * messages that include the above plus any detail, hint, or context fields
   * (these might span multiple lines).  "verbose" includes all available
   * fields.
   */
  void set_verbosity(error_verbosity verbosity) & noexcept;

  /// Set a notice handler to the connection.
  /** When a notice comes in (a warning or error message), the connection or
   * result object on which it happens will call the notice handler, passing
   * the message as its argument.
   *
   * The handler must not throw any exceptions.  If it does, the program will
   * terminate.
   *
   * @warning It's not just the `connection` that can call a notice handler,
   * but any of the `result` objects that it produces as well.  So, be prepared
   * for the possibility that the handler may still receive a call after the
   * connection has been closed.
   */
  void set_notice_handler(std::function<void(zview)> handler)
  {
    m_notice_waiters->notice_handler = std::move(handler);
  }

  /// @deprecated Return pointers to the active errorhandlers.
  /** The entries are ordered from oldest to newest handler.
   *
   * The pointers point to the real errorhandlers.  The container it returns
   * however is a copy of the one internal to the connection, not a reference.
   */
  [[nodiscard, deprecated("Use a notice handler instead.")]]
  std::vector<errorhandler *> get_errorhandlers() const;

  /// Return a connection string encapsulating this connection's options.
  /** The connection must be currently open for this to work.
   *
   * Returns a reconstruction of this connection's connection string.  It may
   * not exactly match the connection string you passed in when creating this
   * connection.
   */
  [[nodiscard]] std::string connection_string() const;

  /// Explicitly close the connection.
  /** The destructor will do this for you automatically.  Still, there is a
   * reason to `close()` objects explicitly where possible: if an error should
   * occur while closing, `close()` can throw an exception.  A destructor
   * cannot.
   *
   * Closing a connection is idempotent.  Closing a connection that's already
   * closed does nothing.
   */
  void close(sl = sl::current());

  /// Seize control of a raw libpq connection.
  /** @warning Do not do this.  Please.  It's for very rare, very specific
   * use-cases.  The mechanism may change (or break) in unexpected ways in
   * future versions.
   *
   * @param raw_conn a raw libpq `::PQconn` pointer, cast to a
   * @ref pqxx::internal::pq::PGconn pointer.
   */
  static connection
  seize_raw_connection(internal::pq::PGconn *raw_conn, sl loc = sl::current())
  {
    return connection{raw_conn, loc};
  }

  /// Release the raw connection without closing it.
  /** @warning Do not do this.  It's for very rare, very specific use-cases.
   * The mechanism may change (or break) in unexpected ways in future versions.
   *
   * The `connection` object becomes unusable after this.
   *
   * In order to _use_ the resulting pointer, for most purposes you'll have to
   * cast it to its original C type: `::PGconn *` as defined by libpq.
   */
  internal::pq::PGconn *release_raw_connection() &&;

  /// Set session variable, using SQL's `SET` command.
  /** @deprecated To set a session variable, use @ref set_session_var.  To set
   * a transaction-local variable, execute an SQL `SET` command.
   *
   * @warning When setting a string value, you must escape and quote it first.
   * Use the @ref quote() function to do that.
   *
   * @warning This executes an SQL query, so do not get or set variables while
   * a table stream or pipeline is active on the same connection.
   *
   * @param var Variable to set.
   * @param value New value for Var.  This can be any SQL expression.  If it's
   * a string, be sure that it's properly escaped and quoted.
   */
  [[deprecated("To set session variables, use set_session_var.")]] void
  set_variable(
    std::string_view var, std::string_view value, sl loc = sl::current()) &;

  /// Read session variable, using SQL's `SHOW` command.
  /** @warning This executes an SQL query, so do not get or set variables while
   * a table stream or pipeline is active on the same connection.
   */
  [[deprecated("Use get_var instead.")]] std::string
  get_variable(std::string_view, sl loc = sl::current());

private:
  /// Type for empty connection parameters sequence.
  using empty_params_t =
    std::initializer_list<std::pair<char const *, char const *>>;

  /// Is the database's server encoding `SQL_ASCII`?
  /** This encoding is also known as the database's _character set._  We don't
   * care what the exact character set is, just whether it's `SQL_ASCII` or
   * not.  There are special rules for that character set.
   *
   * Used to initialise `m_server_is_sql_ascii`; it caches the result.
   */
  [[nodiscard]] bool server_is_sql_ascii() const noexcept;

  friend class connecting;
  enum connect_mode
  {
    connect_nonblocking
  };
  /// Start connecting asynchronously.  For use by @ref connecting.
  connection(connect_mode, zview connection_string, sl);

  /// For use by @ref seize_raw_connection.
  explicit connection(internal::pq::PGconn *raw_conn, sl);

  /// Poll for ongoing connection, try to progress towards completion.
  /** Returns a pair of "now please wait to read data from socket" and "now
   * please wait to write data to socket."  Both will be false when done.
   *
   * Throws an exception if polling indicates that the connection has failed.
   */
  std::pair<bool, bool> poll_connect(sl);

  // Initialise based on connection string and key/value parameter pairs.
  void init(
    std::vector<const char *> const &override_keys,
    std::vector<const char *> const &override_values, sl);

  void set_up_notice_handlers();

  /// Complete setup after libpq has completed creating its connection.
  void complete_connection(sl);

  result make_result(
    internal::pq::PGresult *pgr, std::shared_ptr<std::string> const &query,
    std::string_view desc, sl = sl::current());

  result make_result(
    internal::pq::PGresult *pgr, std::shared_ptr<std::string> const &query,
    sl loc = sl::current())
  {
    return make_result(pgr, query, "", loc);
  }

  PQXX_PRIVATE [[nodiscard]] int status() const noexcept;

  /// Wrap up a `COPY` and go back to normal state.
  /** Consumes all query result objects we get from the `COPY` command.
   */
  PQXX_PRIVATE void finish_copy(sl);

  /// Escape a string, into a buffer allocated by the caller.
  /** The buffer must have room for at least `2*std::size(text) + 1` bytes.
   *
   * Returns the number of bytes written, including the trailing zero.
   */
  [[nodiscard]] std::size_t
  esc_to_buf(std::string_view text, std::span<char> buf, sl loc) const;

  friend class internal::gate::const_connection_largeobject;
  [[nodiscard]] char const *err_msg() const noexcept;

  result exec_prepared(
    std::string_view statement, internal::c_params const &,
    sl loc = sl::current());

  /// Throw @ref usage_error if this connection is not in a movable state.
  void check_movable(sl) const;
  /// Throw @ref usage_error if not in a state where it can be move-assigned.
  void check_overwritable(sl) const;

  friend class internal::gate::connection_errorhandler;
  PQXX_PRIVATE void register_errorhandler(errorhandler *);
  PQXX_PRIVATE void unregister_errorhandler(errorhandler *) noexcept;

  friend class internal::gate::connection_transaction;
  result exec(std::string_view query, sl loc) { return exec(query, "", loc); }
  result exec(std::string_view, std::string_view, sl);

  /// Execute query.
  /** @param notifs Check for pending notifications?
   */
  result exec(
    std::shared_ptr<std::string> const &, std::string_view, bool notifs, sl);
  PQXX_PRIVATE result exec(std::shared_ptr<std::string> const &query, sl loc)
  {
    return exec(query, "", true, loc);
  }

  PQXX_PRIVATE void register_transaction(transaction_base *, sl loc);
  PQXX_PRIVATE void
  unregister_transaction(transaction_base *, sl loc) noexcept;

  friend class internal::gate::connection_stream_from;
  /// Read a line of COPY output.
  /** If the output indicates that the COPY has ended, the buffer pointer
   * will be null and the size will be zero.  Otherwise, the pointer will hold
   * a buffer containing the line, and size will be its length not including
   * the newline at the end.
   */
  std::pair<std::unique_ptr<char[], void (*)(void const *)>, std::size_t>
    read_copy_line(sl);

  friend class internal::gate::connection_stream_to;
  PQXX_PRIVATE void write_copy_line(std::string_view, sl);
  PQXX_PRIVATE void end_copy_write(sl);

  friend class internal::gate::connection_largeobject;
  [[nodiscard]] constexpr internal::pq::PGconn *raw_connection() const noexcept
  {
    return m_conn;
  }

  friend class internal::gate::connection_notification_receiver;
  void add_receiver(notification_receiver *, sl);
  void remove_receiver(notification_receiver *, sl) noexcept;

  friend class internal::gate::connection_pipeline;
  PQXX_PRIVATE PQXX_ZARGS void start_exec(char const query[]);
  PQXX_PRIVATE bool consume_input() noexcept;
  PQXX_PRIVATE [[nodiscard]] bool is_busy() const noexcept;
  internal::pq::PGresult *get_result();

  friend class internal::gate::connection_dbtransaction;
  friend class internal::gate::connection_sql_cursor;
  PQXX_PRIVATE void register_cursor(sl loc)
  {
    ++m_cursors;
    if (m_cursors == 0)
      throw usage_error{"Cursor count overflow.", loc};
  }
  PQXX_PRIVATE void unregister_cursor() noexcept
  {
    assert(m_cursors != 0u);
    --m_cursors;
  }

  result
  exec_params(std::string_view query, internal::c_params const &args, sl);

  /// Connection handle.
  internal::pq::PGconn *m_conn = nullptr;

  /// Active transaction on connection, if any.
  /** We don't use this for anything, except to check for open transactions
   * when we close the connection or start a new transaction.
   *
   * We also don't allow move construction or move assignment while there's a
   * transaction, since moving the connection in that case would leave one or
   * more pointers back from the transaction to the connection dangling.
   */
  transaction_base const *m_trans = nullptr;

  /// 9.0: Replace with just notice handler.
  std::shared_ptr<pqxx::internal::notice_waiters> m_notice_waiters;

  // 9.0: Remove these when we retire notification_receiver.
  // TODO: Can we make these movable?
  using receiver_list =
    std::multimap<std::string, pqxx::notification_receiver *>;
  /// Notification receivers.
  receiver_list m_receivers;

  /// Notification handlers.
  /** These are the functions we call when notifications come in.  Each
   * corresponds to a `LISTEN` we have executed.
   *
   * The map does not contain any `std::function` which are empty.  If the
   * caller registers an empty function, that simply cancels any subscription
   * to that channel.
   */
  std::map<std::string, notification_handler> m_notification_handlers;

  /// A `std::source_location` for where this object was created.
  sl m_created_loc;

  /// Unique number to use as suffix for identifiers (see adorn_name()).
  int m_unique_id = 0;

  /// Number of cursors open on this connection.
  unsigned m_cursors = 0;

  /// Is the server's character set `SQL_ASCII`?
  /** This is a special server encoding where different rules apply.  The
   * server character set can never change during a session, and the exact
   * encoding is of little interest otherwise, so we just cache this one
   * aspect.
   */
  bool m_server_is_sql_ascii;

  /// Is this connection currently handling notifications?
  bool m_handling_notifications{false};
};


/// An ongoing, non-blocking stepping stone to a connection.
/** Use this when you want to create a connection to the database, but without
 * blocking your whole thread.   It is only available on systems that have
 * the `<fcntl.h>` header, and Windows.
 *
 * Connecting in this way is probably not "faster" (it's more complicated and
 * has some extra overhead), but in some situations you can use it to make your
 * application as a whole faster.  It all depends on having other useful work
 * to do in the same thread, and being able to wait on a socket.  If you have
 * other I/O going on at the same time, your event loop can wait for both the
 * libpqxx socket and your own sockets, and wake up whenever any of them is
 * ready to do work.
 *
 * Connecting in this way is not properly "asynchronous;" it's merely
 * "nonblocking."  This means it's not a super-high-performance mechanism like
 * you might get with e.g. `io_uring`.  In particular, if we need to look up
 * the database hostname in DNS, that will happen synchronously.
 *
 * To use this, create the `connecting` object, passing a connection string.
 * Then loop: If @ref wait_to_read returns true, wait for the socket to have
 * incoming data on it.  If @ref wait_to_write returns true, wait for the
 * socket to be ready for writing.  Then call @ref process to process any
 * incoming or outgoing data.  Do all of this until @ref done returns true (or
 * there is an exception).  Finally, call @ref produce to get the completed
 * connection.
 *
 * For example:
 *
 * ```cxx
 *     pqxx::connecting cg{};
 *
 *     // Loop until we're done connecting.
 *     while (!cg.done())
 *     {
 *         wait_for_fd(cg.sock(), cg.wait_to_read(), cg.wait_to_write());
 *         cg.process();
 *     }
 *
 *     pqxx::connection cx = std::move(cg).produce();
 *
 *     // At this point, cx is a working connection.  You can no longer use
 *     // cg at all.
 * ```
 */
class PQXX_LIBEXPORT connecting final
{
public:
  /// Start connecting.
  explicit connecting(zview connection_string = ""_zv, sl = sl::current());

  connecting(connecting const &) = delete;
  connecting(connecting &&) = default;
  ~connecting() = default;
  connecting &operator=(connecting const &) = delete;
  connecting &operator=(connecting &&) = default;

  /// Get the socket.  The socket may change during the connection process.
  [[nodiscard]] int sock() const & noexcept { return m_conn.sock(); }

  /// Should we currently wait to be able to _read_ from the socket?
  [[nodiscard]] constexpr bool wait_to_read() const & noexcept
  {
    return m_reading;
  }

  /// Should we currently wait to be able to _write_ to the socket?
  [[nodiscard]] constexpr bool wait_to_write() const & noexcept
  {
    return m_writing;
  }

  /// Progress towards completion (but don't block).
  void process(sl loc = sl::current()) &;

  /// Is our connection finished?
  [[nodiscard]] constexpr bool done() const & noexcept
  {
    return not m_reading and not m_writing;
  }

  /// Produce the completed connection object.
  /** Use this only once, after @ref done returned `true`.  Once you have
   * called this, the `connecting` instance has no more use or meaning.  You
   * can't call any of its member functions afterwards.
   *
   * This member function is rvalue-qualified, meaning that you can only call
   * it on an rvalue instance of the class.  If what you have is not an rvalue,
   * turn it into one by wrapping it in `std::move()`.
   */
  [[nodiscard]] connection produce(sl = sl::current()) &&;

private:
  connection m_conn;
  bool m_reading{false};
  bool m_writing{true};
};


template<typename T>
inline std::string connection::quote(T const &t, sl loc) const
{
  if (is_null(t))
  {
    // It's easy to forget, but we can't support nulls in string conversion
    // itself, because the "NULL" may end up inside quotes or something.
    // We can only handle nulls at this slightly higher level in the call tree,
    // where there is awareness of the quoting.
    return "NULL";
  }
  else if constexpr (binary<T>)
  {
    return quote_raw(t);
  }
  else
  {
    // TODO: Can we leave the quotes out if unquoted_safe?
    conversion_context c{effective_encoding_group(loc), loc};
    auto const text{to_string(t, c)};

    // Okay, there's an easy way to do this and there's a hard way.  The easy
    // way was "quote, esc(to_string(t)), quote".  I'm going with the hard way
    // because it's going to save some string manipulation that will probably
    // incur some unnecessary memory allocations and deallocations.
    std::string buf{'\''};
    buf.resize(2 + 2 * std::size(text) + 1);
    auto const content_bytes{
      esc_to_buf(text, {std::begin(buf) + 1, std::end(buf)}, loc)};
    auto const closing_quote{1 + content_bytes};
    buf[closing_quote] = '\'';
    auto const end{closing_quote + 1};
    buf.resize(end);
    return buf;
  }
}


template<pqxx::char_strings STRINGS>
inline std::string
connection::quote_columns(STRINGS const &columns, sl loc) const
{
  conversion_context const c{get_encoding_group(), loc};
  return separated_list(
    ","sv, std::cbegin(columns), std::cend(columns),
    [this](auto col) { return this->quote_name(*col); }, c);
}


template<pqxx::ZString STRING, ZKey_ZValues MAPPING>
inline connection::connection(
  STRING const &connection_string, MAPPING &&params, sl loc) :
        m_created_loc{loc}, m_server_is_sql_ascii{true}
{
  // Check that the libpqxx binary library version is compatible with the
  // version against which the application was compiled.  We're in an inline
  // function, so this _call_ ends up in the application binary.  On the other
  // hand, `check_libpqxx_version()` is compiled into the libpqx binary.
  // That's how the function is in a position to compare the two versions.
  //
  // There is no particular reason to do this here in @ref connection, except
  // to ensure that every meaningful libpqxx client will execute it, while
  // minimising overhead.  The ideal would be to pay a small price exactly once
  // per application run.
  //
  // A local static variable is initialised only on the definition's first
  // execution.  Compilers will be well optimised for this, so there's a
  // minimal one-time cost.
  [[maybe_unused]] static auto const version_check{
    pqxx::internal::check_libpqxx_version(
      version_major, version_minor, version_patch, version)};

  // clang-tidy rule bug:
  // NOLINTBEGIN(
  //    cppcoreguidelines-pro-bounds-array-to-pointer-decay,
  //    hicpp-no-array-decay
  // )
  pqxx::internal::connection_string_parser const parsed_string{
    pqxx::internal::as_c_string(connection_string), loc};
  // NOLINTEND(
  //    cppcoreguidelines-pro-bounds-array-to-pointer-decay,
  //    hicpp-no-array-decay
  // )
  auto [keys, values]{parsed_string.parse()};

  // Store parameter key/value strings here for the duration, since we may see
  // them as temporaries as we iterate them.
  pqxx::internal::string_store strings;

  // Merge key/value pairs into the pairs we got from the connection string.
  for (auto const &[key, value] : params)
  {
    // Did we have a value for key already?  This is a horrible O(n^2) search,
    // in principle, but there's only so many possible options.  Trying to
    // optimise this might make it worse in common practical cases.
    //
    // (Landau's "large O" notation really only applies to inputs growing
    // towards infinity.  If there's a known constant bound b such that n < b,
    // then O(n^2) is at worst O(b^2).  Since b is a constant, O(b^2) boils
    // down to O(1).)
    auto const it{std::ranges::find_if(keys, [key](char const *existing) {
      return std::strcmp(existing, pqxx::internal::as_c_string(key)) == 0;
    })};

    if (it == keys.end())
    {
      // New key.  Append.
      keys.push_back(strings.store(key).c_str());
      values.push_back(strings.store(value).c_str());
    }
    else
    {
      // A key we've already seen.  Override.
      auto const idx{
        static_cast<std::size_t>(std::distance(keys.begin(), it))};
      values[idx] = strings.store(value).c_str();
    }
  }

  // Null-terminate both arrays.
  keys.push_back(nullptr);
  values.push_back(nullptr);

  init(keys, values, loc);
}


template<char escape_char>
inline std::string
pqxx::connection::esc_like(std::string_view text, sl loc) const
{
  auto const sz{std::size(text)};
  if (sz == 0u)
    return "";
  auto const data{std::data(text)};
  auto const finder{pqxx::internal::get_escape_finder<'_', '%', escape_char>(
    effective_encoding_group(loc), loc)};

  // We're going to loop in a counterintuitive order.  First we look for the
  // end of the leading sequence of unremarkable characters.
  auto next{finder(text, 0, loc)};
  if (next >= sz)
    // No special characters at all.  Copy the entire input.
    return std::string{text};

  // Still here?  Then we'll need to do some actual escaping.  Start a buffer.
  std::string out;

  // In the worst case we'll need 2 * sz bytes.  So why not just reserve those?
  // Because if the string is short, reserving too much space may lose us the
  // Short String Optimization and cost us an unnecessary memory allocation.
  //
  // For large inputs, std::string will have an efficient growth algorithm so
  // it's not like we'll be re-allocating for every byte.
  out.reserve(std::size(text));

  // Append any leading unremarkable characters that we just scanned.
  out.append(data, data + next);

  // Now we loop.  This is the counterintuitive part.  We'll be dealing in
  // chunks of text, each _starting_ with a special character with zero or more
  // unremarkable ones after.
  for (std::size_t here{next}; here < sz; here = next)
  {
    // We're at a special character.

    // clang-tidy rule bug:
    // NOLINTBEGIN(cert-dcl03-c)
    assert(
      (data[here] == '%') or (data[here] == '_') or
      (data[here] == escape_char) or
      ((escape_char == '\\') and (data[here] == '\x81')));
    // NOLINTEND(cert-dcl03-c)

    out.push_back(escape_char);
    auto const [special, width]{pqxx::internal::special_char(text, here)};

    // Append the special character, or if it's the special nasty SJIS-2004
    // backslash, just a plain old backslash.
    out.push_back(special);

    // Look for the next stopping point after that, whether another special
    // character or the end of the input.  (This search may even start at the
    // end of the input, and find nothing at all.)
    next = finder(text, here + width, loc);

    out.append(data + here + width, data + next);
  }
  return out;
}
} // namespace pqxx
#endif

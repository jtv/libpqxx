#ifndef PQXX_INTERNAL_CONNECTION_STRING_HXX
#define PQXX_INTERNAL_CONNECTION_STRING_HXX

namespace pqxx::internal
{
/// Parse a connection string into option keys and their values.
/** This is a class and not a function for just one reason: the outputs contain
 * pointers to storage that needs to be held in memory.
 */
class PQXX_LIBEXPORT connection_string_parser final
{
public:
  explicit connection_string_parser(
    char const connection_string[], sl = sl::current());
  connection_string_parser() = delete;
  connection_string_parser(connection_string_parser const &) = delete;
  connection_string_parser(connection_string_parser &&) = default;
  connection_string_parser &
  operator=(connection_string_parser const &) = delete;
  connection_string_parser &operator=(connection_string_parser &&) = default;

  ~connection_string_parser() noexcept;

  /// Parse the string, return matching vectors of option names & values.
  /** The two vectors are of equal length.  The first holds the option names
   * and the second their respective values.
   *
   * The outputs remain valid only for as long as the whole
   * `connection_string_parser` does.  You can call `parse()` as many times as
   * you like.  The calls will produce distinct outputs but the ultimate string
   * pointers will be the same, and in the same order.
   *
   * The vectors will only contain values that were actually specified (as
   * opposed to ones that were left to their defaults), but they will have
   * enough room reserved to specify all possible options, plus a terminating
   * null that we may need to add.
   */
  [[nodiscard]] std::array<std::vector<char const *>, 2u> parse() const;

private:
  using opts_pointer = std::unique_ptr<
    pqxx::internal::pq::PQconninfoOption,
    void (*)(pqxx::internal::pq::PQconninfoOption *)>;
  opts_pointer m_options;
};


/// _Try_ to obscure secrets that may be hidden in a libpq error message.
/** There are situations where invalid connection parameters may cause libpq
 * to return an error message containing connection parameters.  Logging such
 * an error message would present an opportunity for secrets (notably a
 * password for the database!) to leak into the logs.
 *
 * This function _attempts_ to replace such secrets with `replacement`.  It's
 * not perfect, but it may help.  Try not to rely on it.
 *
 * Assumptions:
 *
 * 1. The secrets we're trying to hide are not malicious, with any non-ASCII
 *    characters percent-encoded.
 * 2. However an attacker may have managed to inject garbage into other parts
 *    of the connection string.
 * 3. There may be multiple secrets in the string.
 * 4. Each secret parameter is sane: we can recognise it from beginning to
 *    end, including any following character that marks its end, without doing
 *    any percent-decoding.
 * 5. The parameter names (in keyword/value connection strings), or the scheme
 *    (in connection URIs) are _all in lower case._
 */
[[nodiscard]] PQXX_LIBEXPORT std::string censor_connection_error(
  std::string_view message, std::string_view replacement = "*****");
} // namespace pqxx::internal

#endif

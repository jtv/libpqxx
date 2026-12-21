#include <cstdio>
#include <cstdlib>
#include <format>
#include <string>
#include <string_view>

#include "helpers.hxx"

namespace
{
/// ASCII alphanumeric characters.  We use these for passwords.
constexpr std::string_view alnum{
  "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"};


/// Templates for how a password can occur in a connection string.
constexpr std::string_view templates[]{
  "password={}",
  "password = {}",
  "password='{}'",
  "sslpassword={}",
  "postgresql://user:{}@host/db",
  "postgres://user:{}@host/db",
  "postgresql://host/db?password={}",
  "postgresql://user:{}@[::1",
};


/// Generate a password from fuzzed data.
std::string grab_password(pqxx::fuzz::provider &source, bool spaces)
{
  auto const len{source.grab_number<std::size_t>(1u, 32u)};
  std::string pw;
  pw.reserve(len);
  for (std::size_t i{0}; i < len; ++i)
  {
    auto const pick{source.grab_number<std::size_t>(
      0u, std::size(alnum) - (spaces ? 0u : 1u))};
    // XXX: Why not just turn alnum into charset, with space at the end?
    // XXX: Why not other whitespace?
    if (pick >= std::size(alnum))
      pw.push_back(' ');
    else
      pw.push_back(alnum.at(pick));
  }
  return pw;
}


/// Generate a password "similar in shape" to `pw`.
/** Replaces the alphanumeric characters in `pw`, but keeps other characters
 * as they are, as well as the length.
 */
[[nodiscard]] std::string rotate(std::string_view pw)
{
  std::string out;
  out.reserve(std::size(pw));
  for (std::size_t i{0u}; i < std::size(pw); ++i)
    out.push_back((alnum.find(c) + 1) % std::size(alnum));
  return out;
}


// XXX: sanitise_prefix()?


int fuzz_censor_connection_error(pqxx::fuzz::provider &source)
{
  // XXX:
  return 0;
}
} // namespace


PQXX_REGISTER_FUZZ_TARGET(fuzz_censor_connection_error);

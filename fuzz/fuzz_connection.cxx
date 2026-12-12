/* Fuzz target: construct a `pqxx::connection` from fuzzed inputs.
 *
 * Fuzzes the connection string, but also mixes in fuzzed key/value
 * connection parameters.
 *
 * To prevent the fuzz target from trying to make actual network connections
 * and such, the harness appends a few parameters to override any that the
 * random data might have set by coincidence.  This is one situation where an
 * accidental success in fuzz testing would be a problem.
 */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include <fuzzer/FuzzedDataProvider.h>
#include <libpq-fe.h>

#include <pqxx/connection>
#include <pqxx/except>


using namespace std::literals;

namespace
{
/// Maximum length for any single fuzzed string.
constexpr std::size_t max_string{256};

/// Maximum number of fuzzed key/value parameters.
constexpr int max_params{16};


/// Names for our fuzzed connection parameters.
/** If we just passed random connection options, almost all tests would fail
 * in the exact same way: "invalid connection option."  So, we discover what
 * connection options the current libpq version supports, and mostly use
 * those.
 */
class parameter_names final
{
public:
  parameter_names() :
          m_names{[] {
            std::vector<std::string_view> out;
            out.reserve(100);
            PQconninfoOption *const defaults{PQconndefaults()};
            if (defaults != nullptr)
            {
              for (auto const *opt{defaults}; opt->keyword != nullptr; ++opt)
                out.emplace_back(std::string_view{opt->keyword});
              PQconninfoFree(defaults);
            }
            return out;
          }()}
  {}

  parameter_names(parameter_names const &) = delete;
  parameter_names(parameter_names &&) = delete;
  parameter_names &operator=(parameter_names const &) = delete;
  parameter_names &operator=(parameter_names &&) = delete;

  /// Pick one, or sometimes none, of the names at random.
  /** Returns an empty view once in a while.
   */
  [[nodiscard]] std::string_view pick(FuzzedDataProvider &fdp) const
  {
    auto const choice{
      fdp.ConsumeIntegralInRange<std::size_t>(0u, std::size(m_names))};
    return (choice < m_names.size()) ? m_names.at(choice) : ""sv;
  }

private:
  std::vector<std::string_view> m_names;
};


/// The central store of all supported connection parameter names.
parameter_names const keys;


/// A nonexistent file.
pqxx::zview const no_file{"/pqxx-nonexistent-dir/no-file"};
} // namespace


extern "C"
{
  int LLVMFuzzerInitialize(int *, char ***)
  {
    // Keep libpq from reading the user's or system's configuration files.  The
    // values in the connection string and parameters still override these.
    setenv("PGSERVICEFILE", "/dev/null", 1);
    setenv("PGSYSCONFDIR", no_file.data(), 1);
    setenv("PGPASSFILE", no_file.data(), 1);
    unsetenv("PGSERVICE");
    unsetenv("PGHOST");
    unsetenv("PGHOSTADDR");

    return 0;
  }


  /// The actual fuzz target function.  The fuzz engine calls this repeatedly.
  PQXX_HOT int
  LLVMFuzzerTestOneInput(std::uint8_t const data[], std::size_t size)
  {
    FuzzedDataProvider fdp{data, size};

    std::string const connection_string{
      fdp.ConsumeRandomLengthString(max_string)};

    std::vector<std::pair<std::string, std::string>> params;
    auto const num_params{fdp.ConsumeIntegralInRange<int>(0, max_params)};
    params.reserve(num_params);
    for (int i{0}; i < num_params and fdp.remaining_bytes() > 0; ++i)
    {
      auto const key{keys.pick(fdp)};
      auto value{fdp.ConsumeRandomLengthString(max_string)};
      params.emplace_back(
        std::empty(key) ? fdp.ConsumeRandomLengthString(max_string) : key,
        std::move(value));
    }

    // Make sure we never actually go on the network or read passwords.
    params.emplace_back("host", no_file);
    params.emplace_back("hostaddr", "");
    // Would be nice to be able to use /dev/null, but libpq warns that it's not
    // a regular file.
    params.emplace_back("passfile", no_file);

    try
    {
      pqxx::connection {connection_string, params};

      // (libFuzzer reports this as "fuzz target exited," not as a crash, and
      // saves the input.)
      std::fputs(
        "fuzz_connection: Harness was meant to prevent a real connection from "
        "forming, but it happened.  Fix the harness.\n",
        stderr);
      std::exit(1);
    }
    catch (pqxx::failure const &)
    {
      // Expected.
    }
    return 0;
  }
}

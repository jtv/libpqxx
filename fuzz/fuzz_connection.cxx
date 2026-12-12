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
#include <algorithm>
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


namespace
{
/// Maximum length for any single fuzzed string.
constexpr std::size_t max_string{256};

/// Maximum number of fuzzed key/value parameters.
constexpr int max_params{16};


/// Return a random string taken from the random data.
[[nodiscard]] inline std::string grab_string(FuzzedDataProvider &fdp)
{
  return fdp.ConsumeRandomLengthString(max_string);
}


/// Return a random integer from the random data.
/** The integer is somewhere in the range from `low` to `high` inclusive.
 */
template<typename TYPE>
[[nodiscard]] inline TYPE
grab_integer(FuzzedDataProvider &fdp, TYPE low, TYPE high)
{
  return fdp.ConsumeIntegralInRange<TYPE>(low, high);
}


/// Names for our fuzzed connection parameters.
class parameter_names final
{
public:
  parameter_names() :
          m_names{[] {
            std::vector<std::string> vec;
            vec.reserve(100);
            PQconninfoOption *const defaults{PQconndefaults()};
            if (defaults != nullptr)
            {
              for (auto const *opt{defaults}; opt->keyword != nullptr; ++opt)
                vec.emplace_back(opt->keyword);
              PQconninfoFree(defaults);
            }
            return vec;
          }()},
          m_have_servicefile{
            std::find(m_names.begin(), m_names.end(), "servicefile") !=
            m_names.end()}
  {}

  parameter_names(parameter_names const &) = delete;
  parameter_names(parameter_names &&) = delete;
  parameter_names &operator=(parameter_names const &) = delete;
  parameter_names &operator=(parameter_names &&) = delete;

  /// Return a randomly chosen parameter name, or sometimes a random string.
  /** We can't return a random string too often, or almost all tests would fail
   * in the exact same way: "invalid connection option."
   */
  [[nodiscard]] std::string pick(FuzzedDataProvider &fdp) const
  {
    auto const choice{grab_integer<std::size_t>(fdp, 0u, std::size(m_names))};
    return (choice < m_names.size()) ? m_names.at(choice) : grab_string(fdp);
  }

  /// Does this libpq support the `servicefile` parameter?
  [[nodiscard]] bool have_servicefile() const { return m_have_servicefile; }

private:
  std::vector<std::string> m_names;
  bool m_have_servicefile;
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

    unsetenv("PGSERVICE");

    // We force an empty parameter for this at run time, but that just makes
    // libpq fall back on the environment variable.  So ensure that it too is
    // empty.
    unsetenv("PGHOSTADDR");

    return 0;
  }


  /// The actual fuzz target function.  The fuzz engine calls this repeatedly.
  int LLVMFuzzerTestOneInput(std::uint8_t const data[], std::size_t size)
  {
    FuzzedDataProvider fdp{data, size};

    std::string const connection_string{grab_string(fdp)};

    std::vector<std::pair<std::string, std::string>> params;
    auto const num_params{grab_integer(fdp, 0, max_params)};
    params.reserve(num_params);
    for (int i{0}; i < num_params and fdp.remaining_bytes() > 0; ++i)
    {
      // Give this a name so we generate key and value in a well-defined
      // order.  We need a predictable order.
      auto key{keys.pick(fdp)};
      params.emplace_back(std::move(key), grab_string(fdp));
    }

    // Make sure we never actually go on the network.
    params.emplace_back("host", no_file);

    // Override any hostaddr option the fuzzing may have inserted.
    //
    // Beware: this doesn't mean "no hostaddr," it means "fall back on the
    // PGHOSTADDR variable."  Good thing we cleared that earlier.
    params.emplace_back("hostaddr", "");

    // Would be nice to be able to use /dev/null, but libpq warns that it's not
    // a regular file.
    params.emplace_back("passfile", no_file);
    if (keys.have_servicefile())
      params.emplace_back("servicefile", no_file);

    try
    {
      [[maybe_unused]] pqxx::connection const cx{connection_string, params};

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

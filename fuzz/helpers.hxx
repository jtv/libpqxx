/// Helper types and functions for the fuzz targets.

#include <fuzzer/FuzzedDataProvider.h>

namespace pqxx::fuzz
{
/// Wrapper for `FuzzedDataProvider`.
/** I'm sorry, I just can't deal with the miserable naming in that API.  It's
 * just not healthy.  Maybe the API per se is ok but the names are
 * ridiculously long.  Coding requires a lot of short-term memory, which works
 * a bit like a cache of syllables.  Longer names increase cache pressure.
 */
class provider final
{
public:
  /// Maximum length for a fuzzed string.
  static constexpr std::size_t max_string{256};

  /// Start providing data based on what the fuzzer gave us.
  /** Pass the `data` and `size` that the fuzzer passed to our fuzz target.
   *
   * The various fuzzed items that the `provider` can build are all formed out
   * of this data.
   */
  provider(std::uint8_t const data[], std::size_t size) : m_fdp(data, size) {}

  provider(provider const &) = delete;
  provider(provider &&) = delete;
  provider &operator=(provider const &) = delete;
  provider &operator=(provider &&) = delete;

  [[nodiscard]] std::size_t bytes_left() { return m_fdp.remaining_bytes(); }

  /// Grab a fuzzed input string from the fuzzed data.
  [[nodiscard]] std::string grab_string(std::size_t max_len = max_string)
  {
    return m_fdp.ConsumeRandomLengthString(max_len);
  }

  /// Grab an integral value in `[low, high]`, _inclusive._
  template<std::integral TYPE>
  [[nodiscard]] TYPE grab_integer(TYPE low, TYPE high)
  {
    return m_fdp.ConsumeIntegralInRange(low, high);
  }

private:
  FuzzedDataProvider m_fdp;
};


/// Fuzz-test `pqxx::to_string()` for integral `TYPE`.
template<std::integral TYPE>
[[nodiscard]] inline int fuzz_integer_to_string(provider &source)
{
  using limits = std::numeric_limits<TYPE>;
  try
  {
    std::ignore = pqxx::to_string(
      source.grab_integer<TYPE>((limits::min)(), (limits::max)()));
  }
  catch (std::exception const &)
  {
    // Expected.
  }
  return 0;
}


/// Fuzz-test `pqxx::from_string()` for integral `TYPE`.
template<std::integral TYPE>
[[nodiscard]] inline int fuzz_integer_from_string(provider &source)
{
  try
  {
    std::ignore = pqxx::from_string<TYPE>(
      source.grab_string(std::numeric_limits<TYPE>::digits10 * 2u + 3));
  }
  catch (std::exception const &)
  {
    // Expected.
  }
  return 0;
}
} // namespace pqxx::fuzz


/// Define a fuzz target's initialiser function.
/** This is likely to change as we do more with initialisers.
 *
 * Call at global scope, outside of any namespace.  Only one per source file.
 *
 * For `function`, pass a funtion that takes no arguments and returns an `int`.
 */
#define PQXX_REGISTER_FUZZ_INIT(function)                                     \
  extern "C" int LLVMFuzzerInitialize(int *, char ***)                        \
  {                                                                           \
    return function();                                                        \
  }                                                                           \
  static_assert(true) /* (Consume trailing semicolon.) */


/// Define a fuzz target.
/** For `function`, pass a function that takes a reference to a
 * @ref pqxx::fuzz::provider` and returns an `int`.  It should perform one pass
 * of the operation being passed.
 *
 * Call at global scope, outside of any namespace.  Only one per source file.
 */
#define PQXX_REGISTER_FUZZ_TARGET(function)                                   \
  extern "C" int LLVMFuzzerTestOneInput(                                      \
    std::uint8_t const data[], std::size_t size)                              \
  {                                                                           \
    pqxx::fuzz::provider source(data, size);                                  \
    return function(source);                                                  \
  }                                                                           \
  static_assert(true) /* (Consume trailing semicolon.) */

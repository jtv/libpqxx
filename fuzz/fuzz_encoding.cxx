#include "helpers.hxx"

namespace
{
template<pqxx::encoding_group enc>
void try_scan(
  std::string_view data, std::size_t offset,
  pqxx::sl loc = pqxx::sl::current())
{
  auto const find{pqxx::internal::get_escape_finder<'\\'>(enc, loc)};
  try
  {
    assert(find(data, offset, loc) <= std::size(data));
  }
  catch (pqxx::argument_error const &)
  {
    // Expected error.
  }
}


template<pqxx::encoding_group enc>
void try_scan_sjis(
  std::string_view data, std::size_t offset,
  pqxx::sl loc = pqxx::sl::current())
{
  try
  {
    assert(
      pqxx::internal::find_escapable_char<enc>(data, offset, loc) <=
      std::size(data));
  }
  catch (pqxx::argument_error const &)
  {
    // Expected error.
  }
}


/// Generate a fuzzed input.
/** Make this a vector, not a string, so that the sanitizers can detect an
 * off-by-one overrun.  In a string, that would just read the terminating
 * zero.
 */
[[nodiscard]] std::vector<char> make_data(pqxx::fuzz::provider &source)
{
  auto const data{source.grab_string()};
  return std::vector<char>{data.begin(), data.end()};
}


/// Return a `string_view` on `data`.
[[nodiscard]] std::string_view view_data(std::vector<char> const &data)
{
  return std::string_view{std::data(data), std::size(data)};
}


int fuzz_encoding(pqxx::fuzz::provider &source)
{
  auto const data{make_data(source)};
  std::string_view const input{view_data(data)};

  // Allowing starting offsets beyond the end of the data, as well as npos
  // (-1), to see how the code deals with those.
  auto const offset{
    source.grab_number<std::size_t>(0u, std::size(input) + 5u) - 1u};

  try_scan<pqxx::encoding_group::ascii_safe>(input, offset);
  try_scan<pqxx::encoding_group::two_tier>(input, offset);
  try_scan<pqxx::encoding_group::gb18030>(input, offset);

  // Deprecated.
  try_scan_sjis<pqxx::encoding_group::sjis>(input, offset);
  try_scan_sjis<pqxx::encoding_group::shift_jis_2004>(input, offset);

  return 0;
}
} // namespace

PQXX_REGISTER_FUZZ_TARGET(fuzz_encoding);

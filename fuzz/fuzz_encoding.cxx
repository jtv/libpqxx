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


int fuzz_encoding(pqxx::fuzz::provider &source)
{
  auto const input{source.grab_string()};
  auto const offset{
    source.grab_number<std::size_t>(0u, std::size(input) + 1u)};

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

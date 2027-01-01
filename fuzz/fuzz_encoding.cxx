#define PQXX_ENABLE_SJIS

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
    std::ignore = find(data, offset, loc);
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
  try_scan<pqxx::encoding_group::sjis>(input, offset);
  try_scan<pqxx::encoding_group::shift_jis_2004>(input, offset);

  return 0;
}
} // namespace

PQXX_REGISTER_FUZZ_TARGET(fuzz_encoding);

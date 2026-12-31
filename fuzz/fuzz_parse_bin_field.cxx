#include "helpers.hxx"

#include <pqxx/transaction_base>


namespace
{
/// Attempt to parse `line` as `TYPE`, swallow expected exceptions.
template<typename TYPE>
void try_parse(std::string_view line, pqxx::sl loc = pqxx::sl::current())
{
  std::size_t offset{0u};
  try
  {
    std::ignore = pqxx::internal::parse_bin_field<TYPE>(line, offset, loc);
  }
  catch (pqxx::internal_error const &)
  {
    // This will be the most common outcome: structurally nonsensical data.
  }
  catch (pqxx::conversion_error const &)
  {
    // Next common outcome: the structure looks good but the actual
    // conversions are fed nonsense data.
  }
  catch (pqxx::usage_error const &)
  {
    // This can happen for example when the field represents a null, for a
    // type that doesn't support nulls.
  }
}


int fuzz_parse_bin_field(pqxx::fuzz::provider &source)
{
  auto const line{source.grab_string()};
  try_parse<std::int32_t>(line);
  try_parse<std::string_view>(line);
  try_parse<pqxx::bytes_view>(line);
  return 0;
}
} // namespace


PQXX_REGISTER_FUZZ_TARGET(fuzz_parse_bin_field);

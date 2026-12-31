#include "helpers.hxx"


namespace
{
template<typename T> void try_from_bin(std::string_view data)
{
  try
  {
    std::ignore = pqxx::from_bin<T>(data);
  }
  catch (pqxx::conversion_error const &)
  {
    // For the fixed-width cases, this is the most likely outcome.
  }
}


int fuzz_from_bin(pqxx::fuzz::provider &source)
{
  auto const data{source.grab_string(20u)};
  try_from_bin<bool>(data);
  try_from_bin<std::int16_t>(data);
  try_from_bin<std::uint16_t>(data);
  try_from_bin<std::int32_t>(data);
  try_from_bin<std::uint32_t>(data);
  try_from_bin<std::int64_t>(data);
  try_from_bin<std::uint64_t>(data);
  try_from_bin<std::string>(data);
  try_from_bin<std::string_view>(data);
  try_from_bin<pqxx::bytes>(data);
  try_from_bin<pqxx::bytes_view>(data);
  try_from_bin<std::optional<std::int32_t>>(data);
  try_from_bin<std::shared_ptr<std::string>>(data);
  return 0;
}
} // namespace


PQXX_REGISTER_FUZZ_TARGET(fuzz_from_bin);

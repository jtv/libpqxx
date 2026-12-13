#include <pqxx/strconv>

#include "helpers.hxx"


namespace
{
int fuzz_bool_from_string(pqxx::fuzz::provider &source)
{
  try
  {
    std::ignore = pqxx::from_string<bool>(source.grab_string(6));
  }
  catch (std::exception const &)
  {
    // By far the most likely outcome.
  }
  return 0;
}
} // namespace


PQXX_REGISTER_FUZZ_TARGET(pqxx::fuzz::fuzz_number_from_string<int>);

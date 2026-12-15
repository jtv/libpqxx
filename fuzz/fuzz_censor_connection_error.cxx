#include "helpers.hxx"

namespace
{
int fuzz_censor_connection_error(pqxx::fuzz::provider &source)
{
  std::string const msg{source.grab_string()};
  std::string const replacement{source.grab_string()};
  std::ignore = pqxx::internal::censor_connection_error(msg, replacement);
  return 0;
}
} // namespace


PQXX_REGISTER_FUZZ_TARGET(fuzz_censor_connection_error);

#include <cstdio>
#include <cstdlib>
#include <format>
#include <string>
#include <string_view>

#include "helpers.hxx"

namespace
{
int fuzz_censor_connection_error(pqxx::fuzz::provider &source)
{
  std::ignore = pqxx::internal::censor_connection_error(source.grab_string());
  return 0;
}
} // namespace


PQXX_REGISTER_FUZZ_TARGET(fuzz_censor_connection_error);

#include <pqxx/strconv>

#include "helpers.hxx"

namespace
{
int fuzz_esc_bin(pqxx::fuzz::provider &source)
{
  // No exceptions expected.
  std::ignore = pqxx::to_string(source.grab_bytes());
  return 0;
}
} // namespace

PQXX_REGISTER_FUZZ_TARGET(fuzz_esc_bin);

#include <pqxx/strconv>

#include "helpers.hxx"

PQXX_REGISTER_FUZZ_TARGET(
  pqxx::fuzz::fuzz_number_from_string<unsigned long long>);

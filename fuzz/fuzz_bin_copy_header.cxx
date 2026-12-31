#include "helpers.hxx"


namespace
{
int fuzz_bin_copy_header(pqxx::fuzz::provider &source)
{
  // We start with a valid signature, or nothing interesting will happen.
  std::string line{pqxx::internal::bin_copy_signature};
  line.push_back('\0');
  line += source.grab_string();
  try
  {
    std::ignore =
      pqxx::internal::check_bin_copy_header(line, pqxx::sl::current());
  }
  catch (pqxx::failure const &)
  {
    // Meant to fail in the normal case: this is random data.
  }
  return 0;
}
} // namespace


PQXX_REGISTER_FUZZ_TARGET(fuzz_bin_copy_header);

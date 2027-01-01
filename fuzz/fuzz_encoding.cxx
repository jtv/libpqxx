#include "helpers.hxx"

namespace
{
constexpr char needle{'\\'};


template<pqxx::encoding_group enc>
void try_scan(
  std::string_view data, std::size_t offset,
  pqxx::sl loc = pqxx::sl::current())
{
  std::size_t stop{0u};
  try
  {
    stop = pqxx::internal::find_escapable_char<enc, needle>(data, offset, loc);
  }
  catch (pqxx::argument_error const &)
  {
    // Expected error.
    return;
  }

  auto const sz{std::size(data)};
  if (stop > sz)
  {
    throw pqxx::internal_error{
      std::format(
        "Search in {} landed at offset {} out of {}!",
        pqxx::internal::name_encoding_group<enc>(), stop, sz),
      loc};
  }
  else if (stop == sz)
  {
    // The haystack contained no needle.
  }
  else if (pqxx::internal::special_char(data, stop).first != needle)
  {
    std::string text;
    for (char c : data)
      text += std::format("{:02x} ", static_cast<unsigned char>(c));

    throw pqxx::internal_error{
      std::format(
        "Search in {} stopped at {:#04x} (offset {}/{}).\nInput: {}",
        pqxx::internal::name_encoding_group<enc>(),
        static_cast<unsigned char>(data[stop]), stop, sz, text),
      loc};
  }
}


/// Generate a fuzzed input.
/** Make this a vector, not a string, so that the sanitizers can detect an
 * off-by-one overrun.  In a string, that would just read the terminating
 * zero.
 */
[[nodiscard]] std::vector<char> make_data(pqxx::fuzz::provider &source)
{
  auto const data{source.grab_string()};
  return std::vector<char>{data.begin(), data.end()};
}


/// Return a `string_view` on `data`.
[[nodiscard]] std::string_view view_data(std::vector<char> const &data)
{
  return std::string_view{std::data(data), std::size(data)};
}


int fuzz_encoding(pqxx::fuzz::provider &source)
{
  auto const data{make_data(source)};
  std::string_view const input{view_data(data)};

  // Allowing starting offsets beyond the end of the data, as well as npos
  // (-1), to see how the code deals with those.
  auto const offset{
    source.grab_number<std::size_t>(0u, std::size(input) + 5u) - 1u};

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

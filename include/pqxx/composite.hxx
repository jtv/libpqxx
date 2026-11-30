#ifndef PQXX_COMPOSITE_HXX
#define PQXX_COMPOSITE_HXX

#if !defined(PQXX_HEADER_PRE)
#  error "Include libpqxx headers as <pqxx/header>, not <pqxx/header.hxx>."
#endif

#include "pqxx/internal/array-composite.hxx"
#include "pqxx/util.hxx"

namespace pqxx
{
/// Parse a string representation of a value of a composite type.
/** @warning This code is still experimental.  Use with care.
 *
 * You may use this as a helper while implementing your own @ref string_traits
 * for a composite type.
 *
 * This function interprets `text` as the string representation of a value of
 * some composite type, and sets each of `fields` to the respective values of
 * its fields.  The field types must be copy-assignable.
 *
 * The number of fields must match the number of fields in the composite type,
 * and there must not be any other text in the input.  The function is meant to
 * handle any value string that the backend can produce, but not necessarily
 * every valid alternative spelling.
 *
 * Fields in composite types can be null.  When this happens, the C++ type of
 * the corresponding field reference must be of a type that can handle nulls.
 * If you are working with a type that does not have an inherent null value,
 * such as e.g. `int`, consider using `std::optional`.
 *
 * @warning This class will not let you use a view as an element type.  It
 * would be technically possible for some types, but we would need somewhere
 * to store the underlying data.  And that would probably defeat the purpose
 * of storing views: the parser would have to copy the data around.
 *
 * @warning This feature does not work for the Japanese Shift-JIS encodings.
 * In these encodings, the ASCII backslash used for escaping special characters
 * and the Yen currency symbol are indistinguishable, yet they behave very
 * differently.  This makes parsing Shift-JIS text impossble.  Consider UTF-8
 * as an alternative encoding.
 */
template<not_at_all_borrowed... T>
inline void parse_composite(ctx c, std::string_view text, T &...fields)
{
  static constexpr auto num_fields{sizeof...(T)};
  static_assert(num_fields > 0);

  auto const data{std::data(text)};
  auto const size{std::size(text)};
  if (size == 0)
    throw conversion_error{
      "Cannot parse composite value from empty string.", c.loc};

  if (data[0] != '(')
    throw conversion_error{
      std::format("Invalid composite value string: '{}'.", text), c.loc};

  // clang-tidy rule bug:
  // NOLINTBEGIN(misc-const-correctness)
  std::size_t here{1};
  std::size_t index{0};
  // NOLINTEND(misc-const-correctness)
  (pqxx::internal::specialize_parse_composite_field<T>(c)(
     index, text, here, fields, num_fields - 1, c.loc),
   ...);
  if (here != std::size(text))
    throw conversion_error{
      std::format(
        "Composite value did not end at the closing parenthesis: '{}'.", text),
      c.loc};
  if (text[here - 1] != ')')
    throw conversion_error{
      std::format("Composite value did not end in parenthesis: '{}'.", text),
      c.loc};
}
} // namespace pqxx


namespace pqxx::internal
{
constexpr std::string_view empty_composite_str{"()"};
} // namespace pqxx::internal


namespace pqxx
{
/// Estimate the buffer size needed to represent a value of a composite type.
/** Returns a conservative estimate.
 */
template<typename... T>
[[nodiscard]] inline constexpr std::size_t
composite_size_buffer(T const &...fields) noexcept
{
  constexpr auto num{sizeof...(fields)};

  // Size for a multi-field composite includes room for...
  //  + opening parenthesis
  //  + field budgets
  //  + separating comma per field
  //  - comma after final field
  //  + closing parenthesis
  //  + terminating zero

  if constexpr (num == 0)
    return std::size(pqxx::internal::empty_composite_str);
  else
    return 1 + (pqxx::internal::size_composite_field_buffer(fields) + ...) +
           num + 1;
}


/// Render a series of values as a single composite SQL value.
/** You may use this as a helper while implementing your own `string_traits`
 * for a composite type.
 *
 * @param loc An `std::source_location`, so that any error messages can report
 * this as the place where the error occurred.  This is probably more useful to
 * you than a location inside this function itself.
 *
 * After writing the composite's text representation to `buf`, this will append
 * a terminating zero.  This facilitates usage where the resulting SQL string
 * gets passed in as a query parameter.
 */
template<typename... T>
inline constexpr zview
composite_into_buf(ctx c, std::span<char> buf, T const &...fields)
{
  // For some reason, if we let this happen inside the char-finder lookup from
  // inside the write_composite_field() folding expression, clang++ with -O2
  // on Linux fails the test, saying that it threw the exact exception the
  // test was expecting (and, obviously, catching).
  //
  // Also of course, we can present a more specific error message if we test
  // for it here.
  if (c.enc == encoding_group::unknown)
    throw pqxx::argument_error{
      "Tried to write composite without knowing its encoding.", c.loc};

  auto const needed{composite_size_buffer(fields...)};
  if (std::size(buf) < needed)
    throw conversion_error{
      std::format(
        "Buffer space may not be enough to represent composite value.  Need "
        "{} byte(s), got {}.",
        needed, std::size(buf)),
      c.loc};

  constexpr auto num_fields{sizeof...(fields)};
  if constexpr (num_fields == 0)
  {
    return zview{
      std::data(buf), pqxx::internal::copy_chars<true>(
                        pqxx::internal::empty_composite_str, buf, 0, c.loc) -
                        1};
  }

  std::size_t pos{0};
  // C++26: Use buf.at().
  buf[pos++] = '(';

  (pqxx::internal::write_composite_field<T>(buf, pos, fields, c), ...);

  // Every field ended in a comma.  "Backspace" the one at the end.
  --pos;

  // C++26: Use buf.at().
  buf[pos++] = ')';
  buf[pos] = '\0';
  return zview{std::data(buf), pos};
}


/// Render a series of values as a single composite SQL value.
template<typename... T>
[[deprecated(
  "Pass conversion_context and std::span<char>, not two pointers.")]]
inline char *composite_into_buf(char *begin, char *end, T const &...fields)
{
  auto const text{composite_into_buf(
    {sl::current()}, std::span<char>{begin, end}, fields...)};
  return begin + std::size(text);
}
} // namespace pqxx
#endif

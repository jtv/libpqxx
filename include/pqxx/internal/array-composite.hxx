#if !defined(PQXX_ARRAY_COMPOSITE_HXX)
#  define PQXX_ARRAY_COMPOSITE_HXX

#  include <cassert>
#  include <limits>
#  include <type_traits>
#  include <variant>

#  include "pqxx/util.hxx"

#  include "pqxx/internal/encodings.hxx"
#  include "pqxx/strconv.hxx"

namespace pqxx::internal
{
// The width in bytes of a single ASCII character.  In other words, one.
constexpr std::size_t one_ascii_char{1u};


// Find the end of a double-quoted string.
/** `input[pos]` must be the opening double quote.
 *
 * The backend double-quotes strings in composites or arrays, when needed.
 * Special characters are escaped using backslashes.
 *
 * Returns the offset of the first position after the closing quote.
 */
template<encoding_group ENC>
PQXX_INLINE_COV inline constexpr std::size_t
scan_double_quoted_string(std::string_view input, std::size_t pos, sl loc)
{
  // clang-tidy rule bug:
  // NOLINTNEXTLINE(cert-dcl03-c)
  assert(input[pos] == '"');
  auto const sz{std::size(input)};

  // Skip over the opening double-quote, and after that, any leading
  // "un-interesting" characters.
  pos = find_ascii_char<ENC, '"', '\\'>(input, pos + one_ascii_char, loc);
  while (pos < sz)
  {
    // No need to check for a multibyte character here: if it's multibyte, its
    // first byte won't match either of these ASCII characters.
    switch (input[pos])
    {
    case '"':
      // Is this the closing quote we're looking for?  Scan ahead to find out.
      pos += one_ascii_char;
      if (pos >= sz)
      {
        // Clear-cut case.  This is the closing quote and it's right at the end
        // of the input.
        return pos;
      }
      else if (input[pos] == '"')
      {
        // What we found is a doubled-up double-quote.  That's the other way of
        // escaping them.  Why can't this ever be simple?
        pos += one_ascii_char;
        if (pos >= sz)
          throw argument_error{
            "Unexpected end of string: double double-quote."};
      }
      else
      {
        // This was the closing quote (though not at the end of the input).
        // We are now at the one-past-end position.
        return pos;
      }
      break;

    case '\\':
      // Backslash escape.  Move on to the next character, so that at the end
      // of the iteration we'll skip right over it.
      pos += one_ascii_char;
      if (pos >= sz)
        throw argument_error{"Unexpected end of string: backslash.", loc};

      if ((input[pos] == '\\') or (input[pos] == '"'))
      {
        // As you'd expect: the backslash escapes a double-quote, or another
        // backslash.  Move past it, or the find_ascii_char<>() at the end of
        // the iteration will just stop here again.
        pos += one_ascii_char;
        if (pos >= sz)
          throw argument_error{
            "Unexpected end of string: escape sequence.", loc};
      }
      break;
    }

    // We've reached the end of one iteration without reaching the end of the
    // string.
    pos = find_ascii_char<ENC, '"', '\\'>(input, pos, loc);
  }

  // If we got here, we never found the closing double-quote.
  throw argument_error{
    "Missing closing double-quote: " + std::string{input}, loc};
}


// TODO: Needs version with caller-supplied buffer.
/// Un-quote and un-escape a double-quoted SQL string.
/** @param input Text.  The double-quoted string must start at offset `pos`,
 * and must end at the end of `input`.  So, truncate `input` before calling if
 * necessary.
 */
template<encoding_group ENC>
PQXX_INLINE_COV inline constexpr std::string
parse_double_quoted_string(std::string_view input, std::size_t pos, sl loc)
{
  std::string output;
  auto const end{std::size(input)};
  // clang-tidy rule bug:
  // NOLINTBEGIN(cert-dcl03-c)
  assert((end - pos) > 1);
  assert(input[end - 1] == '"');
  // NOLINTEND(cert-dcl03-c)

  // Maximum output size is same as the input size, minus the opening and
  // closing quotes.  Or in the extreme opposite case, the real number could be
  // half that.  Usually it'll be a pretty close estimate.
  output.reserve(std::size_t(end - pos - 2));

  auto const closing_quote{end - 1};

  // clang-tidy rule bug:
  // NOLINTBEGIN(cert-dcl03-c)

  // We're at the starting quote.  Skip it.
  assert(pos < closing_quote);
  assert(input[pos] == '"');
  pos += one_ascii_char;

  assert(pos <= closing_quote);

  // NOLINTEND(cert-dcl03-c)

  // In theory, the closing quote should mean that there's no need for the
  // find_ascii_char() call to check for end-of-string inside its loop.  Not
  // sure whether the compiler will be smart enough to see that though.
  // clang-tidy rule bug:
  // NOLINTNEXTLINE(cert-dcl03-c)
  assert(input[closing_quote] == '"');

  while (pos < closing_quote)
  {
    auto const next{find_ascii_char<ENC, '"', '\\'>(input, pos, loc)};
    output.append(input.substr(pos, next - pos));
    pos = next;
    // clang-tidy rule bug:
    // NOLINTBEGIN(cert-dcl03-c)
    assert(pos <= closing_quote);
    assert((input[pos] == '"') or (input[pos] == '\\'));
    // NOLINTEND(cert-dcl03-c)

    if (pos >= closing_quote)
      return output;

    // We're at either a backslash or a double-quote... and we're not at the
    // closing quote.  Therefore, we're at an escape character.  Skip it.
    pos += one_ascii_char;

    // We are now at the escaped character.
    // If the input has been scanned correctly, the string can't end here.
    // clang-tidy rule bug:
    // NOLINTNEXTLINE(cert-dcl03-c)
    assert(pos < closing_quote);

    if ((input[pos] == '"') or (input[pos] == '\\'))
    {
      // We know this is a single-byte character.  Append that (skipping the
      // escaping character) and move on to the next character.
      output.push_back(input[pos]);
      pos += one_ascii_char;
    }
    else
    {
      // This could be a multibyte character.  But no matter: we can let the
      // next iteration handle it like any run-of-the-mill character.
    }
  }
  // clang-tidy rule bug:
  // NOLINTNEXTLINE(cert-dcl03-c)
  assert(pos == closing_quote);

  return output;
}


/// Find the end of an unquoted string in an array or composite-type value.
/** Stops when it gets to the end of the input; or when it sees any of the
 * characters in STOP which has not been escaped.
 *
 * For array values, STOP is an array element separator (typically comma, or
 * semicolon), or a closing brace.  For a value of a composite type, STOP is a
 * comma or a closing parenthesis.
 */
template<encoding_group ENC, char... STOP>
PQXX_INLINE_COV inline constexpr std::size_t
scan_unquoted_string(std::string_view input, std::size_t pos, sl loc)
{
  return find_ascii_char<ENC, STOP...>(input, pos, loc);
}


/// Parse an unquoted array entry or cfield of a composite-type field.
/** @param input A view on the text, truncated at the end of the string.  So,
 *     the end of `input` must coincide with the end of the string.  Truncate
 *     before calling if necessary.
 * @param pos The string's starting offset within `input`.
 */
template<encoding_group ENC>
PQXX_INLINE_ONLY inline constexpr std::string_view
parse_unquoted_string(std::string_view input, std::size_t pos, sl)
{
  return input.substr(pos);
}


/// Parse a field of a composite-type value.
/** `T` is the C++ type of the field we're parsing, and `index` is its
 * zero-based number.
 *
 * Strip off the leading parenthesis or bracket yourself before parsing.
 * However, this function will parse the lcosing parenthesis or bracket.
 *
 * After a successful parse, `pos` will point at `std::end(text)`.
 *
 * For the purposes of parsing, ranges and arrays count as compositve values,
 * so this function supports parsing those.  If you specifically need a closing
 * parenthesis, check afterwards that `text` did not end in a bracket instead.
 *
 * @param index Index of the current field, zero-based.  It will increment for
 *     the next field.
 * @param input Full input text for the entire composite-type value.
 * @param pos Starting position (in `input`) of the field that we're parsing.
 *     After parsing, this will point at the beginning of the next field if
 *     there is one, or one position past the last character otherwise.
 * @param field Destination for the parsed value.
 * @param scan Glyph scanning function for the relevant encoding type.
 * @param last_field Number of the last field in the value (zero-based).  When
 *     parsing the last field, this will equal `index`.
 */
template<encoding_group ENC, typename T>
PQXX_INLINE_COV inline void parse_composite_field(
  std::size_t &index, std::string_view input, std::size_t &pos, T &field,
  std::size_t last_field, sl loc)
{
  // clang-tidy rule bug:
  // NOLINTBEGIN(cert-dcl03-c)
  assert(index <= last_field);
  if (pos >= std::size(input))
    throw conversion_error{"Unexpected end of input.", loc};
  assert(pos < std::size(input));
  // NOLINTEND(cert-dcl03-c)
  conversion_context const c{ENC, loc};

  // Expect a field.
  switch (input[pos])
  {
  case ',':
  case ')':
  case ']':
    // The field is empty, i.e, null.
    if constexpr (has_null<T>())
      field = make_null<T>();
    else
      throw conversion_error{
        std::format(
          "Can't read composite field {}: C++ type {} does not support nulls.",
          to_string(index), name_type<T>()),
        loc};
    break;

  case '"': {
    auto const stop{scan_double_quoted_string<ENC>(input, pos, loc)};
    PQXX_ASSUME(stop > pos);
    auto const text{
      parse_double_quoted_string<ENC>(input.substr(0, stop), pos, loc)};
    field = from_string<T>(text, c);
    pos = stop;
  }
  break;

  default: {
    // Parse an unquoted string field.  It ends when we see a comma (meaning
    // there's a next field after it), or a closing parenthesis or bracket
    // (meaning we're at the last field).
    auto const stop{scan_unquoted_string<ENC, ',', ')', ']'>(input, pos, loc)};
    PQXX_ASSUME(stop >= pos);
    field = from_string<T>(input.substr(pos, stop - pos), c);
    pos = stop;
  }
  break;
  }

  // End of field.  Expect a comma or a closing parenthesis.

  if (index < last_field)
  {
    // There's another field coming after this one.
    if (input[pos] != ',')
      throw conversion_error{
        std::format(
          "Found '{}' in composite value where comma was expected: '{}.",
          input[pos], input),
        loc};
    pos += one_ascii_char;
  }
  else
  {
    // We're parsing the last field.
    if (input[pos] == ',')
      throw conversion_error{
        std::format(
          "Composite value contained more fields than the expected {}: '{}'.",
          to_string(last_field, c), input),
        loc};
    if (input[pos] != ')' and input[pos] != ']')
      throw conversion_error{
        std::format(
          "Composite value has unexpected characters where closing "
          "parenthesis "
          "was expected: '{}'.",
          input),
        loc};

    pos += one_ascii_char;

    if (pos != std::size(input))
      throw conversion_error{
        std::format(
          "Composite value has unexpected text after closing parenthesis: "
          "'{}'.",
          input),
        loc};
  }
  ++index;
}


/// Pointer to an encoding-specific specialisation of parse_composite_field.
template<typename T>
using composite_field_parser = void (*)(
  std::size_t &index, std::string_view input, std::size_t &pos, T &field,
  std::size_t last_field, sl loc);


/// Look up implementation of parse_composite_field for ENC.
template<typename T>
PQXX_INLINE_COV inline constexpr composite_field_parser<T>
specialize_parse_composite_field(conversion_context const &c)
{
  refuse_sjis(c.enc, c.loc);
  switch (c.enc)
  {
  case encoding_group::unknown:
    throw usage_error{
      "Tried to parse array/composite without knowing its text encoding.",
      c.loc};

  case encoding_group::ascii_safe:
    return parse_composite_field<encoding_group::ascii_safe>;
  case encoding_group::two_tier:
    return parse_composite_field<encoding_group::two_tier>;
  case encoding_group::gb18030:
    return parse_composite_field<encoding_group::gb18030>;
  case encoding_group::sjis:
    return parse_composite_field<encoding_group::sjis>;
  case encoding_group::shift_jis_2004:
    return parse_composite_field<encoding_group::shift_jis_2004>;
  }
  throw internal_error{
    std::format(
      "Unexpected encoding group code: {}.",
      static_cast<std::underlying_type_t<encoding_group>>(c.enc)),
    c.loc};
}


/// Does `T` (or a wrapped/alternative type inside it) represent an SQL array?
template<typename T>
inline constexpr bool composite_field_contains_sql_array{
  is_sql_array<std::remove_cvref_t<T>>};

template<maybe_type T>
inline constexpr bool composite_field_contains_sql_array<T>{
  is_sql_array<std::remove_cvref_t<T>> or
  composite_field_contains_sql_array<
    std::remove_cvref_t<typename maybe_traits<T>::contained_t>>};

template<typename... T>
inline constexpr bool composite_field_contains_sql_array<std::variant<T...>>{
  (composite_field_contains_sql_array<std::remove_cvref_t<T>> or ...)};

/// Can a composite field of type `T` be written without quotes or escaping?
/** An SQL array is safe to use unquoted inside another SQL array, but in a
 * composite its commas and braces require quoting.
 */
template<typename T>
inline constexpr bool is_composite_unquoted_safe{
  is_unquoted_safe<std::remove_cvref_t<T>> and
  not composite_field_contains_sql_array<std::remove_cvref_t<T>>};


/// Conservatively estimate buffer size needed for a composite field.
template<typename T>
PQXX_INLINE_COV inline constexpr std::size_t
size_composite_field_buffer(T const &field)
{
  if (is_null(field))
  {
    // In a composite, a null field is blank.
    return 0;
  }
  else if constexpr (is_composite_unquoted_safe<T>)
  {
    // Safe to copy, without quotes or escaping.
    return size_buffer(field);
  }
  else
  {
    // + Opening quote.
    // + Field budget.
    // + Escaping for each byte in the field's string representation.
    // + Closing quote.
    return 1 + 2 * size_buffer(field) + 1;
  }
}


template<typename T>
PQXX_INLINE_ONLY inline constexpr void write_composite_field(
  std::span<char> buf, std::size_t &pos, T const &field, ctx c)
{
  std::size_t writing{pos};

  if (is_null(field))
  {
    // A null field in a composite is blank.
  }
  else if constexpr (is_composite_unquoted_safe<T>)
  {
    // No need for quoting or escaping.  Convert it straight into its final
    // place in the buffer.
    writing += into_buf(buf.subspan(pos), field, c);
  }
  else
  {
    // Some characters in the field may need escaping, which means we need an
    // intermediate buffer.  To avoid allocating that at run time, we use the
    // end of the buffer that we have.
    //
    // We know there's room for this because we checked the budget and there's
    // room for the field.  We just need to be careful to _move,_ not _copy,_
    // it into place, because the working area and the destination inside the
    // buffer may overlap.
    auto const find{get_escape_finder<'\\', '"'>(c.enc, c.loc)};

    auto const budget{size_buffer(field)};

    {
      auto const available{
        (pos <= std::size(buf)) ? (std::size(buf) - pos) : 0u};
      // Room for opening quote, worst-case escaped field (2 * budget),
      // closing quote, and trailing separator.
      if ((available < 3u) or (((available - 3u) / 2u) < budget))
      {
        constexpr auto max_budget{
          ((std::numeric_limits<std::size_t>::max)() - 3u) / 2u};
        if (budget <= max_budget)
          throw conversion_overrun{
            std::format(
              "Not enough buffer space to write composite field: needed {} "
              "byte(s), got {}.",
              (2u * budget) + 3u, available),
            c.loc};
        else
          throw conversion_overrun{
            std::format(
              "Not enough buffer space to write composite field: needed more "
              "than {} byte(s), got {}.",
              available, available),
            c.loc};
      }
    }

    // C++26: Use buf.at().
    buf[writing++] = '"';

    // "Scratch buffer" where we keep the converted field.  This still needs
    // escaping.  (We may not need the scratch buffer at all; in some cases
    // to_buf() may just return a view on the input, or on a constant string
    // such as "false".)
    auto const scratch{to_buf(buf.last(budget), field, c)};
    assert(std::data(scratch) != nullptr);
    auto const end{std::size(scratch)};

    // Now escape buf into its final position, escaping special characters
    // along the way.  (But beware of bytes inside multibyte characters that
    // happen to look like ASCII backslashes or quotes.)
    std::size_t reading{0};
    while (reading < end)
    {
      // Find the next "interesting" character, i.e. one that needs
      // escaping.  If we find none, this will point at the end.
      auto const next{find(scratch, reading, c.loc)};

      // The number of intervening "uninteresting" characters.
      auto const stretch{next - reading};

      // Now we append the stretch of "uninteresting" characters from the
      // scratch buffer into the main buffer.
      //
      // The two may overlap, so be careful not to overwrite any part of the
      // scratch buffer that we may still need to copy.
      pqxx::internal::memmove(
        buf.subspan(writing),
        std::span<char const>{scratch.substr(reading, stretch)}, c.loc);
      writing += stretch;
      reading = next;

      // Annoying: we have to check for the end twice per iteration, because
      // we have two ways to reach the end.
      if (reading < end)
      {
        // Quote or backslash.  Escape it.
        auto const [character, len]{
          pqxx::internal::special_char(scratch, reading)};
        buf[writing++] = '\\';
        buf[writing++] = character;
        reading += len;
      }
    }

    // C++26: Use at().
    buf[writing++] = '"';
  }
  buf[writing++] = ',';
  pos = writing;
}


/// Write an SQL array representation into `buf`.
/** @return The number of bytes used, from the beginning of `buf`.  There is no
 * terminating zero.
 */
template<nonbinary_range TYPE>
[[nodiscard]] PQXX_INLINE_COV inline std::size_t array_into_buf(
  std::span<char> buf, TYPE const &value, std::size_t budget, ctx c)
{
  using elt_type = std::remove_cvref_t<value_type<TYPE>>;

  if (std::cmp_less(std::size(buf), budget))
    throw conversion_overrun{
      "Not enough buffer space to convert array to string.", c.loc};

  std::size_t here{0u};
  // C++26: Use buf.at().
  buf[here++] = '{';

  bool nonempty{false};
  for (auto const &elt : value)
  {
    static constexpr zview s_null{"NULL"};
    if (is_null(elt))
    {
      here = copy_chars<false>(s_null, buf, here, c.loc);
    }
    else if constexpr (is_unquoted_safe<elt_type>)
    {
      // No need to quote or escape.  Just convert the value straight into
      // its place in the array.
      here += pqxx::into_buf(buf.subspan(here), elt, c);
    }
    else
    {
      // Quote & escape.

      // C++26: Use buf.at().
      buf[here++] = '"';

      auto const elt_budget{pqxx::size_buffer(elt)};
      // Use the tail end of the destination buffer as an intermediate
      // buffer.
      // clang-tidy rule bug:
      // NOLINTNEXTLINE(cert-dcl03-c)
      assert(std::cmp_less(elt_budget, std::size(buf) - here));
      auto const from{pqxx::to_buf(buf.last(elt_budget), elt, c)};
      auto const end{std::size(from)};
      auto const find{get_escape_finder<'\\', '"'>(c.enc, c.loc)};

      // Copy the intermediate buffer into the final buffer, but escape
      // using backslashes.  The tricky part here is to handle encodings right.
      std::size_t i{0};
      while (i < end)
      {
        auto next{find(from, i, c.loc)};
        if (std::cmp_greater(here + next - i, std::size(buf)))
          throw conversion_overrun{
            std::format(
              "Text copy exceeded buffer space: tried to copy {} bytes "
              "into a buffer of {} bytes at offset {} ('{}').",
              next - i, std::size(buf), here, from.substr(i)),
            c.loc};
        // XXX: Use our own memmove()?
        // XXX: Checked against buf size?
        std::memmove(std::data(buf) + here, std::data(from) + i, next - i);
        here += (next - i);
        if (next < end)
        {
          // We hit either a quote or a backslash.  Insert an escape
          // character (which is always a simple single ASCII byte).
          // C++26: Use buf.at().
          buf[here++] = '\\';

          // Write the escaped character.
          //
          // This is another simple single ASCII byte, even if what we found
          // in the text was a multibyte stand-in for it.  Shift JIS-2004 has
          // an extra 2-byte backslash character, which the server will replace
          // with a simple ASCII backslash anyway, so we'll just escape that
          // one as an ASCII backslash to keep things (relatively) simple.
          auto const [special, width]{special_char(from, next)};
          // C++26: Use buf.at().
          buf[here++] = special;
          next += width;
        }
        i = next;
      }
      // Copy any final text.
      here =
        copy_chars<false>({std::data(from) + i, end - i}, buf, here, c.loc);

      // C++26:Use buf.at().
      buf[here++] = '"';
    }
    // C++26:Use buf.at().
    buf[here++] = array_separator<elt_type>;
    nonempty = true;
  }

  // Erase that last comma, if present.
  if (nonempty)
    here--;

  // C++26:Use buf.at().
  buf[here++] = '}';

  return here;
}
} // namespace pqxx::internal
#endif

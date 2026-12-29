#ifndef PQXX_INTERNAL_CONVERSIONS_HXX
#define PQXX_INTERNAL_CONVERSIONS_HXX

#include <array>
#include <bit>
#include <concepts>
#include <cstring>
#include <map>
#include <memory>
#include <numeric>
#include <span>
#include <type_traits>
#include <variant>

#include "pqxx/encoding_group.hxx"
#include "pqxx/strconv.hxx"


/* Internal helpers for string conversion, and conversion implementations.
 *
 * Do not include this header directly.  The libpqxx headers do it for you.
 */
namespace pqxx::internal
{
/// Convert a number in [0, 9] to its ASCII digit.
template<integer TYPE>
PQXX_PURE PQXX_HOT inline constexpr char number_to_digit(TYPE i) noexcept
{
  PQXX_ASSUME(i >= 0);
  PQXX_ASSUME(i <= 9);
  return static_cast<char>(i + '0');
}


/// Compute numeric value of given textual digit (assuming that it is a digit).
/** The digit must be the ASCII value for a valid base-10 digit.
 */
PQXX_PURE PQXX_HOT inline constexpr unsigned short
digit_to_number(char c) noexcept
{
  PQXX_ASSUME(c >= '0');
  PQXX_ASSUME(c <= '9');
  return static_cast<unsigned short>(c - '0');
}


/// Summarize buffer overrun.
/** Don't worry about the exact parameter types: the sizes will be reasonably
 * small, and nonnegative.
 */
PQXX_COLD PQXX_LIBEXPORT std::string
state_buffer_overrun(int have_bytes, int need_bytes);


template<typename HAVE, typename NEED>
PQXX_COLD PQXX_INLINE_COV inline std::string
state_buffer_overrun(HAVE have_bytes, NEED need_bytes)
{
  return state_buffer_overrun(
    static_cast<int>(have_bytes), static_cast<int>(need_bytes));
}


/// Throw exception for attempt to convert SQL NULL to given type.
[[noreturn]] PQXX_COLD PQXX_LIBEXPORT void
throw_null_conversion(std::string const &type, sl);


/// Throw exception for attempt to convert SQL NULL to given type.
[[noreturn]] PQXX_COLD PQXX_LIBEXPORT void
throw_null_conversion(std::string_view type, sl);


/// Deliberately nonfunctional conversion traits for `char` types.
/** There are no string conversions for `char` and its signed and unsigned
 * variants.  Such a conversion would be dangerously ambiguous: should we treat
 * it as text, or as a small integer?  It'd be an open invitation for bugs.
 *
 * But the error message when you get this wrong is very cryptic.  So, we
 * derive dummy @ref string_traits implementations from this dummy type, and
 * ensure that the compiler disallows their use.  The compiler error message
 * will at least contain a hint of the root of the problem.
 */
template<pqxx::internal::char_type CHAR_TYPE>
struct disallowed_ambiguous_char_conversion
{
  static constexpr std::size_t
  size_buffer(CHAR_TYPE const &) noexcept = delete;

  static constexpr std::string_view
  to_buf(std::span<char>, CHAR_TYPE const &, ctx = {}) noexcept = delete;

  static CHAR_TYPE from_string(std::string_view, ctx = {}) = delete;
};


template<std::floating_point T>
PQXX_LIBEXPORT extern std::string to_string_float(T, ctx = {});


/// Generic implementation for `into_buf()`, on top of `to_buf()`.
template<typename T>
[[deprecated("into_buf() is no longer part of the string conversion API.")]]
inline char *
generic_into_buf(char *begin, char *end, T const &value, ctx c = {})
{
  zview text{to_buf({begin, end}, value, c)};
  auto const space{end - begin};
  // Include the trailing zero.
  auto const len = std::size(text) + 1;
  if (std::cmp_greater(len, space))
    throw conversion_overrun{
      std::format("Not enough buffer space to insert {}.", name_type<T>()) +
        state_buffer_overrun(space, len),
      c.loc};
  // We called to_buf(), not into_buf(), so we may still need to move the
  // string into the buffer.  Not the terminating zero (there may not be one
  // yet), we add that once it's all in the buffer.
  std::memmove(begin, std::data(text), len - 1);
  begin[len - 1] = '\0';
  return begin + len;
}


/// Generic implementation for `into_buf()`, on top of `to_buf()`.
template<typename T>
[[deprecated("into_buf() is no longer part of the string conversion API.")]]
inline std::size_t
generic_into_buf(std::span<char> buf, T const &value, ctx c = {})
{
  auto const begin{std::data(buf)};
  zview text{to_buf(buf, value, c)};
  auto const space{std::size(buf)};
  // Include the trailing zero.
  auto const len = std::size(text) + 1;
  if (len > space)
    throw conversion_overrun{
      std::format("Not enough buffer space to insert {}.  ", name_type<T>()) +
        state_buffer_overrun(space, len),
      c.loc};
  // Move the text into place if needed.  Not the terminating zero though; it
  // may not be in the string.  We add that after, in the buffer.
  std::memmove(begin, std::data(text), len - 1);
  buf[len - 1] = '\0';
  return len;
}


/// String traits for builtin floating-point types.
/** It _would_ make sense to define this directly as the definition for
 * `pqxx::string_traits<T>` where `T` is a `std::floating_point`.  However
 * Visual Studio 2022 does not seem to accept that syntax.
 *
 * So instead, we create a separate base class for `std::floating_point` types
 * and then derive specialisations of `pqxx::string_traits` from that.
 */
template<std::floating_point T> struct float_string_traits
{
  PQXX_LIBEXPORT PQXX_HOT static T
  from_string(std::string_view text, ctx = {});

  PQXX_LIBEXPORT PQXX_HOT static std::string_view
  to_buf(std::span<char> buf, T const &value, ctx c = {});

  // Return a nonnegative integral value's number of decimal digits.
  PQXX_HOT static constexpr std::size_t digits10(std::size_t value) noexcept
  {
    if (value < 10)
      return 1;
    else
      return 1 + digits10(value / 10);
  }

  PQXX_HOT PQXX_INLINE_COV static constexpr std::size_t
  size_buffer(T const &) noexcept
  {
    using lims = std::numeric_limits<T>;
    // See #328 for a detailed discussion on the maximum number of digits.
    //
    // In a nutshell: for the big cases, the scientific notation is always
    // the shortest one, and therefore the one that to_chars will pick.
    //
    // So... How long can the scientific notation get?  1 (for sign) + 1 (for
    // decimal point) + 1 (for 'e') + 1 (for exponent sign) + max_digits10 +
    // max number of digits in the exponent + 1 (terminating zero).
    //
    // What's the max number of digits in the exponent?  It's the max number of
    // digits out of the most negative exponent and the most positive one.
    //
    // The longest positive exponent is easy: 1 + ceil(log10(max_exponent10)).
    // (The extra 1 is because 10^n takes up 1 + n digits, not n.)
    //
    // The longest negative exponent is a bit harder: min_exponent10 gives us
    // the smallest power of 10 which a normalised version of T can represent.
    // But the smallest denormalised power of 10 that T can represent is
    // another max_digits10 powers of 10 below that.  It also needs room for a
    // a minus sign.
    //
    // All this stuff messes with my head a bit because it's on the order of
    // log10(log10(n)).  It's easy to get the number of logs wrong.
    auto const max_pos_exp{digits10(lims::max_exponent10)};
    // Really want std::abs(lims::min_exponent10), but MSVC 2017 apparently has
    // problems with std::abs.  So we use -lims::min_exponent10 instead.
    auto const max_neg_exp{
      digits10(lims::max_digits10 - lims::min_exponent10)};
    return 1 +                                    // Sign.
           1 +                                    // Decimal point.
           std::numeric_limits<T>::max_digits10 + // Mantissa digits.
           1 +                                    // Exponent "e".
           1 +                                    // Exponent sign.
           // Spell this weirdly to stop Windows compilers from reading this as
           // a call to their "max" macro when NOMINMAX is not defined.
           (std::max)(max_pos_exp, max_neg_exp); // Exponent digits.
  }
};


/// Concept: "Properly" arithmetic type (so not `bool` or `char`).
template<typename T>
concept arith = pqxx::internal::integer<T> or std::floating_point<T>;


// C++23: Make constexpr.
template<arith TYPE>
inline TYPE from_string_arithmetic(std::string_view in, pqxx::ctx c)
{
  char const *here{std::data(in)};
  auto const end{std::data(in) + std::size(in)};

  // Skip whitespace.  This is not the proper way to do it, but I see no way
  // that any of the supported encodings could ever produce a valid character
  // whose byte sequence would confuse this code.
  while (here < end and (*here == ' ' or *here == '\t')) ++here;

  TYPE out{};
  auto const res{std::from_chars(here, end, out)};
  if (res.ec == std::errc() and res.ptr == end) [[likely]]
    return out;

  std::string msg;
  if (res.ec == std::errc())
  {
    msg = "Could not parse full string.";
  }
  else
  {
    switch (res.ec)
    {
    case std::errc::result_out_of_range: msg = "Value out of range."; break;
    case std::errc::invalid_argument: msg = "Invalid argument."; break;
    default: break;
    }
  }

  auto const base{std::format(
    "Could not convert '{}' to {}", std::string(in), pqxx::name_type<TYPE>())};
  if (std::empty(msg))
    throw pqxx::conversion_error{std::format("{}.", base), c.loc};
  else
    throw pqxx::conversion_error{std::format("{}: {}", base, msg), c.loc};
}


/// Workaround for C++20: Parse integral value from string at compile time.
/** In C++23, `std::from_chars()` for integral values becomes `constexpr`.
 * But until then, we can't use @ref from_string_arithmetic() at compile time.
 *
 * Do not _ever_ use this at run time.  It's just a workaround, and not at all
 * optimised.
 */
template<integer T>
constexpr T fake_from_string_integer(std::string_view text, ctx c)
{
  // This function is only useful at compile time.
  assert(std::is_constant_evaluated());

  using limits = std::numeric_limits<T>;

  if (std::empty(text))
    throw conversion_error{"Expected integer, got empty string.", c.loc};

  // Built-in operators like + and * for short return int.
  using computation_type = decltype(std::declval<T>() + 1);

  computation_type out{0};
  computation_type sign{1};
  if constexpr (std::is_signed_v<T>)
  {
    if (text.at(0) == '-') [[unlikely]]
    {
      sign = -1;
      text = text.substr(1);
    }
  }
  T const ceiling{(limits::max)()};
  for (char ch : text)
  {
    if ((ch < '0') or (ch > '9'))
      throw conversion_error{"Invalid byte in number.", c.loc};

    computation_type const additional{digit_to_number(ch)};

    if constexpr (not limits::is_signed)
    {
      // Check for overflow.  There's no need to check for signed types, since
      // signed overflow is undefined behaviour and we're running this code at
      // compile time, where the compiler is required to detect and flag any
      // undefined behaviour.
      if ((out > (ceiling / 10)) or ((10 * out) > (ceiling - additional)))
        throw conversion_error{
          "Overflow while parsing unsigned integer.", c.loc};
    }
    out = 10 * out + sign * computation_type{additional};
  }
  return static_cast<T>(out);
}


/// String traits for builtin integer types.
/** This does not cover `bool` or (unlike `std::integral`) the `char` types.
 *
 * (There is no string conversion for `char`.  This is deliberate.  It would
 * invite mistakes.)
 *
 * Once upon a time this was a partial specialisation of `string_traits` for
 * the `pqxx::internal::integer` concept, but MSVC 2026 had a mysterious
 * problem with that (see #1160).  So, we had to revert to a much clunkier way
 * of creating those specialisations.
 */
template<integer T> struct integer_string_traits
{
  PQXX_LIBEXPORT PQXX_HOT static constexpr T
  from_string(std::string_view text, ctx c = {})
  {
    // C++23: std::from_chars() becomes constexpr, so ditch workaround.
    if (std::is_constant_evaluated())
      return fake_from_string_integer<T>(text, c);
    else
      return from_string_arithmetic<T>(text, c);
  }

  PQXX_LIBEXPORT PQXX_HOT static constexpr std::string_view
  to_buf(std::span<char> buf, T value, ctx c = {})
  {
    // Zero is both common and a nasty special case.  Might as well catch it
    // here and avoid a function-call penalty in the run-time case, or a
    // complication in the compile-time case.
    if (std::cmp_equal(value, 0))
      return "0";
    else if (std::is_constant_evaluated())
    {
      // Converting at compile time.  Don't worry about buffer overflows
      // (since the compiler is required to catch those) or optimisation
      // (since that only affects the build, not use).
      constexpr T const ten{10};

      // We'll write *backwards* through buf, because it's easier to compute
      // the digits that way.  One of the fun things about the to_buf() API is
      // that it doesn't have to write exactly from the beginning of buf.
      std::size_t start{buf.size()};
      if constexpr (not std::numeric_limits<T>::is_signed)
      {
        for (; value != 0; value = static_cast<T>(value / ten))
          buf[--start] = number_to_digit(value % ten);
      }
      else if (value >= 0)
      {
        // Yes, this is the same as the unsigned-types case above.  But MSVC
        // complained that otherwise, we might just apply the unary minus
        // operator to an unsigned number.
        for (; value != 0; value = static_cast<T>(value / ten))
          buf[--start] = number_to_digit(value % ten);
      }
      else
      {
        // Can't just start by negating: it might be the minimal value which
        // "negates" back to itself.
        //
        // Luckily the C++ standard nowadays specifies the results of % with
        // negative numbers!
        for (; value != 0; value = static_cast<T>(value / ten))
          buf[--start] = number_to_digit(-(value % ten));
        buf[--start] = '-';
      }

      auto const number{buf.subspan(start)};
      return std::string_view{number.data(), number.size()};
    }
    else
    {
      // Converting nonzero number at run time.  Call the out-of-line
      // implementation.
      return dynamic_to_buf(buf, value, c);
    }
  }

  PQXX_INLINE_ONLY PQXX_HOT static constexpr std::size_t
  size_buffer(T const &) noexcept
  {
    /** Includes a sign if needed; the number of base-10 digits which the type
     * can reliably represent; and the one extra base-10 digit which the type
     * can only partially represent.
     */
    return std::is_signed_v<T> + std::numeric_limits<T>::digits10 + 1;
  }

private:
  /// Implementation for @ref to_buf() for run-time values.
  PQXX_LIBEXPORT static std::string_view
  dynamic_to_buf(std::span<char> buf, T const &value, ctx c = {});
};
} // namespace pqxx::internal


namespace pqxx
{
/// The built-in arithmetic types do not have inherent null values.
/** Not-a-Number values (or NaNs for short) behave a lot like an SQL null, but
 * they are not nulls.  A non-null SQL float can be NaN.
 */
template<typename T>
  requires std::is_arithmetic_v<T>
struct nullness<T> final : no_null<T>
{};


template<pqxx::internal::integer T>
inline constexpr bool is_unquoted_safe<T>{true};
template<std::floating_point T>
inline constexpr bool is_unquoted_safe<T>{true};

#define PQXX_SPECIALIZE_INT_TRAIT(typ)                                        \
  template<>                                                                  \
  struct string_traits<typ> final                                             \
          : pqxx::internal::integer_string_traits<typ>                        \
  {}

PQXX_SPECIALIZE_INT_TRAIT(short);
PQXX_SPECIALIZE_INT_TRAIT(unsigned short);
PQXX_SPECIALIZE_INT_TRAIT(int);
PQXX_SPECIALIZE_INT_TRAIT(unsigned);
PQXX_SPECIALIZE_INT_TRAIT(long);
PQXX_SPECIALIZE_INT_TRAIT(unsigned long);
PQXX_SPECIALIZE_INT_TRAIT(long long);
PQXX_SPECIALIZE_INT_TRAIT(unsigned long long);

#undef PQXX_SPECIALIZE_INT_TRAIT

template<>
struct string_traits<float> final : pqxx::internal::float_string_traits<float>
{};
template<>
struct string_traits<double> final
        : pqxx::internal::float_string_traits<double>
{};
template<>
struct string_traits<long double> final
        : pqxx::internal::float_string_traits<long double>
{};


template<> struct string_traits<bool> final
{
  PQXX_LIBEXPORT PQXX_HOT static constexpr bool
  from_string(std::string_view text, ctx c = {})
  {
    // The server represents a Boolean as 't' or 'f'.  However there's no end
    // to possible representations: TRUE True true t 1 01 0x01 2...
    //
    // For simplicity and performance, we only support a fairly minimal palette
    // of spellings.  The stanrad 't'/'f'.  A zero or a one just because it
    // sounds like the sort of thing somebody out there might have started
    // relying on.  And "true" / "false" because converting a Boolean to text
    // on the server produces one of those strings.
    switch (std::size(text))
    {
    case 1: [[likely]] switch (text[0]) {
      case 'f':
      case '0': return false;

      case 't':
      case '1': return true;

      default: break;
      }
      break;

    case std::size("true"sv):
      if (text == "true")
        return true;
      break;

    case std::size("false"sv):
      if (text == "false")
        return false;
      break;

    default: break;
    }

    throw conversion_error{
      std::format("Could not convert string to bool: '{}'.", text), c.loc};
  }

  PQXX_PURE PQXX_HOT static constexpr std::string_view
  to_buf(std::span<char>, bool const &value, ctx = {}) noexcept
  {
    return value ? "true" : "false";
  }

  PQXX_PURE PQXX_HOT static constexpr std::size_t
  size_buffer(bool const &) noexcept
  {
    return 6;
  }
};


template<> inline constexpr bool is_unquoted_safe<bool>{true};


/// Specialisation for `std::optional` and smart pointers.
template<maybe_type T> inline constexpr format param_format(T const &value)
{
  // Recurse for tricky cases, e.g. std::optional<std::shared_ptr<...>>.
  return param_format(maybe_traits<T>::get_value(value));
}


/// Specialisation for `std::optional` and smart pointers.
template<maybe_type T>
inline constexpr bool is_unquoted_safe<T>{
  is_unquoted_safe<typename maybe_traits<T>::contained_t>};


template<typename... T> struct nullness<std::variant<T...>> final
{
  static constexpr bool has_null = (pqxx::has_null<T>() or ...);
  static constexpr bool always_null = (pqxx::always_null<T>() and ...);

  [[nodiscard]] PQXX_PURE static constexpr bool
  is_null(std::variant<T...> const &value) noexcept
  {
    return value.valueless_by_exception() or
           std::visit(
             [](auto const &i) noexcept {
               return nullness<std::remove_cvref_t<decltype(i)>>::is_null(i);
             },
             value);
  }

  // We don't support `null()` for `std::variant`.
  /** It would be technically possible to have a `null` in the case where just
   * one of the types has a null, but it gets complicated and arbitrary.
   */
  static constexpr std::variant<T...> null() = delete;
};


template<typename... T> struct string_traits<std::variant<T...>> final
{
  static constexpr std::string_view
  to_buf(std::span<char> buf, std::variant<T...> const &value, ctx c = {})
  {
    return std::visit(
      [buf, c](auto const &i) {
        using field_t = std::remove_cvref_t<decltype(i)>;
        return pqxx::to_buf<field_t>(buf, i, c);
      },
      value);
  }
  static constexpr std::size_t
  size_buffer(std::variant<T...> const &value) noexcept
  {
    if (pqxx::is_null(value))
      return 0;
    else
      return std::visit(
        [](auto const &i) noexcept { return pqxx::size_buffer(i); }, value);
  }

  /** There's no from_string for std::variant.  We could have one with a rule
   * like "pick the first type which fits the value," but we'd have to look
   * into how natural that API feels to users.
   */
  static constexpr std::variant<T...>
    from_string(std::string_view, ctx = {}) = delete;
};


template<typename... Args>
inline constexpr format param_format(std::variant<Args...> const &value)
{
  return std::visit([](auto &v) { return param_format(v); }, value);
}


template<typename... T>
inline constexpr bool is_unquoted_safe<std::variant<T...>>{
  (is_unquoted_safe<T> and ...)};


template<typename T>
inline T from_string(std::stringstream const &text, ctx c = {})
{
  return from_string<T>(text.str(), c);
}


template<> struct string_traits<std::nullptr_t> final
{
  [[deprecated("Do not convert nulls.")]] static constexpr zview
  to_buf(std::span<char>, std::nullptr_t const &, ctx = {}) noexcept
  {
    return {};
  }

  [[deprecated("Do not convert nulls.")]] static constexpr std::size_t
  size_buffer(std::nullptr_t = nullptr) noexcept
  {
    return 0;
  }
  static std::nullptr_t from_string(std::string_view, ctx = {}) = delete;
};


template<> struct string_traits<std::nullopt_t> final
{
  [[deprecated("Do not convert nulls.")]] static constexpr zview
  to_buf(char *, char *, std::nullopt_t const &) noexcept
  {
    return {};
  }

  [[deprecated("Do not convert nulls.")]] static constexpr std::size_t
  size_buffer(std::nullopt_t) noexcept
  {
    return 0;
  }
  static std::nullopt_t from_string(std::string_view, ctx = {}) = delete;
};


template<> struct string_traits<std::monostate> final
{
  [[deprecated("Do not convert nulls.")]] static constexpr zview
  to_buf(char *, char *, std::monostate const &) noexcept
  {
    return {};
  }

  [[deprecated("Do not convert nulls.")]] static constexpr std::size_t
  size_buffer(std::monostate) noexcept
  {
    return 0;
  }

  [[deprecated("Do not convert nulls.")]] static std::monostate
    from_string(std::string_view, ctx = {}) = delete;
};


template<> inline constexpr bool is_unquoted_safe<std::nullptr_t>{true};


template<> struct nullness<char const *> final
{
  static constexpr bool has_null = true;
  static constexpr bool always_null = false;
  [[nodiscard]] PQXX_PURE PQXX_ZARGS static constexpr bool
  is_null(char const *t) noexcept
  {
    return t == nullptr;
  }
  [[nodiscard]] PQXX_PURE static constexpr char const *null() noexcept
  {
    return nullptr;
  }
};


/// String traits for C-style string ("pointer to char const").
/** This conversion is not bidirectional.  You can convert a C-style string to
 * an SQL string, but not the other way around.
 *
 * The reason for this is the terminating zero.  The incoming SQL string is a
 * `std::string_view`, which may or may not have a zero at the end.  (And
 * there's no reliable way of checking, since the next memory position may not
 * be a valid address.  Even if there happens to be a zero there, it isn't
 * necessarily part of the same block of mmory.)
 */
template<> struct string_traits<char const *> final
{
  static char const *from_string(std::string_view text, ctx = {}) = delete;

  constexpr PQXX_ZARGS static std::string_view
  to_buf(std::span<char>, char const *const &value, ctx c = {})
  {
    if (value == nullptr)
      pqxx::internal::throw_null_conversion("char const *"sv, c.loc);
    return value;
  }

  PQXX_ZARGS static constexpr std::size_t
  size_buffer(char const *value) noexcept
  {
    // std::char_traits::length() is like std::strlen(), but constexpr.
    return std::char_traits<char>::length(value);
  }
};


template<> struct nullness<char *> final
{
  static constexpr bool has_null = true;
  static constexpr bool always_null = false;
  [[nodiscard]] PQXX_PURE static constexpr bool is_null(char const *t) noexcept
  {
    return t == nullptr;
  }
  [[nodiscard]] PQXX_PURE static constexpr char *null() { return nullptr; }
};


/// String traits for non-const C-style string ("pointer to char").
/** This conversion is not bidirectional.  You can convert a `char *` to an
 * SQL string, but not vice versa.
 *
 * There are two reasons.  One is the fact that an SQL string arrives in the
 * form of a `std::string_view`; there is no guarantee of a trailing zero.
 *
 * The other reason is constness.  We can't give you a non-const pointer into
 * a string that was handed into the conversion as `const`.
 */
template<> struct string_traits<char *> final
{
  static constexpr std::string_view
  to_buf(std::span<char> buf, char *const &value, ctx c = {})
  {
    return pqxx::to_buf<char const *>(buf, value, c);
  }
  static constexpr std::size_t size_buffer(char *const &value) noexcept
  {
    if (pqxx::is_null(value))
      return 0;
    else
      return pqxx::size_buffer(const_cast<char const *>(value));
  }

  static char *from_string(std::string_view, ctx = {}) = delete;
};


template<std::size_t N> struct nullness<char[N]> final : no_null<char[N]>
{};


/// String traits for C-style string constant ("pointer to array of char").
/** @warning This assumes that every array-of-char is a C-style string literal.
 * So, it must include a trailing zero. and it must have static duration.
 */
template<std::size_t N> struct string_traits<char[N]> final
{
  static constexpr zview
  to_buf(std::span<char>, char const (&value)[N], ctx = {}) noexcept
  {
    return zview{value, N - 1};
  }

  static constexpr std::size_t size_buffer(char const (&)[N]) noexcept
  {
    return N;
  }

  /// Don't allow conversion to this type.
  static void from_string(std::string_view, ctx = {}) = delete;
};


template<> struct nullness<std::string> final : no_null<std::string>
{};


template<> struct string_traits<std::string> final
{
  PQXX_INLINE_ONLY static constexpr std::string
  from_string(std::string_view text, ctx = {})
  {
    return std::string{text};
  }

  PQXX_INLINE_ONLY static constexpr std::string_view
  to_buf(std::span<char>, std::string const &value, ctx = {})
  {
    return {std::data(value), std::size(value)};
  }

  PQXX_INLINE_ONLY static constexpr std::size_t
  size_buffer(std::string const &value) noexcept
  {
    return std::size(value);
  }
};


/// There's no real null value for `std::string_view`.
/** A `string_view` may have a null data pointer, which is analogous to a null
 * `char` pointer, but the standard does not really seem to guarantee that it
 * is distinct from other empty string views.
 */
template<> struct nullness<std::string_view> final : no_null<std::string_view>
{};


/// String traits for `string_view`.
/** @warning This conversion does not store the string's contents anywhere.
 * When you convert a string to a `std::string_view`, _do not access the
 * resulting view after the original string has been destroyed.  The contents
 * will no longer be valid, even though tests may not make this obvious.
 */
template<> struct string_traits<std::string_view> final
{
  PQXX_INLINE_ONLY static constexpr std::size_t
  size_buffer(std::string_view const &value) noexcept
  {
    return std::size(value);
  }

  PQXX_INLINE_ONLY static constexpr std::string_view
  to_buf(std::span<char>, std::string_view const &value, ctx = {})
  {
    return value;
  }

  PQXX_INLINE_ONLY static constexpr std::string_view
  from_string(std::string_view value, ctx = {})
  {
    return value;
  }
};


template<> struct nullness<zview> final : no_null<zview>
{};


/// String traits for `zview`.
template<> struct string_traits<zview> final
{
  PQXX_INLINE_ONLY static constexpr std::size_t
  size_buffer(std::string_view const &value) noexcept
  {
    return std::size(value);
  }

  static constexpr zview to_buf(std::span<char>, zview const &value, ctx = {})
  {
    return value;
  }

  /// Don't convert to this type.  There may not be a terminating zero.
  /** There is no valid way to figure out here whether there is a terminating
   * zero.  Even if there is one, that may just be the first byte of an
   * entirely separately allocated piece of memory.
   */
  static zview from_string(std::string_view, ctx = {}) = delete;
};


template<>
struct nullness<std::stringstream> final : no_null<std::stringstream>
{};


template<> struct string_traits<std::stringstream> final
{
  static std::size_t size_buffer(std::stringstream const &) = delete;

  static std::stringstream from_string(std::string_view text, ctx = {})
  {
    std::stringstream stream;
    stream.write(text.data(), std::streamsize(std::size(text)));
    return stream;
  }

  static std::string_view
  to_buf(std::span<char>, std::stringstream const &, ctx = {}) = delete;
};


template<>
struct nullness<std::nullptr_t> final : all_null<std::nullptr_t, nullptr>
{};

static_assert(always_null<std::nullptr_t>());
static_assert(is_null(nullptr));

template<>
struct nullness<std::nullopt_t> final : all_null<std::nullopt_t, std::nullopt>
{};

static_assert(always_null<std::nullopt_t>());
static_assert(is_null(std::nullopt));

template<>
struct nullness<std::monostate> final
        : all_null<std::monostate, std::monostate{}>
{};

static_assert(always_null<std::monostate>());
static_assert(is_null(std::monostate{}));


/// Specialisation for `std::optional` and smart pointers.
template<maybe_type T> struct nullness<T> final
{
  using maybe_traits = pqxx::maybe_traits<T>;

  static constexpr bool has_null = true;
  static constexpr bool always_null = false;
  [[nodiscard]] PQXX_PURE static constexpr bool is_null(T const &t) noexcept
  {
    return not maybe_traits::has_value(t) or
           pqxx::is_null(maybe_traits::get_value(t));
  }
  [[nodiscard]] PQXX_PURE static constexpr T null() noexcept
  {
    return maybe_traits::make_blank();
  }
};


/// Specialisation for `std::optional` and smart pointers.
template<maybe_type T> struct string_traits<T> final
{
  using maybe_traits = pqxx::maybe_traits<T>;

  static constexpr T from_string(std::string_view text, ctx c = {})
  {
    return maybe_traits::make(
      pqxx::from_string<typename maybe_traits::contained_t>(text, c));
  }

  static constexpr std::string_view
  to_buf(std::span<char> buf, T const &value, ctx c = {})
  {
    if (not maybe_traits::has_value(value))
      internal::throw_null_conversion(name_type<T>(), c.loc);
    return pqxx::to_buf(buf, maybe_traits::get_value(value), c);
  }

  static constexpr std::size_t size_buffer(T const &value) noexcept
  {
    if (pqxx::is_null(value))
      return 0;
    else
      return pqxx::size_buffer(maybe_traits::get_value(value));
  }
};


template<binary DATA> struct nullness<DATA> final : no_null<DATA>
{};


template<binary DATA> struct string_traits<DATA> final
{
  static constexpr std::size_t size_buffer(DATA const &value) noexcept
  {
    return internal::size_esc_bin(std::size(value));
  }

  static constexpr std::string_view
  to_buf(std::span<char> buf, DATA const &value, ctx c = {})
  {
    // Budget for this type is precise.
    auto const budget{size_buffer(value)};
    if (std::size(buf) < budget)
      throw conversion_overrun{
        "Not enough buffer space to escape binary data.", c.loc};
    internal::esc_bin(value, buf);
    // The budget included a terminating zero, which we do not include in the
    // view.
    return {std::data(buf), budget - 1};
  }

  /// Convert a string to binary data.
  static constexpr DATA from_string(std::string_view text, ctx c = {})
  {
    auto const size{pqxx::internal::size_unesc_bin(std::size(text))};
    DATA buf{};
    if constexpr (requires { buf.resize(std::size_t{}); })
    {
      // Make `buf` allocate the number of bytes we need to store.
      buf.resize(size);
    }
    else
    {
      // There's no suitable `DATA::resize()`.  But perhaps the caller has
      // ensured that `DATA` is a type that inherently has the right size.
      // Might a `std::array<std::byte, ...>` for instance.
      if (std::size(buf) != size)
        throw conversion_error{
          std::format(
            "Can't convert binary data from SQL text to {}: I don't know how "
            "to "
            "resize that type.",
            name_type<DATA>()),
          c.loc};
    }

    pqxx::internal::unesc_bin(text, buf, c.loc);
    return buf;
  }
};


/// Optimised specialisation: convert string into existing `binary` object.
template<binary TYPE>
inline constexpr void
from_string(std::string_view text, TYPE &value, ctx c = {})
{
  auto const size{pqxx::internal::size_unesc_bin(std::size(text))};
  if constexpr (requires { value.resize(std::size(value)); })
  {
    // Make `value` allocate exactly the right size (which we already know).
    value.resize(size);
  }
  else
  {
    // There's no suitable `TYPE::resize()`.  But perhaps the caller has
    // ensured that `value` is already the right size.
    if (std::size(value) != size)
      throw conversion_error{
        std::format(
          "Can't convert binary data from SQL text to {}: need {} byte(s), "
          "found {}, and there's no resize().",
          name_type<TYPE>(), size, std::size(value)),
        c.loc};
  }
  pqxx::internal::unesc_bin(text, value, c.loc);
}
} // namespace pqxx


namespace pqxx::internal
{
template<nonbinary_range TYPE>
inline std::size_t array_into_buf(
  std::span<char> buf, TYPE const &value, std::size_t budget, ctx c = {});


/// Base class for `string_traits` specialisations for nonbinary ranges.
/** We use the same code for the `pqxx::array` traits, and I'm not sure how to
 * delegate directly to a specialisation for a broader concept.
 */
template<typename T> struct nonbinary_range_traits
{
  using elt_type = std::remove_cvref_t<value_type<T>>;
  using elt_traits = string_traits<elt_type>;
  static constexpr zview s_null{"NULL"};

  /// This will terminate the process if iterating the range fails.
  static constexpr std::size_t size_buffer(T const &value) noexcept
  {
    return (
      // Opening brace.
      1u +
      // Combined budgets for all elements.
      std::accumulate(
        std::begin(value), std::end(value), std::size_t{},
        [](std::size_t acc, elt_type const &elt) {
          static constexpr bool need_quotes{not is_unquoted_safe<elt_type>};
          // Budget required for quotes around each element (if needed).
          static constexpr std::size_t const quotes{need_quotes ? 2u : 0u};
          // Double budget if each byte in a value *may* need escaping.
          static constexpr std::size_t const escape_factor{
            need_quotes ? 2u : 1u};
          return (
            acc +
            (pqxx::is_null(elt) ?
               std::size(s_null) :
               (escape_factor * elt_traits::size_buffer(elt) + quotes)) +
            // Separator.
            1u);
        }) +
      // Closing brace.
      1u);
  }

  static std::string_view
  to_buf(std::span<char> buf, T const &value, ctx c = {})
  {
    auto const sz{
      pqxx::internal::array_into_buf(buf, value, size_buffer(value), c)};
    return {std::data(buf), sz};
  }
};
} // namespace pqxx::internal


namespace pqxx
{
template<nonbinary_range T> struct nullness<T> final : no_null<T>
{};


/// String traits for SQL arrays.
/** This is a very generic implementation,  It doesn't carry enough type
 * information about the container to support _parsing_ of a string into an
 * array of a more or less arbitrary C++ type, but it's handy for converting
 * various container types _to_ strings.
 */
template<nonbinary_range T>
struct string_traits<T> final : pqxx::internal::nonbinary_range_traits<T>
{};


/// We don't know how to pass array params in binary format, so pass as text.
template<nonbinary_range T> inline constexpr format param_format(T const &)
{
  return format::text;
}


/// A contiguous range of `std::byte` is a binary string; other ranges are not.
template<binary T> inline constexpr format param_format(T const &)
{
  return format::binary;
}


/// An SQL array does not need its own quoting inside an array.
/** The _elements of_an SQL array of course may still need quoting and
 * escaping.  But the enclosing braces should not be in quotes.
 */
template<nonbinary_range T> inline constexpr bool is_unquoted_safe<T>{true};


template<nonbinary_range T> inline constexpr bool is_sql_array<T>{true};


template<typename TYPE>
PQXX_INLINE_COV inline constexpr std::string
to_string(TYPE const &value, ctx c)
{
  if (is_null(value))
  {
    if (std::is_constant_evaluated())
      throw conversion_error{"Attempt to convert null to a string."};
    else
      throw conversion_error{
        std::format("Attempt to convert null to a string.", name_type<TYPE>()),
        c.loc};
  }

  if constexpr (pqxx::always_null<TYPE>())
  {
    // Have to separate out this case: some functions in the "regular" code
    // may not exist in the "always null" case.
    PQXX_UNREACHABLE;
    // C++23: The return may not be needed when std::unreachable is available.
    return {};
  }
  else
  {
    std::string buf;
    // We can't just reserve() space; modifying the terminating zero leads to
    // undefined behaviour.
    buf.resize(pqxx::size_buffer(value));
    std::size_t const stop{pqxx::into_buf(buf, value, c)};
    buf.resize(stop);
    return buf;
  }
}


template<> inline std::string to_string(float const &value, ctx c)
{
  return pqxx::internal::to_string_float(value, c);
}
template<> inline std::string to_string(double const &value, ctx c)
{
  return pqxx::internal::to_string_float(value, c);
}
template<> inline std::string to_string(long double const &value, ctx c)
{
  return pqxx::internal::to_string_float(value, c);
}

// clang-tidy rule bug:
// NOLINTNEXTLINE(misc-unused-parameters)
template<> inline std::string to_string(std::stringstream const &value, ctx)
{
  return value.str();
}


template<typename T>
inline constexpr void into_string(T const &value, std::string &out, ctx c = {})
{
  if (is_null(value))
    throw conversion_error{
      std::format("Attempt to convert null {} to a string.", name_type<T>()),
      c.loc};

  // We can't just reserve() data; modifying the terminating zero leads to
  // undefined behaviour.
  out.resize(size_buffer(value));
  auto const end{into_buf(out, value, c)};
  out.resize(static_cast<std::size_t>(end - out.data()));
}
} // namespace pqxx


namespace pqxx::internal
{
/// Throw exception: Binary value is the wrong size for the expected type.
template<typename TYPE>
[[noreturn]] inline constexpr void
wrong_bin_len([[maybe_unused]] std::string_view data, sl loc)
{
  // C++26: Use constexpr std::format().
  if (std::is_constant_evaluated())
    throw binary_conversion_mismatch{
      "Wrong data size for "s + std::string{name_type<TYPE>()} + "."s, loc};
  else
    throw binary_conversion_mismatch{
      std::format(
        "Wrong data size for {}: got {} byte(s).", name_type<TYPE>(),
        data.size()),
      loc};
}


/// Extract a Big-Endian unsigned integral value from `buffer`.
/** The field does not need to be aligned, but it does need to begin and end
 * at byte boundaries.
 *
 * It's the caller's job to ensure that the byte field falls entirely within
 * `buffer`.
 */
template<std::unsigned_integral TYPE = unsigned>
[[nodiscard]] constexpr TYPE extract_bytefield(
  std::string_view buffer, std::size_t startpos, std::size_t endpos) noexcept
{
  assert(startpos < endpos);
  assert((endpos - startpos) <= sizeof(TYPE));
  assert(endpos <= buffer.size());

  constexpr auto get_byte{[](std::string_view buf, std::size_t index) {
    return unsigned{static_cast<unsigned char>(buf[index])};
  }};

  // Avoid shifting for that first byte: we might be reading a single-byte
  // value, where shifting by 8 bits is undefined.
  TYPE out{get_byte(buffer, startpos++)};
  while (startpos < endpos) out = (out << 8) | get_byte(buffer, startpos++);
  return out;
}


// XXX: Static tests for extract_bytefield().
} // namespace pqxx::internal


namespace pqxx
{
/// Parse a built-in unsigned integer type from binary.
/** Use this for `std::uint8_t`, `std::uint16_t`, etc.
 *
 * If `data.size() != sizeof(TYPE)`, throws @ref binary_conversion_mismatch.
 */
template<std::unsigned_integral TYPE>
inline constexpr TYPE from_bin(std::string_view data, sl loc = sl::current())
  requires(not std::same_as<TYPE, bool>)
{
  if (data.size() != sizeof(TYPE))
    pqxx::internal::wrong_bin_len<TYPE>(data, loc);
  return pqxx::internal::extract_bytefield(data, 0u, sizeof(TYPE));
}


/// Parse a built-in signed integer type from binary.
/** Use this for `std::int8_t`, `std::int16_t`, etc.
 *
 * If `data.size() != sizeof(TYPE)`, throws @ref binary_conversion_mismatch.
 */
template<std::signed_integral TYPE>
inline constexpr TYPE from_bin(std::string_view data, sl loc = sl::current())
{
  if (data.size() != sizeof(TYPE))
    pqxx::internal::wrong_bin_len<TYPE>(data, loc);
  using utype = std::make_unsigned_t<TYPE>;
  return static_cast<TYPE>(
    pqxx::internal::extract_bytefield<utype>(data, 0u, sizeof(TYPE)));
}


template<>
[[nodiscard]] inline constexpr bool
from_bin<bool>(std::string_view data, sl loc)
{
  if (data.size() != 1u)
    pqxx::internal::wrong_bin_len<bool>(data, loc);
  switch (data.front())
  {
  case '\0': return false;
  case '\1': return true;
  default: throw conversion_error{"Invalid data for bool.", loc};
  }
}


template<>
[[nodiscard]] inline bytes from_bin<bytes>(std::string_view data, sl)
{
  std::span<char const> const sp{data.begin(), data.end()};
  auto const bt{std::as_bytes(sp)};
  return {bt.begin(), bt.end()};
}


template<>
[[nodiscard]] inline bytes_view from_bin<bytes_view>(std::string_view data, sl)
{
  std::span<char const> const sp{data.begin(), data.end()};
  return std::as_bytes(sp);
}


template<>
[[nodiscard]] inline constexpr std::string_view
from_bin<std::string_view>(std::string_view data, sl)
{
  return data;
}


template<>
[[nodiscard]] inline constexpr std::string
from_bin<std::string>(std::string_view data, sl)
{
  return std::string{data};
}


// XXX: Support maybe_type types...  Will need to make this a struct first!
/*
template<maybe_type TYPE> [[nodiscard]] inline constexpr TYPE
from_bin<TYPE>(std::string_view data, sl loc) requires (has_from_bin<typename
maybe_traits<TYPE>::contained_t>)
{
  return from_bin<typename maybe_traits<TYPE>::contained_t>(data, loc);
}
*/
} // namespace pqxx
#endif

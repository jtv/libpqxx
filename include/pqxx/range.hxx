#ifndef PQXX_RANGE_HXX
#define PQXX_RANGE_HXX

#if !defined(PQXX_HEADER_PRE)
#  error "Include libpqxx headers as <pqxx/header>, not <pqxx/header.hxx>."
#endif

#include <cstring>
#include <format>
#include <utility>
#include <variant>

#include "pqxx/internal/array-composite.hxx"

namespace pqxx
{
/// An _unlimited_ boundary value to a @ref pqxx::range.
/** Use this as a lower or upper bound for a range if the range should extend
 * to infinity on that side.
 *
 * An unlimited boundary is always inclusive of "infinity" values, if the
 * range's value type supports them.
 */
struct no_bound final
{
  template<typename TYPE>
  [[nodiscard]] constexpr bool extends_down_to(TYPE const &) const noexcept
  {
    return true;
  }
  template<typename TYPE>
  [[nodiscard]] constexpr bool extends_up_to(TYPE const &) const noexcept
  {
    return true;
  }
};


/// Concept: `T` supports copying, and less-than operator.
template<typename T>
concept has_less = std::copy_constructible<T> and requires(T n) { n < n; };


/// Concept: `T` supports equality comparison.
template<typename T>
concept has_equal = requires(T n) { n == n; };


/// An _inclusive_ boundary value to a @ref pqxx::range.
/** Use this as a lower or upper bound for a range if the range should include
 * the value.
 */
template<has_less TYPE> class inclusive_bound final
{
  // (Putting private section first to work around bug in gcc < 10: see #665.)
private:
  TYPE m_value;

public:
  inclusive_bound() = delete;
  constexpr explicit inclusive_bound(
    TYPE const &value, sl loc = sl::current()) :
          m_value{value}
  {
    if (is_null(value))
      throw argument_error{"Got null value as an inclusive range bound.", loc};
  }

  [[nodiscard]] constexpr TYPE const &get() const & noexcept
  {
    return m_value;
  }

  /// Would this bound, as a lower bound, include value?
  [[nodiscard]] constexpr bool extends_down_to(TYPE const &value) const
    noexcept(noexcept(value < m_value))
  {
    return not(value < m_value);
  }

  /// Would this bound, as an upper bound, include value?
  [[nodiscard]] constexpr bool extends_up_to(TYPE const &value) const
    noexcept(noexcept(value < m_value))
  {
    return not(m_value < value);
  }
};


/// An _exclusive_ boundary value to a @ref pqxx::range.
/** Use this as a lower or upper bound for a range if the range should _not_
 * include the value.
 */
template<has_less TYPE> class exclusive_bound final
{
  // (Putting private section first to work around bug in gcc < 10: see #665.)
private:
  TYPE m_value;

public:
  exclusive_bound() = delete;
  constexpr explicit exclusive_bound(
    TYPE const &value, sl loc = sl::current()) :
          m_value{value}
  {
    if (is_null(value))
      throw argument_error{"Got null value as an exclusive range bound.", loc};
  }

  [[nodiscard]] constexpr TYPE const &get() const & noexcept
  {
    return m_value;
  }

  /// Would this bound, as a lower bound, include value?
  [[nodiscard]] constexpr bool extends_down_to(TYPE const &value) const
    noexcept(noexcept(m_value < value))
  {
    return m_value < value;
  }

  /// Would this bound, as an upper bound, include value?
  [[nodiscard]] constexpr bool extends_up_to(TYPE const &value) const
    noexcept(noexcept(value < m_value))
  {
    return value < m_value;
  }
};


/// A range boundary value.
/** A range bound is either no bound at all; or an inclusive bound; or an
 * exclusive bound.  Pass one of the three to the constructor.
 */
template<has_less TYPE> class range_bound final
{
  // (Putting private section first to work around bug in gcc < 10: see #665.)
private:
  std::variant<no_bound, inclusive_bound<TYPE>, exclusive_bound<TYPE>> m_bound;

  static constexpr bool equal(TYPE const &lhs, TYPE const &rhs)
  {
    if constexpr (requires { lhs == rhs; })
      // TYPE supports equality comparison.
      return lhs == rhs;
    else
      // Oh well.  We do require less-than comparison, so use that.
      return not((lhs < rhs) or (rhs < lhs));
  }

public:
  range_bound() = delete;

  // NOLINTNEXTLINE(google-explicit-constructor,hicpp-explicit-conversions)
  constexpr range_bound(no_bound) noexcept : m_bound{} {}

  // NOLINTNEXTLINE(google-explicit-constructor,hicpp-explicit-conversions)
  constexpr range_bound(inclusive_bound<TYPE> const &bound) noexcept(
    noexcept(inclusive_bound<TYPE>{bound})) :
          m_bound{bound}
  {}

  // NOLINTNEXTLINE(google-explicit-constructor,hicpp-explicit-conversions)
  constexpr range_bound(exclusive_bound<TYPE> const &bound) noexcept(
    noexcept(exclusive_bound{bound})) :
          m_bound{bound}
  {}

  constexpr range_bound(range_bound const &) noexcept(
    noexcept(inclusive_bound<TYPE>{
      std::declval<inclusive_bound<TYPE> const &>()}) and
    noexcept(exclusive_bound<TYPE>{
      std::declval<exclusive_bound<TYPE> const &>()})) = default;

  constexpr range_bound(range_bound &&) = default;

  ~range_bound() = default;

  constexpr bool operator==(range_bound const &rhs) const
  {
    if (this->is_limited())
      return (
        rhs.is_limited() and (this->is_inclusive() == rhs.is_inclusive()) and
        equal(*this->value(), *rhs.value()));
    else
      return not rhs.is_limited();
  }

  constexpr bool operator!=(range_bound const &rhs) const
    noexcept(noexcept(*this == rhs))
  {
    return not(*this == rhs);
  }
  range_bound &operator=(range_bound const &) = default;
  range_bound &operator=(range_bound &&) = default;

  /// Is this a finite bound?
  [[nodiscard]] constexpr bool is_limited() const noexcept
  {
    return not std::holds_alternative<no_bound>(m_bound);
  }

  /// Is this boundary an inclusive one?
  [[nodiscard]] constexpr bool is_inclusive() const noexcept
  {
    return std::holds_alternative<inclusive_bound<TYPE>>(m_bound);
  }

  /// Is this boundary an exclusive one?
  [[nodiscard]] constexpr bool is_exclusive() const noexcept
  {
    return std::holds_alternative<exclusive_bound<TYPE>>(m_bound);
  }

  /// Would this bound, as a lower bound, include `value`?
  [[nodiscard]] constexpr bool extends_down_to(TYPE const &value) const
  {
    return std::visit(
      [&value](auto const &bound) noexcept(noexcept(bound.extends_down_to(
        value))) { return bound.extends_down_to(value); },
      m_bound);
  }

  /// Would this bound, as an upper bound, include `value`?
  [[nodiscard]] constexpr bool extends_up_to(TYPE const &value) const
  {
    return std::visit(
      [&value](auto const &bound) noexcept(noexcept(
        bound.extends_up_to(value))) { return bound.extends_up_to(value); },
      m_bound);
  }

  /// Return bound value, or `nullptr` if it's not limited.
  [[nodiscard]] constexpr TYPE const *value() const & noexcept
  {
    return std::visit(
      [](auto const &bound) noexcept {
        using bound_t = std::decay_t<decltype(bound)>;
        if constexpr (std::is_same_v<bound_t, no_bound>)
          return static_cast<TYPE const *>(nullptr);
        else
          return &bound.get();
      },
      m_bound);
  }
};


/// A C++ equivalent to PostgreSQL's range types.
/** You can use this as a client-side representation of a "range" in SQL.
 *
 * PostgreSQL defines several range types, differing in the data type over
 * which they range.  You can also define your own range types.
 *
 * Usually you'll want the server to deal with ranges.  But on occasions where
 * you need to work with them client-side, you may want to use @ref
 * pqxx::range. (In cases where all you do is pass them along to the server
 * though, it's not worth the complexity.  In that case you might as well treat
 * ranges as just strings.)
 *
 * For documentation on PostgreSQL's range types, see:
 * https://www.postgresql.org/docs/current/rangetypes.html
 *
 * The value type `TYPE` must typically be copyable and default-constructible,
 * and support the less-than (`<`) and equals (`==`) comparisons, but there
 * can be rare cases where they need not be.
 *
 * For ranges over text and such, your text values must be encoded in the
 * client encoding.
 */
template<typename TYPE> class range final
{
  // (Putting private section first to work around bug in gcc < 10: see #665.)
private:
  range_bound<TYPE> m_lower, m_upper;

public:
  /// Create a range.
  /** For each of the two bounds, pass a @ref no_bound, @ref inclusive_bound,
   * or
   * @ref exclusive_bound.
   */
  constexpr range(
    range_bound<TYPE> lower, range_bound<TYPE> upper, sl loc = sl::current()) :
          m_lower{lower}, m_upper{upper}
  {
    if (
      lower.is_limited() and upper.is_limited() and
      (*upper.value() < *lower.value()))
      throw range_error{
        std::format(
          "Range's lower bound ({}) is greater than its upper bound ({}).",
          to_string(*lower.value()), to_string(*upper.value())),
        loc};
  }

  /// Create an empty range.
  /** SQL has a separate literal to denote an empty range, but any range which
   * encompasses no values is an empty range.
   */
  constexpr range() noexcept(noexcept(exclusive_bound<TYPE>{TYPE{}})) :
          m_lower{exclusive_bound<TYPE>{TYPE{}}},
          m_upper{exclusive_bound<TYPE>{TYPE{}}}
  {}

  ~range() = default;

  constexpr bool operator==(range const &rhs) const noexcept(
    noexcept(this->lower_bound() == rhs.lower_bound()) and
    noexcept(this->upper_bound() == rhs.upper_bound()) and
    noexcept(this->empty()))
  {
    return (this->lower_bound() == rhs.lower_bound() and
            this->upper_bound() == rhs.upper_bound()) or
           (this->empty() and rhs.empty());
  }

  constexpr bool operator!=(range const &rhs) const
    noexcept(noexcept(*this == rhs))
  {
    return not(*this == rhs);
  }

  range(range const &) = default;
  range(range &&) = default;
  range &operator=(range const &) = default;
  range &operator=(range &&) = default;

  /// Is this range clearly empty?
  /** An empty range encompasses no values.
   *
   * It is possible to "fool" this.  For example, if your range is of an
   * integer type and has exclusive bounds of 0 and 1, it encompasses no values
   * but its `empty()` will return false.  The PostgreSQL implementation, by
   * contrast, will notice that it is empty.  Similar things can happen for
   * floating-point types, but with more subtleties and edge cases.
   */
  [[nodiscard]] constexpr bool empty() const noexcept(
    noexcept(m_lower.is_exclusive()) and noexcept(m_lower.is_limited()) and
    noexcept(*m_lower.value() < *m_upper.value()))
  {
    return (m_lower.is_exclusive() or m_upper.is_exclusive()) and
           m_lower.is_limited() and m_upper.is_limited() and
           not(*m_lower.value() < *m_upper.value());
  }

  /// Does this range encompass `value`?
  [[nodiscard]] constexpr bool contains(TYPE value) const noexcept(
    noexcept(m_lower.extends_down_to(value)) and
    noexcept(m_upper.extends_up_to(value)))
  {
    return m_lower.extends_down_to(value) and m_upper.extends_up_to(value);
  }

  /// Does this range encompass all of `other`?
  /** This function is not particularly smart.  It does not know, for example,
   * that integer ranges `[0,9]` and `[0,10)` contain the same values.
   */
  [[nodiscard]] constexpr bool contains(range<TYPE> const &other) const
    noexcept(noexcept((*this & other) == other))
  {
    return (*this & other) == other;
  }

  [[nodiscard]] constexpr range_bound<TYPE> const &
  lower_bound() const & noexcept
  {
    return m_lower;
  }
  [[nodiscard]] constexpr range_bound<TYPE> const &
  upper_bound() const & noexcept
  {
    return m_upper;
  }

  /// Intersection of two ranges.
  /** Returns a range describing those values which are in both ranges.
   */
  constexpr range operator&(range const &other) const
  {
    range_bound<TYPE> lower{no_bound{}};
    if (not this->lower_bound().is_limited())
      lower = other.lower_bound();
    else if (not other.lower_bound().is_limited())
      lower = this->lower_bound();
    else if (*this->lower_bound().value() < *other.lower_bound().value())
      lower = other.lower_bound();
    else if (*other.lower_bound().value() < *this->lower_bound().value())
      lower = this->lower_bound();
    else if (this->lower_bound().is_exclusive())
      lower = this->lower_bound();
    else
      lower = other.lower_bound();

    range_bound<TYPE> upper{no_bound{}};
    if (not this->upper_bound().is_limited())
      upper = other.upper_bound();
    else if (not other.upper_bound().is_limited())
      upper = this->upper_bound();
    else if (*other.upper_bound().value() < *this->upper_bound().value())
      upper = other.upper_bound();
    else if (*this->upper_bound().value() < *other.upper_bound().value())
      upper = this->upper_bound();
    else if (this->upper_bound().is_exclusive())
      upper = this->upper_bound();
    else
      upper = other.upper_bound();

    if (
      lower.is_limited() and upper.is_limited() and
      (*upper.value() < *lower.value()))
      return {};
    else
      return {lower, upper};
  }

  // NOLINTBEGIN(google-explicit-constructor,hicpp-explicit-conversions)

  /// Convert to another base type.
  template<typename DEST> operator range<DEST>() const
  {
    range_bound<DEST> lower{no_bound{}}, upper{no_bound{}};
    if (lower_bound().is_inclusive())
      lower = inclusive_bound<DEST>{*lower_bound().value()};
    else if (lower_bound().is_exclusive())
      lower = exclusive_bound<DEST>{*lower_bound().value()};

    if (upper_bound().is_inclusive())
      upper = inclusive_bound<DEST>{*upper_bound().value()};
    else if (upper_bound().is_exclusive())
      upper = exclusive_bound<DEST>{*upper_bound().value()};

    return {lower, upper};
  }

  // NOLINTEND(google-explicit-constructor,hicpp-explicit-conversions)
};


/// String conversions for a @ref range type.
/** Parsing assumes an ASCII-safe encoding.  So does conversion to a string,
 * unless you specify the encoding.
 */
template<typename TYPE> struct string_traits<range<TYPE>> final
{
  [[nodiscard]] static std::string_view
  to_buf(std::span<char> buf, range<TYPE> const &value, ctx c = {})
  {
    if (value.empty())
    {
      if (std::cmp_less_equal(std::size(buf), std::size(s_empty)))
        throw conversion_overrun{s_overrun.c_str(), c.loc};
      return s_empty;
    }
    else
    {
      if (std::cmp_less(std::size(buf), size_buffer(value)))
        throw conversion_overrun{s_overrun.c_str(), c.loc};
      std::span<char> tmp{buf};
      // C++26: Use at().
      tmp[0] =
        (static_cast<char>(value.lower_bound().is_inclusive() ? '[' : '('));
      tmp = tmp.subspan(1);
      TYPE const *lower{value.lower_bound().value()};
      if (lower != nullptr)
        tmp = write_bound(tmp, *lower, c);
      if (std::cmp_less(std::size(tmp), 2))
        throw conversion_overrun{s_overrun.c_str(), c.loc};
      // C++26: Use at().
      tmp[0] = ',';
      tmp = tmp.subspan(1);
      TYPE const *upper{value.upper_bound().value()};
      if (upper != nullptr)
        tmp = write_bound(tmp, *upper, c);
      if (std::cmp_less(std::size(tmp), 2))
        throw conversion_overrun{s_overrun.c_str(), c.loc};
      tmp[0] =
        static_cast<char>(value.upper_bound().is_inclusive() ? ']' : ')');
      tmp = tmp.subspan(1);
      return {
        std::data(buf),
        static_cast<std::size_t>(std::data(tmp) - std::data(buf))};
    }
  }

  [[nodiscard]] static inline range<TYPE>
  from_string(std::string_view text, ctx c = {})
  {
    pqxx::internal::refuse_sjis(c.enc, c.loc);
    if (std::size(text) < 3)
      throw pqxx::conversion_error{err_bad_input(text), c.loc};
    switch (text[0])
    {
    case '[':
    case '(': break;

    case 'e':
    case 'E':
      if (
        (std::size(text) != std::size(s_empty)) or
        (text[1] != 'm' and text[1] != 'M') or
        (text[2] != 'p' and text[2] != 'P') or
        (text[3] != 't' and text[3] != 'T') or
        (text[4] != 'y' and text[4] != 'Y'))
        throw pqxx::conversion_error{err_bad_input(text), c.loc};
      return {};
      break;

    default: throw pqxx::conversion_error{err_bad_input(text), c.loc};
    }

    // The field parser uses this to track which field it's parsing, and
    // when not to expect a field separator.
    // clang-tidy rule bug:
    // NOLINTNEXTLINE(misc-const-correctness)
    std::size_t index{0};
    // The last field we expect to see.
    static constexpr std::size_t last{1};

    // Current parsing position.  We skip the opening parenthesis or bracket.
    // clang-tidy rule bug:
    // NOLINTNEXTLINE(misc-const-correctness)
    std::size_t pos{1};

    // The string may leave out either bound to indicate that it's unlimited.
    std::optional<TYPE> lower, upper;
    // We reuse the same field parser we use for composite values and arrays.
    auto const field_parser{
      pqxx::internal::specialize_parse_composite_field<std::optional<TYPE>>(
        c)};
    field_parser(index, text, pos, lower, last, c.loc);
    field_parser(index, text, pos, upper, last, c.loc);

    // We need one more character: the closing parenthesis or bracket.
    if (pos != std::size(text))
      throw pqxx::conversion_error{err_bad_input(text), c.loc};
    char const closing{text[pos - 1]};
    if (closing != ')' and closing != ']')
      throw pqxx::conversion_error{err_bad_input(text), c.loc};

    range_bound<TYPE> lower_bound{no_bound{}}, upper_bound{no_bound{}};
    if (lower)
    {
      bool const left_inc{text[0] == '['};
      if (left_inc)
        lower_bound = inclusive_bound{*lower};
      else
        lower_bound = exclusive_bound{*lower};
    }
    if (upper)
    {
      bool const right_inc{closing == ']'};
      if (right_inc)
        upper_bound = inclusive_bound{*upper};
      else
        upper_bound = exclusive_bound{*upper};
    }

    return {lower_bound, upper_bound};
  }

  [[nodiscard]] static inline constexpr std::size_t
  size_buffer(range<TYPE> const &value) noexcept
  {
    TYPE const *lower{value.lower_bound().value()},
      *upper{value.upper_bound().value()};
    std::size_t const lsz{lower == nullptr ? 0 : size_bound(*lower)},
      usz{upper == nullptr ? 0 : size_bound(*upper)};

    if (value.empty())
      return std::size(s_empty) + 1;
    else
      return 1 + lsz + 1 + usz + 2;
  }

private:
  static constexpr zview s_empty{"empty"_zv};
  static constexpr auto s_overrun{"Not enough space in buffer for range."_zv};

  /// Conservatively estimate buffer size needed for a bound's value.
  static constexpr std::size_t size_bound(TYPE const &bound) noexcept
  {
    if constexpr (pqxx::internal::is_composite_unquoted_safe<TYPE>)
      return pqxx::size_buffer(bound);
    else
      // Opening quote, worst-case text, closing quote.
      return 1 + 2 * pqxx::size_buffer(bound) + 1;
  }

  /// Write a bound's value to the beginning of `buf`.
  /** Quotes and escapes the value where needed, just like a composite field.
   *
   * Requires at least `size_bound(bound)` bytes of space.
   *
   * @return The remainder of `buf`, right after the bound's value.
   */
  static std::span<char>
  write_bound(std::span<char> buf, TYPE const &bound, ctx c)
  {
    if constexpr (pqxx::internal::is_composite_unquoted_safe<TYPE>)
    {
      // No need for quoting or escaping.  Convert it straight into its final
      // place in the buffer.
      return buf.subspan(pqxx::into_buf(buf, bound, c));
    }
    else
    {
      // The bound may need escaping, which means we need an intermediate
      // buffer.  To avoid allocating that at run time, we use the end of the
      // buffer that we have.
      auto const from{
        pqxx::to_buf(buf.last(pqxx::size_buffer(bound)), bound, c)};
      auto const end{std::size(from)};

      // It's _almost_ safe to
      auto const find{
        pqxx::internal::get_escape_finder<'\\', '"'>(c.enc, c.loc)};
      std::size_t here{0};
      // C++26: Use at().
      buf[here++] = '"';

      // Copy the intermediate buffer into the final buffer, but escape using
      // backslashes.  The tricky part here is to handle encodings right.
      std::size_t i{0};
      while (i < end)
      {
        auto next{find(from, i, c.loc)};
        std::memmove(std::data(buf) + here, std::data(from) + i, next - i);
        here += (next - i);
        if (next < end)
        {
          // Either a quote or a backslash.  Escape it.
          buf[here++] = '\\';
          // Copy the escaped character itself.  This is usually an ASCII
          // character, but there's one weird 2-byte alias for the backslash
          // in SJIS-2004.  We convert that one to a backslash right here.
          auto const [character, char_len]{
            pqxx::internal::special_char(from, next)};
          buf[here++] = character;
          next += char_len;
        }
        i = next;
      }

      // C++26: Use at().
      buf[here++] = '"';
      return buf.subspan(here);
    }
  }

  /// Compose error message for invalid range input.
  static std::string err_bad_input(std::string_view text)
  {
    return std::format("Invalid range input: '{}'.", text);
  }
};


/// A range type does not have an innate null value.
template<typename TYPE>
struct nullness<range<TYPE>> final : no_null<range<TYPE>>
{};
} // namespace pqxx
#endif

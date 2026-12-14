#include <memory>
#include <optional>

#include <pqxx/range>
#include <pqxx/time>
#include <pqxx/transaction>

#include "helpers.hxx"

namespace
{
enum colour
{
  red,
  green,
  blue
};
enum class weather : short
{
  hot,
  cold,
  wet
};
enum class many : unsigned long long
{
  bottom = 0,
  top = std::numeric_limits<unsigned long long>::max(),
};
} // namespace

namespace pqxx
{
PQXX_DECLARE_ENUM_CONVERSION(colour);
PQXX_DECLARE_ENUM_CONVERSION(weather);
PQXX_DECLARE_ENUM_CONVERSION(many);
} // namespace pqxx


namespace
{
using namespace std::literals;
using pqxx::operator""_zv;

/// Check that converting `text` to type `TO` throws `conversion_error`.
template<typename TO>
void check_fails(std::string_view text, pqxx::sl loc = pqxx::sl::current())
{
  PQXX_CHECK_THROWS(
    std::ignore = pqxx::from_string<TO>(text), pqxx::conversion_error,
    std::format(
      "Did not get expected failure converting '{}' to {}.", text,
      pqxx::name_type<TO>()),
    loc);
}


void test_strconv_bool(pqxx::test::context &)
{
  PQXX_CHECK_EQUAL(pqxx::to_string(false), "false");
  PQXX_CHECK_EQUAL(pqxx::to_string(true), "true");

  // NOLINTBEGIN(readability-simplify-boolean-expr)
  static_assert(pqxx::from_string<bool>("f") == false);
  static_assert(pqxx::from_string<bool>("false") == false);
  static_assert(pqxx::from_string<bool>("0") == false);
  static_assert(pqxx::from_string<bool>("t") == true);
  static_assert(pqxx::from_string<bool>("true") == true);
  static_assert(pqxx::from_string<bool>("1") == true);
  // NOLINTEND(readability-simplify-boolean-expr)

  // C++26: Test error cases at compile time.
  static constexpr std::string_view bad_strings[]{
    "",   "T",  "F",  "True", "False", "TRUE",  "FALSE",
    "00", "01", "11", "tt",   "ff",    "trues", "falses"};
  for (auto const bad : bad_strings) check_fails<bool>(bad);

  // Nasty little corner case: to_buf() for bool will return a view on a
  // string constant, and not use the buffer you give it.  But into_buf() will
  // copy that into the buffer, and this requires a separate overrun check.
  std::array<char, 3> small_buf{};
  PQXX_CHECK_THROWS(
    std::ignore = pqxx::into_buf(small_buf, true), pqxx::conversion_overrun);
}


void test_strconv_enum(pqxx::test::context &)
{
  PQXX_CHECK_EQUAL(pqxx::to_string(red), "0");
  PQXX_CHECK_EQUAL(pqxx::to_string(green), "1");
  PQXX_CHECK_EQUAL(pqxx::to_string(blue), "2");
  static_assert(pqxx::to_string(red) == "0");
  static_assert(pqxx::to_string(green) == "1");
  static_assert(pqxx::to_string(blue) == "2");

  colour col{};
  pqxx::from_string("2", col);
  PQXX_CHECK_EQUAL(col, blue);
  static_assert(pqxx::from_string<colour>("2") == blue);
}


void test_strconv_class_enum(pqxx::test::context &)
{
  PQXX_CHECK_EQUAL(pqxx::to_string(weather::hot), "0");
  PQXX_CHECK_EQUAL(pqxx::to_string(weather::wet), "2");

  weather w{};
  pqxx::from_string("2", w);
  PQXX_CHECK_EQUAL(w, weather::wet);
  static_assert(pqxx::from_string<weather>("2") == weather::wet);

  PQXX_CHECK_EQUAL(pqxx::to_string(many::bottom), "0");
  static_assert(pqxx::to_string(many::bottom) == "0");
  PQXX_CHECK_EQUAL(
    pqxx::to_string(many::top),
    pqxx::to_string(std::numeric_limits<unsigned long long>::max()));
  static_assert(
    pqxx::to_string(many::top) ==
    pqxx::to_string(std::numeric_limits<unsigned long long>::max()));

  pqxx::connection cx;
  pqxx::work tx{cx};
  std::tuple<weather> out;
  tx.exec("SELECT 0").one_row().to(out);
  PQXX_CHECK_EQUAL(std::get<0>(out), weather::hot);
}


void test_strconv_optional(pqxx::test::context &)
{
  PQXX_CHECK_THROWS(
    pqxx::to_string(std::optional<int>{}), pqxx::conversion_error);
  PQXX_CHECK_EQUAL(
    pqxx::to_string(std::optional<int>{std::in_place, 10}), "10");
  PQXX_CHECK_EQUAL(
    pqxx::to_string(std::optional<int>{std::in_place, -10000}), "-10000");

  static_assert(
    pqxx::to_string(std::optional<int>{std::in_place, 10}) == "10");
  static_assert(
    pqxx::to_string(std::optional<int>{std::in_place, -10000}) == "-10000");
}


void test_strconv_smart_pointer(pqxx::test::context &)
{
  // C++26: Test error case at compile time.
  PQXX_CHECK_THROWS(
    pqxx::to_string(std::unique_ptr<int>{}), pqxx::conversion_error);
  PQXX_CHECK_EQUAL(pqxx::to_string(std::make_unique<int>(10)), "10");
  PQXX_CHECK_EQUAL(pqxx::to_string(std::make_unique<int>(-10000)), "-10000");

  PQXX_CHECK_THROWS(
    pqxx::to_string(std::shared_ptr<int>{}), pqxx::conversion_error);
  PQXX_CHECK_EQUAL(pqxx::to_string(std::make_shared<int>(10)), "10");
  PQXX_CHECK_EQUAL(pqxx::to_string(std::make_shared<int>(-10000)), "-10000");
}


// Cast a char to an unsigned int.
constexpr unsigned char_as_unsigned(char n)
{
  return static_cast<unsigned char>(n);
}


// Hash a std::size_t into a char.
constexpr char hash_index(std::size_t index)
{
  return static_cast<char>(
    static_cast<unsigned char>((index ^ 37) + (index >> 5)));
}


/// Estimate number of bytes needed for `value`'s string representation.
/** This is the generic implementation.
 *
 * All we really need to know for the purpose of our test is:
 *
 * 1. Will `into_buf()` overflow a zero-byte buffer?
 * 2. Will `into_buf()` overflow a one-byte buffer?
 *
 * We can't just use `pqxx::size_buffer()` because it's designed to give a
 * pessimistic estimate.  Also, we're trying to test the string conversions, so
 * we'd like to avoid circular logic where we can.
 */
template<typename T> constexpr std::size_t needs_bytes(T const &value)
{
  // This is the generic implementation, because it works for all types we
  // support, but it's kind of circular reasoning.  Might still catch a bug
  // though.
  return std::size(
    pqxx::to_string(
      value, pqxx::conversion_context{pqxx::encoding_group::ascii_safe}));
}


/// Specialisation for some types we know `std::format()` can handle.
/** There can be differences of opinion on how long the text representation of
 * a floating-point number should be.  But not ones that will affect our test.
 */
template<typename T>
  requires(std::is_arithmetic_v<T>)
std::size_t needs_bytes(T const &value)
{
  // Implementation using standard formatting library as an authority.
  return std::formatted_size("{}", value);
}


/// Local, `constexpr`, best-effort variant of `name_type()`.
/** Used for composing test failure messages.
 */
template<typename T>
[[nodiscard]] inline constexpr std::string_view guess_type_name()
{
#if defined(PQXX_HAVE_TYPE_DISPLAY)
  // We know that we can easily get the name at compile time.
  return pqxx::name_type<T>();
#else
  if (std::is_constant_evaluated())
  {
    // There's no _reliable_ way to get the type's name.  We may still be
    // able to get it from name_type(), but there's no easy way to find out
    // whether we can.
    //
    // Luckily, at compile time, the feedback on test failures tends to be
    // pretty generous with the details.
    return "<unknown type>";
  }
  else
  {
    return pqxx::name_type<T>();
  }
#endif
}

// Extra-thorough test for to_buf() & into_buf() on a given type.
template<typename T>
constexpr bool check_write(
  T const &value, std::string_view expected,
  pqxx::sl loc = pqxx::sl::current())
{
  std::string_view const name{guess_type_name<T>()};
  std::array<char, 1000> buf{};
  for (auto i{0u}; i < std::size(buf); ++i) buf.at(i) = hash_index(i);

  pqxx::conversion_context const c{pqxx::encoding_group::ascii_safe};

  // Test to_buf().
  std::string_view const out{pqxx::to_buf(buf, value, c)};
  PQXX_CHECK_EQUAL(std::size(out), std::size(expected), name, loc);

  auto const sz{std::size(out)};
  PQXX_CHECK_LESS_EQUAL(
    sz, pqxx::string_traits<T>::size_buffer(value), name, loc);
  PQXX_CHECK_LESS(sz, std::size(buf), name, loc);

  PQXX_CHECK_EQUAL(out, expected, name, loc);
  if (sz > 0)
    PQXX_CHECK_NOT_EQUAL(char_as_unsigned(out.at(sz - 1)), 0u, name, loc);

  // Test into_buf().
  for (auto i{0u}; i < std::size(buf); ++i) buf.at(i) = hash_index(i);
  std::size_t const end{pqxx::into_buf(buf, value, c)};
  PQXX_CHECK_LESS_EQUAL(end, std::size(buf), name, loc);
  PQXX_CHECK_LESS_EQUAL(
    end, pqxx::string_traits<T>::size_buffer(value), name, loc);
  PQXX_CHECK_EQUAL(
    (std::string_view{std::data(buf), end}), expected, name, loc);

  // Check overrun reporting.  Can't do this at compile time because the
  // generic implementation of needs_bytes() relies on non-constexpr
  // std::formatted_size().
  if (not std::is_constant_evaluated())
  {
    std::size_t const bytes_needed{needs_bytes(value)};
    if (bytes_needed > 0u)
    {
      std::array<char, 2> small{'x', 'y'};
      std::span<char> const smallspan{small};
      PQXX_CHECK_THROWS(
        std::ignore = pqxx::into_buf(smallspan.first<0>(), value, c),
        pqxx::conversion_overrun);
      PQXX_CHECK(small[0] == 'x');
      PQXX_CHECK(small[1] == 'y');
      if (bytes_needed > 1u)
      {
        PQXX_CHECK_THROWS(
          std::ignore = pqxx::into_buf(smallspan.first<1>(), value, c),
          pqxx::conversion_overrun);
        PQXX_CHECK(small[1] == 'y');
      }
    }
  }

  if constexpr (pqxx::has_null<T>())
  {
    auto const a_null{pqxx::make_null<T>()};
    PQXX_CHECK(pqxx::is_null(a_null));
    if (not std::is_constant_evaluated())
      PQXX_CHECK_THROWS(pqxx::to_string(a_null), pqxx::conversion_error);
  }

  return true;
}


void test_to_buf_into_buf(pqxx::test::context &tctx)
{
  check_write(false, "false");
  check_write(true, "true");
  static_assert(check_write(false, "false"));
  static_assert(check_write(true, "true"));

  check_write(short{0}, "0");
  check_write(short{1}, "1");
  check_write(short{10}, "10");
  check_write(short{99}, "99");
  check_write(short{100}, "100");
  check_write(short{999}, "999");
  check_write(short{1000}, "1000");
  check_write(short{9999}, "9999");
  check_write(short{10000}, "10000");
  check_write(short{32767}, "32767");
  check_write(short{-1}, "-1");
  check_write(short{-10}, "-10");
  check_write(short{-99}, "-99");
  check_write(short{-100}, "-100");
  check_write(short{-999}, "-999");
  check_write(short{-1000}, "-1000");
  check_write(short{-9999}, "-9999");
  check_write(short{-10000}, "-10000");
  check_write(short{-32767}, "-32767");
  check_write(short{-32768}, "-32768");

  static_assert(check_write(short{0}, "0"));
  static_assert(check_write(short{1}, "1"));
  static_assert(check_write(short{10}, "10"));
  static_assert(check_write(short{99}, "99"));
  static_assert(check_write(short{100}, "100"));
  static_assert(check_write(short{999}, "999"));
  static_assert(check_write(short{1000}, "1000"));
  static_assert(check_write(short{9999}, "9999"));
  static_assert(check_write(short{10000}, "10000"));
  static_assert(check_write(short{32767}, "32767"));
  static_assert(check_write(short{-1}, "-1"));
  static_assert(check_write(short{-10}, "-10"));
  static_assert(check_write(short{-99}, "-99"));
  static_assert(check_write(short{-100}, "-100"));
  static_assert(check_write(short{-999}, "-999"));
  static_assert(check_write(short{-1000}, "-1000"));
  static_assert(check_write(short{-9999}, "-9999"));
  static_assert(check_write(short{-10000}, "-10000"));
  static_assert(check_write(short{-32767}, "-32767"));
  static_assert(check_write(short{-32768}, "-32768"));

  check_write(static_cast<unsigned short>(0), "0");
  check_write(static_cast<unsigned short>(1), "1");
  check_write(static_cast<unsigned short>(9), "9");
  check_write(static_cast<unsigned short>(10), "10");
  check_write(static_cast<unsigned short>(99), "99");
  check_write(static_cast<unsigned short>(32767), "32767");
  check_write(static_cast<unsigned short>(32768), "32768");
  check_write(static_cast<unsigned short>(65535), "65535");

  check_write(0, "0");
  check_write(1, "1");
  check_write(9, "9");
  check_write(10, "10");
  check_write(99, "99");
  check_write(2147483647, "2147483647");
  check_write(-1, "-1");
  check_write(-9, "-9");
  check_write(-10, "-10");
  check_write(-99, "-99");
  check_write(-2147483647, "-2147483647");
  check_write(-2147483648, "-2147483648");

  static_assert(check_write(0, "0"));
  static_assert(check_write(1, "1"));
  static_assert(check_write(9, "9"));
  static_assert(check_write(10, "10"));
  static_assert(check_write(99, "99"));
  static_assert(check_write(2147483647, "2147483647"));
  static_assert(check_write(-1, "-1"));
  static_assert(check_write(-9, "-9"));
  static_assert(check_write(-10, "-10"));
  static_assert(check_write(-99, "-99"));
  static_assert(check_write(-2147483647, "-2147483647"));
  static_assert(check_write(-2147483648, "-2147483648"));

  check_write(0u, "0");
  check_write(1u, "1");
  check_write(2147483647u, "2147483647");
  check_write(4294967296u, "4294967296");

  static_assert(check_write(0u, "0"));
  static_assert(check_write(1u, "1"));
  static_assert(check_write(2147483647u, "2147483647"));
  static_assert(check_write(4294967296u, "4294967296"));

  check_write(0L, "0");
  check_write(1L, "1");
  check_write(100000L, "100000");
  check_write(2147483647L, "2147483647");
  check_write(-1L, "-1");
  check_write(-2147483647L, "-2147483647");
  check_write(-2147483648L, "-2147483648");

  static_assert(check_write(0L, "0"));
  static_assert(check_write(1L, "1"));
  static_assert(check_write(100000L, "100000"));
  static_assert(check_write(2147483647L, "2147483647"));
  static_assert(check_write(-1L, "-1"));
  static_assert(check_write(-2147483647L, "-2147483647"));
  static_assert(check_write(-2147483648L, "-2147483648"));

  check_write(0uL, "0");
  check_write(1uL, "1");
  check_write(2147483647uL, "2147483647");
  check_write(4294967296uL, "4294967296");

  static_assert(check_write(0uL, "0"));
  static_assert(check_write(1uL, "1"));
  static_assert(check_write(2147483647uL, "2147483647"));
  static_assert(check_write(4294967296uL, "4294967296"));

  check_write(0LL, "0");
  check_write(1LL, "1");
  check_write(100000LL, "100000");
  check_write(2147483647LL, "2147483647");
  check_write(-1LL, "-1");
  check_write(-2147483647LL, "-2147483647");
  check_write(-2147483648LL, "-2147483648");

  static_assert(check_write(0LL, "0"));
  static_assert(check_write(1LL, "1"));
  static_assert(check_write(100000LL, "100000"));
  static_assert(check_write(2147483647LL, "2147483647"));
  static_assert(check_write(-1LL, "-1"));
  static_assert(check_write(-2147483647LL, "-2147483647"));
  static_assert(check_write(-2147483648LL, "-2147483648"));

  check_write(0ULL, "0");
  check_write(1ULL, "1");
  check_write(2147483647ULL, "2147483647");
  check_write(4294967296ULL, "4294967296");

  static_assert(check_write(0ULL, "0"));
  static_assert(check_write(1ULL, "1"));
  static_assert(check_write(2147483647ULL, "2147483647"));
  static_assert(check_write(4294967296ULL, "4294967296"));

  check_write(0.0f, "0");
  check_write(0.125f, "0.125");
  check_write(1.0f, "1");
  check_write(10000.0f, "10000");
  check_write(-0.0f, "-0");
  check_write(-0.125f, "-0.125");
  check_write(-1.0f, "-1");
  check_write(-10000.0f, "-10000");

  check_write(0.0, "0");
  check_write(0.125, "0.125");
  check_write(1.0, "1");
  check_write(10000.0, "10000");
  check_write(-0.0, "-0");
  check_write(-0.125, "-0.125");
  check_write(-1.0, "-1");
  check_write(-10000.0, "-10000");

  check_write(0.0L, "0");
  check_write(0.125L, "0.125");
  check_write(1.0L, "1");
  check_write(10000.0L, "10000");
  check_write(-0.0L, "-0");
  check_write(-0.125L, "-0.125");
  check_write(-1.0L, "-1");
  check_write(-10000.0L, "-10000");

  check_write(std::optional<int>{37}, "37");
  static_assert(check_write(std::optional<int>{37}, "37"));

  check_write(std::variant<int, unsigned long>{482}, "482");
  check_write(std::variant<int, unsigned long>{777UL}, "777");
  static_assert(check_write(std::variant<int, unsigned long>{482}, "482"));
  static_assert(check_write(std::variant<int, unsigned long>{777UL}, "777"));

  check_write(static_cast<char const *>(""), "");
  check_write(static_cast<char const *>("Hello"), "Hello");
  static_assert(check_write(static_cast<char const *>(""), ""));
  static_assert(check_write(static_cast<char const *>("Hello"), "Hello"));

  std::array<char, 10> chars{};
  chars.at(0) = '\0';
  for (auto i{1u}; i < std::size(chars); ++i) chars.at(i) = 'x';
  check_write(std::data(chars), "");

  chars.at(0) = 'n';
  chars.at(1) = '\0';
  check_write(std::data(chars), "n");

  check_write("World", "World");
  check_write("", "");

  check_write(""s, "");
  check_write("Blah"s, "Blah");
  std::string const randstr{tctx.make_name("x")};
  check_write(randstr, randstr);

  check_write(""sv, "");
  // NOLINTNEXTLINE(bugprone-string-constructor)
  check_write(std::string_view{"abc", 0u}, "");
  check_write("view"sv, "view");
  check_write(std::string_view{"viewport", 4u}, "view");
  check_write(std::string_view{randstr}, randstr);

  check_write(""_zv, "");
  check_write("foo"_zv, "foo");
  check_write(pqxx::zview{randstr}, randstr);

  check_write(std::make_unique<std::string>("Boogie"), "Boogie");
  check_write(std::make_shared<std::string>("Woogie"), "Woogie");
  check_write(std::make_shared<std::string>(randstr), randstr);

  check_write(std::vector<int>{}, "{}");
  check_write(std::array<int, 3>{10, 9, 8}, "{10,9,8}");
  check_write(std::vector<int>{3, 2, 1}, "{3,2,1}");
  check_write(std::vector<std::string>{}, "{}");

  // TODO: Use raw strings once Visual Studio copes with backslashes there.

  // NOLINTBEGIN(modernize-raw-string-literal)
  check_write(std::vector<std::string>{"eins", "zwo"}, "{\"eins\",\"zwo\"}");
  check_write(std::vector<std::string>{"x,y", "z"}, "{\"x,y\",\"z\"}");
  // NOLINTEND(modernize-raw-string-literal)
  check_write(std::list<std::string_view>{"foo"}, "{\"foo\"}");

  check_write(
    std::chrono::year_month_day{
      std::chrono::year{2025}, std::chrono::month{03}, std::chrono::day{01}},
    "2025-03-01");

  check_write(
    pqxx::range<int>{
      pqxx::inclusive_bound<int>{9}, pqxx::inclusive_bound<int>{17}},
    "[9,17]");
  check_write(
    pqxx::range<int>{
      pqxx::exclusive_bound<int>{0}, pqxx::exclusive_bound<int>{10}},
    "(0,10)");
  check_write(pqxx::range<int>{pqxx::no_bound{}, pqxx::no_bound{}}, "(,)");

  check_write(std::vector<std::byte>{}, "\\x");
  check_write(std::vector<std::byte>{std::byte{0x61}}, "\\x61");
  check_write(
    std::array<std::byte, 2>{std::byte{'a'}, std::byte{'b'}}, "\\x6162");
}


void test_to_buf_multi(pqxx::test::context &)
{
  std::vector<char> buf{};
  buf.resize(50);
  auto strings{pqxx::to_buf_multi(buf, "foo", -1025, "bar", 3ul, "zarg")};
  PQXX_CHECK_EQUAL(std::size(strings), 5u);
  PQXX_CHECK_EQUAL(strings.at(0), "foo");
  PQXX_CHECK_EQUAL(strings.at(1), "-1025");
  PQXX_CHECK_EQUAL(strings.at(2), "bar");
  PQXX_CHECK_EQUAL(strings.at(3), "3");
  PQXX_CHECK_EQUAL(strings.at(4), "zarg");

  // The strings start right at the beginning of buf.
  PQXX_CHECK(std::data(strings.at(0)) == std::data(buf));

  // The strings are packed tightly together.
  for (std::size_t i{1}; i < std::size(strings); ++i)
    PQXX_CHECK(
      std::data(strings.at(i)) ==
      std::data(strings.at(i - 1)) + std::size(strings.at(i - 1)));

  // Compare to the version that takes a conversion_context.
  std::vector<char> buf2{};
  buf2.resize(50);
  auto strings2{pqxx::to_buf_multi(
    pqxx::conversion_context{}, buf2, "foo", -1025, "bar", 3ul, "zarg")};
  PQXX_CHECK_EQUAL(std::size(strings2), std::size(strings));
  PQXX_CHECK_EQUAL(strings2.at(0), strings.at(0));
  PQXX_CHECK_EQUAL(strings2.at(1), strings.at(1));
  PQXX_CHECK_EQUAL(strings2.at(2), strings.at(2));
  PQXX_CHECK_EQUAL(strings2.at(3), strings.at(3));
  PQXX_CHECK_EQUAL(strings2.at(4), strings.at(4));
}


template<std::floating_point T> void check_float(T value)
{
  PQXX_CHECK_BOUNDS(
    pqxx::from_string<T>(pqxx::to_string(value)), value - 0.001,
    value + 0.001);
}


void test_to_buf_float(pqxx::test::context &tctx)
{
  check_float(tctx.make_float_num<float>());
  check_float(tctx.make_float_num<double>());
  check_float(tctx.make_float_num<long double>());
}


template<typename T> void check_string(T const &value)
{
  PQXX_CHECK_EQUAL(pqxx::to_string(value), value);
  PQXX_CHECK_EQUAL(pqxx::from_string<T>(value), value);
}


void test_string_to_string(pqxx::test::context &tctx)
{
  auto const str{tctx.make_name("str")};

  PQXX_CHECK_EQUAL(pqxx::to_string<std::string>(str), str);
  PQXX_CHECK_EQUAL(pqxx::from_string<std::string>(str), str);

  PQXX_CHECK_EQUAL(pqxx::to_string<std::string_view>(str), str);
  PQXX_CHECK_EQUAL(pqxx::from_string<std::string_view>(str), str);

  PQXX_CHECK_EQUAL(pqxx::to_string<pqxx::zview>(str), str);
}


void test_from_string_rejects_bad_inputs(pqxx::test::context &)
{
  check_fails<int>("");
  check_fails<int>("n");
  check_fails<int>("0n");
  check_fails<int>("0x3");
  check_fails<int>("10l");

  check_fails<double>("");
  check_fails<double>("0.0.0");
  check_fails<double>("n");
  check_fails<double>("0,1");
  check_fails<double>("3.141f");
  check_fails<double>("-");
  check_fails<double>("--0");
}


void test_conversion_context_is_swappable(pqxx::test::context &)
{
  pqxx::sl const loc1{pqxx::sl::current()};
  pqxx::encoding_group const enc1{pqxx::encoding_group::ascii_safe};
  pqxx::conversion_context c1{enc1, loc1};
  pqxx::sl const loc2{pqxx::sl::current()};
  pqxx::encoding_group const enc2{pqxx::encoding_group::gb18030};
  pqxx::conversion_context c2{enc2, loc2};

  PQXX_CHECK_NOT_EQUAL(loc2.line(), loc1.line());

  PQXX_CHECK_EQUAL(c1.loc.line(), loc1.line());
  PQXX_CHECK_EQUAL(static_cast<int>(c1.enc), static_cast<int>(enc1));
  PQXX_CHECK_EQUAL(c2.loc.line(), loc2.line());
  PQXX_CHECK_EQUAL(static_cast<int>(c2.enc), static_cast<int>(enc2));

  std::swap(c1, c2);

  PQXX_CHECK_EQUAL(c1.loc.line(), loc2.line());
  PQXX_CHECK_EQUAL(static_cast<int>(c1.enc), static_cast<int>(enc2));

  PQXX_CHECK_EQUAL(c2.loc.line(), loc1.line());
  PQXX_CHECK_EQUAL(static_cast<int>(c2.enc), static_cast<int>(enc1));
}


// The from_string() function is a bit of a special case: we have a separate
// compile-time implementation because std::from_chars() isn't constexpr
// until C++23.  So, test the constexpr version separately.
//
// C++23: Do more of these tests only at compile time.
// C++26: Test the error cases only at compile time as well.
static_assert(pqxx::from_string<unsigned>("0") == 0);
static_assert(pqxx::from_string<unsigned>("1") == 1);
static_assert(pqxx::from_string<int>("0") == 0);
static_assert(pqxx::from_string<int>("1") == 1);
static_assert(pqxx::from_string<int>("-1") == -1);
static_assert(pqxx::from_string<int>("2") == 2);
static_assert(pqxx::from_string<int>("-2") == -2);
static_assert(pqxx::from_string<unsigned>("1") == 1);
static_assert(pqxx::from_string<unsigned>("2") == 2);

static_assert(
  ((std::numeric_limits<short>::max)() < 32767) or
  (pqxx::from_string<short>("32767") == 32767));
static_assert(
  (std::numeric_limits<short>::lowest() > -32767) or
  (pqxx::from_string<short>("-32767") == -32767));
static_assert(
  (std::numeric_limits<short>::lowest() > -32768) or
  (pqxx::from_string<short>("-32768") == -32768));
static_assert(
  ((std::numeric_limits<unsigned short>::max)() < 65535) or
  (pqxx::from_string<unsigned short>("65535") == 65535));


PQXX_REGISTER_TEST(test_strconv_bool);
PQXX_REGISTER_TEST(test_strconv_enum);
PQXX_REGISTER_TEST(test_strconv_class_enum);
PQXX_REGISTER_TEST(test_strconv_optional);
PQXX_REGISTER_TEST(test_strconv_smart_pointer);
PQXX_REGISTER_TEST(test_to_buf_into_buf);
PQXX_REGISTER_TEST(test_to_buf_multi);
PQXX_REGISTER_TEST(test_to_buf_float);
PQXX_REGISTER_TEST(test_string_to_string);
PQXX_REGISTER_TEST(test_from_string_rejects_bad_inputs);
PQXX_REGISTER_TEST(test_conversion_context_is_swappable);
} // namespace

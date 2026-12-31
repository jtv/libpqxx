/* Various utility definitions for libpqxx.
 *
 * DO NOT INCLUDE THIS FILE DIRECTLY; include pqxx/util instead.
 *
 * Copyright (c) 2000-2026, Jeroen T. Vermeulen.
 *
 * See COPYING for copyright license.  If you did not receive a file called
 * COPYING with this source code, please notify the distributor of this
 * mistake, or contact the author.
 */
#ifndef PQXX_UTIL_HXX
#define PQXX_UTIL_HXX

#if !defined(PQXX_HEADER_PRE)
#  error "Include libpqxx headers as <pqxx/header>, not <pqxx/header.hxx>."
#endif

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <iterator>
#include <limits>
#include <list>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

#include "pqxx/except.hxx"
#include "pqxx/types.hxx"
#include "pqxx/version.hxx"
#include "pqxx/zview.hxx"


/// The home of all libpqxx classes, functions, templates, etc.
namespace pqxx
{} // namespace pqxx


// C++23: Retire wrapper.
// PQXX_UNREACHABLE: equivalent to `std::unreachable()` if available.
#if defined(__cpp_lib_unreachable) && __cpp_lib_unreachable
#  define PQXX_UNREACHABLE std::unreachable()
#else
#  define PQXX_UNREACHABLE [[unlikely]] while (false)
#endif


/// Private namespace for libpqxx's internal use; do not access.
/** This namespace hides definitions internal to libpqxx.  These are not
 * supposed to be used by client programs, and they may change at any time
 * without notice.
 *
 * Conversely, if you find something in this namespace tremendously useful, by
 * all means do lodge a request for its publication.
 *
 * @warning Here be dragons!
 */
namespace pqxx::internal
{} // namespace pqxx::internal


namespace pqxx
{
using namespace std::literals;


/// Cast a numeric value to another type, or throw if it underflows/overflows.
/** Both types must be arithmetic types, and they must either be both integral
 * or both floating-point types.
 */
template<typename TO, typename FROM>
inline TO
check_cast(FROM value, std::string_view description, sl loc = sl::current())
  requires(
    std::is_arithmetic_v<FROM> and std::is_arithmetic_v<TO> and
    (std::is_integral_v<FROM> == std::is_integral_v<TO>))
{
  // The rest of this code won't quite work for bool, but bool is trivially
  // convertible to other arithmetic types as far as I can see.
  if constexpr (std::is_same_v<FROM, bool>)
    return static_cast<TO>(value);

  using to_limits = std::numeric_limits<TO>;

  if constexpr (std::is_integral_v<FROM>)
  {
    // Integral value.  These are simple, but only thanks to the standard
    // library's safe comparison functions.
    if (std::cmp_less(value, to_limits::lowest()))
      throw range_error{
        std::format(
          "Underflow casting {} from {} to {}: {}", value, name_type<FROM>(),
          name_type<TO>(), description),
        loc};
    if (std::cmp_greater(value, (to_limits::max)()))
      throw range_error{
        std::format(
          "Overflow casting {} from {} to {}: {}", value, name_type<FROM>(),
          name_type<TO>(), description),
        loc};
  }
  else if (std::isinf(value))
  {
    // Floating-point infinities.  These will always exceed TO's upper or lower
    // limit, but that's fine; they will translate directly to a TO infinity.
  }
  else
  {
    // NaN, or a regular floating-point value.  A NaN will never be less than
    // or greater than any value, such as TO's upper/lower bounds.
    if (value < to_limits::lowest())
      throw range_error{
        std::format(
          "Underflow casting {} from {} to {}: {}", value, name_type<FROM>(),
          name_type<TO>(), description),
        loc};
    if (value > (to_limits::max)())
      throw range_error{
        std::format(
          "Overflow casting {} from {} to {}: {}", value, name_type<FROM>(),
          name_type<TO>(), description),
        loc};
  }

  return static_cast<TO>(value);
}


// libpq17: No longer useful as libpq 17+ is always thread-safe.
/// Descriptor of library's thread-safety model.
/** This describes what the library knows about various risks to thread-safety.
 */
struct PQXX_LIBEXPORT thread_safety_model final
{
  /// A human-readable description of any thread-safety issues.
  std::string description;

  /// Is the underlying libpq build thread-safe?
  bool safe_libpq = false;

  /// Is Kerberos thread-safe?
  /** @warning Is currently always `false`.
   *
   * If your application uses Kerberos, all accesses to libpqxx or Kerberos
   * must be serialized.  Confine their use to a single thread, or protect it
   * with a global lock.
   */
  bool safe_kerberos = false;
};


/// Describe thread safety available in this build.
[[nodiscard]] PQXX_LIBEXPORT thread_safety_model describe_thread_safety();


/// Custom `std::char_trast` if the compiler does not provide one.
/** Needed for strings of bytes if the standard library lacks a generic
 * implementation or a specialisation for `std::byte`.  They aren't strictly
 * required to provide either, and libc++ 19 removed its generic
 * implementation.
 *
 * @deprecated Because of these complications, and because standard strings
 * aren't really suited to binary data, you should use @ref pqxx::bytes or
 * @ref pqxx::bytes_view instead.  This type will be removed.
 */
struct byte_char_traits final : std::char_traits<char>
{
  using char_type = std::byte;

  static void assign(std::byte &a, const std::byte &b) noexcept { a = b; }
  static bool eq(std::byte a, std::byte b) { return a == b; }
  static bool lt(std::byte a, std::byte b) { return a < b; }

  static int compare(const std::byte *a, const std::byte *b, std::size_t size)
  {
    return std::memcmp(a, b, size);
  }

  /// Deliberately undefined: "guess" the length of an array of bytes.
  /* This would be nonsense: we can't determine the length of a random sequence
   * of bytes.  There is no terminating zero like there is for C strings.
   *
   * But `std::char_traits` requires us to provide this function, so we
   * declare it without defining it.
   */
  static size_t length(const std::byte *data);

  static const std::byte *
  find(const std::byte *data, std::size_t size, const std::byte &value)
  {
    return static_cast<const std::byte *>(
      std::memchr(data, static_cast<int>(value), size));
  }

  PQXX_RETURNS_NONNULL static std::byte *
  move(std::byte *dest, const std::byte *src, std::size_t size)
  {
    return static_cast<std::byte *>(std::memmove(dest, src, size));
  }

  PQXX_RETURNS_NONNULL static std::byte *
  copy(std::byte *dest, const std::byte *src, std::size_t size)
  {
    return static_cast<std::byte *>(std::memcpy(dest, src, size));
  }

  PQXX_RETURNS_NONNULL static std::byte *
  assign(std::byte *dest, std::size_t size, std::byte value)
  {
    return static_cast<std::byte *>(
      std::memset(dest, static_cast<int>(value), size));
  }

  /// Declared but not defined: makes no sense for binary data.
  static int_type not_eof(int_type value);

  static std::byte to_char_type(int_type value) { return std::byte(value); }

  static int_type to_int_type(std::byte value) { return int_type(value); }

  static bool eq_int_type(int_type a, int_type b) { return a == b; }

  /// Declared but not defined: makes no sense for binary data.
  static int_type eof();
};

// Suppress warnings from potentially using a deprecated generic
// std::char_traits.
// Necessary for libc++ 18.
#include "pqxx/internal/ignore-deprecated-pre.hxx"

/// Type alias for a container containing bytes.
using bytes = std::vector<std::byte>;

#include "pqxx/internal/ignore-deprecated-post.hxx"


/// Cast binary data to a type that libpqxx will recognise as binary.
/** There are many different formats for storing binary data in memory.  You
 * may have yours as a `std::string`, or a `std::vector<uchar_t>`, or one of
 * many other types.
 *
 * For libpqxx to recognise your data as binary, we recommend using a
 * `pqxx::bytes`, or a `pqxx::bytes_view`; but any contiguous block of
 * `std::byte` should do.
 *
 * Use `binary_cast` as a convenience helper to cast your data as a
 * `pqxx::bytes_view`.
 *
 * @warning You must keep the storage holding the actual data alive for as
 * long as you might use this function's return value.
 */
template<potential_binary TYPE> inline bytes_view binary_cast(TYPE const &data)
{
  using item_t = value_type<TYPE>;
  return std::as_bytes(
    std::span<item_t const>{std::data(data), std::size(data)});
}


/// Construct a type that libpqxx will recognise as binary.
/** Takes a data pointer and a size, without being too strict about their
 * types, and constructs a `pqxx::bytes_view` pointing to the same data.
 *
 * This makes it a little easier to turn binary data, in whatever form you
 * happen to have it, into binary data as libpqxx understands it.
 */
template<char_sized CHAR, typename SIZE>
bytes_view binary_cast(CHAR const *data, SIZE size)
{
  return binary_cast(
    std::span<CHAR const>{data, check_cast<std::size_t>(size, "binary size")});
}


/// The "null" oid.
constexpr oid oid_none{0};


/// Ignore an unused item.
/** This should no longer be needed.  In modern C++, use `[[maybe_unused]]`,
 * `std::ignore`, and/or the "`_`" (underscore) variable.
 */
template<typename... T>
[[maybe_unused, deprecated("Use [[maybe_unused]], std::ignore, etc.")]]
inline constexpr void ignore_unused(T &&...) noexcept
{}


// clang-tidy rule bug:
// NOLINTBEGIN(
//    cppcoreguidelines-pro-bounds-array-to-pointer-decay,
//    hicpp-no-array-decay
// )

/// Does string `haystack` contain `needle`?
/** This is a wrapper for C++23 `haystack.contains(needle)`.  It will
 * disappear when libpqxx requires C++23 or better.
 */
template<typename HAYSTACK, typename NEEDLE>
inline bool str_contains(HAYSTACK const &haystack, NEEDLE const &needle)
  requires(
    std::same_as<HAYSTACK, std::string> or
    std::same_as<HAYSTACK, std::string_view>)
{
  // C++23: Replace with `haystack.contains(needle)`.  Retire wrapper.
  return haystack.find(needle) != HAYSTACK::npos;
}
// NOLINTEND(
//    cppcoreguidelines-pro-bounds-array-to-pointer-decay,
//    hicpp-no-array-decay
// )


/// Concept: something that works like a `std::source_location`.
/** Needed only so we can test this against test doubles.  For any other
 * purpose, read just `std::source_location` (or @ref pqxx::sl for short).
 */
template<typename SL>
concept c_source_location = requires(SL const loc) {
  { loc.file_name() } -> std::convertible_to<char const *>;
  { loc.function_name() } -> std::convertible_to<char const *>;
  { loc.line() } -> std::convertible_to<std::uint_least32_t>;
  { loc.column() } -> std::convertible_to<std::uint_least32_t>;
};

/// Represent a `std::source_location` as human-readable text.
/** The text is also machine-readable to the extent that many IDEs will let
 * you click on the text to let you navigate easily to that location in the
 * source code.
 */
template<c_source_location LOC>
PQXX_PURE inline std::string source_loc(LOC const &loc)
{
  char const *const file{loc.file_name()};

  // clang-tidy rule bug:
  // NOLINTNEXTLINE(cert-dcl03-c)
  assert(file != nullptr);

  char const *const func{loc.function_name()};
  unsigned const line{loc.line()}, column{loc.column()};

  // (The standard says this can't be null, but let's be conservative.)
  bool const have_func{func != nullptr and *func != '\0'}, have_line{line > 0},
    have_column{column > 0};

  if (have_func and have_line and have_column)
  {
    return std::format("{}:{}:{}: ({})", file, line, column, func);
  }
  else if (have_func and have_line)
  {
    return std::format("{}:{}: ({})", file, line, func);
  }
  else if (have_line and have_column)
  {
    return std::format("{}:{}:{}:", file, line, column);
  }
  else if (have_func)
  {
    // (In this case we don't care whether we have a column.)
    return std::format("{}: ({})", file, func);
  }
  else if (have_line)
  {
    return std::format("{}:{}:", file, line);
  }
  else
  {
    return std::format("{}:", file);
  }
}


/// Types that do nothing but _optionally contain a value_ of some other type.
/** This generalises some properties of `std::optional` and standard smart
 * pointer types: whether a given instance contains a value, accessing the
 * contained value, and constructing an instance with or without a value.
 *
 * The generic definition exists for reference only.  It does not implement any
 * of the member functions.
 *
 * _In principle_ we could define this for raw, C-style pointer types as well.
 * But we don't.  The reason is that a raw pointer does not tell us to _how
 * many_ objects it points: it could be one, it could be a bunch forming a
 * C-style array, or it could even be an empty array.
 */
template<typename MAYBE> struct maybe_traits final
{
  /// The "maybe type" that this traits type describes.
  using maybe_t = MAYBE;

  /// The type that may or may not be contained in a `maybe_t`.
  /** This is not known in the case of the reference definition.  Not a problem
   * since the reference definition isn't meant to be usable.
   */
  using contained_t = struct
  {};

  /// Does `x` contain a value?
  [[nodiscard]] static constexpr bool
  has_value(maybe_t const &) noexcept = delete;

  /// Obtain a const reference to the contained value.
  /** Call this only for an object where `has_value()` returns `true`.
   *
   * The return type would normally be `contained_t const &`.
   */
  [[nodiscard]] static constexpr auto const &
  get_value(maybe_t const &) = delete;

  /// Create an instance of `maybe_t` not containing any value.
  /** The return type would normally be `contained_t`.
   */
  [[nodiscard]] static constexpr auto make_blank() noexcept = delete;

  /// Construct an instance of `maybe_t` containing the given value.
  /** The return type would normally be `contained_t`.
   */
  [[nodiscard]] static constexpr auto make(contained_t &&) = delete;
};


/// Concept: A "maybe type" (for which we have specialised `maybe_traits`).
template<typename MAYBE>
concept maybe_type = requires(MAYBE m) {
  // If we hadn't specialised maybe_traits<MAYBE>, these would be deleted:
  maybe_traits<MAYBE>::has_value(m);
  maybe_traits<MAYBE>::get_value(m);
  maybe_traits<MAYBE>::make_blank();
};


template<typename CONTAINED> struct maybe_traits<std::optional<CONTAINED>>
{
  using maybe_t = std::optional<CONTAINED>;
  using contained_t = CONTAINED;

  [[nodiscard]] static constexpr bool has_value(maybe_t const &m) noexcept
  {
    return m.has_value();
  }

  [[nodiscard]] static constexpr contained_t const &get_value(maybe_t const &m)
  {
    // clang-tidy rule bug:
    // NOLINTNEXTLINE(cert-dcl03-c)
    assert(has_value(m));
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
    return m.value();
  }

  [[nodiscard]] static constexpr maybe_t make_blank() noexcept { return {}; }

  [[nodiscard]] static constexpr maybe_t make(contained_t &&c) { return {c}; }
};


template<typename CONTAINED> struct maybe_traits<std::shared_ptr<CONTAINED>>
{
  using maybe_t = std::shared_ptr<CONTAINED>;
  using contained_t = CONTAINED;

  [[nodiscard]] static constexpr bool has_value(maybe_t const &m) noexcept
  {
    return bool{m};
  }

  [[nodiscard]] static constexpr contained_t const &get_value(maybe_t const &m)
  {
    // clang-tidy rule bug:
    // NOLINTNEXTLINE(cert-dcl03-c)
    assert(has_value(m));
    return *m;
  }

  [[nodiscard]] static constexpr maybe_t make_blank() noexcept { return {}; }

  [[nodiscard]] static constexpr maybe_t make(contained_t &&c)
  {
    return std::make_shared<contained_t>(c);
  }
};


template<typename CONTAINED> struct maybe_traits<std::unique_ptr<CONTAINED>>
{
  using maybe_t = std::unique_ptr<CONTAINED>;
  using contained_t = CONTAINED;

  [[nodiscard]] static constexpr bool has_value(maybe_t const &m) noexcept
  {
    return bool{m};
  }

  [[nodiscard]] static constexpr contained_t const &get_value(maybe_t const &m)
  {
    // clang-tidy rule bug:
    // NOLINTNEXTLINE(cert-dcl03-c)
    assert(has_value(m));
    return *m;
  }

  [[nodiscard]] static constexpr maybe_t make_blank() noexcept { return {}; }

  [[nodiscard]] static constexpr maybe_t make(contained_t &&c)
  {
    return std::make_unique<contained_t>(c);
  }
};


#ifndef NDEBUG
static_assert(not maybe_type<int>);
static_assert(maybe_type<std::optional<int>>);
static_assert(maybe_type<std::shared_ptr<int>>);
static_assert(maybe_type<std::unique_ptr<int>>);
#endif
} // namespace pqxx


namespace pqxx::internal
{
template<typename TYPE> struct core_type_wrapper;

template<typename TYPE>
  requires(not maybe_type<TYPE>)
struct core_type_wrapper<TYPE>
{
  using core_t = TYPE;
};

template<typename TYPE>
  requires(maybe_type<TYPE>)
struct core_type_wrapper<TYPE>
{
  using core_t = typename maybe_traits<TYPE>::contained_t;
};
} // namespace pqxx::internal


namespace pqxx
{
/// Concept: The ultimate core inside `TYPE` is not borrowed.
template<typename TYPE>
concept not_at_all_borrowed =
  not_borrowed<typename pqxx::internal::core_type_wrapper<TYPE>::core_t>;


static_assert(not_borrowed<int>);
static_assert(not not_borrowed<std::string_view>);
static_assert(not_at_all_borrowed<int>);
static_assert(not_at_all_borrowed<std::optional<int>>);
static_assert(std::ranges::borrowed_range<std::string_view>);
static_assert(not not_at_all_borrowed<std::string_view>);
static_assert(not not_at_all_borrowed<std::optional<std::string_view>>);
} // namespace pqxx


namespace pqxx::internal
{
using namespace std::literals;


/// Check library binary version against application's expectations.
/** Helps detect version mismatches between libpqxx headers and the libpqxx
 * library binary.
 *
 * Sometimes users run into trouble linking their code against libpqxx because
 * they build their own libpqxx, but the system also has a different version
 * installed; or, they install a dynamically linked application with a
 * mismatched libpqxx binary.
 *
 * This function's definition is in the libpqxx binary, so it knows the version
 * as it stood when the libpqxx binary was compiled.  The calling binary
 * contains a call to this function (inlined from @ref check_version()),
 * passing the version numbers as they applied when the application was
 * compiled.  That's why they're called "the app's" version components.
 */
PQXX_NOINLINE PQXX_LIBEXPORT int check_libpqxx_version(
  int apps_major, int apps_minor, int apps_patch,
  std::string_view apps_version);


/// Get a raw C string pointer.
PQXX_ZARGS inline constexpr char const *as_c_string(char const str[]) noexcept
{
  return str;
}
/// Get a raw C string pointer.
template<std::size_t N>
inline constexpr char const *as_c_string(char (&str)[N]) noexcept
{
  return str;
}
/// Get a raw C string pointer.
template<std::size_t N>
inline constexpr char const *as_c_string(char const (&str)[N]) noexcept
{
  return str;
}
/// Get a raw C string pointer.
inline constexpr char const *as_c_string(std::string const &str) noexcept
{
  return str.c_str();
}
/// Get a raw C string pointer.
inline constexpr char const *as_c_string(std::string_view const &str) noexcept
{
  return std::data(str);
}


// LCOV_EXCL_START
/// A safer and more generic replacement for `std::isdigit`.
/** Turns out `std::isdigit` isn't as easy to use as it sounds.  It takes an
 * `int`, but requires it to be nonnegative.  Which means it's an outright
 * liability on systems where `char` is signed.
 */
template<typename CHAR> inline constexpr bool is_digit(CHAR c) noexcept
{
  return (c >= '0') and (c <= '9');
}


#if !defined(NDEBUG)
static_assert(is_digit('0'));
static_assert(is_digit('1'));
static_assert(is_digit('9'));
static_assert(not is_digit('a'));
static_assert(not is_digit('f'));
static_assert(not is_digit('z'));
static_assert(not is_digit(' '));
#endif
// LCOV_EXCL_STOP


/// Describe an object for humans, based on class name and optional name.
/** Interprets an empty name as "no name given."
 */
[[nodiscard]] std::string
describe_object(std::string_view class_name, std::string_view name);


/// Check validity of registering a new "guest" in a "host."
/** The host might be e.g. a connection, and the guest a transaction.  The
 * host can only have one guest at a time, so it is an error to register a new
 * guest while the host already has a guest.
 *
 * If the new registration is an error, this function throws a descriptive
 * exception.
 *
 * Pass the old guest (if any) and the new guest (if any), for both, a type
 * name (at least if the guest is not null), and optionally an object name
 * (but which may be omitted if the caller did not assign one).
 */
void check_unique_register(
  void const *old_guest, std::string_view old_class, std::string_view old_name,
  void const *new_guest, std::string_view new_class, std::string_view new_name,
  sl loc);


/// Like @ref check_unique_register, but for un-registering a guest.
/** Pass the guest which was registered, as well as the guest which is being
 * unregistered, so that the function can check that they are the same one.
 */
void check_unique_unregister(
  void const *old_guest, std::string_view old_class, std::string_view old_name,
  void const *new_guest, std::string_view new_class, std::string_view new_name,
  sl loc);


/// Compute buffer size needed to escape binary data for use as a BYTEA.
/** This uses the hex-escaping format.  The return value includes room for the
 * "\x" prefix.
 */
PQXX_PURE inline constexpr std::size_t
size_esc_bin(std::size_t binary_bytes) noexcept
{
  // clang-tidy rule bug:
  // NOLINTBEGIN(cert-dcl03-c)
  assert(
    std::cmp_less(
      binary_bytes, (std::numeric_limits<std::size_t>::max)() / 2u));
  // NOLINTEND(cert-dcl03-c)
  return 2 + (2 * binary_bytes) + 1;
}


/// Compute binary size from the size of its escaped version.
/** Do not include a terminating zero in `escaped_bytes`.
 */
PQXX_PURE inline constexpr std::size_t
size_unesc_bin(std::size_t escaped_bytes) noexcept
{
  if (escaped_bytes < 2u) [[unlikely]]
    return 0;
  else
    return (escaped_bytes - 2) / 2;
}


/// Hex-escape binary data into a buffer.
/** The buffer must have room for `size_esc_bin(std::size(binary_data))` bytes,
 * and the function will write exactly that number of bytes into the buffer.
 * This includes a trailing zero.
 */
PQXX_LIBEXPORT void
esc_bin(bytes_view binary_data, std::span<char> buffer) noexcept;


/// Hex-escape binary data into a buffer.
/** The buffer must have room for `size_esc_bin(std::size(binary_data))` bytes,
 * and the function will write exactly that number of bytes into the buffer.
 * This includes a trailing zero.
 */
template<binary T>
inline void esc_bin(T &&binary_data, std::span<char> buffer) noexcept
{
  esc_bin(binary_cast(binary_data), buffer);
}


/// Hex-escape binary data into a std::string.
PQXX_LIBEXPORT std::string esc_bin(bytes_view binary_data);


/// Reconstitute binary data from its escaped version.
PQXX_LIBEXPORT void
unesc_bin(std::string_view escaped_data, std::span<std::byte> buffer, sl loc);


/// Reconstitute binary data from its escaped version.
PQXX_LIBEXPORT bytes unesc_bin(std::string_view escaped_data, sl loc);


/// Helper for determining a function's parameter types.
/** This function has no definition.  It's not meant to be actually called.
 * It's just there for pattern-matching in the compiler, so we can use its
 * hypothetical return value.
 */
template<typename RETURN, typename... ARGS>
std::tuple<ARGS...> args_f(RETURN (&func)(ARGS...));


/// Helper for determining a `std::function`'s parameter types.
/** This function has no definition.  It's not meant to be actually called.
 * It's just there for pattern-matching in the compiler, so we can use its
 * hypothetical return value.
 */
template<typename RETURN, typename... ARGS>
std::tuple<ARGS...> args_f(std::function<RETURN(ARGS...)> const &);


/// Helper for determining a member function's parameter types.
/** This function has no definition.  It's not meant to be actually called.
 * It's just there for pattern-matching in the compiler, so we can use its
 * hypothetical return value.
 */
template<typename CLASS, typename RETURN, typename... ARGS>
std::tuple<ARGS...> member_args_f(RETURN (CLASS::*)(ARGS...));


/// Helper for determining a const member function's parameter types.
/** This function has no definition.  It's not meant to be actually called.
 * It's just there for pattern-matching in the compiler, so we can use its
 * hypothetical return value.
 */
template<typename CLASS, typename RETURN, typename... ARGS>
std::tuple<ARGS...> member_args_f(RETURN (CLASS::*)(ARGS...) const);


/// Helper for determining a callable type's parameter types.
/** This specialisation should work for lambdas.
 *
 * This function has no definition.  It's not meant to be actually called.
 * It's just there for pattern-matching in the compiler, so we can use its
 * hypothetical return value.
 */
template<typename CALLABLE>
auto args_f(CALLABLE const &f)
  -> decltype(member_args_f(&CALLABLE::operator()));


/// A callable's parameter types, as a tuple.
template<typename CALLABLE>
using args_t = decltype(args_f(std::declval<CALLABLE>()));


/// Apply `std::remove_cvref_t` to each of a tuple type's component types.
/** This function has no definition.  It is not meant to be called, only to be
 * used to deduce the right types.
 */
template<typename... TYPES>
std::tuple<std::remove_cvref_t<TYPES>...>
strip_types(std::tuple<TYPES...> const &);


/// Take a tuple type and apply std::remove_cvref_t to its component types.
template<typename... TYPES>
using strip_types_t = decltype(strip_types(std::declval<TYPES...>()));


// LCOV_EXCL_START
/// Return original byte for escaped character.
PQXX_PURE inline constexpr char unescape_char(char escaped) noexcept
{
  switch (escaped)
  {
  case 'b': // Backspace.
    [[unlikely]] return '\b';
  case 'f': // Form feed
    [[unlikely]] return '\f';
  case 'n': // Line feed.
    return '\n';
  case 'r': // Carriage return.
    return '\r';
  case 't': // Horizontal tab.
    return '\t';
  case 'v': // Vertical tab.
    return '\v';
  default: break;
  }
  // Regular character ("self-escaped").
  return escaped;
}


#if !defined(NDEBUG)
static_assert(unescape_char('a') == 'a');
static_assert(unescape_char('b') == '\b');
static_assert(unescape_char('f') == '\f');
static_assert(unescape_char('n') == '\n');
static_assert(unescape_char('r') == '\r');
static_assert(unescape_char('t') == '\t');
static_assert(unescape_char('v') == '\v');
static_assert(unescape_char('z') == 'z');
#endif
// LCOV_EXCL_STOP


/// Helper for avoiding type trouble with `strerror_r()`/`strerror_s()`.
/** Extracts the error string from a `strerror_s()` or a POSIX-style
 * `streror_r()` outcome.
 *
 * The problem is with `strerror_r()`, really.  There's a GNU version which
 * returns the error string as a `char *`; and there's a POSIX version which
 * writes the error string into `buffer` and returns a status code.
 *
 * Not all compilers will let us handle that with a "if constexpr" on the
 * return type.  In particular, clang 17 on a Mac complains.  it insists on
 * even the non-applicable branch returning the right type.  So, instead of
 * having an `if constexpr` with an `else`, we _overload_ functions for the two
 * alternatives.
 */
[[maybe_unused]] PQXX_COLD inline char const *
make_strerror_rs_result(int err_result, std::span<char> buffer)
{
  if (err_result == 0)
    return std::data(buffer);
  else
    return "Unknown error; could not retrieve error string.";
}


/// Helper for avoiding type trouble with `strerror_r()`/`strerror_s()`.
/** Extracts the error string from a GNU-style `strerror_r()` outcome.
 *
 * There's another overload for th `strerror_s()` and POSIX-style
 * `strerror_r()` case.
 */
[[maybe_unused]] PQXX_COLD PQXX_ZARGS inline char const *
make_strerror_rs_result(char const *err_result, std::span<char>)
{
  return err_result;
}


/// Get error string for a given @c errno value.
[[nodiscard]] PQXX_COLD inline char const *error_string(
  [[maybe_unused]] int err_num, [[maybe_unused]] std::span<char> buffer)
{
  // Not entirely clear whether strerror_s will be in std or global namespace.
  // NOLINTNEXTLINE(google-build-using-namespace)
  using namespace std;

#if defined(PQXX_HAVE_STERROR_S) || defined(PQXX_HAVE_STRERROR_R)
#  if defined(PQXX_HAVE_STRERROR_S)
  auto const err_result{
    strerror_s(std::data(buffer), std::size(buffer), err_num)};
#  else
  auto const err_result{
    strerror_r(err_num, std::data(buffer), std::size(buffer))};
#  endif
  return make_strerror_rs_result(err_result, buffer);
#else
  // Fallback case, hopefully for no actual platforms out there.
  return "(No error information available.)";
#endif
}


/// Copy text from `src` into `buf` at offset `dst_offset`.
/** This is a wrapper for `std::string_view::copy()` with a few changes.
 *
 * First, it checks for overruns and throws @ref pqxx::conversion_overrun if
 * needed.  (To that end, the destination is a `std::span`, not a raw pointer.)
 *
 * Second, it takes an offset _into the destination buffer,_ i.e. you can tell
 * it where in the destination buffer the copy should write, but there's no
 * parameter to influence which part of `src` you want to copy.  You always
 * copy the whole thing.
 *
 * Third, it returns not the number of bytes it copied, but rather, the offset
 * into `dst` that's right behind the last copied byte.
 *
 * If `terminate` is true, also writes a terminating zero.
 */
template<bool terminate>
inline std::size_t copy_chars(
  std::string_view src, std::span<char> dst, std::size_t dst_offset, sl loc)
{
  auto const sz{std::size(src)};
  if (std::cmp_greater(
        dst_offset + sz + std::size_t(terminate), std::size(dst)))
    throw conversion_overrun{
      std::format(
        "Text copy exceeded buffer space: tried to copy {} bytes '{}' into a "
        "buffer of {} bytes, at offset {}.",
        sz, src, std::size(dst), dst_offset),
      loc};
  // clang-tidy rule bug:
  // NOLINTNEXTLINE(misc-const-correctness)
  auto at{dst_offset + src.copy(std::data(dst) + dst_offset, sz)};
  if constexpr (terminate)
    dst[at++] = '\0';
  return at;
}


/// Like `std::memmove()`, but safer, and capable of running at compile time.
/** This really copies raw _memory,_ not objects.  However it is typed, and it
 * checks for overruns.
 */
template<typename TYPE>
inline constexpr void
memmove(std::span<TYPE> dst, std::span<TYPE const> src, sl loc = sl::current())
  requires(std::is_trivially_copyable_v<TYPE>)
{
  auto const len{src.size()};
  if (len > std::size(dst))
    throw pqxx::internal_error{
      "Tried to copy more memory than would fit.", loc};

  // C++23: Use "if consteval".
  if (std::is_constant_evaluated())
  {
    // We're running at compile time.  Deal with the risk of dst overwriting
    // src simply by allocating some intermediate storage.  Optimisation isn't
    // as big a concern at compile time.
    std::vector<TYPE> const tmp{std::begin(src), std::end(src)};
    for (std::size_t i{0}; i < len; ++i) dst[i] = tmp.at(i);
  }
  else
  {
    auto const src_bytes{std::as_bytes(src)};

    // Punt to the standard library.  This is not constexpr, so had to check
    // whether we're running at compile time.
    std::memmove(
      std::data(std::as_writable_bytes(dst)), std::data(src_bytes),
      std::size(src_bytes));
  }
}


/// Like `std::memmove()`, but typed, and capable of running at compile time.
template<typename TYPE>
inline constexpr void
memmove(std::span<TYPE> dst, std::span<TYPE> src, sl loc = sl::current())
  requires(std::is_trivially_copyable_v<TYPE>)
{
  std::span<TYPE const> const_src{std::data(src), std::size(src)};
  memmove(dst, const_src, loc);
}


// C++26: Can probably replace innards with a std::hive.
/// An append-only, stable store for strings.
/** Copies strings into internal storage, then keeps them around for as long
 * as the `string_store` exists.  There is no deletion.  There's no iteration
 * or lookup either; it just stores the actual string contents.
 *
 * Once stored inside, each string stays in place for the rest of the store's
 * lifetime.
 */
class string_store final
{
public:
  string_store() = default;
  string_store(string_store const &) = delete;
  string_store(string_store &&) = default;
  string_store &operator=(string_store const &) = delete;
  string_store &operator=(string_store &&) = default;

  /// Store `str` and return a view to its stored copy.
  /** The stored copy is zero-terminated, so that you can use it as a C-style
   * string.
   */
  [[nodiscard]] zview store(std::string_view str)
  {
    std::size_t blocksz{0u};
    for (auto &block : m_store)
    {
      if (fits(str, block))
        return insert(str, block);
      blocksz = block.capacity();
    }

    auto &block = allocate(blocksz, str.size() + 1u);
    return insert(str, block);
  }

  /// Smallest storage block size.
  /** The first allocation will be this size, unless more is needed to
   * accommodate a larger string.
   */
  static constexpr std::size_t s_min_block{300u};

  /// Maximum storage block size.
  /** Storage blocks will only exceed this size if needed to accommodate a
   * larger string.
   *
   * This limit also helps prevent overflows in block size computation.
   */
  static constexpr std::size_t s_max_block{10'000'000};

private:
  /// Will `str` fit into the spare capacity at the end of `block`?
  [[nodiscard]] static bool
  fits(std::string_view str, std::vector<char> const &block)
  {
    return str.size() < (block.capacity() - block.size());
  }

  /// Allocate a fresh block.
  /** @param prev_size The previous block's size, to guide scaling.
   * @param needed The number of bytes we need to store right now.
   */
  [[nodiscard]] std::vector<char> &
  allocate(std::size_t prev_size, std::size_t needed)
  {
    auto &block = m_store.emplace_back();

    // Grow by more or less the golden ratio, or more if that's what's needed
    // to fit the string.  (If we need to allocate more, just assume that's
    // the new baseline for future growth.)  Doubling capacity would push us
    // towards a storage pool that's mostly empty.
    //
    // Clamp to s_max_block, unless we actually _need_ a larger block.  The
    // limitation is mainly to prevent the multiplication from overflowing on
    // 32-bit systems.
    //
    // At the other end though, never allocate less than s_min_block.
    auto const ideal{std::clamp(
      (std::min)(prev_size, s_max_block) * 16u / 10u, s_min_block,
      s_max_block)};
    block.reserve((std::max)(ideal, needed));
    return block;
  }

  /// Insert `str` into `block`.  Assume there's room.
  /** This never resizes `block`.  To do so would invalidate any existing
   * views into the block.
   */
  [[nodiscard]] static zview
  insert(std::string_view str, std::vector<char> &block)
  {
    auto const sz{std::size(str)};
    auto const ustart{std::size(block)};
#ifndef NDEBUG
    auto const cap{block.capacity()};
#endif
    assert(ustart + sz < cap);

    // C++23: Use append_range().
    block.insert(std::end(block), std::begin(str), std::end(str));
    block.push_back('\0');

    assert(std::size(block) == ustart + sz + 1u);
    // The data still fits.
    assert(std::size(block) <= cap);
    // The vector has not reallocated.
    assert(block.capacity() == cap);
    return zview{std::data(block) + ustart, sz};
  }

  std::list<std::vector<char>> m_store;
};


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
  TYPE out{static_cast<TYPE>(get_byte(buffer, startpos++))};
  while (startpos < endpos)
    out = static_cast<TYPE>(
      static_cast<TYPE>(out << 8) | get_byte(buffer, startpos++));
  return out;
}


#ifndef NDEBUG
static_assert(
  extract_bytefield<>("n", 0u, 1u) == static_cast<unsigned char>('n'));
static_assert(
  extract_bytefield<>("abcde", 2u, 3u) == static_cast<unsigned char>('c'));
static_assert(
  extract_bytefield<>("abcde", 2u, 4u) ==
  ((static_cast<unsigned char>('c') << 8) | static_cast<unsigned char>('d')));
#endif
} // namespace pqxx::internal


namespace pqxx::internal::pq
{
/// Wrapper for `PQfreemem()`, with C++ linkage.
PQXX_LIBEXPORT void pqfreemem(void const *) noexcept;
} // namespace pqxx::internal::pq
#endif

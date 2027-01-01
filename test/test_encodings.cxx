/** In this test module we'll be searching for the ASCII character '|' in
 * strings in various encodings.
 *
 * This gets interesting in the one scenario where we actually need to know
 * about the text's encoding: if a multibyte character contains a byte whose
 * numerical value happens to be the same as that of the ASCII character we're
 * trying to find.
 *
 * The '|' (pipe) character was chosen because it _can_ occur as a trail byte
 * in all of the supported non-ASCII-safe encodings, with the exception of
 * UHC, where letters are the only ASCII trail bytes allowed.  We don't permit
 * searching for ASCII letters for exactly that reason: with a guarantee that
 * we won't be searching for ASCII letters, it's safe to treat UHC as if it
 * were ASCII-safe as well.
 */

#include "helpers.hxx"

#include "pqxx/internal/encodings.hxx"
#include <pqxx/transaction>


namespace
{
using namespace std::literals;


/// Convenience shorthand: `std::source_location::current()`.
[[nodiscard]] constexpr pqxx::sl callsite(pqxx::sl l = pqxx::sl::current())
{
  return l;
}


/// A simple test text, no special tricks.
/** The text is "My hovercraft is full of eels" translated to various
 * languages using Google Translate, and encoded in the respective encoding
 * groups.
 */
template<pqxx::encoding_group ENC> constexpr std::string_view const eels;

/// Big5: Traditional Chinese.
template<>
constexpr auto const eels<pqxx::encoding_group::two_tier>{
  "\xa7\xda\xaa\xba\xae\xf0\xb9\xd4\xb2\xee\xb8\xcc\xa5\xfe\xac\x4f\xc5\xc1"
  "\xb3\xbd"sv};
/// ASCII-safe: German.
template<>
constexpr auto const eels<pqxx::encoding_group::ascii_safe>{
  "Mein Luftkissenfahrzeug ist voll mit Aalen."sv};
/// GB18030: Simplified Chinese.
template<>
constexpr auto const eels<pqxx::encoding_group::gb18030>{
  "\xce\xd2\xb5\xc4\xc6\xf8\xb5\xe6\xb4\xac\xc0\xef\xd7\xb0\xc2\xfa\xc1\xcb"
  "\xf7\xa9\xd3\xe3\xa1\xa3"sv};
/// SJIS: Japanese.
template<>
constexpr auto const eels<pqxx::encoding_group::sjis>{
  "\x8e\x84\x82\xcc\x83\x7a\x83\x6f\x81\x5b\x83\x4e\x83\x89\x83\x74\x83\x67"
  "\x82\xcd\x83\x45\x83\x69\x83\x4d\x82\xc5\x82\xa2\x82\xc1\x82\xcf\x82\xa2"
  "\x82\xc5\x82\xb7"sv};


/// A tricky test text.
/** These represent multibyte characters in various encodings which happen to
 * contain a byte with the same numeric value as the ASCII pipe symbol, '|'.
 */
template<pqxx::encoding_group ENC> constexpr std::string_view const tricky;

template<>
constexpr auto const tricky<pqxx::encoding_group::two_tier>{"\xa1|"sv};
// (Yeah such a string is not possible here.)
template<>
constexpr auto const tricky<pqxx::encoding_group::gb18030>{"\x81|"sv};
template<> constexpr auto const tricky<pqxx::encoding_group::sjis>{"\x81|"sv};
template<>
constexpr auto const tricky<pqxx::encoding_group::shift_jis_2004>{"\x81|"sv};


/// Test basic sanity of search in encoding group `ENC`.
/** Searches test texts for first occurrence of '.' (a dot).
 *
 * Ensure that the text does not contain the ASCII _character_ '.'.  However,
 * it may contain the _byte value_ for that character.  In fact it makes the
 * test stronger and more useful.
 *
 * The texts are both `eels` and `tricky` for each of the encodings.
 */
template<pqxx::encoding_group ENC>
constexpr bool test_search(pqxx::sl loc = pqxx::sl::current())
{
  auto const finder{pqxx::internal::get_char_finder<'|'>(ENC, callsite())};

  // First, we do some generic tests on ASCII strings.  All supported
  // encodings are ASCII supersets, so a plain ASCII string is valid and
  // correct in each of them.
  PQXX_CHECK_EQUAL(
    finder("", 0, callsite()), 0u, "Empty string search went out of bounds.",
    loc);
  PQXX_CHECK_EQUAL(
    finder("|||", 0, callsite()), 0u,
    "Search on ASCII string missed starting char.", loc);
  PQXX_CHECK_EQUAL(
    finder("|||", 1, callsite()), 1u,
    "Search at non-zero offset ended in the wrong place.", loc);
  PQXX_CHECK_EQUAL(
    finder("abcd", 0, callsite()), 4u,
    "Search for absent character in ASCII string went wrong.", loc);

  // Now try searching a text that actually uses ENC.  First a failing search,
  // since the text does not contain the character we're looking for:
  PQXX_CHECK_EQUAL(
    finder(eels<ENC>, 0, callsite()), std::size(eels<ENC>),
    "Search for absent character did not hit end.");
  // Then, a successful search.
  PQXX_CHECK_EQUAL(
    finder(std::string{eels<ENC>} + "|nn", 0, callsite()),
    std::size(eels<ENC>), "False negative on search.");

  // Finally, we perform similar searches but for the tricky strings which
  // contain a byte with value 0x7c ("|") inside a multibyte character.  The
  // search should ignore that embedded byte.
  PQXX_CHECK_EQUAL(
    finder(tricky<ENC>, 0, callsite()), std::size(tricky<ENC>),
    "Looks like we fell for an embedded '|' byte.");
  // Then, a successful search.
  PQXX_CHECK_EQUAL(
    finder(std::string{tricky<ENC>} + "|nn", 0, callsite()),
    std::size(tricky<ENC>),
    "Did not find '|' after string with embedded '|' byte.");

  return true;
}


void test_find_chars(pqxx::test::context &)
{
  static_assert(test_search<pqxx::encoding_group::two_tier>());
  static_assert(test_search<pqxx::encoding_group::ascii_safe>());
  static_assert(test_search<pqxx::encoding_group::gb18030>());
  static_assert(test_search<pqxx::encoding_group::sjis>());
  static_assert(test_search<pqxx::encoding_group::shift_jis_2004>());
}


/// Cast `char` to `unsigned int` in a deterministic way.
[[nodiscard]] inline constexpr unsigned char_to_u(char c) noexcept
{
  return static_cast<unsigned char>(c);
}


/// Test the "escape finders."
/** In Shift_JIS-2004, the server reads the 2-byte character 0x81 0x5f as an
 * ASCII backslash.  (Thankfully this wart is gone in general SJIS.)  An
 * escape finder looking for backslashes finds these characters as well..  A
 * regular char finder does not, not even the regular SJIS ones.
 */
void test_find_escapable_chars(pqxx::test::context &)
{
  using group = pqxx::encoding_group;
  constexpr std::string_view fake_backslash{"\x81\x5f"sv},
    fake_tilde{"\x81\xb0"sv}, text{"ab\x81\x5f|\\"sv};

#ifdef PQXX_ENABLE_SJIS
  auto const find_2004{pqxx::internal::get_escape_finder<'\\'>(
    group::shift_jis_2004, callsite())};
  // This finder finds the special SJIS-2004 2-byte backslash.
  PQXX_CHECK_EQUAL(find_2004(text, 0, callsite()), 2u);
  // Of course it also finds an ASCII backslash, even though in SJIS it's
  // used as a Yen sign.
  PQXX_CHECK_EQUAL(find_2004(text, 4, callsite()), 5u);
  // Fake tilde is also weird, but our finder isn't looking for that.
  PQXX_CHECK_EQUAL(
    find_2004(fake_tilde, 0, callsite()), std::size(fake_tilde));
  PQXX_CHECK_THROWS(find_2004("\x81", 0, callsite()), pqxx::argument_error);
#endif

  auto const find_tilde{
    pqxx::internal::get_escape_finder<'~'>(group::shift_jis_2004, callsite())};
  // This finder does spot the special tilde.
  PQXX_CHECK_EQUAL(find_tilde(fake_tilde, 0, callsite()), 0u);
  // It skips the fake backslash, since we're not looking for tildes.
  PQXX_CHECK_EQUAL(
    find_tilde(fake_backslash, 0, callsite()), std::size(fake_backslash));

  auto const [special, width]{pqxx::internal::special_char(text, 2)};
  PQXX_CHECK_EQUAL(char_to_u(special), char_to_u('\\'));
  PQXX_CHECK_EQUAL(width, 2u);
  auto const [special2, width2]{pqxx::internal::special_char(text, 5)};
  PQXX_CHECK_EQUAL(char_to_u(special2), char_to_u('\\'));
  PQXX_CHECK_EQUAL(width2, 1u);

  // Regular char finders don't know about this wart.  They read the text
  // as the server will send it to us, and the server never sends these.
  auto const find_plain{
    pqxx::internal::get_char_finder<'\\'>(group::two_tier, callsite())};
  PQXX_CHECK_EQUAL(find_plain(text, 0, callsite()), 5u);

#ifdef PQXX_ENABLE_SJIS
  auto const find_char_2004{
    pqxx::internal::get_char_finder<'\\'>(group::shift_jis_2004, callsite())};
  PQXX_CHECK_EQUAL(find_char_2004(text, 0, callsite()), 5u);

  // In plain SJIS, the same bytes are just an unremarkable character.
  auto const find_sjis{
    pqxx::internal::get_escape_finder<'\\'>(group::sjis, callsite())};
  PQXX_CHECK_EQUAL(find_sjis(text, 0, callsite()), 5u);
#endif
}


template<pqxx::encoding_group ENC> void check_unfinished_character()
{
  auto const finder{pqxx::internal::get_char_finder<'|'>(ENC, callsite())};

  // This happens to be an incomplete character in all supported non-ASCII-safe
  // encodings.
  PQXX_CHECK_THROWS(finder("\x81", 0, callsite()), pqxx::argument_error);
}


void test_find_chars_fails_for_unfinished_character(pqxx::test::context &)
{
  check_unfinished_character<pqxx::encoding_group::two_tier>();
  check_unfinished_character<pqxx::encoding_group::gb18030>();
  check_unfinished_character<pqxx::encoding_group::sjis>();
  check_unfinished_character<pqxx::encoding_group::shift_jis_2004>();
}


template<std::size_t N>
auto find_x(std::array<char, N> const &data, pqxx::encoding_group enc)
{
  auto const find{pqxx::internal::get_char_finder<'|'>(enc, callsite())};
  std::string_view const buf{std::data(data), N};
  return find(buf, 0u, callsite());
}


void test_find_chars_reports_malencoded_text(pqxx::test::context &tctx)
{
  // Set up an array containing random char values, but not '|'.
  //
  // We really need an amazingly large array here, since our encoding support
  // is only designed to detect structural problems, not invalid characters per
  // se.  So even an array of 500 bytes will pass the SJIS checks far too
  // often.
  std::array<char, 1000> data{};
  for (std::size_t i{0}; i < std::size(data); ++i)
  {
    data.at(i) = tctx.make_char();
    while (data.at(i) == '|') data.at(i) = tctx.make_char();
  }

  // Bet that the random data isn't going to be fully valid text in these
  // encodings.  (Not testing the "two-tier" encodings here, since the only way
  // to get those wrong is in the final byte.)
  PQXX_CHECK_THROWS(
    find_x(data, pqxx::encoding_group::gb18030), pqxx::argument_error);
  PQXX_CHECK_THROWS(
    find_x(data, pqxx::encoding_group::sjis), pqxx::argument_error);
}


/// Represent `data` as a hex string.
[[nodiscard]] std::string hexdump(std::string_view data)
{
  std::string out{};
  for (char c : data) out += std::format("{:02x} ", c);
  std::size_t const sz{std::size(out)};
  // Strip trailing space.
  if (sz > 0u) out.resize(sz - 1u);
  return out;
}


void test_gbk_handles_euro_result(pqxx::test::context &)
{
  pqxx::connection cx;
  pqxx::work tx{cx};

  tx.exec("CREATE TEMP TABLE pqxxgah(id integer, x text)").no_rows();

  cx.set_client_encoding("UTF8");
  // Insert Euro symbol.
  tx.exec("INSERT INTO pqxxgah(id, x) VALUES (1, '\xe2\x82\xac')").no_rows();
  // Insert Euro symbol plus an 'X' (0x58).
  tx.exec("INSERT INTO pqxxgah(id, x) VALUES (2, '\xe2\x82\xacX')").no_rows();

  cx.set_client_encoding("GBK");
  std::string_view query{"SELECT x FROM pqxxgah ORDER BY id"};

  // We can read these lines as a result object.  We get a single-byte euro
  // character.
  {
    auto const res{tx.exec(query)};
    auto const row{[&res](int i){ return res.at(i).at(0).view(); }};
    PQXX_CHECK_EQUAL(std::size(res), 2);
    PQXX_CHECK_EQUAL(hexdump(row(0)), "80");
    PQXX_CHECK_EQUAL(hexdump(row(1)), "80 58");  // ('X' == 0x58)
  }

  // We can also stream them.  However the euro character is 1 or 2 bytes
  // depending on what follows.
  {
    std::vector<std::string> out;
    for (auto [f] : tx.stream<std::string_view>(query)) out.emplace_back(f);
    PQXX_CHECK_EQUAL(std::size(out), 2u);
    PQXX_CHECK_EQUAL(hexdump(out.at(0)), "80 00");
    PQXX_CHECK_EQUAL(hexdump(out.at(1)), "80 58");  // ('X' == 0x58)
  }

  // And we can binary-stream them.
  {
    std::vector<std::string> out;
    for (auto [f] : tx.stream_binary<std::string_view>(query))
      out.emplace_back(f);
    PQXX_CHECK_EQUAL(std::size(out), 2u);
    PQXX_CHECK_EQUAL(hexdump(out.at(0)), "80");
    PQXX_CHECK_EQUAL(hexdump(out.at(1)), "80 58");  // ('X' == 0x58)
  }
}




PQXX_REGISTER_TEST(test_find_chars);
PQXX_REGISTER_TEST(test_find_escapable_chars);
PQXX_REGISTER_TEST(test_find_chars_fails_for_unfinished_character);
PQXX_REGISTER_TEST(test_find_chars_reports_malencoded_text);
PQXX_REGISTER_TEST(test_gbk_handles_euro_result);
} // namespace

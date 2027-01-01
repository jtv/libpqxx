#include <pqxx/range>
#include <pqxx/strconv>
#include <pqxx/transaction>

#include "helpers.hxx"


namespace
{
void test_range_construct(pqxx::test::context &)
{
  using optint = std::optional<int>;
  using oibound = pqxx::inclusive_bound<std::optional<int>>;
  using oxbound = pqxx::inclusive_bound<std::optional<int>>;
  PQXX_CHECK_THROWS(
    (pqxx::range<optint>{oibound{optint{}}, oibound{optint{}}}),
    pqxx::argument_error);
  PQXX_CHECK_THROWS(
    (pqxx::range<optint>{oxbound{optint{}}, oxbound{optint{}}}),
    pqxx::argument_error);

  using ibound = pqxx::inclusive_bound<int>;
  PQXX_CHECK_THROWS(
    (pqxx::range<int>{ibound{1}, ibound{0}}), pqxx::range_error);

  PQXX_CHECK_THROWS(
    (pqxx::range<float>{
      pqxx::inclusive_bound<float>{-1000.0},
      pqxx::inclusive_bound<float>{-std::numeric_limits<float>::infinity()}}),
    pqxx::range_error);
}


void test_range_equality(pqxx::test::context &)
{
  using range = pqxx::range<int>;
  using ibound = pqxx::inclusive_bound<int>;
  using xbound = pqxx::exclusive_bound<int>;
  using ubound = pqxx::no_bound;

  PQXX_CHECK_EQUAL(range{}, range{});
  PQXX_CHECK_EQUAL(
    (range{xbound{0}, xbound{0}}), (range{xbound{5}, xbound{5}}));

  PQXX_CHECK_EQUAL((range{ubound{}, ubound{}}), (range{ubound{}, ubound{}}));
  PQXX_CHECK_EQUAL(
    (range{ibound{5}, ibound{8}}), (range{ibound{5}, ibound{8}}));
  PQXX_CHECK_EQUAL(
    (range{xbound{5}, xbound{8}}), (range{xbound{5}, xbound{8}}));
  PQXX_CHECK_EQUAL(
    (range{xbound{5}, ibound{8}}), (range{xbound{5}, ibound{8}}));
  PQXX_CHECK_EQUAL(
    (range{ibound{5}, xbound{8}}), (range{ibound{5}, xbound{8}}));
  PQXX_CHECK_EQUAL((range{ubound{}, ibound{8}}), (range{ubound{}, ibound{8}}));
  PQXX_CHECK_EQUAL((range{ibound{8}, ubound{}}), (range{ibound{8}, ubound{}}));

  PQXX_CHECK_NOT_EQUAL(
    (range{ibound{5}, ibound{8}}), (range{xbound{5}, ibound{8}}));
  PQXX_CHECK_NOT_EQUAL(
    (range{ibound{5}, ibound{8}}), (range{ubound{}, ibound{8}}));
  PQXX_CHECK_NOT_EQUAL(
    (range{xbound{5}, ibound{8}}), (range{ubound{}, ibound{8}}));
  PQXX_CHECK_NOT_EQUAL(
    (range{ibound{5}, ibound{8}}), (range{ibound{5}, xbound{8}}));
  PQXX_CHECK_NOT_EQUAL(
    (range{ibound{5}, ibound{8}}), (range{ibound{5}, ubound{}}));
  PQXX_CHECK_NOT_EQUAL(
    (range{ibound{5}, xbound{8}}), (range{ibound{5}, ubound{}}));

  PQXX_CHECK_NOT_EQUAL(
    (range{ibound{5}, ibound{8}}), (range{ibound{4}, ibound{8}}));
  PQXX_CHECK_NOT_EQUAL(
    (range{xbound{5}, ibound{8}}), (range{xbound{4}, ibound{8}}));
  PQXX_CHECK_NOT_EQUAL(
    (range{xbound{5}, ibound{8}}), (range{xbound{5}, ibound{7}}));
  PQXX_CHECK_NOT_EQUAL(
    (range{xbound{5}, xbound{8}}), (range{xbound{5}, xbound{7}}));
}


void test_range_empty(pqxx::test::context &)
{
  using range = pqxx::range<int>;
  using ibound = pqxx::inclusive_bound<int>;
  using xbound = pqxx::exclusive_bound<int>;
  using ubound = pqxx::no_bound;
  PQXX_CHECK((range{}.empty()));
  PQXX_CHECK((range{ibound{10}, xbound{10}}).empty());
  PQXX_CHECK((range{xbound{10}, ibound{10}}).empty());
  PQXX_CHECK((range{xbound{10}, xbound{10}}).empty());

  PQXX_CHECK(not(range{ibound{10}, ibound{10}}).empty());
  PQXX_CHECK(not(range{xbound{10}, ibound{11}}.empty()));
  PQXX_CHECK(not(range{ubound{}, ubound{}}.empty()));
  PQXX_CHECK(not(range{ubound{}, xbound{0}}.empty()));
  PQXX_CHECK(not(range{xbound{0}, ubound{}}.empty()));
}


void test_range_contains(pqxx::test::context &)
{
  using range = pqxx::range<int>;
  using ibound = pqxx::inclusive_bound<int>;
  using xbound = pqxx::exclusive_bound<int>;
  using ubound = pqxx::no_bound;

  PQXX_CHECK(not(range{}.contains(-1)));
  PQXX_CHECK(not(range{}.contains(0)));
  PQXX_CHECK(not(range{}.contains(1)));

  PQXX_CHECK(not(range{ibound{5}, ibound{8}}.contains(4)));
  PQXX_CHECK((range{ibound{5}, ibound{8}}.contains(5)));
  PQXX_CHECK((range{ibound{5}, ibound{8}}.contains(6)));
  PQXX_CHECK((range{ibound{5}, ibound{8}}.contains(8)));
  PQXX_CHECK(not(range{ibound{5}, ibound{8}}.contains(9)));

  PQXX_CHECK(not(range{ibound{5}, xbound{8}}.contains(4)));
  PQXX_CHECK((range{ibound{5}, xbound{8}}.contains(5)));
  PQXX_CHECK((range{ibound{5}, xbound{8}}.contains(6)));
  PQXX_CHECK(not(range{ibound{5}, xbound{8}}.contains(8)));
  PQXX_CHECK(not(range{ibound{5}, xbound{8}}.contains(9)));

  PQXX_CHECK(not(range{xbound{5}, ibound{8}}.contains(4)));
  PQXX_CHECK(not(range{xbound{5}, ibound{8}}.contains(5)));
  PQXX_CHECK((range{xbound{5}, ibound{8}}.contains(6)));
  PQXX_CHECK((range{xbound{5}, ibound{8}}.contains(8)));
  PQXX_CHECK(not(range{xbound{5}, ibound{8}}.contains(9)));

  PQXX_CHECK(not(range{xbound{5}, xbound{8}}.contains(4)));
  PQXX_CHECK(not(range{xbound{5}, xbound{8}}.contains(5)));
  PQXX_CHECK((range{xbound{5}, xbound{8}}.contains(6)));
  PQXX_CHECK(not(range{xbound{5}, xbound{8}}.contains(8)));
  PQXX_CHECK(not(range{xbound{5}, xbound{8}}.contains(9)));

  PQXX_CHECK((range{ubound{}, ibound{8}}.contains(7)));
  PQXX_CHECK((range{ubound{}, ibound{8}}.contains(8)));
  PQXX_CHECK(not(range{ubound{}, ibound{8}}.contains(9)));

  PQXX_CHECK((range{ubound{}, xbound{8}}.contains(7)));
  PQXX_CHECK(not(range{ubound{}, xbound{8}}.contains(8)));
  PQXX_CHECK(not(range{ubound{}, xbound{8}}.contains(9)));

  PQXX_CHECK(not(range{ibound{5}, ubound{}}.contains(4)));
  PQXX_CHECK((range{ibound{5}, ubound{}}.contains(5)));
  PQXX_CHECK((range{ibound{5}, ubound{}}.contains(6)));

  PQXX_CHECK(not(range{xbound{5}, ubound{}}.contains(4)));
  PQXX_CHECK(not(range{xbound{5}, ubound{}}.contains(5)));
  PQXX_CHECK((range{xbound{5}, ubound{}}.contains(6)));

  PQXX_CHECK((range{ubound{}, ubound{}}.contains(-1)));
  PQXX_CHECK((range{ubound{}, ubound{}}.contains(0)));
  PQXX_CHECK((range{ubound{}, ubound{}}.contains(1)));
}


void test_float_range_contains(pqxx::test::context &)
{
  using range = pqxx::range<double>;
  using ibound = pqxx::inclusive_bound<double>;
  using xbound = pqxx::exclusive_bound<double>;
  using ubound = pqxx::no_bound;
  using limits = std::numeric_limits<double>;
  constexpr auto inf{limits::infinity()};

  PQXX_CHECK(not(range{ibound{4.0}, ibound{8.0}}.contains(3.9)));
  PQXX_CHECK((range{ibound{4.0}, ibound{8.0}}.contains(4.0)));
  PQXX_CHECK((range{ibound{4.0}, ibound{8.0}}.contains(5.0)));

  PQXX_CHECK((range{ibound{0}, ibound{inf}}).contains(9999.0));
  PQXX_CHECK(not(range{ibound{0}, ibound{inf}}.contains(-0.1)));
  PQXX_CHECK((range{ibound{0}, xbound{inf}}.contains(9999.0)));
  PQXX_CHECK((range{ibound{0}, ibound{inf}}).contains(inf));
  PQXX_CHECK(not(range{ibound{0}, xbound{inf}}.contains(inf)));
  PQXX_CHECK((range{ibound{0}, ubound{}}).contains(inf));

  PQXX_CHECK((range{ibound{-inf}, ibound{0}}).contains(-9999.0));
  PQXX_CHECK(not(range{ibound{-inf}, ibound{0}}.contains(0.1)));
  PQXX_CHECK((range{xbound{-inf}, ibound{0}}).contains(-9999.0));
  PQXX_CHECK((range{ibound{-inf}, ibound{0}}).contains(-inf));
  PQXX_CHECK(not(range{xbound{-inf}, ibound{0}}).contains(-inf));
  PQXX_CHECK((range{ubound{}, ibound{0}}).contains(-inf));
}


pqxx::conversion_context make_context(
  pqxx::encoding_group enc = pqxx::encoding_group::ascii_safe,
  pqxx::sl loc = pqxx::sl::current())
{
  return pqxx::conversion_context{enc, loc};
}


void test_range_subset(pqxx::test::context &)
{
  using range = pqxx::range<int>;
  using traits = pqxx::string_traits<range>;

  auto const c{make_context()};

  std::vector<std::array<std::string_view, 2>> const subsets{
    {"empty", "empty"},  {"(,)", "empty"},    {"(0,1)", "empty"},
    {"(,)", "[-10,10]"}, {"(,)", "(-10,10)"}, {"(,)", "(,)"},
    {"(,10)", "(,10)"},  {"(,10)", "(,9)"},   {"(,10]", "(,10)"},
    {"(,10]", "(,10]"},  {"(1,)", "(10,)"},   {"(1,)", "(9,)"},
    {"[1,)", "(10,)"},   {"[1,)", "[10,)"},   {"[0,5]", "[1,4]"},
    {"(0,5)", "[1,4]"},
  };
  // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-array-to-pointer-decay)
  for (auto const &[super, sub] : subsets)
    PQXX_CHECK(
      traits::from_string(super, c).contains(traits::from_string(sub, c)));

  std::vector<std::array<std::string_view, 2>> const non_subsets{
    {"empty", "[0,0]"},   {"empty", "(,)"},     {"[-10,10]", "(,)"},
    {"(-10,10)", "(,)"},  {"(,9)", "(,10)"},    {"(,10)", "(,10]"},
    {"[1,4]", "[0,4]"},   {"[1,4]", "[1,5]"},   {"(0,10)", "[0,10]"},
    {"(0,10)", "(0,10]"}, {"(0,10)", "[0,10)"},
  };
  // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-array-to-pointer-decay)
  for (auto const &[super, sub] : non_subsets)
    PQXX_CHECK(
      not traits::from_string(super, c).contains(traits::from_string(sub, c)));
}


void test_range_to_string(pqxx::test::context &)
{
  using range = pqxx::range<int>;
  using ibound = pqxx::inclusive_bound<int>;
  using xbound = pqxx::exclusive_bound<int>;
  using ubound = pqxx::no_bound;

  PQXX_CHECK_EQUAL(pqxx::to_string(range{}), "empty");

  PQXX_CHECK_EQUAL(pqxx::to_string(range{ibound{5}, ibound{8}}), "[5,8]");
  PQXX_CHECK_EQUAL(pqxx::to_string(range{xbound{5}, ibound{8}}), "(5,8]");
  PQXX_CHECK_EQUAL(pqxx::to_string(range{ibound{5}, xbound{8}}), "[5,8)");
  PQXX_CHECK_EQUAL(pqxx::to_string(range{xbound{5}, xbound{8}}), "(5,8)");

  // Unlimited boundaries can use brackets or parentheses.  Doesn't matter.
  // We cheat and use some white-box knowledge of our implementation here.
  PQXX_CHECK_EQUAL(pqxx::to_string(range{ubound{}, ubound{}}), "(,)");
  PQXX_CHECK_EQUAL(pqxx::to_string(range{ubound{}, ibound{8}}), "(,8]");
  PQXX_CHECK_EQUAL(pqxx::to_string(range{ubound{}, xbound{8}}), "(,8)");
  PQXX_CHECK_EQUAL(pqxx::to_string(range{ibound{5}, ubound{}}), "[5,)");
  PQXX_CHECK_EQUAL(pqxx::to_string(range{xbound{5}, ubound{}}), "(5,)");

  // Stretch the buffer budget to the limit:
  auto const bottom{std::numeric_limits<int>::lowest()}, top{bottom + 1};
  range const stretchy{ibound{bottom}, ibound{top}};
  auto const expected{std::format("[{},{}]", bottom, top)};
  PQXX_CHECK_GREATER_EQUAL(pqxx::size_buffer(stretchy), std::size(expected));
  PQXX_CHECK_EQUAL(
    pqxx::to_string(range{ibound{bottom}, ibound{bottom + 1}}), expected);
}


void test_range_to_string_quotes_bounds(pqxx::test::context &)
{
  // For range subtypes such as integer, writing a bound is easy.  But for
  // more flexible types such as text, the text representation quotes and
  // escapes the bounds.
  using range = pqxx::range<std::string>;
  using ibound = pqxx::inclusive_bound<std::string>;
  using ubound = pqxx::no_bound;

  // Text bounds get quoted.
  PQXX_CHECK_EQUAL(
    pqxx::to_string(range{ibound{"a"}, ibound{"b"}}, make_context()),
    "[\"a\",\"b\"]");
  PQXX_CHECK_EQUAL(
    pqxx::to_string(range{ubound{}, ibound{"b"}}, make_context()), "(,\"b\"]");

  // An empty string is not the same thing as an empty (unlimited) bound.
  PQXX_CHECK_EQUAL(
    pqxx::to_string(range{ibound{""}, ibound{"b"}}, make_context()),
    "[\"\",\"b\"]");

  // Special characters in text bounds get escaped.
  // NOLINTBEGIN(modernize-raw-string-literal)
  PQXX_CHECK_EQUAL(
    pqxx::to_string(range{ibound{"a\\b"}, ibound{"b"}}, make_context()),
    "[\"a\\\\b\",\"b\"]");
  PQXX_CHECK_EQUAL(
    pqxx::to_string(range{ibound{"!,\""}, ibound{"\"z"}}, make_context()),
    "[\"!,\\\"\",\"\\\"z\"]");
  PQXX_CHECK_EQUAL(
    pqxx::to_string(range{ibound{"\"\"\""}, ibound{"\\\\\\"}}, make_context()),
    "[\"\\\"\\\"\\\"\",\"\\\\\\\\\\\\\"]");
  // NOLINTEND(modernize-raw-string-literal)

  auto const c{make_context()};
  for (auto const &r :
       {range{ibound{""}, ibound{""}}, range{ibound{""}, ubound{}},
        range{ibound{" (a,"}, ibound{"[b] "}},
        range{ibound{"\"\\"}, ibound{"\\\""}}})
    PQXX_CHECK_EQUAL(pqxx::from_string<range>(pqxx::to_string(r, c), c), r);

  // The backslash in a binary bound's text needs escaping as well.
  using bytes_bound = pqxx::inclusive_bound<pqxx::bytes>;
  PQXX_CHECK_EQUAL(
    pqxx::to_string(
      pqxx::range<pqxx::bytes>{
        bytes_bound{pqxx::bytes{std::byte{0x61}}},
        bytes_bound{pqxx::bytes{std::byte{0x62}}}},
      make_context()),
    "[\"\\\\x61\",\"\\\\x62\"]");

  // A byte inside a multibyte character may look like a backslash.  The
  // quoting is not fooled.
  // NOLINTNEXTLINE(misc-redundant-expression)
  static_assert('\\' == '\x5c');
  range const tough{ibound{"\x83\x5c"}, ibound{"\x83\x5c\\"}};
  PQXX_CHECK_EQUAL(
    pqxx::to_string(
      tough, pqxx::conversion_context{pqxx::encoding_group::two_tier}),
    "[\"\x83\x5c\",\"\x83\x5c\\\\\"]");

#ifdef PQXX_ENABLE_SJIS
  range const katakana{ibound{"\x83\x5c"}, ibound{"\x83\x5c\\"}};
  PQXX_CHECK_EQUAL(
    pqxx::to_string(
      katakana, pqxx::conversion_context{pqxx::encoding_group::sjis}),
    "[\"\x83\x5c\",\"\x83\x5c\\\\\"]");
#endif
}


void test_parse_range(pqxx::test::context &)
{
  using range = pqxx::range<int>;
  using ubound = pqxx::no_bound;
  using traits = pqxx::string_traits<range>;

  std::vector<std::string_view> const empties{"empty", "EMPTY", "eMpTy"};
  for (auto const empty : empties)
    PQXX_CHECK(traits::from_string(empty).empty());

  std::vector<std::string_view> const universals{"(,)", "[,)", "(,]", "[,]"};
  for (auto const univ : universals)
    PQXX_CHECK_EQUAL(
      traits::from_string(univ, make_context()), (range{ubound{}, ubound{}}));

  PQXX_CHECK(
    traits::from_string("(0,10]", make_context())
      .lower_bound()
      .is_exclusive());
  PQXX_CHECK(
    traits::from_string("[0,10]", make_context())
      .lower_bound()
      .is_inclusive());
  PQXX_CHECK(
    traits::from_string("(0,10)", make_context())
      .upper_bound()
      .is_exclusive());
  PQXX_CHECK(
    traits::from_string("[0,10]", make_context())
      .upper_bound()
      .is_inclusive());

  PQXX_CHECK_EQUAL(
    *traits::from_string("(\"0\",\"10\")", make_context())
       .lower_bound()
       .value(),
    0);
  PQXX_CHECK_EQUAL(
    *traits::from_string("(\"0\",\"10\")", make_context())
       .upper_bound()
       .value(),
    10);

  auto const floats{pqxx::string_traits<pqxx::range<double>>::from_string(
    "(0,1.0)", make_context())};
  PQXX_CHECK_GREATER(*floats.lower_bound().value(), -0.001);
  PQXX_CHECK_LESS(*floats.lower_bound().value(), 0.001);
  PQXX_CHECK_GREATER(*floats.upper_bound().value(), 0.999);
  PQXX_CHECK_LESS(*floats.upper_bound().value(), 1.001);
}


void test_parse_bad_range(pqxx::test::context &)
{
  using range = pqxx::range<int>;
  using conv_err = pqxx::conversion_error;
  using traits = pqxx::string_traits<range>;
  std::vector<std::string_view> const bad_ranges{
    "",   "x",       "e",          "empt",       "emptyy",   "()",
    "[]", "(empty)", "(empty, 0)", "(0, empty)", ",",        "(,",
    ",)", "(1,2,3)", "(4,5x)",     "(null, 0)",  "[0, 1.0]", "[1.0, 0]",
  };

  for (auto bad : bad_ranges)
    PQXX_CHECK_THROWS(
      std::ignore = traits::from_string(bad, make_context()), conv_err);
}


void test_range_parser_refuses_sjis(pqxx::test::context &)
{
  pqxx::conversion_context const sjis{
    make_context(pqxx::encoding_group::sjis)};
  pqxx::conversion_context const sjis2004{
    make_context(pqxx::encoding_group::shift_jis_2004)};
  std::string_view const input{"(0,1)"};
#ifdef PQXX_ENABLE_SJIS
  PQXX_CHECK_EQUAL(
    *pqxx::from_string<pqxx::range<int>>(input, sjis).upper_bound().value(),
    1);
  PQXX_CHECK_EQUAL(
    *pqxx::from_string<pqxx::range<int>>(input, sjis2004)
       .upper_bound()
       .value(),
    1);
#else
  PQXX_CHECK_THROWS(
    std::ignore = pqxx::from_string<pqxx::range<int>>(input, sjis),
    pqxx::usage_error);
  PQXX_CHECK_THROWS(
    std::ignore = pqxx::from_string<pqxx::range<int>>(input, sjis2004),
    pqxx::usage_error);
#endif
}


/// Parse ranges lhs and rhs, return their intersection as a string.
template<typename TYPE>
std::string intersect(std::string_view lhs, std::string_view rhs)
{
  using traits = pqxx::string_traits<pqxx::range<TYPE>>;
  auto const c{make_context()};
  return pqxx::to_string(
    traits::from_string(lhs, c) & traits::from_string(rhs, c));
}


void test_range_intersection(pqxx::test::context &)
{
  // Intersections and their expected results, in text form.
  // Each row contains two ranges, and their intersection.
  std::vector<std::array<std::string_view, 3>> const intersections{
    {"empty", "empty", "empty"},
    {"(,)", "empty", "empty"},
    {"[,]", "empty", "empty"},
    {"empty", "[0,10]", "empty"},
    {"(,)", "(,)", "(,)"},
    {"(,)", "(5,8)", "(5,8)"},
    {"(,)", "[5,8)", "[5,8)"},
    {"(,)", "(5,8]", "(5,8]"},
    {"(,)", "[5,8]", "[5,8]"},
    {"(-1000,10)", "(0,1000)", "(0,10)"},
    {"[-1000,10)", "(0,1000)", "(0,10)"},
    {"(-1000,10]", "(0,1000)", "(0,10]"},
    {"[-1000,10]", "(0,1000)", "(0,10]"},
    {"[0,100]", "[0,100]", "[0,100]"},
    {"[0,100]", "[0,100)", "[0,100)"},
    {"[0,100]", "(0,100]", "(0,100]"},
    {"[0,100]", "(0,100)", "(0,100)"},
    {"[0,10]", "[11,20]", "empty"},
    {"[0,10]", "(11,20]", "empty"},
    {"[0,10]", "[11,20)", "empty"},
    {"[0,10]", "(11,20)", "empty"},
    {"[0,10]", "[10,11]", "[10,10]"},
    {"[0,10)", "[10,11]", "empty"},
    {"[0,10]", "(10,11]", "empty"},
    {"[0,10)", "(10,11]", "empty"},
  };
  for (auto const &[left, right, expected] : intersections)
  {
    PQXX_CHECK_EQUAL(intersect<int>(left, right), expected);
    PQXX_CHECK_EQUAL(intersect<int>(right, left), expected);
  }
}


void test_range_conversion(pqxx::test::context &)
{
  std::array<std::string_view, 8> const ranges{
    "empty", "(,)", "(,10)", "(0,)", "[0,10]", "[0,10)", "(0,10]", "(0,10)",
  };

  for (auto const r : ranges)
  {
    auto const shortr{
      pqxx::from_string<pqxx::range<short>>(r, make_context())};
    pqxx::range<int> const intr{shortr};
    PQXX_CHECK_EQUAL(pqxx::to_string(intr), r);
  }
}


constexpr void test_range_is_constexpr(pqxx::test::context &)
{
  // Test compile-time operations.
  using range = pqxx::range<int>;
  using ibound = pqxx::inclusive_bound<int>;

  constexpr ibound one{1}, three{3};
  constexpr range oneone{one, one}, onethree{one, three};
  static_assert(oneone == range{oneone});
  static_assert(oneone != onethree);
  static_assert(onethree.contains(oneone));
}


void test_range_handles_truncation(pqxx::test::context &)
{
  PQXX_CHECK_THROWS(
    std::ignore = pqxx::from_string<pqxx::range<int>>("[1,", make_context()),
    pqxx::conversion_error);
}


void test_range_quotes_wrapped_array(pqxx::test::context &)
{
  using ints = std::vector<int>;
  pqxx::range<ints> const r{
    pqxx::inclusive_bound<ints>{ints{1, 2}},
    pqxx::inclusive_bound<ints>{ints{3, 4}}};
  PQXX_CHECK_EQUAL(
    pqxx::to_string(r, make_context()), "[\"{1,2}\",\"{3,4}\"]");
}


void test_range_of_nasty_type_converts_both_ways(pqxx::test::context &)
{
  using strings = std::vector<std::string>;

  pqxx::connection cx;
  pqxx::work tx{cx};
  tx.exec("CREATE TYPE pg_temp.pqxxtextsrange AS RANGE (subtype = text[])");

  for (std::string const value :
       {"plain", "x,y", "NULL", "a\"b\\c", "{x}", "[x)", " ", ""})
  {
    // We combine each of the test values with an extra string, so that
    // there's always a risk of confusion over how many elements there are if
    // the quoting is not right.
    strings const bound{value, "second"};
    pqxx::range<strings> const r{
      pqxx::inclusive_bound<strings>{bound}, pqxx::no_bound{}};

    // Passing tx tells params which encoding to use when escaping.
    auto const [size, first, second, open, text]{
      tx.exec(
          "SELECT cardinality(lower(x)), (lower(x))[1], (lower(x))[2], "
          "upper_inf(x), x::text "
          "FROM (SELECT $1::pg_temp.pqxxtextsrange AS x) AS q",
          pqxx::params{tx, r})
        .one_row()
        .as<
          int, std::optional<std::string>, std::string, bool, std::string>()};
    PQXX_CHECK_EQUAL(size, 2);
    PQXX_CHECK(first.has_value());
    PQXX_CHECK_EQUAL(first.value_or("(null)"), value);
    PQXX_CHECK_EQUAL(second, "second");
    PQXX_CHECK(open);

    // Roundtrip: parse the server's representation back.
    PQXX_CHECK(
      (pqxx::from_string<pqxx::range<strings>>(text, make_context()) == r));
  }

  // In a range with both lower and upper bounds, check for possible
  // confusion between a comma between bounds and a comma within a bound.
  strings const lower{"a,b", "c"}, upper{"b", "d\"e"};
  pqxx::range<strings> const both{
    pqxx::inclusive_bound<strings>{lower},
    pqxx::exclusive_bound<strings>{upper}};
  PQXX_CHECK(tx.query_value<bool>(
    "SELECT x = pg_temp.pqxxtextsrange($2::text[], $3::text[], '[)') "
    "FROM (SELECT $1::pg_temp.pqxxtextsrange AS x) AS q",
    pqxx::params{tx, both, lower, upper}));

  PQXX_CHECK(tx.query_value<bool>(
    std::format(
      "SELECT {}::pg_temp.pqxxtextsrange = $1::pg_temp.pqxxtextsrange",
      tx.quote(both)),
    pqxx::params{tx, both}));
}


PQXX_REGISTER_TEST(test_range_construct);
PQXX_REGISTER_TEST(test_range_equality);
PQXX_REGISTER_TEST(test_range_empty);
PQXX_REGISTER_TEST(test_range_contains);
PQXX_REGISTER_TEST(test_float_range_contains);
PQXX_REGISTER_TEST(test_range_subset);
PQXX_REGISTER_TEST(test_range_to_string);
PQXX_REGISTER_TEST(test_range_to_string_quotes_bounds);
PQXX_REGISTER_TEST(test_parse_range);
PQXX_REGISTER_TEST(test_parse_bad_range);
PQXX_REGISTER_TEST(test_range_parser_refuses_sjis);
PQXX_REGISTER_TEST(test_range_intersection);
PQXX_REGISTER_TEST(test_range_conversion);
PQXX_REGISTER_TEST(test_range_is_constexpr);
PQXX_REGISTER_TEST(test_range_handles_truncation);
PQXX_REGISTER_TEST(test_range_quotes_wrapped_array);
PQXX_REGISTER_TEST(test_range_of_nasty_type_converts_both_ways);
} // namespace

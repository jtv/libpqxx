#include <pqxx/pqxx>

#include "helpers.hxx"


namespace
{
/// Connect to the database, passing `app_name` for its `application_name`.
/** Does not do any quoting or escaping.  The caller will have to do that.
 */
pqxx::connection
connect(std::string const &app_name, pqxx::sl loc = pqxx::sl::current())
{
  return pqxx::connection{std::format("application_name={}", app_name), loc};
}


/// Extract the application name from a connection's connection string.
/** Does not do any un-escaping, does not remove quotes.  This is deliberate.
 *
 * Also does not handle much in the way of weird inputs.  It just looks for
 * the first instance of "application_name=" and goes from there.  This is
 * because I'm lazy and I see no substantial security risks in this.
 */
std::string app_name(pqxx::connection const &cx)
{
  constexpr std::string_view const marker{"application_name="};
  std::string const &all{cx.connection_string()};

  auto const intro{all.find(marker)};
  auto start{intro + std::size(marker)};
  if (start == std::string::npos)
    return "";

  // Space around the equals sign is optional (although we assume for finding
  // the entry we need that there's none before the equals sign).
  for (; std::isspace(all.at(start)); ++start)
    if (start == std::size(all))
      return "";

  std::size_t here{start}, end{};
  if (all.at(here) == '\'')
  {
    // Quoted string.
    ++here;
    for (bool esc{false};
         (here < std::size(all)) and ((all.at(here) != '\'') or esc); ++here)
      esc = (all.at(here) == '\\' and not esc);

    // clang-tidy rule bug:
    // NOLINTBEGIN(cert-dcl03-c)
    assert(here < std::size(all));
    assert(all.at(here) == '\'');
    // NOLINTEND(cert-dcl03-c)

    // Skip closing quote.
    end = here + 1;
  }
  else
  {
    // Simple string.  Just stop at the next space, or end of string.
    // This find() can return npos, but that's fine here.
    end = all.find(' ', start);
  }
  return all.substr(start, end - start);
}


/// Check that the connection's application name is as expected.
void check_connect_string(
  std::string const &in, std::string const &expected,
  pqxx::sl loc = pqxx::sl::current())
{
  auto const cx{connect(in, loc)};
  PQXX_CHECK_EQUAL(
    app_name(cx), expected, "Connection string value did not match.", loc);

  // Check that connection_string() produced a valid, more or less equivalent
  // connection string.
  pqxx::connection{cx.connection_string()};
}


void test_connection_string_escapes(pqxx::test::context &)
{
  // If there are no special characters, quotes are optional.
  check_connect_string("hello", "hello");
  check_connect_string("'hello'", "hello");

  // Embedded spaces need quoting (but no escaping).
  check_connect_string("x.y", "x.y");
  check_connect_string("'x y'", "'x y'");
  check_connect_string("'x\ty'", "'x\ty'");
  check_connect_string("'x\ny'", "'x\ny'");
  check_connect_string("'x\ry'", "'x\ry'");
  check_connect_string("'x\fy'", "'x\fy'");
  check_connect_string("'x\vy'", "'x\vy'");

  // Tricky: leading & trailing space.
  check_connect_string(" ' foo ' ", "' foo '");

  // This gets quoted because of the space, not because of the backslashes.
  check_connect_string("'x \\\\y'", "'x \\\\y'");

  // TODO: Use raw strings once Visual Studio copes with backslashes there.

  // NOLINTNEXTLINE(modernize-raw-string-literal)
  check_connect_string("\\\\r\\\\n", "\\\\r\\\\n");

  // Embedded quotes need escaping (but not necessarily quoting).
  check_connect_string("don\\'t", "don\\'t");
}


/// Convenience alias for a long, long name.
using parser = pqxx::internal::connection_string_parser;


void test_connection_string_parser_accepts_empty_string(pqxx::test::context &)
{
  parser const p{""};
  auto const [keys, values]{p.parse()};
  PQXX_CHECK(keys.empty());
  PQXX_CHECK(values.empty());
}


void test_connection_string_parser_accepts_connection_string(
  pqxx::test::context &tctx)
{
  int const timeout{tctx.make_num(10) + 5};
  parser const p{std::format("connect_timeout={}", timeout).c_str()};
  auto const [keys, values]{p.parse()};
  PQXX_CHECK_EQUAL(std::size(keys), std::size(values));
  PQXX_CHECK_EQUAL(std::size(keys), 1u);
  PQXX_CHECK_EQUAL(std::string{keys.at(0)}, "connect_timeout");
  PQXX_CHECK_EQUAL(pqxx::from_string<int>(values.at(0)), timeout);
}


void test_connection_string_parser_deduplicates(pqxx::test::context &tctx)
{
  auto const name1{tctx.make_name()}, name2{tctx.make_name()};
  parser const p{
    std::format("application_name={} application_name={}", name1, name2)
      .c_str()};
  auto const [keys, values]{p.parse()};
  PQXX_CHECK_EQUAL(std::size(keys), std::size(values));
  PQXX_CHECK_EQUAL(std::size(keys), 1u);
  PQXX_CHECK_EQUAL((std::string{keys.at(0)}), "application_name");
  PQXX_CHECK_EQUAL((std::string{values.at(0)}), name2);
}


void test_connection_string_parser_unquotes(pqxx::test::context &)
{
  parser const p1{"application_name='q u o t e d'"};
  auto const [k1, v1]{p1.parse()};
  PQXX_CHECK_EQUAL(std::size(k1), 1u);
  PQXX_CHECK_EQUAL(std::string{v1.at(0)}, "q u o t e d");
}


void test_connection_string_parser_unescapes(pqxx::test::context &)
{
  parser const p1{"application_name=can\\'t"};
  auto const [k1, v1]{p1.parse()};
  PQXX_CHECK_EQUAL(std::size(k1), 1u);
  PQXX_CHECK_EQUAL(std::string{v1.at(0)}, "can't");
}


void test_connection_string_can_be_zview(pqxx::test::context &)
{
  pqxx::connection const cx_without_params{pqxx::zview{}};
  PQXX_CHECK(cx_without_params.is_open());

  pqxx::connection const cx_with_params{
    pqxx::zview{}, std::array<std::pair<pqxx::zview, std::string>, 1u>{
                     {{"connect_timeout", "5"}}}};
  PQXX_CHECK(cx_with_params.is_open());
}


void test_connection_string_can_be_c_string(pqxx::test::context &)
{
  pqxx::connection const cx_without_params{""};
  PQXX_CHECK(cx_without_params.is_open());

  pqxx::connection const cx_with_params{
    "", std::array<std::pair<pqxx::zview, std::string>, 1u>{
          {{"connect_timeout", "5"}}}};
  PQXX_CHECK(cx_with_params.is_open());
}


void test_connection_string_can_be_string(pqxx::test::context &)
{
  pqxx::connection const cx_without_params{std::string{}};
  PQXX_CHECK(cx_without_params.is_open());

  pqxx::connection const cx_with_params{
    std::string{}, std::array<std::pair<pqxx::zview, std::string>, 1u>{
                     {{"connect_timeout", "5"}}}};
  PQXX_CHECK(cx_with_params.is_open());
}


/// Shorthand: censor `message` using the default replacement.
[[nodiscard]] std::string censor(std::string_view message)
{
  return pqxx::internal::censor_connection_error(message);
}


/// Shorthand: censor `message` using `replacement`.
[[nodiscard]] std::string
censor(std::string_view message, std::string_view replacement)
{
  return pqxx::internal::censor_connection_error(message, replacement);
}


void test_censor_connection_error(pqxx::test::context &)
{
  PQXX_CHECK_EQUAL(censor("", ""), "");
  PQXX_CHECK_EQUAL(censor("user=foo", "X"), "user=foo");
  PQXX_CHECK_EQUAL(censor("password=hullo"), "password=*****");
  PQXX_CHECK_EQUAL(censor("passwor"), "passwor");
  PQXX_CHECK_EQUAL(censor("password"), "password");
  PQXX_CHECK_EQUAL(censor("password="), "password=");
  PQXX_CHECK_EQUAL(censor("password=n"), "password=*****");
  PQXX_CHECK_EQUAL(censor("password=password=foo bar"), "password=***** bar");
  PQXX_CHECK_EQUAL(
    censor("user=me password=one password=two"),
    "user=me password=***** password=*****");
  PQXX_CHECK_EQUAL(
    censor("postgresql://moi:secrid@foo.com"),
    "postgresql://moi:*****@foo.com");
  PQXX_CHECK_EQUAL(
    censor("postgresql://moi:secrid@foo.com"),
    "postgresql://moi:*****@foo.com");
  PQXX_CHECK_EQUAL(
    censor("postgres://moi:secrid@foo.com"), "postgres://moi:*****@foo.com");
}


void test_censor_hides_keyword_password_variants(pqxx::test::context &tctx)
{
  std::string const pw{tctx.make_name()};
  std::string const host{tctx.make_name()};
  std::string const spaced{
    censor(std::format("password = {} host={}", pw, host))};
  PQXX_CHECK_NOT_STR_CONTAINS(spaced, pw);
  PQXX_CHECK_STR_CONTAINS(spaced, std::format("host={}", host));

  std::string const space_before{
    censor(std::format("password ={} host={}", pw, host))};
  PQXX_CHECK_NOT_STR_CONTAINS(space_before, pw);

  std::string const space_after{
    censor(std::format("password= {} host={}", pw, host))};
  PQXX_CHECK_NOT_STR_CONTAINS(space_after, pw);

  std::string const extrapw{tctx.make_name()};
  std::string const quoted{
    censor(std::format("password='{} {}' host={}", pw, extrapw, host))};
  PQXX_CHECK_NOT_STR_CONTAINS(quoted, pw);
  PQXX_CHECK_NOT_STR_CONTAINS(quoted, extrapw);
  PQXX_CHECK_STR_CONTAINS(quoted, std::format("host={}", host));

  std::string const escaped_quote{
    censor(R"(password='it\'s secret' host=db)")};
  PQXX_CHECK_NOT_STR_CONTAINS(escaped_quote, "secret");
  PQXX_CHECK_STR_CONTAINS(escaped_quote, "host=db");

  std::string const unterminated{
    censor(std::format("password='{} {}", pw, extrapw))};
  PQXX_CHECK_NOT_STR_CONTAINS(unterminated, pw);
  PQXX_CHECK_NOT_STR_CONTAINS(unterminated, extrapw);

  std::string const quoted_space{
    censor(std::format("password='{} {}' host={}", pw, extrapw, host))};
  PQXX_CHECK_NOT_STR_CONTAINS(quoted_space, pw);
  PQXX_CHECK_NOT_STR_CONTAINS(quoted_space, extrapw);
  PQXX_CHECK_STR_CONTAINS(quoted_space, std::format("host={}", host));

  // Other whitespace can also separate fields.  At least don't leak.
  PQXX_CHECK_NOT_STR_CONTAINS(
    censor(std::format("password={}\thost={}", pw, host)), pw);
  PQXX_CHECK_NOT_STR_CONTAINS(
    censor(std::format("password={}\nhost={}", pw, host)), pw);
  PQXX_CHECK_NOT_STR_CONTAINS(
    censor(std::format("password={}\r\nhost={}", pw, host)), pw);

  PQXX_CHECK_EQUAL(
    censor(std::format("sslpassword={} host={}", pw, host)),
    std::format("sslpassword=***** host={}", host));

  PQXX_CHECK_EQUAL(
    censor(std::format("host={} password={}", host, pw)),
    std::format("host={} password=*****", host));

  std::string const in_quotes{
    censor(std::format("error in \"host={} password={} port=x\"", host, pw))};
  PQXX_CHECK_NOT_STR_CONTAINS(in_quotes, pw);
  PQXX_CHECK_STR_CONTAINS(in_quotes, std::format("host={}", host));
}


void test_censor_hides_uri_passwords(pqxx::test::context &tctx)
{
  std::string const user{tctx.make_name("u")};
  std::string const pw{tctx.make_name()};
  std::string const host{std::format("{}.exmple.com", tctx.make_name("h"))};
  std::string const extrauser{tctx.make_name("u")};
  std::string const extrapw{tctx.make_name()};
  for (std::string_view const scheme : {"postgresql", "postgres"})
  {
    std::string const plain{
      censor(std::format("{}://{}:{}@{}/app", scheme, user, pw, host))};
    PQXX_CHECK_NOT_STR_CONTAINS(plain, pw);
    PQXX_CHECK_STR_CONTAINS(plain, host);

    int const port{tctx.make_num(65535)};
    std::string const with_port{censor(
      std::format(
        "{}://{}:{}@{}:{}/app?sslmode=require", scheme, user, pw, host,
        port))};
    PQXX_CHECK_NOT_STR_CONTAINS(with_port, pw);
    PQXX_CHECK_STR_CONTAINS(with_port, std::format("{}:{}", host, port));
    PQXX_CHECK_STR_CONTAINS(with_port, "sslmode=require");

    // IPv6 host.
    std::string const ipv6{
      censor(std::format("{}://{}:{}@[::1]:{}/app", scheme, user, pw, port))};
    PQXX_CHECK_NOT_STR_CONTAINS(ipv6, pw);
    PQXX_CHECK_STR_CONTAINS(ipv6, std::format("[::1]:{}", port));

    std::string const broken_ipv6{censor(
      std::format(
        "end of string reached when looking for matching \"]\" in IPv6 host "
        "address in URI: \"{}://{}:{}@[::1\"",
        scheme, user, pw))};
    PQXX_CHECK_NOT_STR_CONTAINS(broken_ipv6, pw);

    std::string const query{
      censor(std::format("{}:///app?host=/tmp&password={}", scheme, pw))};
    PQXX_CHECK_NOT_STR_CONTAINS(query, pw);
    PQXX_CHECK_STR_CONTAINS(query, "/app");

    std::string const query_mid{censor(
      std::format("{}://db/app?password={}&sslmode=require", scheme, pw))};
    PQXX_CHECK_NOT_STR_CONTAINS(query_mid, pw);

    std::string const encoded{
      censor(std::format("{}://{}:hun%40ter%202@db/app", scheme, user))};
    PQXX_CHECK_NOT_STR_CONTAINS(encoded, "hun");
    PQXX_CHECK_NOT_STR_CONTAINS(encoded, "ter");

    std::string const two{censor(
      std::format(
        "{}://{}:{}@{}/app and {}://{}:{}@db2/app", scheme, user, pw, host,
        scheme, extrauser, extrapw))};
    PQXX_CHECK_NOT_STR_CONTAINS(two, pw);
    PQXX_CHECK_NOT_STR_CONTAINS(two, extrapw);
    PQXX_CHECK_STR_CONTAINS(two, "db2/app");
  }

  std::string const mixed{censor(
    std::format("password={} postgres://{}:{}@db/app", pw, user, extrapw))};
  PQXX_CHECK_NOT_STR_CONTAINS(mixed, pw);
  PQXX_CHECK_NOT_STR_CONTAINS(mixed, extrapw);
}


void test_censor_leaves_harmless_messages_alone(pqxx::test::context &tctx)
{
  // These are real libpq error messages.  There's nothing secret in
  // them, and users need to be able to read them.
  std::vector<std::string> const messages{
    std::format(
      "FATAL:  password authentication failed for user \"{}\"",
      tctx.make_name()),
    "fe_sendauth: no password supplied",
    "could not connect to postgresql server",
    "invalid connection option \"passwrd\"",
    // NOLINTNEXTLINE(modernize-raw-string-literal)
    "missing \"=\" after \"x\" in connection info string",
    "see postgresql.conf for details"};
  for (std::string_view const msg : messages)
    PQXX_CHECK_EQUAL(censor(msg), std::string{msg});

  std::string const user{tctx.make_name("u")};
  std::string const host{std::format("{}.exmple.com", tctx.make_name("h"))};
  int const port{tctx.make_num(65535)};

  std::vector<std::string> const nonsecret{
    {std::format("postgresql://{}.example.com/app", host),
     std::format(
       "postgresql://{}.example.com:{}/app?sslmode=require", host, port),
     std::format("postgres://{}.example.com/app", host), "postgresql:///app",
     std::format("postgresql://[::1]:{}/app", port)},
  };
  for (std::string_view const uri : nonsecret)
    PQXX_CHECK_EQUAL(censor(uri), std::string{uri});

  // A username without a password is not secret either.  At the very least,
  // the host should still be visible.
  PQXX_CHECK_STR_CONTAINS(
    censor(std::format("postgresql://{}@{}.example.com/app", user, host)),
    std::format("{}.example.com/app", host));
}


void test_censor_replacement(pqxx::test::context &tctx)
{
  using pqxx::internal::censor_connection_error;

  std::string const user{tctx.make_name()};
  std::string const pw{tctx.make_name()};
  std::string const host{tctx.make_name()};

  PQXX_CHECK_EQUAL(
    censor_connection_error(
      std::format("password={} host={}", pw, host), "[redacted]"),
    std::format("password=[redacted] host={}", host));

  // An empty replacement should simply remove the password.
  PQXX_CHECK_EQUAL(
    censor_connection_error(std::format("password={} host={}", pw, host), ""),
    std::format("password= host={}", host));
  PQXX_CHECK_NOT_STR_CONTAINS(
    censor_connection_error(
      std::format("postgresql://{}:{}@{}/app", user, pw, host), ""),
    pw);

  // Censorship is not recursive.  The replacement does not get censored.
  PQXX_CHECK_EQUAL(
    censor_connection_error(
      std::format("password={} host={}", pw, host), "password=x"),
    std::format("password=password=x host={}", host));
  PQXX_CHECK_EQUAL(
    censor_connection_error(
      std::format("password={} host={}", pw, host), "postgresql://"),
    std::format("password=postgresql:// host={}", host));
}


std::function<std::string(pqxx::broken_connection const &)> const get_what{
  [](pqxx::broken_connection const &error) { return error.what(); }};


void test_connection_error_hides_uri_password(pqxx::test::context &tctx)
{
  // Trigger a libpq error message that contains the full connection URI,
  // including the password.  The password gets censored.
  for (std::string_view const scheme : {"postgresql", "postgres"})
  {
    std::string const user{tctx.make_name()};
    std::string const pw{tctx.make_name("secret")};
    std::string const uri{std::format("{}://{}:{}@[::1", scheme, user, pw)};
    std::string const text{std::format("connection({})", uri)};

    std::string const what{pqxx::test::check_throws(
      [&uri] { pqxx::connection{uri}; }, text.c_str(),
      "Did not get expected broken_connection error.", pqxx::sl::current(),
      get_what)};
    PQXX_CHECK_NOT_STR_CONTAINS(what, pw);
  }
}


PQXX_REGISTER_TEST(test_connection_string_escapes);
PQXX_REGISTER_TEST(test_connection_string_parser_accepts_empty_string);
PQXX_REGISTER_TEST(test_connection_string_parser_accepts_connection_string);
PQXX_REGISTER_TEST(test_connection_string_parser_deduplicates);
PQXX_REGISTER_TEST(test_connection_string_parser_unquotes);
PQXX_REGISTER_TEST(test_connection_string_parser_unescapes);
PQXX_REGISTER_TEST(test_connection_string_can_be_zview);
PQXX_REGISTER_TEST(test_connection_string_can_be_c_string);
PQXX_REGISTER_TEST(test_connection_string_can_be_string);
PQXX_REGISTER_TEST(test_censor_connection_error);
PQXX_REGISTER_TEST(test_censor_hides_keyword_password_variants);
PQXX_REGISTER_TEST(test_censor_hides_uri_passwords);
PQXX_REGISTER_TEST(test_censor_leaves_harmless_messages_alone);
PQXX_REGISTER_TEST(test_censor_replacement);
PQXX_REGISTER_TEST(test_connection_error_hides_uri_password);
} // namespace

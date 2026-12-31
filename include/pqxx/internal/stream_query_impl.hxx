/* Code for parts of pqxx::internal::stream_query.
 *
 * These definitions need to be in a separate file in order to iron out
 * circular dependencies between headers.
 */
#ifndef PQXX_INTERNAL_STREAM_QUERY_IMPL_HXX
#define PQXX_INTERNAL_STREAM_QUERY_IMPL_HXX

namespace pqxx::internal
{
template<typename... TYPE>
inline stream_query<TYPE...>::stream_query(
  transaction_base &tx, std::string_view query, char_finder_func *finder,
  conversion_context c) :
        transaction_focus{tx, "stream_query", c.loc},
        m_char_finder{finder},
        m_ctx{c}
{
  assert(finder != nullptr);
  auto const r{tx.exec(std::format("COPY ({}) TO STDOUT", query), m_ctx.loc)};
  r.expect_columns(sizeof...(TYPE), m_ctx.loc);
  r.no_rows(m_ctx.loc);
  register_me(m_ctx.loc);
}


// C++23: Replace iteration fittings with std::generator.
/// Minimal iterator for stream_query.
/** Just barely enough to support range-based "for" loops on @ref stream_query.
 * It's so minimal, it isn't even an `input_iterator`.
 *
 * Do not assume that anything beyond that works: post-increment, comparison to
 * anything other than `end()`, assignment between iterators on different
 * streams, and probably several more common and sensible things to do with
 * iterators are all anathema here.
 */
template<typename... TYPE> class stream_query_iterator final
{
  using stream_t = stream_query<TYPE...>;

public:
  using value_type = std::tuple<TYPE...>;
  using difference_type = long;

  stream_query_iterator(stream_t &home, sl loc) :
          m_home(&home),
          m_line{typename stream_query<TYPE...>::line_handle(
            nullptr, pqxx::internal::pq::pqfreemem)},
          m_created_loc{loc}
  {
    consume_line(loc);
  }

  stream_query_iterator(stream_query_iterator const &) = delete;
  stream_query_iterator(stream_query_iterator &&) = delete;
  ~stream_query_iterator() = default;

  stream_query_iterator &operator=(stream_query_iterator const &) = delete;
  stream_query_iterator &operator=(stream_query_iterator &&) = delete;

  /// Pre-increment.
  /** We don't even support post-increment, because we only do what's needed
   * for range-based `for` loops.
   */
  stream_query_iterator &operator++() &
  {
    // clang-tidy rule bug:
    // NOLINTNEXTLINE(cert-dcl03-c)
    assert(not done());
    consume_line(m_created_loc);
    return *this;
  }

  /// Dereference.  There's no caching in here, so don't repeat calls.
  value_type operator*() const
  {
    return m_home->parse_line(std::string_view{m_line.get(), m_line_size});
  }

  /// Are we at the end?
  bool operator==(stream_query_end_iterator) const noexcept { return done(); }

  /// Do we have more iterations to go?
  bool operator!=(stream_query_end_iterator) const noexcept
  {
    return not done();
  }

  friend bool
  operator==(stream_query_end_iterator, stream_query_iterator const &i)
  {
    return i.done();
  }

  friend bool
  operator!=(stream_query_end_iterator, stream_query_iterator const &i)
  {
    return not i.done();
  }

private:
  /// Have we finished?
  [[nodiscard]] bool done() const noexcept { return m_home->done(); }

  /// Read a line from the stream, store it in the iterator.
  /** Replaces the newline at the end with a tab, as a sentinel to simplify
   * (and thus hopefully speed up) the field parsing loop.
   */
  void consume_line(sl loc) &
  {
    auto [line, size]{m_home->read_line(loc)};
    m_line = std::move(line);
    m_line_size = size;
    if (m_line)
    {
      // We know how many fields to expect.  Replace the newline at the end
      // with the field separator, so the parsing loop only needs to scan for a
      // tab, not a tab or a newline.
      char *const ptr{m_line.get()};
      // clang-tidy rule bug:
      // NOLINTNEXTLINE(cert-dcl03-c)
      assert(ptr[m_line_size] == '\n');
      ptr[m_line_size] = '\t';
    }
  }

  stream_t *const m_home = nullptr;

  /// Last COPY line we read, allocated by libpq.
  typename stream_t::line_handle m_line;

  /// Length of the last COPY line we read.
  std::size_t m_line_size = 0u;

  /// A `std::source_location` for where this object was created.
  sl const m_created_loc;
};


template<typename... TYPE> inline auto stream_query<TYPE...>::begin() &
{
  return stream_query_iterator<TYPE...>{*this, m_ctx.loc};
}


template<typename... TYPE>
inline std::pair<typename stream_query<TYPE...>::line_handle, std::size_t>
stream_query<TYPE...>::read_line(sl loc) &
{
  // clang-tidy rule bug:
  // NOLINTNEXTLINE(cert-dcl03-c)
  assert(not done());

  internal::gate::connection_stream_from gate{trans().conn()};
  try
  {
    auto [line, size]{gate.read_copy_line(loc)};
    if (line) [[likely]]
    {
      // The size includes a newline, which we ignore.
      assert(size > 0u);
    }
    else
    {
      // This is how we get told the iteration is finished.
      close();
    }
    return std::make_pair(std::move(line), line ? size - 1u : 0u);
  }
  catch (std::exception const &)
  {
    close();
    throw;
  }
}


template<has_from_bin... TYPE>
inline stream_query_bin<TYPE...>::stream_query_bin(
  transaction_base &tx, std::string_view query, sl loc) :
        transaction_focus{tx, "stream_query_bin", loc},
        m_line{nullptr, nullptr}
{
  auto const r{tx.exec(
    std::format("COPY ({}) TO STDOUT WITH (FORMAT BINARY)", query), loc)};
  r.expect_columns(sizeof...(TYPE), loc);
  r.no_rows(loc);
  register_me(loc);
}


/// Leading "signature" on a binary COPY stream.  Includes terminating zero.
constexpr zview bin_copy_signature{"PGCOPY\n\xff\r\n"};
static_assert(bin_copy_signature.size() == 10u);


/// Check binary COPY header, return payload.
inline constexpr std::string_view
check_bin_copy_header(std::string_view line, sl loc)
{
  if (not line.starts_with(bin_copy_signature))
    throw internal_error{
      "Binary COPY data did not start with expected signature.", loc};

  // The signature's length includes the zero at the end.
  constexpr std::size_t sig_len{bin_copy_signature.size() + 1u};
  // The (fixed part of) the header starts with the signature, including the
  // terminating zero, followed by two 32-bit fields.
  constexpr std::size_t header_len{sig_len + 4u + 4u};
  if (line.size() < header_len)
    throw internal_error{
      std::format(
        "Did not receive full signature and header for binary stream: "
        "need {} bytes, got {}.",
        header_len, line.size()),
      loc};
  if (line.at(bin_copy_signature.size()) != '\0')
    throw internal_error{"No zero byte at end of binary COPY header.", loc};
  assert(line.at(sig_len - 2u) == '\n');

  // After the fixed-length header, there's 8 bytes of fixed metadata followed
  // by the payload.
  std::string_view const metadata{line.substr(sig_len)};

  // The first 2 bytes of metadata are flags for critical issues.  They must
  // be zero.
  unsigned const critical_flags{extract_bytefield<>(metadata, 0u, 2u)};
  if (critical_flags != 0u)
  {
    if ((critical_flags & 0x01) != 0x0)
      throw usage_error{
        "COPY output seems to contain obsolete OID fields.", loc};
    else
      throw usage_error{
        std::format(
          "Unexpected critical flag set in COPY header: {:#06x}.  Your "
          "libpqxx may "
          "need updating.",
          critical_flags),
        loc};
  }

  // The next two bytes contain backward-compatible format flags.  We ignore
  // those, at least until we know of something in there we might want to pay
  // attention to.

  // Next, the 32-bit length field for an optional "header extension"
  // (currently always zero).
  std::size_t const header_extension_length{
    extract_bytefield<>(metadata, 4u, 8u)};
  if (header_extension_length > 65536)
    throw internal_error{
      std::format(
        "Suspiciously long header extension: {} bytes.",
        header_extension_length),
      loc};

  // The number of bytes from the beginning of the metadata view to the
  // beginning of the first line header.
  std::size_t const metadata_to_payload{8u + header_extension_length};
  if (metadata_to_payload > metadata.size())
    throw usage_error{"Truncated binary COPY header.", loc};

  // The header extension length field is the last fixed item in the header.
  // Skip past that, as well as the header extension itself.
  auto const payload{metadata.substr(metadata_to_payload)};

  if (std::size(payload) < 2u)
    throw internal_error{std::format(
      "Expected at least 2 bytes of binary tuple payload, got {}.",
      std::size(payload))};

  return payload;
}


#ifndef NDEBUG
static_assert(
  check_bin_copy_header(
    "PGCOPY\n\xff\r\n\0\0\0\0\0\0\0\0\0hello"sv, sl::current()) == "hello");
static_assert(
  check_bin_copy_header(
    "PGCOPY\n\xff\r\n\0\0\0\0\0\0\0\0\x03nnnhello"sv, sl::current()) ==
  "hello");
static_assert(
  check_bin_copy_header(
    "PGCOPY\n\xff\r\n\0\0\0\xff\xff\0\0\0\0hello"sv, sl::current()) ==
  "hello");
#endif


template<has_from_bin... TYPE>
inline void stream_query_bin<TYPE...>::read_line(sl loc) &
{
  assert(not done());
  pqxx::internal::gate::connection_stream_from gate{trans().conn()};
  try
  {
    auto [line, size]{gate.read_copy_line(loc)};
    m_line = std::move(line);
    if (not m_line) [[unlikely]]
      throw broken_connection{"Stream ended unexpectedly.", loc};

    m_fields = std::string_view{m_line.get(), size};
  }
  catch (std::exception const &)
  {
    close();
    throw;
  }
  check_done(loc);
}


template<has_from_bin... TYPE>
inline void stream_query_bin<TYPE...>::check_done(sl loc) &
{
  std::size_t sz{std::size(m_fields)};
  if ((sz == 2u) and (extract_bytefield<>(m_fields, 0u, 2u) == 0xffff))
  {
    // Arguably we should do this in close(), but if things go horribly
    // wrong, it's probably better to just close the stream without fully
    // wrapping up.
    pqxx::internal::gate::connection_stream_from gate{trans().conn()};
    // (Not using structured binding due to a false positive from Infer.)
    auto const line{gate.read_copy_line(loc)};
    if (line.first)
      throw broken_connection{"Stream produced data beyond end."};

    close();
  }
}


/// Minimal iterator type for @ref query_stream_bin.
template<typename... TYPE> class binstream_iterator final
{
  using stream_t = stream_query_bin<TYPE...>;

public:
  using value_type = std::tuple<TYPE...>;
  using difference_type = long;

  binstream_iterator(stream_t &home, sl loc) :
          m_home(&home), m_created_loc{loc}
  {}

  binstream_iterator(binstream_iterator const &) = delete;
  binstream_iterator(binstream_iterator &&) = delete;
  ~binstream_iterator() = default;

  binstream_iterator &operator=(binstream_iterator const &) = delete;
  binstream_iterator &operator=(binstream_iterator &&) = delete;

  /// Pre-increment.
  /** We don't even support post-increment, because we only do what's needed
   * for range-based `for` loops.
   */
  binstream_iterator &operator++() &
  {
    // clang-tidy rule bug:
    // NOLINTNEXTLINE(cert-dcl03-c)
    assert(not done());
    m_home->read_line(m_created_loc);
    return *this;
  }

  /// Dereference.  There's no caching in here, so don't repeat calls.
  value_type operator*() const { return m_home->parse_line(m_created_loc); }

  /// Are we at the end?
  bool operator==(stream_query_end_iterator) const noexcept { return done(); }

  /// Do we have more iterations to go?
  bool operator!=(stream_query_end_iterator) const noexcept
  {
    return not done();
  }

  friend bool
  operator==(stream_query_end_iterator, binstream_iterator const &i)
  {
    return i.done();
  }

  friend bool
  operator!=(stream_query_end_iterator, binstream_iterator const &i)
  {
    return not i.done();
  }

private:
  /// Have we finished?
  [[nodiscard]] bool done() const noexcept { return m_home->done(); }

  stream_t *const m_home = nullptr;

  /// A `std::source_location` for where this object was created.
  sl const m_created_loc;
};


template<has_from_bin... TYPE> inline auto stream_query_bin<TYPE...>::begin() &
{
  // The compiler calls begin(), so we don't get to pass a source_location.
  // Usually the location where begin() gets called is of no particular
  // interest, so we'll have to use the creation location instead.
  auto const loc{focus_created_loc()};

  // In the binary format, we receive a header along with the first line, so
  // we need to treat that a little differently.
  //
  // This is why we've got separate m_line and m_fields members: that first
  // line contains a header before we get to the `m_line` part.
  read_line(loc);

  // Overwrite m_fields for the first line, restricting it to just its
  // payload part.  On future lines, the payload is all we'll get.
  m_fields = check_bin_copy_header(m_fields, loc);

  // After stripping away the header from `m_line`, we can check for EOF.
  check_done(loc);
  return binstream_iterator<TYPE...>{*this, loc};
}
} // namespace pqxx::internal
#endif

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
        transaction_focus{tx, "stream_query"}, m_char_finder{finder}, m_ctx{c}
{
  assert(finder != nullptr);
  auto const r{tx.exec(std::format("COPY ({}) TO STDOUT", query), m_ctx.loc)};
  r.expect_columns(sizeof...(TYPE), m_ctx.loc);
  r.expect_rows(0, m_ctx.loc);
  register_me();
}


// TODO: Replace with generator?  Could be faster (local vars vs. members).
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
      assert(ptr[size] == '\n');
      ptr[size] = '\t';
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
    auto line{gate.read_copy_line(loc)};
    if (not line.first) [[unlikely]]
    {
      // This is how we get told the iteration is finished.
      close();
    }
    return line;
  }
  catch (std::exception const &)
  {
    close();
    throw;
  }
}


template<has_from_bin... TYPE>
inline stream_query_bin<TYPE...>::stream_query_bin(
  transaction_base &tx, std::string_view query, conversion_context c) :
        transaction_focus{tx, "stream_query"}, m_ctx{c}
{
  auto const r{tx.exec(
    std::format("COPY ({}) TO STDOUT WITH (FORMAT BIN)", query), m_ctx.loc)};
  r.expect_columns(sizeof...(TYPE), m_ctx.loc);
  r.expect_rows(0, m_ctx.loc);
  register_me();
}


/// Leading "signature" on a binary COPY stream.  PostgreSQL zero-terminates.
constexpr zview bin_copy_signature{"PGCOPY\n\377\r\n"};
static_assert(bin_copy_signature.size() == 10);


/// Check binary COPY header, return payload.
constexpr std::string_view check_bin_copy_header(std::string_view line, sl loc)
{
  // The (fixed part of) the header starts with the signature, including the
  // terminating zero, followed by two 32-bit fields.
  constexpr std::size_t header_len{bin_copy_signature.size() + 1u + 4u + 4u};
  if (not line.starts_with(bin_copy_signature))
    throw internal_error{
      "Binary COPY data did not start with expected signature.", loc};
  if (line.size() < header_len)
    throw internal_error{
      std::format(
        "Did not receive full signature and header for binary stream: "
        "need {} bytes, got {}.",
        header_len, line.size()),
      loc};
  if (line.at(bin_copy_signature.size()) != '\0')
    throw internal_error{"No zero byte at end of binary COPY header.", loc};

  // Extract a byte from metadata.
  auto const extract_byte{[](std::string_view meta, std::size_t index) {
    assert(index < std::size(meta));
    return unsigned{static_cast<unsigned char>(meta[index])};
  }};

  // Extract a fixed-length numeric or bit field from metadata.
  auto const extract_field{
    [extract_byte](std::string_view meta, std::size_t ifrom, std::size_t ito) {
      static_assert(sizeof(unsigned) > 1);
      assert(ifrom < ito);
      assert((ito - ifrom) <= sizeof(unsigned));
      assert(ito <= meta.size());
      unsigned out{0u};
      for (std::size_t i{ifrom}; i < ito; ++i)
        out = (out << 8) | extract_byte(meta, i);
      return out;
    }};

  std::string_view const metadata{line.substr(bin_copy_signature.size() + 1u)};

  // The first 2 bytes are flags for critical issues.  They must be zero.
  unsigned const critical_flags{extract_field(metadata, 0u, 2u)};
  if (critical_flags != 0u)
  {
    if ((critical_flags & 0x01) != 0x0)
      throw usage_error{
        "COPY output seems to contain obsolete OID fields.", loc};
    else
      throw usage_error{
        std::format(
          "Unexpected critical flag set in COPY header: {:#04x}.  Your "
          "libpqxx may "
          "need updating.",
          critical_flags),
        loc};
  }

  // The next two bytes contain backward-compatible format flags.  We ignore
  // those.

  // Next, the 32-bit length field for an optional "header extension"
  // (currently always zero).
  std::size_t const header_extension_length{extract_field(metadata, 4u, 8u)};

  // The header extension length field is the last fixed item in the header.
  // Return everything after that.
  return line.substr(header_len + header_extension_length);
}


template<has_from_bin... TYPE>
inline auto stream_query_bin<TYPE...>::begin(sl loc) &
{
  // In the binary format, we receive a header along with the first line, so
  // we need to treat that a little differently.
  //
  // This is why we've got separate m_line and m_fields members: that first
  // line contains a header before we get to the `m_line` part.
  auto [line, size]{read_line(loc)};
  m_line = line;
  m_fields = check_bin_copy_header(std::string_view{line.get(), size}, loc);
  return stream_query_iterator<TYPE...>{*this, m_ctx.loc};
}


} // namespace pqxx::internal
#endif

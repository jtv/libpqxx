/** Implementation of the pqxx::stream_from class.
 *
 * pqxx::stream_from enables optimized batch reads from a database table.
 *
 * Copyright (c) 2000-2026, Jeroen T. Vermeulen.
 *
 * See COPYING for copyright license.  If you did not receive a file called
 * COPYING with this source code, please notify the distributor of this
 * mistake, or contact the author.
 */
#include "pqxx-source.hxx"

#include <cassert>
#include <cstring>
#include <string_view>

#include "pqxx/internal/header-pre.hxx"

#include "pqxx/internal/encodings.hxx"
#include "pqxx/internal/gates/connection-stream_from.hxx"
#include "pqxx/stream_from.hxx"
#include "pqxx/transaction_base.hxx"

#include "pqxx/internal/header-post.hxx"


namespace
{
pqxx::internal::char_finder_func *get_finder(pqxx::transaction_base const &tx)
{
  pqxx::sl const loc{pqxx::sl::current()};
  auto const group{tx.conn().get_encoding_group(loc)};
  return pqxx::internal::get_char_finder<'\t', '\\'>(group, loc);
}


constexpr std::string_view stream_from_name{"stream_from"};
} // namespace


pqxx::stream_from
pqxx::stream_from::query(transaction_base &tx, std::string_view q, sl loc)
{
  pqxx::internal::refuse_sjis(tx.conn().get_encoding_group(), loc);
#include "pqxx/internal/ignore-deprecated-pre.hxx"
  return {tx, from_query, q, loc};
#include "pqxx/internal/ignore-deprecated-post.hxx"
}


pqxx::stream_from::stream_from(
  transaction_base &tx, from_query_t, std::string_view query, sl loc) :
        transaction_focus{tx, stream_from_name, loc},
        m_char_finder{get_finder(tx)}
{
  tx.exec(std::format("COPY ({}) TO STDOUT", query), loc).no_rows(loc);
  register_me(loc);
}


pqxx::stream_from::stream_from(
  transaction_base &tx, from_table_t, std::string_view table, sl loc) :
        transaction_focus{tx, stream_from_name, table, loc},
        m_char_finder{get_finder(tx)}
{
  tx.exec(std::format("COPY {} TO STDOUT", tx.quote_name(table)), loc)
    .no_rows(loc);
  register_me(loc);
}


pqxx::stream_from::stream_from(
  transaction_base &tx, std::string_view table, std::string_view columns,
  from_table_t, sl loc) :
        transaction_focus{tx, stream_from_name, table, loc},
        m_char_finder{get_finder(tx)}
{
  if (std::empty(columns)) [[unlikely]]
    tx.exec(std::format("COPY {} TO STDOUT", table), loc).no_rows(loc);
  else [[likely]]
    tx.exec(std::format("COPY {}({}) TO STDOUT", table, columns), loc)
      .no_rows(loc);
  register_me(loc);
}


pqxx::stream_from::stream_from(
  transaction_base &tx, std::string_view unquoted_table,
  std::string_view columns, from_table_t, int, sl loc) :
        stream_from{
          tx, tx.conn().quote_table(unquoted_table), columns, from_table, loc}
{}


pqxx::stream_from pqxx::stream_from::raw_table(
  transaction_base &tx, std::string_view path, std::string_view columns,
  sl loc)
{
  return {tx, path, columns, from_table, loc};
}


pqxx::stream_from pqxx::stream_from::table(
  transaction_base &tx, table_path path,
  std::initializer_list<std::string_view> columns, sl loc)
{
  auto const &cx{tx.conn()};
  pqxx::internal::refuse_sjis(tx.conn().get_encoding_group(), sl::current());
#include "pqxx/internal/ignore-deprecated-pre.hxx"
  return raw_table(tx, cx.quote_table(path), cx.quote_columns(columns), loc);
#include "pqxx/internal/ignore-deprecated-post.hxx"
}


pqxx::stream_from::~stream_from() noexcept
{
  try
  {
    close();
  }
  catch (std::exception const &e)
  {
    reg_pending_error(e.what(), sl::current());
  }
}


pqxx::stream_from::raw_line pqxx::stream_from::get_raw_line(sl loc)
{
  if (*this)
  {
    internal::gate::connection_stream_from gate{trans().conn()};
    try
    {
      raw_line line{gate.read_copy_line(loc)};
      if (line.second > 0u) [[likely]]
      {
        // Strip trailing newline.
        assert(line.first.get()[line.second - 1u] == '\n');
        return raw_line{std::move(line.first), line.second - 1u};
      }
      else if (line.first == nullptr)
      {
        close();
        return line;
      }
      return line;
    }
    catch (std::exception const &)
    {
      close();
      throw;
    }
  }
  else
  {
    return std::make_pair(
      std::unique_ptr<char[], void (*)(void const *)>{nullptr, nullptr}, 0u);
  }
}


void pqxx::stream_from::close()
{
  if (not m_finished) [[unlikely]]
  {
    m_finished = true;
    unregister_me();
  }
}


void pqxx::stream_from::complete(sl loc)
{
  if (m_finished)
    return;
  try
  {
    // Flush any remaining lines - libpq will automatically close the stream
    // when it hits the end.
    bool done{false};
    while (not done)
    {
      [[maybe_unused]] auto [line, size] = get_raw_line(loc);
      done = not line.get();
    }
  }
  catch (broken_connection const &)
  {
    close();
    throw;
  }
  catch (std::exception const &e)
  {
    reg_pending_error(e.what(), loc);
  }
  close();
}


void pqxx::stream_from::parse_line(sl loc)
{
  if (m_finished) [[unlikely]]
    return;

  m_fields.clear();

  auto const [line, sz] = get_raw_line(loc);
  if (line.get() == nullptr)
  {
    m_finished = true;
    return;
  }

  if (sz >= (std::numeric_limits<decltype(sz)>::max() / 2))
    throw range_error{"Stream produced a ridiculously long line.", loc};

  // The line size we got included a newline at the end, which we ignore.
  assert(sz > 0u);

  // Make room for unescaping the line.  It's a pessimistic size.
  //
  // This is the only place where we modify m_row.  MAKE SURE THE BUFFER DOES
  // NOT GET RESIZED while we're working, because we're working with views into
  // its buffer.
  m_row.resize(sz);

  char const *const line_begin{line.get()};
  std::string_view const line_view{line_begin, sz};

  // Output iterator for unescaped text.
  char *write{m_row.data()};

  // The pointer cannot be null at this point.  But we initialise field_begin
  // with this value, and carry it around the loop, and it can later become
  // null.  Static analysis in clang-tidy then likes to assume a case where
  // field_begin is null, and deduces from this that "write" must have been
  // null -- and so it marks "*write" as a null pointer dereference.
  //
  // This assertion tells clang-tidy just what it needs in order to deduce
  // that *write never dereferences a null pointer.

  // clang-tidy rule bug:
  // NOLINTNEXTLINE(cert-dcl03-c)
  assert(write != nullptr);

  // Beginning of current field in m_row, or nullptr for null fields.
  char const *field_begin{write};

  std::size_t offset{0};
  while (offset < sz)
  {
    auto const stop_char{m_char_finder(line_view, offset, loc)};
    // clang-tidy rule bug:
    // NOLINTNEXTLINE(cert-dcl03-c)
    assert(stop_char <= sz);
    // Copy the text we have so far.  It's got no special characters in it.
    std::memcpy(write, &line_begin[offset], stop_char - offset);
    write += (stop_char - offset);
    if (stop_char >= sz)
      break;
    offset = stop_char;

    char const special{line_begin[stop_char]};
    ++offset;
    if (special == '\t')
    {
      // Field separator.  End the field.
      // End the field.
      if (field_begin == nullptr)
        m_fields.emplace_back();
      else
        m_fields.emplace_back(field_begin, write - field_begin);

      // Set up for the next field.
      field_begin = write;
    }
    else
    {
      // Escape sequence.

      // clang-tidy rule bug:
      // NOLINTNEXTLINE(cert-dcl03-c)
      assert(special == '\\');
      if ((offset) >= sz)
        throw failure{"Row ends in backslash", loc};

      // The database will only escape ASCII characters, so no need to use
      // the glyph scanner.
      char const escaped{line_begin[offset++]};
      if (escaped == 'N')
      {
        // Null value.
        if (write != field_begin)
          throw failure{"Null sequence found in nonempty field", loc};
        field_begin = nullptr;
        // (If there's any characters _after_ the null we'll just crash.)
      }
      *write++ = pqxx::internal::unescape_char(escaped);
    }
  }

  // End the last field here.
  if (field_begin == nullptr)
  {
    m_fields.emplace_back();
  }
  else
  {
    m_fields.emplace_back(field_begin, write - field_begin);
  }

  // DO NOT shrink m_row to fit.  We're carrying string_views pointing into
  // the buffer.  (Also, how useful would shrinking really be?)
}


std::vector<std::string_view> const *pqxx::stream_from::read_row(sl loc) &
{
  parse_line(loc);
  return m_finished ? nullptr : &m_fields;
}

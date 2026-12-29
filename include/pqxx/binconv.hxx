/* Binary conversion definitions.
 *
 * DO NOT INCLUDE THIS FILE DIRECTLY; include pqxx/stringconv instead.
 *
 * Copyright (c) 2000-2026, Jeroen T. Vermeulen.
 *
 * See COPYING for copyright license.  If you did not receive a file called
 * COPYING with this source code, please notify the distributor of this
 * mistake, or contact the author.
 */
#ifndef PQXX_BINCONV_HXX
#define PQXX_BINCONV_HXX

#if !defined(PQXX_HEADER_PRE)
#  error "Include libpqxx headers as <pqxx/header>, not <pqxx/header.hxx>."
#endif

#include <string_view>

#include "pqxx/util.hxx"


namespace pqxx
{
/**
 * @defgroup binaryconversion Binary conversion
 *
 * @warning This is still _experimental._  Everything may change.
 *
 * Communication with the database server by default happens mostly in a text
 * format (see @ref stringconversion).
 *
 * For high-performance applications, however, some communication can be done
 * in PostgreSQL's binary format instead.  In particular, to execute a query
 * that produces only supported column types, you can stream it in binary
 * format using @ref pqxx::transaction_base::stream_binary().
 *
 * This file defines generic items for converting between that binary format
 * and client-side C++ types.  This conversion is generally faster than the
 * equivalent text conversion.  Not necessarily _always_ though, so as with
 * all optimisation work... measure first.
 *
 * You can extend the binary conversion API with your own conversion
 * definitions, by defining `pqxx::bin_traits<T>` for your own type `T`.  Be
 * warned, however: the server does not send any type information beyond the
 * length of the field.  It is up to the application to ensure that its
 * client-side C++ types match what the server will actually send.
 */
//@{

template<typename TYPE> struct bin_traits final
{
  /// Parse an instance of `TYPE` from its binary representation.
  /** @param data The exact binary-format input for the value, without any
   *   extraneous data.
   */
  [[nodiscard]] static inline constexpr TYPE
  from_bin(std::string_view data, sl loc = sl::current()) = delete;
};


/// Concept: Does `TYPE` support conversion from binary format?
template<typename TYPE>
concept has_from_bin = requires(TYPE t, std::string_view v, sl loc) {
  t = pqxx::bin_traits<TYPE>::from_bin(v, loc);
};


/// Parse a `TYPE` value from its binary representation.
template<has_from_bin TYPE>
[[nodiscard]] inline constexpr TYPE
from_bin(std::string_view data, sl loc = sl::current())
{
  return bin_traits<TYPE>::from_bin(data, loc);
}
//@}
} // namespace pqxx

#endif

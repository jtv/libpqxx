/** Transaction focus: types which monopolise a transaction's attention.
 *
 * Copyright (c) 2000-2026, Jeroen T. Vermeulen.
 *
 * See COPYING for copyright license.  If you did not receive a file called
 * COPYING with this source code, please notify the distributor of this
 * mistake, or contact the author.
 */
#ifndef PQXX_TRANSACTION_FOCUS_HXX
#define PQXX_TRANSACTION_FOCUS_HXX

#if !defined(PQXX_HEADER_PRE)
#  error "Include libpqxx headers as <pqxx/header>, not <pqxx/header.hxx>."
#endif

#include "pqxx/util.hxx"

namespace pqxx
{
/// Base class for things that monopolise a transaction's attention.
/** You probably won't need to use this class.  But it can be useful to _know_
 * that a given libpqxx class is derived from it.
 *
 * Pipelines, SQL statements, and data streams are examples of classes derived
 * from `transaction_focus`.  In any given transaction, only one object of
 * such a class can be active at any given time.
 */
class PQXX_LIBEXPORT transaction_focus
{
public:
#include "pqxx/internal/ignore-deprecated-pre.hxx"

  transaction_focus(
    transaction_base &t, std::string_view cname, std::string_view oname,
    sl loc) :
          m_trans{&t},
          m_classname{cname},
          m_name{oname},
          m_focus_created_loc{loc}
  {}

  transaction_focus(
    transaction_base &t, std::string_view cname, std::string &&oname, sl loc) :
          m_trans{&t},
          m_classname{cname},
          m_name{std::move(oname)},
          m_focus_created_loc{loc}
  {}

  transaction_focus(transaction_base &t, std::string_view cname, sl loc) :
          m_trans{&t}, m_classname{cname}, m_focus_created_loc{loc}
  {}

#include "pqxx/internal/ignore-deprecated-post.hxx"

  transaction_focus() = delete;
  transaction_focus(transaction_focus const &) = delete;
  transaction_focus &operator=(transaction_focus const &) = delete;
  ~transaction_focus() = default;

  /// Class name, for human consumption.
  [[nodiscard]] constexpr std::string_view classname() const noexcept
  {
    return m_classname;
  }

  /// Name for this object, if the caller passed one; empty string otherwise.
  [[nodiscard]] std::string_view name() const & noexcept { return m_name; }

  [[nodiscard]] std::string description() const
  {
    return pqxx::internal::describe_object(m_classname, m_name);
  }

#include "pqxx/internal/ignore-deprecated-pre.hxx"
  transaction_focus(transaction_focus &&other, sl loc = sl::current()) :
          m_trans{other.m_trans},
          m_classname{other.m_classname},
          m_focus_created_loc{other.m_focus_created_loc},
          m_registered{other.m_registered}
  {
    // This is a bit more complicated than you might expect.  The transaction
    // has a backpointer to the focus, and we need to transfer that to the new
    // focus.
    move_name_and_registration(other, loc);
  }

  transaction_focus &operator=(transaction_focus &&other)
  {
    if (&other != this)
    {
      if (m_registered)
        unregister_me();
      m_trans = other.m_trans;
      m_classname = other.m_classname;
      m_focus_created_loc = other.m_focus_created_loc;
      move_name_and_registration(other, sl::current());
    }
    return *this;
  }
#include "pqxx/internal/ignore-deprecated-post.hxx"

protected:
  void register_me(sl);
  void unregister_me() noexcept { unregister_me(focus_created_loc()); }
  void unregister_me(sl loc) noexcept;
  void reg_pending_error(std::string const &, sl) noexcept;
  [[nodiscard]] bool registered() const noexcept { return m_registered; }

  /// A `std::source_location` for where the derived object was created.
  [[nodiscard]] sl focus_created_loc() const noexcept
  {
    return m_focus_created_loc;
  }

#include "pqxx/internal/ignore-deprecated-pre.hxx"
  /// The transaction focused on this `transaction_focus`.
  [[nodiscard]] transaction_base &trans() noexcept { return *m_trans; }
  /// The transaction focused on this `transaction_focus`.
  [[nodiscard]] transaction_base const &trans() const noexcept
  {
    return *m_trans;
  }
#include "pqxx/internal/ignore-deprecated-post.hxx"

  // NOLINTBEGIN(
  //    cppcoreguidelines-non-private-member-variables-in-classes,
  //    misc-non-private-member-variables-in-classes
  // )
  [[deprecated(
    "This will become private.  Use trans() instead.")]] transaction_base
    *m_trans;
  // NOLINTEND(
  //    cppcoreguidelines-non-private-member-variables-in-classes,
  //    misc-non-private-member-variables-in-classes
  // )

private:
  /// Perform part of a move operation.
  void move_name_and_registration(transaction_focus &other, sl loc)
  {
    bool const reg{other.m_registered};
    // Unregister the original while it still owns its name.
    if (reg)
      other.unregister_me(loc);
    // Now!  Quick!  Steal that name.
    m_name = std::move(other.m_name);
    // Now that we own the name, register ourselves instead.
    if (reg)
      this->register_me(loc);
  }

  std::string_view m_classname;
  std::string m_name;
  sl m_focus_created_loc;
  bool m_registered = false;
};
} // namespace pqxx
#endif

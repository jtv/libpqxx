#ifndef PQXX_INTERNAL_GATES_CONNECTION_TRANSACTION_HXX
#define PQXX_INTERNAL_GATES_CONNECTION_TRANSACTION_HXX

#include <pqxx/internal/callgate.hxx>

namespace pqxx
{
class connection;
} // namespace pqxx

namespace pqxx::internal::gate
{
class PQXX_PRIVATE connection_transaction final : callgate<connection>
{
  friend class pqxx::transaction_base;

  explicit constexpr connection_transaction(reference x) noexcept : super(x) {}

  template<typename STRING>
  result exec(STRING const &query, std::string_view desc, sl loc)
  {
    return home().exec(query, desc, loc);
  }

  result exec(
    std::shared_ptr<std::string> const &query, std::string_view desc, sl loc)
  {
    return home().exec(query, desc, true, loc);
  }

  template<typename STRING> result exec(STRING query, sl loc)
  {
    return home().exec(query, "", loc);
  }

  void register_transaction(transaction_base *t, sl loc)
  {
    home().register_transaction(t, loc);
  }
  void unregister_transaction(transaction_base *t, sl loc) noexcept
  {
    home().unregister_transaction(t, loc);
  }

  auto read_copy_line(sl loc) { return home().read_copy_line(loc); }
  void write_copy_line(std::string_view line, sl loc)
  {
    home().write_copy_line(line, loc);
  }
  void end_copy_write(sl loc) { home().end_copy_write(loc); }

  result exec_prepared(
    std::string_view statement, internal::c_params const &args, sl loc)
  {
    return home().exec_prepared(statement, args, loc);
  }

  result
  exec_params(std::string_view query, internal::c_params const &args, sl loc)
  {
    return home().exec_params(query, args, loc);
  }
};
} // namespace pqxx::internal::gate
#endif

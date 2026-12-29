#ifndef PQXX_INTERNAL_GATES_TRANSACTION_TRANSACTION_FOCUS_HXX
#define PQXX_INTERNAL_GATES_TRANSACTION_TRANSACTION_FOCUS_HXX

#include <pqxx/internal/callgate.hxx>

#include "pqxx/transaction_base.hxx"

namespace pqxx::internal::gate
{
class PQXX_PRIVATE transaction_transaction_focus final
        : callgate<transaction_base>
{
  friend class pqxx::transaction_focus;

  explicit constexpr transaction_transaction_focus(reference x) noexcept :
          super(x)
  {}

  void register_focus(transaction_focus *focus, sl loc)
  {
    home().register_focus(focus, loc);
  }
  void unregister_focus(transaction_focus *focus, sl loc) noexcept
  {
    home().unregister_focus(focus, loc);
  }
  void register_pending_error(zview error, sl loc)
  {
    home().register_pending_error(error, loc);
  }
  void register_pending_error(std::string &&error, sl loc)
  {
    home().register_pending_error(std::move(error), loc);
  }
};
} // namespace pqxx::internal::gate
#endif

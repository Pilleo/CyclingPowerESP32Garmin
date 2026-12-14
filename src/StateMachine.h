#ifndef STATE_MACHINE_H
#define STATE_MACHINE_H

#include <utility>
#include <variant>

template <class... Ts> struct Overloaded : Ts... {
  using Ts::operator()...;
};
template <class... Ts> Overloaded(Ts...) -> Overloaded<Ts...>;

template <class Variant, class... Visitors>
auto match(Variant &&variant, Visitors &&...visitors) -> decltype(auto) {
  return std::visit(Overloaded{std::forward<Visitors>(visitors)...},
                    std::forward<Variant>(variant));
}

#endif // STATE_MACHINE_H

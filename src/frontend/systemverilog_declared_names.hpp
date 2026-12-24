// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/support/symbol.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::frontend {

/// The constants and types declared so far in the lexical scopes around the
/// parser's position (IEEE 1800-2023 23.9). A name is declared before its use
/// in a declaration (6.21), so this tells `[name]` as an array size from
/// `[name]` as an associative index type (7.4.2, 7.8). Imported names are
/// the package member table's.
class SystemVerilogDeclaredNames {
public:
  enum class Kind {
    // A parameter, an enumeration literal or a genvar.
    constant,
    // A typedef, a type parameter or a class.
    type,
  };

  /// A scope from its construction to its destruction. Names it declared are
  /// then forgotten; those it hid are visible again.
  class Scope {
  public:
    explicit Scope(SystemVerilogDeclaredNames& names)
        : names_(names)
        , first_(names.declared_.size()) {}
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    ~Scope() { names_.leave(first_); }

  private:
    friend class SystemVerilogDeclaredNames;
    SystemVerilogDeclaredNames& names_;
    std::size_t first_;
  };

  void declare(const std::string_view name, const Kind kind) {
    declare(support::systemverilog_symbol(name), Entry { kind, { } });
  }

  /// Declares class `name`, whose own names are those `body` holds; they stay
  /// known under `identity` (`p::C`) for `C::N` and for derived classes.
  void declare_class(
      const std::string_view name, const std::string_view identity) {
    declare(support::systemverilog_symbol(name),
        Entry { Kind::type, support::systemverilog_symbol(identity) });
  }
  void retain_class(const std::string_view identity, const Scope& body) {
    auto& members = classes_[support::systemverilog_symbol(identity)];
    for (auto index = body.first_; index < declared_.size(); ++index) {
      const auto name = declared_[index].first;
      members.insert_or_assign(name, visible_.at(name));
    }
  }

  /// Declares what class `identity` declares and inherits (8.13), as a
  /// class derived from it does. A name scope `derived` has declared, such as
  /// a parameter of the derived class, hides the inherited one (8.14, 23.9).
  void inherit(const std::string_view identity,
      const Scope* const derived = nullptr) {
    const auto found = classes_.find(support::systemverilog_symbol(identity));
    if (found == classes_.end()) return;
    std::unordered_set<support::SymbolId, support::SymbolHash> own;
    for (auto index = derived != nullptr ? derived->first_ : declared_.size();
         index < declared_.size(); ++index) {
      own.insert(declared_[index].first);
    }
    for (const auto& [name, entry] : found->second) {
      if (!own.contains(name)) declare(name, entry);
    }
  }

  [[nodiscard]] std::optional<Kind> find(const std::string_view name) const {
    return kind_in(visible_, name);
  }

  /// The identity of the class `name` names; empty when it names none.
  [[nodiscard]] std::string class_identity(const std::string_view name) const {
    const auto found = visible_.find(support::systemverilog_symbol(name));
    return found == visible_.end()
        ? std::string { }
        : std::string { support::SymbolTable::global().text(
              found->second.class_identity) };
  }
  [[nodiscard]] bool knows_class(const std::string_view identity) const {
    return classes_.contains(support::systemverilog_symbol(identity));
  }
  [[nodiscard]] std::optional<Kind> find_in_class(
      const std::string_view identity, const std::string_view name) const {
    const auto owner = classes_.find(support::systemverilog_symbol(identity));
    return owner == classes_.end() ? std::nullopt
                                   : kind_in(owner->second, name);
  }

private:
  struct Entry {
    Kind kind { Kind::constant };
    support::SymbolId class_identity;
  };
  using Names = std::unordered_map<support::SymbolId, Entry, support::SymbolHash>;

  [[nodiscard]] static std::optional<Kind> kind_in(
      const Names& names, const std::string_view name) {
    const auto found = names.find(support::systemverilog_symbol(name));
    return found == names.end() ? std::nullopt
                                : std::optional { found->second.kind };
  }

  void declare(const support::SymbolId name, const Entry entry) {
    const auto [position, added] = visible_.try_emplace(name, entry);
    declared_.emplace_back(name,
        added ? std::nullopt : std::optional { position->second });
    if (!added) position->second = entry;
  }

  void leave(const std::size_t first) {
    while (declared_.size() > first) {
      const auto& [name, hidden] = declared_.back();
      if (hidden) {
        visible_.insert_or_assign(name, *hidden);
      } else {
        visible_.erase(name);
      }
      declared_.pop_back();
    }
  }

  Names visible_;
  // Each declaration in effect, in order, with the entry it hid.
  std::vector<std::pair<support::SymbolId, std::optional<Entry>>> declared_;
  std::unordered_map<support::SymbolId, Names, support::SymbolHash> classes_;
};

} // namespace fsim::frontend

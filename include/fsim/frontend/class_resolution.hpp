// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/frontend/design.hpp"
#include "fsim/frontend/diagnostic.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace fsim::frontend {

/// Resolve SystemVerilog class declarations and handle types in one merged
/// project snapshot. Diagnostics are appended transactionally; declarations
/// retain their source spellings and gain canonical identities on success.
[[nodiscard]] bool resolve_systemverilog_classes(
    ParsedDesign& design,
    std::vector<Diagnostic>& diagnostics);

// Whether `name`, a simple identifier, is the reserved word `this` or
// `super`, which name the running object (IEEE 1800-2023 8.11, 8.15).
[[nodiscard]] constexpr bool systemverilog_running_object(
    const std::string_view name) noexcept
{
    return name == "this" || name == "super";
}

// Keeps operand 0 of `selection`, a marked static member selection, as the
// handle the member is selected through (IEEE 1800-2023 8.9, 8.10, 8.25;
// Expression::systemverilog_static_receiver). `this` and `super` are
// dropped: the selection denotes the running class's member without them.
void keep_systemverilog_static_receiver(Expression& selection);

/// The owner of a class scope selection `C#(...)::m` (IEEE 1800-2017
/// 8.25.1): the parameterized selection bound to class `C`'s canonical
/// declaration identity. Consumers outside the frontend obtain the owner
/// type here rather than reconstructing frontend types themselves.
[[nodiscard]] std::shared_ptr<const Type> systemverilog_class_scope_owner(
    const Type& selection, const support::ScopedName& declaration_identity);

/// The marker of a built-in method called on an instance container class
/// property (`obj.q.size()`, IEEE 1800-2023 7.5.1, 7.10.2, 7.12.3): the
/// marked methods the container method lowering reads, push_back its own
/// marker, and any other method the generic container method marker. Shared
/// by the source resolver and the binder of compiled library classes.
[[nodiscard]] support::ExpressionMarker systemverilog_container_method_marker(
    support::BuiltinMethod method);

namespace generate_class_detail {

// The scope path of a generate block: its enclosing blocks' labels, then
// its own when it has one.
[[nodiscard]] inline support::ScopedName join_scope(
    const support::ScopedName& path, const std::string& label) {
  if (label.empty()) return path;
  return path.child(label);
}

template <typename Body, typename Visitor>
void visit_body(Body& body, const support::ScopedName& path,
    const std::string& branch, Visitor& visit);

[[nodiscard]] inline std::string join_branch(
    const std::string& branch, const std::size_t region,
    const std::string_view arm) {
  auto step = std::to_string(region) + std::string{arm};
  return branch.empty() ? step : branch + "/" + step;
}

template <typename Regions, typename Visitor>
void visit_regions(Regions& regions, const support::ScopedName& path,
    const std::string& branch, Visitor& visit) {
  for (std::size_t index = 0; index < regions.size(); ++index) {
    auto& region = regions[index];
    visit_body(region.then_body, join_scope(path, region.then_scope),
        join_branch(branch, index, "t"), visit);
    visit_body(region.else_body, join_scope(path, region.else_scope),
        join_branch(branch, index, "e"), visit);
    for (std::size_t alternative = 0;
         alternative < region.alternatives.size(); ++alternative) {
      visit_body(region.alternatives[alternative].body,
          join_scope(path, region.alternatives[alternative].scope),
          join_branch(
              branch, index, "a" + std::to_string(alternative)),
          visit);
    }
  }
}

template <typename Body, typename Visitor>
void visit_body(Body& body, const support::ScopedName& path,
    const std::string& branch, Visitor& visit) {
  for (auto& declaration : body.systemverilog_classes) {
    if constexpr (std::is_invocable_v<Visitor&, decltype(declaration),
                      const support::ScopedName&, const std::string&>) {
      visit(declaration, path, branch);
    } else {
      visit(declaration, path);
    }
  }
  visit_regions(body.generate_regions, path, branch, visit);
}

}  // namespace generate_class_detail

/// Calls `visit(declaration, scope_path)` for each class declared directly
/// in a generate body of `unit` (IEEE 1800-2017 27.3, 8.2). `scope_path` is
/// the chain of enclosing generate block labels, empty when the body adds
/// no named scope. A class declared in a generate block is local to that
/// block's scope, so its identity is library, unit, scope_path and name,
/// which lets lexical lookup from the
/// block walk outward through the enclosing scopes. A visitor taking a
/// third argument also receives the branch path: the arm chosen in each
/// enclosing conditional or case generate region. Arms of one region are
/// alternatives, at most one of which is instantiated (IEEE 1800-2017
/// 27.5), so classes under different arms may share a scope path.
template <typename Unit, typename Visitor>
void for_each_generate_class(Unit& unit, Visitor&& visit) {
  generate_class_detail::visit_regions(
      unit.generate_regions, support::ScopedName{}, std::string{}, visit);
}

}  // namespace fsim::frontend

// SPDX-License-Identifier: Apache-2.0
// The members of the SystemVerilog packages a compilation knows (IEEE
// 1800-2023 26.3, 26.6): part of the design model, used by the parser and by
// the commands that read compiled packages back.
#include "fsim/frontend/parser.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::frontend {

void SystemVerilogPackageMembers::add(const DesignUnit& package) {
  auto& record = packages_[package.name];
  const auto member = [&](const std::string& name,
                          const SystemVerilogPackageMember kind) {
    record.members.try_emplace(name, kind);
  };
  const auto literals = [&](const Type& type) {
    for (const auto& literal : type.enumeration_literals) {
      member(literal, SystemVerilogPackageMember::value);
    }
  };
  for (const auto& parameter : package.parameters) {
    member(parameter.name, parameter.kind == ParameterKind::Type
            ? SystemVerilogPackageMember::type
            : SystemVerilogPackageMember::value);
    literals(parameter.type);
  }
  for (const auto& variable : package.variables) {
    member(variable.name, SystemVerilogPackageMember::value);
    literals(variable.type);
  }
  for (const auto& signal : package.signals) {
    member(signal.name, SystemVerilogPackageMember::value);
    literals(signal.type);
  }
  // A typedef of a class, of a specialization of one, or of such a typedef
  // names a class (6.18, 8.25).
  const auto names_class = [&](const Type& type) {
    if (type.systemverilog_virtual_interface || type.named_type.empty()) {
      return false;
    }
    const auto written = named_type_name(type);
    // (The actuals of `C#(8)::t` are those of C, whatever t is.)
    if (!type.systemverilog_class_declaration.empty()
        || (!written.scoped()
            && !type.systemverilog_class_parameter_actuals.empty())) {
      return true;
    }
    if (written.scoped()) {
      return written.size() == 2U
          && find(written.first(), written.last(), {})
              == SystemVerilogPackageMember::class_type;
    }
    if (const auto earlier = record.members.find(written.last());
        earlier != record.members.end()) {
      return earlier->second == SystemVerilogPackageMember::class_type;
    }
    return std::ranges::any_of(package.systemverilog_classes,
        [&](const SystemVerilogClassDeclaration& declared) {
          return !declared.is_forward_declaration
              && declared.name == written.last();
        });
  };
  for (const auto& alias : package.type_aliases) {
    member(alias.name, alias.type.systemverilog_container
            ? SystemVerilogPackageMember::unpacked_type
            : names_class(alias.type) ? SystemVerilogPackageMember::class_type
                                      : SystemVerilogPackageMember::type);
    literals(alias.type);
    for (const auto& literal : alias.enum_literals) {
      member(literal.name, SystemVerilogPackageMember::value);
    }
  }
  for (const auto& function : package.functions) {
    member(function.name, SystemVerilogPackageMember::value);
  }
  for (const auto& task : package.tasks) {
    member(task.name, SystemVerilogPackageMember::value);
  }
  for (const auto& let : package.systemverilog_lets) {
    member(let.name, SystemVerilogPackageMember::value);
  }
  // A sequence or property declaration (IEEE 1800-2023 16.8, 16.12).
  for (const auto& declaration : package.systemverilog_assertion_declarations) {
    if (declaration.kind != SystemVerilogAssertionDeclarationKind::Checker) {
      member(declaration.name, SystemVerilogPackageMember::value);
      record.assertion_declarations.push_back(declaration);
    }
  }
  for (const auto& covergroup : package.systemverilog_covergroups) {
    member(covergroup.name, SystemVerilogPackageMember::type);
  }
  for (const auto& declared : package.systemverilog_classes) {
    member(declared.name, SystemVerilogPackageMember::class_type);
  }
  record.imports = package.systemverilog_imports;
  record.exports = package.systemverilog_exports;
  record.wildcard_references.insert(
      package.systemverilog_wildcard_references.begin(),
      package.systemverilog_wildcard_references.end());
}

void SystemVerilogPackageMembers::add_member(const std::string_view package,
    const std::string_view member, const SystemVerilogPackageMember kind) {
  packages_[std::string { package }].members.try_emplace(
      std::string { member }, kind);
}

SystemVerilogPackageMember SystemVerilogPackageMembers::find(
    const std::string_view package, const std::string_view member,
    const SystemVerilogPackageMemberLookup& fallback) const {
  std::vector<std::string_view> visiting;
  return find(package, member, fallback, visiting);
}

std::optional<SystemVerilogPackageAssertions>
SystemVerilogPackageMembers::assertions(const std::string_view package,
    const SystemVerilogPackageAssertionLookup& fallback) const {
  const auto record = packages_.find(std::string { package });
  if (record != packages_.end()) {
    return SystemVerilogPackageAssertions { record->second.assertion_declarations, {} };
  }
  if (fallback) {
    return fallback(package);
  }
  return std::nullopt;
}

SystemVerilogPackageMember SystemVerilogPackageMembers::find(
    const std::string_view package, const std::string_view member,
    const SystemVerilogPackageMemberLookup& fallback,
    std::vector<std::string_view>& visiting) const {
  const auto record = packages_.find(std::string { package });
  if (record == packages_.end()) {
    return fallback ? fallback(package, member)
                    : SystemVerilogPackageMember::none;
  }
  if (std::ranges::find(visiting, package) != visiting.end()) {
    return SystemVerilogPackageMember::none;
  }
  if (const auto found = record->second.members.find(std::string { member });
      found != record->second.members.end()) {
    return found->second;
  }
  // An export carries on a member of a package the package imports; a
  // wildcard export of a wildcard import carries on only the names the
  // package refers to (IEEE 1800-2023 26.6).
  visiting.push_back(package);
  for (const auto& exported : record->second.exports) {
    if ((exported.package == "*" && !exported.name.empty())
        || (!exported.name.empty() && exported.name != member)) {
      continue;
    }
    for (const auto& imported : record->second.imports) {
      if ((exported.package != "*" && exported.package != imported.package)
          || (!imported.name.empty() && imported.name != member)) {
        continue;
      }
      if (exported.name.empty() && imported.name.empty()
          && !record->second.wildcard_references.contains(
              std::string { member })) {
        continue;
      }
      const auto kind = find(imported.package, member, fallback, visiting);
      if (kind != SystemVerilogPackageMember::none) {
        visiting.pop_back();
        return kind;
      }
    }
  }
  visiting.pop_back();
  return SystemVerilogPackageMember::none;
}

}  // namespace fsim::frontend

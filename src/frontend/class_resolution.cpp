// SPDX-License-Identifier: Apache-2.0
#include "fsim/frontend/class_resolution.hpp"
#include "fsim/frontend/class_specialization_selection.hpp"

#include "class_expression_resolution.hpp"
#include "fsim/support/stack_growth.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::frontend {

namespace {

// The design whose classes are being resolved; its typedefs name base
// classes (`class c extends t;` with `typedef b t;`).
thread_local const ParsedDesign* resolving_design = nullptr;

struct ClassEntry {
  SystemVerilogClassDeclaration* declaration{};
  const std::vector<SystemVerilogImport>* imports{};
  std::string library;
  std::string compilation_unit_identity;
  // A class of a compilation-unit scope ($unit, IEEE 1800-2023 3.12.1).
  bool compilation_unit_class{};
};

[[nodiscard]] std::string effective_library(const std::string_view library) {
  return library.empty() ? std::string{"work"} : std::string{library};
}

void diagnose(
    std::vector<Diagnostic>& diagnostics,
    std::string code,
    std::string message,
    const SourceSpan& span) {
  diagnostics.push_back({
      DiagnosticSeverity::Error,
      std::move(code),
      std::move(message),
      span,
      span.expansion_stack});
}

void assign_class_identities(
    SystemVerilogClassDeclaration& declaration,
    const support::ScopedName& prefix,
    const std::string_view library,
    const std::string_view compilation_unit_identity,
    const std::vector<SystemVerilogImport>* imports,
    std::vector<ClassEntry>& entries,
    const bool compilation_unit_class = false) {
  declaration.library = effective_library(library);
  declaration.compilation_unit_identity = compilation_unit_identity;
  declaration.identity_path = prefix.child(declaration.name);
  declaration.canonical_identity = support::spelled(declaration.identity_path);
  for (auto& method : declaration.methods) {
    method.library = declaration.library;
    method.compilation_unit_identity = declaration.compilation_unit_identity;
    method.identity_path = declaration.identity_path.child(method.name);
    method.canonical_identity = support::spelled(method.identity_path);
  }
  for (auto& constraint : declaration.constraints) {
    constraint.identity_path =
        declaration.identity_path.child(constraint.name);
    constraint.canonical_identity = support::spelled(constraint.identity_path);
  }
  entries.push_back({
      &declaration,
      imports,
      declaration.library,
      declaration.compilation_unit_identity,
      compilation_unit_class});
  for (auto& nested : declaration.nested_classes) {
    assign_class_identities(
        nested,
        declaration.identity_path,
        declaration.library,
        declaration.compilation_unit_identity,
        imports,
        entries,
        compilation_unit_class);
  }
}

[[nodiscard]] std::vector<ClassEntry*> unique_entries(
    std::vector<ClassEntry*> entries) {
  std::ranges::sort(
      entries,
      {},
      [](const ClassEntry* entry) {
        return entry->declaration->identity_path;
      });
  entries.erase(
      std::unique(
          entries.begin(),
          entries.end(),
          [](const ClassEntry* left, const ClassEntry* right) {
            return left->declaration->identity_path
                == right->declaration->identity_path;
          }),
      entries.end());
  return entries;
}

[[nodiscard]] std::vector<ClassEntry*> resolve_name(
    const support::ScopedName& name,
    const ClassEntry& owner,
    std::vector<ClassEntry>& entries,
    const bool through_bases = true) {
  const auto matching = [&](const auto& predicate) {
    std::vector<ClassEntry*> result;
    for (auto& entry : entries) {
      if (predicate(entry)) {
        result.push_back(&entry);
      }
    }
    return unique_entries(std::move(result));
  };
  // Package names form one name space across libraries (IEEE 1800-2017
  // 3.13): a package compiled into another library, such as a mapped UVM
  // library, is still found by its name. The owner's library is preferred.
  const auto in_library = [&](const auto& predicate) {
    auto local = matching([&](const ClassEntry& entry) {
      return entry.library == owner.library && predicate(entry);
    });
    return local.empty() ? matching(predicate) : local;
  };
  if (name.empty()) {
    return {};
  }
  // `p::C`, `C::N`: the class whose identity ends with the written
  // identifiers (IEEE 1800-2023 8.23, 26.3).
  if (name.scoped()) {
    return in_library([&](const ClassEntry& entry) {
      return entry.declaration->identity_path.ends_with(name);
    });
  }
  const auto& spelling = name.last();

  // The enclosing scopes from the innermost outward.
  for (auto lexical = owner.declaration->identity_path; !lexical.empty();
       lexical = lexical.qualifier()) {
    const auto selected = lexical.child(spelling);
    auto direct = matching([&](const ClassEntry& entry) {
      return entry.declaration->identity_path == selected;
    });
    if (!direct.empty()) {
      return direct;
    }
    if (!lexical.scoped()) {
      break;
    }
  }

  // A nested class inherited from a base class (IEEE 1800-2017 8.13, 8.23).
  std::set<support::ScopedName> visited;
  for (const ClassEntry* current = &owner;
       through_bases && current->declaration->base
       && visited.insert(current->declaration->identity_path).second;) {
    const auto& base = *current->declaration->base;
    const auto bases = base.declaration_path.empty()
        ? resolve_name(class_base_name(base), *current, entries, false)
        : matching([&](const ClassEntry& entry) {
            return entry.declaration->identity_path == base.declaration_path;
          });
    if (bases.size() != 1U) {
      break;
    }
    const auto selected =
        bases.front()->declaration->identity_path.child(spelling);
    auto inherited = matching([&](const ClassEntry& entry) {
      return entry.declaration->identity_path == selected;
    });
    if (!inherited.empty()) {
      return inherited;
    }
    current = bases.front();
  }

  if (owner.declaration->identity_path.scoped()) {
    const auto selected =
        owner.declaration->identity_path.qualifier().child(spelling);
    auto sibling = matching([&](const ClassEntry& entry) {
      return entry.declaration->identity_path == selected;
    });
    if (!sibling.empty()) {
      return sibling;
    }
  }

  if (owner.imports != nullptr) {
    std::vector<ClassEntry*> imported;
    for (const auto& import : *owner.imports) {
      if (!import.name.empty() && import.name != spelling) {
        continue;
      }
      const support::ScopedName selected{{import.package, spelling}};
      auto candidates = in_library([&](const ClassEntry& entry) {
        return entry.declaration->identity_path.ends_with(selected);
      });
      imported.insert(
          imported.end(), candidates.begin(), candidates.end());
    }
    imported = unique_entries(std::move(imported));
    if (!imported.empty()) {
      return imported;
    }
  }

  // Only the compilation unit's own `$unit` classes; a package class needs
  // an import or `pkg::` (IEEE 1800-2017 26.3, 3.12.1).
  return matching([&](const ClassEntry& entry) {
    return entry.library == owner.library
        && entry.compilation_unit_identity
            == owner.compilation_unit_identity
        && entry.declaration->name == spelling
        && entry.compilation_unit_class;
  });
}

void resolve_type(
    Type& type,
    const ClassEntry& owner,
    std::vector<ClassEntry>& entries,
    const std::set<std::string>& shadowed_types,
    std::vector<Diagnostic>& diagnostics) {
  for (auto& member : type.packed_members) {
    for (auto& nested : member.nested_types) {
      resolve_type(
          nested, owner, entries, shadowed_types, diagnostics);
    }
  }
  if (type.systemverilog_container
      && type.systemverilog_container->associative_index_type) {
    resolve_type(
        *type.systemverilog_container->associative_index_type,
        owner,
        entries,
        shadowed_types,
        diagnostics);
  }
  // The element of an unpacked array, queue or associative array names its
  // class like the declaration does (`C table [string];`, IEEE 1800-2023
  // 7.4, 7.8, 7.9). The compiled environment binds it again from object
  // metadata (SourceEnvironment::bind_type); resolving it here gives the
  // sources checked in one workspace the same element type.
  if (type.systemverilog_container) {
    for (auto& element : type.systemverilog_container->element_types) {
      resolve_type(
          element,
          owner,
          entries,
          shadowed_types,
          diagnostics);
    }
  }
  for (auto& actual : type.systemverilog_class_parameter_actuals) {
    if (actual.type_actual) {
      resolve_type(
          *actual.type_actual,
          owner,
          entries,
          shadowed_types,
          diagnostics);
    }
  }
  if (type.systemverilog_virtual_interface) {
    return;
  }
  const auto type_name = named_type_name(type);
  if (type_name.empty()
      || (!type_name.scoped() && shadowed_types.contains(type_name.last()))) {
    return;
  }
  auto candidates = resolve_name(type_name, owner, entries);
  if (candidates.empty()) {
    return;
  }
  if (candidates.size() != 1U) {
    diagnose(
        diagnostics,
        "FSIM-SV-CLASS-004",
        "class handle type '" + type.named_type
            + "' is ambiguous in lexical/import scope",
        type.named_type_span);
    return;
  }
  // A forward class declaration completed by a typedef of a class or of a
  // specialization (`typedef class event_pool; ... typedef pool#(e)
  // event_pool;`, IEEE 1800-2023 6.18) names that class and its parameter
  // values; the typedef is the one whose identity is the forward
  // declaration's, resolved in its own scope.
  auto* const forward = candidates.front();
  if (forward->declaration->is_forward_declaration
      && resolving_design != nullptr) {
    const Type* aliased = nullptr;
    for (const auto& unit : resolving_design->units) {
      if (unit.language != Language::SystemVerilog2017) continue;
      const support::ScopedName prefix{
          {effective_library(unit.library), unit.name}};
      for (const auto& alias : unit.type_aliases) {
        if (prefix.child(alias.name)
            == forward->declaration->identity_path) {
          aliased = &alias.type;
        }
      }
    }
    const auto aliased_name =
        aliased == nullptr ? support::ScopedName{} : named_type_name(*aliased);
    if (!aliased_name.empty()
        && aliased_name != support::scoped_name(forward->declaration->name)) {
      auto completed = resolve_name(aliased_name, *forward, entries);
      if (completed.size() == 1U
          && !completed.front()->declaration->is_forward_declaration) {
        set_named_type(type, aliased_name);
        copy_systemverilog_type_spelling(type, *aliased);
        type.systemverilog_class_parameter_actuals =
            aliased->systemverilog_class_parameter_actuals;
        for (auto& actual : type.systemverilog_class_parameter_actuals) {
          if (actual.type_actual) {
            resolve_type(*actual.type_actual, *forward, entries,
                shadowed_types, diagnostics);
          }
        }
        candidates = std::move(completed);
      }
    }
  }
  type.systemverilog_class_name = type.named_type;
  set_class_declaration(type, candidates.front()->declaration->identity_path);
}

// Resolves the parameter and type-alias types of one scope; returns the
// names its type parameters and aliases add to `shadowed_types`.
template <typename Parameters, typename Aliases>
std::set<std::string> resolve_declared_types(
    Parameters& parameters,
    Aliases& type_aliases,
    std::set<std::string> shadowed_types,
    ClassEntry& owner,
    std::vector<ClassEntry>& entries,
    std::vector<Diagnostic>& diagnostics) {
  for (const auto& parameter : parameters) {
    if (parameter.kind == ParameterKind::Type) {
      shadowed_types.insert(parameter.name);
    }
  }
  for (const auto& alias : type_aliases) {
    shadowed_types.insert(alias.name);
  }
  for (auto& parameter : parameters) {
    resolve_type(
        parameter.type, owner, entries, shadowed_types, diagnostics);
    if (parameter.default_type) {
      resolve_type(
          *parameter.default_type,
          owner,
          entries,
          shadowed_types,
          diagnostics);
    }
  }
  for (auto& alias : type_aliases) {
    resolve_type(alias.type, owner, entries, shadowed_types, diagnostics);
  }
  return shadowed_types;
}

void resolve_statement_types(
    Statement& statement,
    const ClassEntry& owner,
    std::vector<ClassEntry>& entries,
    const std::set<std::string>& shadowed_types,
    std::vector<Diagnostic>& diagnostics);

void resolve_declaration_types(
    ClassEntry& owner,
    std::vector<ClassEntry>& entries,
    std::vector<Diagnostic>& diagnostics) {
  auto& declaration = *owner.declaration;
  const auto shadowed_types = resolve_declared_types(declaration.parameters,
      declaration.type_aliases, { }, owner, entries, diagnostics);
  for (auto& property : declaration.properties) {
    resolve_type(
        property.declaration.type,
        owner,
        entries,
        shadowed_types,
        diagnostics);
  }
  for (auto& method : declaration.methods) {
    auto method_shadowed_types = shadowed_types;
    for (const auto& alias : method.type_aliases) {
      method_shadowed_types.insert(alias.name);
    }
    resolve_type(
        method.return_type,
        owner,
        entries,
        method_shadowed_types,
        diagnostics);
    for (auto& alias : method.type_aliases) {
      resolve_type(
          alias.type,
          owner,
          entries,
          method_shadowed_types,
          diagnostics);
    }
    for (auto& argument : method.arguments) {
      resolve_type(
          argument.type,
          owner,
          entries,
          method_shadowed_types,
          diagnostics);
    }
    for (auto& variable : method.variables) {
      resolve_type(
          variable.type,
          owner,
          entries,
          method_shadowed_types,
          diagnostics);
    }
    // The locals of nested blocks and statements name their classes in the
    // scope of the class's package like the method's own locals do (IEEE
    // 1800-2023 6.18, 9.3.4); an out-of-block definition resolves its
    // statements the same way.
    for (auto& statement : method.statements) {
      resolve_statement_types(
          statement,
          owner,
          entries,
          method_shadowed_types,
          diagnostics);
    }
  }
  if (declaration.base) {
    const auto base_name = class_base_name(*declaration.base);
    const bool deferred_type_parameter = !base_name.empty()
        && !base_name.scoped() && shadowed_types.contains(base_name.last());
      if (!deferred_type_parameter
          && declaration.base->declaration_identity.empty()) {
      auto candidates = resolve_name(base_name, owner, entries);
      // A typedef of a class or of a specialization names that class and
      // its parameter values (IEEE 1800-2017 8.13, 6.18).
      if (candidates.empty() && resolving_design != nullptr
          && !base_name.empty() && !base_name.scoped()) {
        const Type* aliased = nullptr;
        for (const auto& unit : resolving_design->units) {
          if (unit.language != Language::SystemVerilog2017) continue;
          const support::ScopedName prefix{
              {effective_library(unit.library), unit.name}};
          const bool lexical =
              (declaration.identity_path.scoped()
                  && declaration.identity_path.starts_with(prefix))
              || (unit.systemverilog_compilation_unit_package
                  && unit.compilation_unit_identity
                      == owner.compilation_unit_identity);
          if (!lexical) continue;
          for (const auto& alias : unit.type_aliases) {
            if (alias.name == base_name.last()) {
              aliased = &alias.type;
            }
          }
        }
        const auto aliased_name = aliased == nullptr
            ? support::ScopedName{} : named_type_name(*aliased);
        if (!aliased_name.empty() && aliased_name != base_name) {
          candidates = resolve_name(aliased_name, owner, entries);
          if (candidates.size() == 1U) {
            set_class_base_name(*declaration.base, aliased_name);
            if (declaration.base->parameter_actuals.empty()) {
              for (const auto& actual :
                   aliased->systemverilog_class_parameter_actuals) {
                declaration.base->parameter_actuals.push_back(
                    SystemVerilogClassParameterActual{
                        actual.name.value_or(std::string{}),
                        actual.value,
                        actual.type_actual
                            ? std::optional<Type>{*actual.type_actual}
                            : std::nullopt,
                        actual.span});
              }
            }
          }
        }
      }
      if (candidates.empty()) {
        diagnose(
            diagnostics,
            "FSIM-SV-CLASS-002",
            "base class '" + declaration.base->name
                + "' is not visible from '"
                + declaration.canonical_identity + "'",
            declaration.base->span);
      } else if (candidates.size() != 1U) {
        diagnose(
            diagnostics,
            "FSIM-SV-CLASS-003",
            "base class '" + declaration.base->name
                + "' is ambiguous in lexical/import scope",
            declaration.base->span);
      } else {
        set_class_base_declaration(*declaration.base,
            candidates.front()->declaration->identity_path);
      }
    }
    for (auto& actual : declaration.base->parameter_actuals) {
      if (actual.type_actual) {
        resolve_type(
            *actual.type_actual,
            owner,
            entries,
            shadowed_types,
            diagnostics);
      }
    }
  }
  for (auto& extended : declaration.extended_interfaces) {
    auto candidates = extended.declaration_identity.empty()
        ? resolve_name(class_base_name(extended), owner, entries)
        : std::vector<ClassEntry*> {};
    if (!extended.declaration_identity.empty()) {
      // A compiled package environment already selected this identity.
    } else if (candidates.empty()) {
      diagnose(
          diagnostics,
          "FSIM-SV-CLASS-009",
          "extended interface class '" + extended.name
              + "' is not visible from '"
              + declaration.canonical_identity + "'",
          extended.span);
    } else if (candidates.size() != 1U) {
      diagnose(
          diagnostics,
          "FSIM-SV-CLASS-010",
          "extended interface class '" + extended.name
              + "' is ambiguous in lexical/import scope",
          extended.span);
    } else {
      set_class_base_declaration(extended,
          candidates.front()->declaration->identity_path);
    }
    for (auto& actual : extended.parameter_actuals) {
      if (actual.type_actual) {
        resolve_type(
            *actual.type_actual,
            owner,
            entries,
            shadowed_types,
            diagnostics);
      }
    }
  }
  for (auto& implemented : declaration.implemented_interfaces) {
    auto candidates = implemented.declaration_identity.empty()
        ? resolve_name(class_base_name(implemented), owner, entries)
        : std::vector<ClassEntry*> {};
    if (!implemented.declaration_identity.empty()) {
      // Imported class declarations remain in compiled HIR.
    } else if (candidates.empty()) {
      diagnose(
          diagnostics,
          "FSIM-SV-CLASS-009",
          "implemented interface class '" + implemented.name
              + "' is not visible from '"
              + declaration.canonical_identity + "'",
          implemented.span);
    } else if (candidates.size() != 1U) {
      diagnose(
          diagnostics,
          "FSIM-SV-CLASS-010",
          "implemented interface class '" + implemented.name
              + "' is ambiguous in lexical/import scope",
          implemented.span);
    } else {
      set_class_base_declaration(implemented,
          candidates.front()->declaration->identity_path);
    }
    for (auto& actual : implemented.parameter_actuals) {
      if (actual.type_actual) {
        resolve_type(
            *actual.type_actual,
            owner,
            entries,
            shadowed_types,
            diagnostics);
      }
    }
  }
}

void resolve_statement_types(
    Statement& statement,
    const ClassEntry& owner,
    std::vector<ClassEntry>& entries,
    const std::set<std::string>& shadowed_types,
    std::vector<Diagnostic>& diagnostics) {
  if (!fsim::support::stack_growth_detail::has_room()) {
      return fsim::support::with_stack(
          [&] { return resolve_statement_types(statement, owner, entries, shadowed_types, diagnostics); });
  }
  auto local_shadowed_types = shadowed_types;
  for (const auto& alias : statement.type_aliases) {
    local_shadowed_types.insert(alias.name);
  }
  for (auto& alias : statement.type_aliases) {
    resolve_type(
        alias.type,
        owner,
        entries,
        local_shadowed_types,
        diagnostics);
  }
  for (auto& declaration : statement.declarations) {
    resolve_type(
        declaration.type,
        owner,
        entries,
        local_shadowed_types,
        diagnostics);
  }
  for (auto& child : statement.statements) {
    resolve_statement_types(
        child, owner, entries, local_shadowed_types, diagnostics);
  }
  for (auto& child : statement.else_statements) {
    resolve_statement_types(
        child, owner, entries, local_shadowed_types, diagnostics);
  }
  for (auto& child : statement.loop_initializations) {
    resolve_statement_types(
        child, owner, entries, local_shadowed_types, diagnostics);
  }
  for (auto& alternative : statement.case_alternatives) {
    for (auto& child : alternative.statements) {
      resolve_statement_types(
          child, owner, entries, local_shadowed_types, diagnostics);
    }
  }
}

void resolve_function_types(
    FunctionDeclaration& function,
    const ClassEntry& owner,
    std::vector<ClassEntry>& entries,
    const std::set<std::string>& inherited_shadowed_types,
    std::vector<Diagnostic>& diagnostics) {
  auto shadowed_types = inherited_shadowed_types;
  for (const auto& alias : function.type_aliases) {
    shadowed_types.insert(alias.name);
  }
  resolve_type(
      function.return_type,
      owner,
      entries,
      shadowed_types,
      diagnostics);
  for (auto& alias : function.type_aliases) {
    resolve_type(
        alias.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& argument : function.arguments) {
    resolve_type(
        argument.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& variable : function.variables) {
    resolve_type(
        variable.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& statement : function.statements) {
    resolve_statement_types(
        statement, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& nested : function.functions) {
    resolve_function_types(
        nested, owner, entries, shadowed_types, diagnostics);
  }
}

void resolve_task_types(
    TaskDeclaration& task,
    const ClassEntry& owner,
    std::vector<ClassEntry>& entries,
    const std::set<std::string>& inherited_shadowed_types,
    std::vector<Diagnostic>& diagnostics) {
  auto shadowed_types = inherited_shadowed_types;
  for (const auto& alias : task.type_aliases) {
    shadowed_types.insert(alias.name);
  }
  for (auto& alias : task.type_aliases) {
    resolve_type(
        alias.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& argument : task.arguments) {
    resolve_type(
        argument.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& variable : task.variables) {
    resolve_type(
        variable.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& statement : task.statements) {
    resolve_statement_types(
        statement, owner, entries, shadowed_types, diagnostics);
  }
}

void migrate_class_signals(
    std::vector<SignalDeclaration>& signals,
    std::vector<VariableDeclaration>& variables,
    std::vector<Diagnostic>& diagnostics) {
  std::vector<SignalDeclaration> retained;
  retained.reserve(signals.size());
  for (auto& signal : signals) {
    if (signal.direction == PortDirection::Unknown
        && !signal.type.systemverilog_class_declaration.empty()) {
      const bool duplicate = std::ranges::any_of(
          variables, [&](const VariableDeclaration& variable) {
            return variable.name == signal.name;
          });
      if (duplicate) {
        diagnose(
            diagnostics,
            "FSIM-SV-SEM-006",
            "duplicate class object declaration '" + signal.name + "'",
            signal.span);
      } else {
        variables.push_back({
            std::move(signal.name),
            std::move(signal.type),
            std::move(signal.default_value),
            std::move(signal.span)});
      }
    } else {
      retained.push_back(std::move(signal));
    }
  }
  signals = std::move(retained);
}

template <typename Process>
void resolve_process_types(
    Process& process,
    ClassEntry& owner,
    std::vector<ClassEntry>& entries,
    std::set<std::string> shadowed_types,
    std::vector<Diagnostic>& diagnostics) {
  for (const auto& alias : process.type_aliases) {
    shadowed_types.insert(alias.name);
  }
  for (auto& alias : process.type_aliases) {
    resolve_type(alias.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& variable : process.variables) {
    resolve_type(variable.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& function : process.functions) {
    resolve_function_types(
        function, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& statement : process.statements) {
    resolve_statement_types(
        statement, owner, entries, shadowed_types, diagnostics);
  }
}

void resolve_generate_body_types(
    GenerateBody& body,
    const support::ScopedName& scope_path,
    ClassEntry& owner,
    std::vector<ClassEntry>& entries,
    const std::set<std::string>& inherited_shadowed_types,
    std::vector<Diagnostic>& diagnostics);

template <typename Regions>
void resolve_generate_region_types(
    Regions& regions,
    const support::ScopedName& scope_path,
    ClassEntry& owner,
    std::vector<ClassEntry>& entries,
    const std::set<std::string>& shadowed_types,
    std::vector<Diagnostic>& diagnostics) {
  using generate_class_detail::join_scope;
  for (auto& region : regions) {
    resolve_generate_body_types(
        region.then_body, join_scope(scope_path, region.then_scope), owner,
        entries, shadowed_types, diagnostics);
    resolve_generate_body_types(
        region.else_body, join_scope(scope_path, region.else_scope), owner,
        entries, shadowed_types, diagnostics);
    for (auto& alternative : region.alternatives) {
      resolve_generate_body_types(
          alternative.body, join_scope(scope_path, alternative.scope),
          owner, entries, shadowed_types, diagnostics);
    }
  }
}

void resolve_generate_body_types(
    GenerateBody& body,
    const support::ScopedName& scope_path,
    ClassEntry& unit_owner,
    std::vector<ClassEntry>& entries,
    const std::set<std::string>& inherited_shadowed_types,
    std::vector<Diagnostic>& diagnostics) {
  // Names in a generate block are looked up from the block's scope outward
  // through its enclosing generate blocks to the unit (IEEE 1800-2017
  // 27.3); the block's classes are identified under that scope path.
  SystemVerilogClassDeclaration lexical_owner;
  lexical_owner.identity_path =
      unit_owner.declaration->identity_path.joined(scope_path);
  lexical_owner.canonical_identity =
      support::spelled(lexical_owner.identity_path);
  ClassEntry owner{
      &lexical_owner,
      unit_owner.imports,
      unit_owner.library,
      unit_owner.compilation_unit_identity};
  const auto shadowed_types
      = resolve_declared_types(body.constants, body.type_aliases,
          inherited_shadowed_types, owner, entries, diagnostics);
  for (auto& signal : body.signals) {
    resolve_type(signal.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& variable : body.variables) {
    resolve_type(variable.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& function : body.functions) {
    resolve_function_types(
        function, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& task : body.tasks) {
    resolve_task_types(task, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& process : body.processes) {
    resolve_process_types(
        process, owner, entries, shadowed_types, diagnostics);
  }
  migrate_class_signals(body.signals, body.variables, diagnostics);
  resolve_generate_region_types(
      body.generate_regions, scope_path, unit_owner, entries,
      shadowed_types, diagnostics);
}

void resolve_unit_types(
    DesignUnit& unit,
    std::vector<ClassEntry>& entries,
    std::vector<Diagnostic>& diagnostics) {
  SystemVerilogClassDeclaration lexical_owner;
  lexical_owner.identity_path =
      support::ScopedName{{effective_library(unit.library), unit.name}};
  lexical_owner.canonical_identity =
      support::spelled(lexical_owner.identity_path);
  ClassEntry owner{
      &lexical_owner,
      &unit.systemverilog_imports,
      effective_library(unit.library),
      unit.compilation_unit_identity};
  const auto shadowed_types = resolve_declared_types(
      unit.parameters, unit.type_aliases, { }, owner, entries, diagnostics);
  for (auto& port : unit.ports) {
    resolve_type(
        port.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& signal : unit.signals) {
    resolve_type(
        signal.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& variable : unit.variables) {
    resolve_type(
        variable.type, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& function : unit.functions) {
    resolve_function_types(
        function, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& task : unit.tasks) {
    resolve_task_types(
        task, owner, entries, shadowed_types, diagnostics);
  }
  for (auto& process : unit.processes) {
    resolve_process_types(
        process, owner, entries, shadowed_types, diagnostics);
  }
  migrate_class_signals(unit.signals, unit.variables, diagnostics);
  resolve_generate_region_types(
      unit.generate_regions, support::ScopedName{}, owner, entries,
      shadowed_types,
      diagnostics);
}

}  // namespace

bool resolve_systemverilog_classes(
    ParsedDesign& design,
    std::vector<Diagnostic>& diagnostics) {
  const auto initial_diagnostic_count = diagnostics.size();
  const struct DesignScope {
    explicit DesignScope(const ParsedDesign& design) {
      resolving_design = &design;
    }
    ~DesignScope() { resolving_design = nullptr; }
    DesignScope(const DesignScope&) = delete;
    DesignScope& operator=(const DesignScope&) = delete;
  } design_scope{design};
  std::vector<ClassEntry> entries;
  // Arm path of each class declared in a generate block.
  std::map<const SystemVerilogClassDeclaration*, std::string>
      generate_branches;
  for (auto& unit : design.units) {
    if (unit.language != Language::SystemVerilog2017) {
      continue;
    }
    const auto library = effective_library(unit.library);
    const support::ScopedName prefix{{library, unit.name}};
    for (auto& declaration : unit.systemverilog_classes) {
      assign_class_identities(
          declaration,
          prefix,
          library,
          declaration.compilation_unit_identity,
          &unit.systemverilog_imports,
          entries);
    }
    // A class declared in a generate block belongs to that block's scope
    // (IEEE 1800-2017 27.3, 8.2).
    for_each_generate_class(
        unit,
        [&](SystemVerilogClassDeclaration& declaration,
            const support::ScopedName& scope_path,
            const std::string& branch) {
          const auto first = entries.size();
          assign_class_identities(
              declaration,
              prefix.joined(scope_path),
              library,
              unit.compilation_unit_identity,
              &unit.systemverilog_imports,
              entries);
          for (auto index = first; index < entries.size(); ++index) {
            generate_branches.emplace(entries[index].declaration, branch);
          }
        });
  }
  for (auto& declaration : design.systemverilog_classes) {
    const auto library = effective_library(declaration.library);
    // `$unit`, or `$unit@<unit>` for one of several compilation units: one
    // identifier (no reader takes it apart).
    std::string compilation_unit = "$unit";
    if (!declaration.compilation_unit_identity.empty()) {
      compilation_unit += "@" + declaration.compilation_unit_identity;
    }
    assign_class_identities(
        declaration,
        support::ScopedName{{library, std::move(compilation_unit)}},
        library,
        declaration.compilation_unit_identity,
        &declaration.compilation_unit_imports,
        entries,
        true);
  }

  std::map<std::pair<support::ScopedName, std::string>, std::size_t>
      identities;
  std::set<support::ScopedName> alias_identities;
  for (const auto& unit : design.units) {
    if (unit.language != Language::SystemVerilog2017) {
      continue;
    }
    const support::ScopedName prefix{
        {effective_library(unit.library), unit.name}};
    for (const auto& alias : unit.type_aliases) {
      alias_identities.insert(prefix.child(alias.name));
    }
  }
  for (auto& entry : entries) {
    auto& declaration = *entry.declaration;
    if (declaration.is_forward_declaration
        && !alias_identities.contains(declaration.identity_path)) {
      diagnose(
          diagnostics,
          "FSIM-SV-CLASS-001",
          "class '" + declaration.canonical_identity
              + "' has no defining declaration",
          declaration.span);
    }
    // Classes under different arms of a generate region are alternatives
    // that never coexist (IEEE 1800-2017 27.5), so the arm path is part of
    // the uniqueness key.
    const auto branch = generate_branches.find(&declaration);
    if (!identities.emplace(
             std::pair{declaration.identity_path,
                 branch == generate_branches.end()
                     ? std::string{} : branch->second},
             1U).second) {
      diagnose(
          diagnostics,
          "FSIM-SV-CLASS-005",
          "duplicate canonical class identity '"
              + declaration.canonical_identity + "'",
          declaration.span);
    }
  }
  for (auto& entry : entries) {
    // Whether a generate block is instantiated depends on parameter values
    // bound at elaboration, and an unselected block is not elaborated
    // (IEEE 1800-2017 27.5), so its classes still gain resolved names but
    // their lookup failures cannot be reported against the design here.
    if (generate_branches.contains(entry.declaration)) {
      std::vector<Diagnostic> deferred;
      resolve_declaration_types(entry, entries, deferred);
      continue;
    }
    resolve_declaration_types(entry, entries, diagnostics);
  }
  for (auto& unit : design.units) {
    if (unit.language == Language::SystemVerilog2017) {
      resolve_unit_types(unit, entries, diagnostics);
    }
  }

  std::set<support::ScopedName> linked_definitions;
  std::vector<SystemVerilogClassMethod*> method_definitions;
  method_definitions.reserve(
      design.systemverilog_class_method_definitions.size());
  for (auto& definition :
       design.systemverilog_class_method_definitions) {
    method_definitions.push_back(&definition);
  }
  for (auto& unit : design.units) {
    for (auto& definition :
         unit.systemverilog_class_method_definitions) {
      if (definition.library.empty()) {
        definition.library = unit.library;
      }
      if (definition.compilation_unit_identity.empty()) {
        definition.compilation_unit_identity =
            unit.compilation_unit_identity;
      }
      method_definitions.push_back(&definition);
    }
  }
  for (auto* definition_pointer : method_definitions) {
    auto& definition = *definition_pointer;
    // `C::m`, `p::C::m` (IEEE 1800-2023 8.24): the owner's identifiers and
    // the method's.
    if (!definition.name_path.scoped()) {
      continue;
    }
    const auto owner_name = definition.name_path.qualifier();
    const auto& method_name = definition.name_path.last();
    std::vector<ClassEntry*> owners;
    for (auto& entry : entries) {
      if (entry.library == effective_library(definition.library)
          && entry.compilation_unit_identity
              == definition.compilation_unit_identity
          && entry.declaration->identity_path.ends_with(owner_name)) {
        owners.push_back(&entry);
      }
    }
    owners = unique_entries(std::move(owners));
    if (owners.size() != 1U) {
      diagnose(
          diagnostics,
          "FSIM-SV-CLASS-006",
          "out-of-block method owner '" + support::spelled(owner_name)
              + "' is missing or ambiguous",
          definition.span);
      continue;
    }
    auto& methods = owners.front()->declaration->methods;
    const auto prototype = std::ranges::find_if(
        methods,
        [&](const SystemVerilogClassMethod& method) {
          return method.name == method_name && method.is_extern
              && method.arguments.size() == definition.arguments.size();
        });
    const auto canonical_path =
        owners.front()->declaration->identity_path.child(method_name);
    const auto canonical = support::spelled(canonical_path);
    if (prototype == methods.end()) {
      diagnose(
          diagnostics,
          "FSIM-SV-CLASS-007",
          "out-of-block definition '" + canonical
              + "' has no matching extern prototype",
          definition.span);
      continue;
    }
    if (!linked_definitions.insert(canonical_path).second) {
      diagnose(
          diagnostics,
          "FSIM-SV-CLASS-008",
          "class method '" + canonical
              + "' has more than one out-of-block definition",
          definition.span);
      continue;
    }
    // The return type of an out-of-block definition is written outside the
    // class: a type or parameter the class declares is named with the class
    // scope there (`C::T`, IEEE 1800-2023 8.24).
    {
      const auto& owner_class = *owners.front()->declaration;
      std::set<std::string_view> class_names;
      for (const auto& parameter : owner_class.parameters) {
        class_names.insert(parameter.name);
      }
      for (const auto& alias : owner_class.type_aliases) {
        class_names.insert(alias.name);
      }
      const auto class_member = [&](const std::string_view name) {
        return class_names.contains(name);
      };
      std::optional<std::string> unscoped;
      const auto scan = [&](const auto& self, const Type& type) -> void {
        if (unscoped) return;
        if (!type.named_type.empty() && !named_type_scoped(type)
            && class_member(type.named_type)) {
          unscoped = type.named_type;
          return;
        }
        for (const auto& actual : type.systemverilog_class_parameter_actuals) {
          if (actual.type_actual) {
            self(self, *actual.type_actual);
          } else if (actual.value.kind == ExpressionKind::Identifier
              && actual.value.name_components.empty()
              && class_member(actual.value.text)) {
            unscoped = actual.value.text;
          }
          if (unscoped) return;
        }
      };
      scan(scan, definition.return_type);
      if (unscoped) {
        diagnose(
            diagnostics,
            "FSIM-SV-CLASS-034",
            "the return type of out-of-block definition '" + canonical
                + "' names '" + *unscoped + "', which class '"
                + owner_class.name + "' declares; write '"
                + support::spelled(
                    support::scoped_name(owner_class.name).child(*unscoped))
                + "' (IEEE 1800-2023 8.24)",
            definition.return_type.named_type.empty()
                ? definition.span
                : definition.return_type.named_type_span);
        continue;
      }
    }
    std::set<std::string> definition_shadowed_types;
    for (const auto& parameter : owners.front()->declaration->parameters) {
      if (parameter.kind == ParameterKind::Type) {
        definition_shadowed_types.insert(parameter.name);
      }
    }
    for (const auto& alias : owners.front()->declaration->type_aliases) {
      definition_shadowed_types.insert(alias.name);
    }
    for (const auto& alias : definition.type_aliases) {
      definition_shadowed_types.insert(alias.name);
    }
    resolve_type(
        definition.return_type,
        *owners.front(),
        entries,
        definition_shadowed_types,
        diagnostics);
    for (auto& alias : definition.type_aliases) {
      resolve_type(
          alias.type,
          *owners.front(),
          entries,
          definition_shadowed_types,
          diagnostics);
    }
    for (auto& argument : definition.arguments) {
      resolve_type(
          argument.type,
          *owners.front(),
          entries,
          definition_shadowed_types,
          diagnostics);
    }
    for (auto& variable : definition.variables) {
      resolve_type(
          variable.type,
          *owners.front(),
          entries,
          definition_shadowed_types,
          diagnostics);
    }
    for (auto& statement : definition.statements) {
      resolve_statement_types(
          statement,
          *owners.front(),
          entries,
          definition_shadowed_types,
          diagnostics);
    }
    const auto visibility = prototype->visibility;
    const auto is_static = prototype->is_static;
    const auto is_virtual = prototype->is_virtual;
    const auto is_final = prototype->is_final;
    // The library role recorded on the prototype (support::UvmRole).
    const auto uvm_role = prototype->uvm_role;
    *prototype = definition;
    prototype->uvm_role = uvm_role;
    prototype->name = method_name;
    prototype->name_path = {};
    prototype->identity_path = canonical_path;
    prototype->canonical_identity = canonical;
    prototype->visibility = visibility;
    prototype->is_static = is_static;
    prototype->is_virtual = is_virtual;
    prototype->is_final = is_final;
    prototype->is_extern = false;
    prototype->out_of_block_definition = true;
    prototype->defined = true;
  }
  if (std::none_of(
          diagnostics.begin()
              + static_cast<std::ptrdiff_t>(initial_diagnostic_count),
          diagnostics.end(),
          [](const Diagnostic& diagnostic) {
            return diagnostic.severity == DiagnosticSeverity::Error;
          })) {
    (void)resolve_systemverilog_class_expressions(design, diagnostics);
  }
  return std::none_of(
      diagnostics.begin()
          + static_cast<std::ptrdiff_t>(initial_diagnostic_count),
      diagnostics.end(),
      [](const Diagnostic& diagnostic) {
        return diagnostic.severity == DiagnosticSeverity::Error;
      });
}

std::shared_ptr<const Type> systemverilog_class_scope_owner(
    const Type& selection, const support::ScopedName& declaration_identity) {
  auto owner = selection;
  set_class_declaration(owner, declaration_identity);
  return std::make_shared<const Type>(std::move(owner));
}

static Type class_specialization_type(
    const SystemVerilogClassSelection& specialization,
    const SourceSpan& span) {
  Type result;
  set_systemverilog_type_name(result, specialization.name);
  set_named_type(result, support::scoped_name(specialization.name));
  result.named_type_span = span;
  result.systemverilog_class_name = specialization.name;
  set_class_declaration(result, specialization.declaration_identity);
  result.systemverilog_class_parameter_actuals
      = systemverilog_class_specialization_actuals(specialization, span);
  return result;
}

std::vector<SystemVerilogClassTypeActual>
systemverilog_class_specialization_actuals(
    const SystemVerilogClassSelection& specialization,
    const SourceSpan& span) {
  std::vector<SystemVerilogClassTypeActual> actuals;
  for (const auto& actual : specialization.actuals) {
    SystemVerilogClassTypeActual converted;
    converted.name = actual.formal;
    converted.span = span;
    if (actual.type) {
      converted.type_actual = std::make_shared<Type>(
          class_specialization_type(*actual.type, span));
    } else {
      converted.value = { actual.literal_kind, actual.literal_text, {}, span };
      converted.value.decoded_string = actual.decoded_string;
    }
    actuals.push_back(std::move(converted));
  }
  return actuals;
}

std::shared_ptr<const Type> systemverilog_class_specialization_owner(
    const SystemVerilogClassSelection& specialization,
    const SourceSpan& span) {
  return std::make_shared<const Type>(
      class_specialization_type(specialization, span));
}

}  // namespace fsim::frontend

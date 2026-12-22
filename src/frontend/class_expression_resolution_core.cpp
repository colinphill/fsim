// SPDX-License-Identifier: Apache-2.0
#include "class_expression_resolution_internal.hpp"
#include "fsim/frontend/class_resolution.hpp"
#include "fsim/support/stack_growth.hpp"

#include <algorithm>
#include <cctype>
#include <deque>
#include <ranges>
#include <utility>

namespace fsim::frontend::class_resolution_detail {

namespace {

// Turns `expression` into the synthesized node `marker` with `argument`; the
// text of a marked node is empty.
void mark_expression(Expression& expression,
    const support::ExpressionMarker marker, std::string argument = { },
    std::string owner = { }, std::string member = { })
{
  expression.text.clear();
  expression.marker = marker;
  expression.marker_argument = std::move(argument);
  expression.marker_owner = std::move(owner);
  expression.marker_member = std::move(member);
}

// The type the typedef `name` denotes where `scope` sees it (6.18): a
// typedef of an enclosing procedural block, of the enclosing units and
// packages walking outward from the scope's lexical identity, of its
// compilation unit (3.12.1), or of an imported package (26.3); none for a
// name the scope does not see. `declaring` receives the region of a typedef
// found in a unit or package.
const Type* scoped_typedef(const support::ScopedName& name,
    const Scope& scope,
    const std::map<support::ScopedName, const Type*>& aliases,
    const std::map<std::pair<std::string, std::string>,
        std::vector<const Type*>>& unit_aliases,
    support::ScopedName* const declaring = nullptr)
{
  if (name.empty()) return nullptr;
  if (!name.scoped()) {
    if (const auto local = scope.aliases.find(name.last());
        local != scope.aliases.end()) {
      return local->second;
    }
  }
  const auto find = [&](const support::ScopedName& prefix) -> const Type* {
    const auto found = aliases.find(prefix.joined(name));
    return found == aliases.end() ? nullptr : found->second;
  };
  for (auto lexical = scope.lexical_path; !lexical.empty();
       lexical = lexical.qualifier()) {
    if (const auto* found = find(lexical)) {
      if (declaring != nullptr) *declaring = lexical;
      return found;
    }
  }
  // A typedef of the compilation unit or of an imported package is named
  // by one identifier.
  if (name.scoped()) return nullptr;
  // A compilation-unit typedef, unique in the scope's library as
  // Resolver::resolve_alias_type takes it.
  if (const auto candidates
      = unit_aliases.find({scope.library, name.last()});
      candidates != unit_aliases.end() && candidates->second.size() == 1U) {
    return candidates->second.front();
  }
  const Type* imported = nullptr;
  for (const auto* import : scope.imports) {
    if (import == nullptr
        || (!import->name.empty() && import->name != name.last())) {
      continue;
    }
    const auto* found =
        find(support::ScopedName{{scope.library, import->package}});
    if (found == nullptr) continue;
    if (imported != nullptr && imported != found) return nullptr;
    imported = found;
    if (declaring != nullptr) {
      *declaring = support::ScopedName{{scope.library, import->package}};
    }
  }
  return imported;
}

// The structure type (IEEE 1800-2023 7.2) the typedef `name` denotes where
// `scope` sees it; none for another type.
const Type* scoped_structure_type(const support::ScopedName& name,
    const Scope& scope,
    const std::map<support::ScopedName, const Type*>& aliases,
    const std::map<std::pair<std::string, std::string>,
        std::vector<const Type*>>& unit_aliases)
{
  const auto* type = scoped_typedef(name, scope, aliases, unit_aliases);
  return type != nullptr && !type->packed_members.empty() ? type : nullptr;
}

// The number of identifiers before a `#(...)` the parser read (the link's
// name, gate BE R5).
[[nodiscard]] std::size_t selection_link_size(const Type& link)
{
  return named_type_name(link).size();
}

// The `#(...)` the parser read right after the first `count` identifiers,
// following `parsed`'s chain of earlier ones; null when none.
[[nodiscard]] const Type* parsed_selection_link(
    const Type* parsed, const std::size_t count)
{
  while (parsed != nullptr && selection_link_size(*parsed) != count) {
    parsed = parsed->systemverilog_class_enclosing_selection.get();
  }
  return parsed;
}

// The name a type is written with: its named type, else the one identifier
// its spelling is (gate BE R5).
[[nodiscard]] support::ScopedName written_type_name(const Type& type)
{
  if (!type.named_type.empty()) return named_type_name(type);
  return type.spelling.empty() ? support::ScopedName{}
                               : support::scoped_name(type.spelling);
}

// The name a structure member's type is written with (`inner_t`,
// `p::inner_t`).
[[nodiscard]] support::ScopedName member_type_name(const PackedMember& member)
{
  if (member.nested_types.size() == 1U
      && !member.nested_types.front().named_type.empty()) {
    return named_type_name(member.nested_types.front());
  }
  return member.spelling.empty() ? support::ScopedName{}
                                 : support::scoped_name(member.spelling);
}

} // namespace

bool is_class_property_access(const Expression& expression)
{
  if (expression.kind != ExpressionKind::Call) return false;
  if (expression.marker == support::ExpressionMarker::sv_property
      || expression.marker == support::ExpressionMarker::sv_static_property) {
    return true;
  }
  return expression.marker == support::ExpressionMarker::sv_select
      && expression.operands.size() == 1U
      && is_class_property_access(expression.operands.front());
}


[[nodiscard]] std::string effective_library(const std::string_view library) {
  return library.empty() ? std::string{"work"} : std::string{library};
}

[[nodiscard]] std::optional<std::string> class_identity(const Type& type) {
  if (type.systemverilog_class_declaration.empty()) return std::nullopt;
  return type.systemverilog_class_declaration;
}

[[nodiscard]] Type class_type(
    const SystemVerilogClassDeclaration& declaration) {
  Type type;
  set_systemverilog_type_name(type, declaration.name);
  set_named_type(type, support::scoped_name(declaration.name));
  type.systemverilog_class_name = declaration.name;
  set_class_declaration(type, declaration.identity_path);
  return type;
}

[[nodiscard]] Type chandle_type() {
  Type type;
  set_systemverilog_builtin_type(type, support::SystemVerilogBuiltinType::chandle);
  type.domain = ValueDomain::Unknown;
  type.systemverilog_scalar = SystemVerilogScalarKind::Chandle;
  return type;
}

[[nodiscard]] bool chandle(const std::optional<Type>& type) {
  // A virtual interface shares the chandle representation but is not one.
  return type
      && !type->systemverilog_container
      && !type->systemverilog_virtual_interface
      && type->systemverilog_scalar == SystemVerilogScalarKind::Chandle;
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

Resolver::Resolver(ParsedDesign& design, std::vector<Diagnostic>& diagnostics)
    : design_(design), diagnostics_(diagnostics) {
  for (const auto& unit : design_.units) {
    const support::ScopedName prefix{
        {effective_library(unit.library), unit.name}};
    if (unit.kind == UnitKind::SystemVerilogPackage) {
      if (const auto [entry, fresh] = packages_.try_emplace(
              std::pair{effective_library(unit.library), unit.name}, &unit);
          !fresh) {
        entry->second = nullptr;
      }
      auto& package = package_parameters_[prefix];
      package.name = unit.name;
      for (const auto& parameter : unit.parameters) {
        if (parameter.kind == ParameterKind::Value) {
          package.values.insert(parameter.name);
        }
      }
    }
    for (const auto& alias : unit.type_aliases) {
      add_class_alias(prefix.child(alias.name), alias.type);
      if (unit.systemverilog_compilation_unit_package) {
        compilation_unit_aliases_[{ effective_library(unit.library),
            alias.name }].push_back(&alias.type);
      }
    }
  }
  for (auto& declaration : design_.systemverilog_classes) {
    collect(declaration, nullptr);
  }
  for (auto& unit : design_.units) {
    for (auto& declaration : unit.systemverilog_classes) {
      collect(declaration, &unit);
    }
    for_each_generate_class(
        unit,
        [&](SystemVerilogClassDeclaration& declaration,
            const support::ScopedName&) {
          collect(declaration, &unit);
        });
  }
}
// A class typedef's actuals are names of the scope the typedef is declared
// in (IEEE 1800-2023 6.18, 8.25.1): they are resolved there, once, and every
// use of the typedef reads them as resolved here. `unit` is the package
// whose own typedefs an actual may name (`typedef C #(t) c_t;` in p names
// p::t), null elsewhere.
void Resolver::resolve_typedef_actuals(
    TypeAliasDeclaration& alias, const Scope& scope, const DesignUnit* unit) {
  if (!class_identity(alias.type)
      || alias.type.systemverilog_class_parameter_actuals.empty()) {
    return;
  }
  const auto* const named = find_class(class_declaration_path(alias.type));
  if (named == nullptr) return;
  ClassSelection selection{named, alias.type};
  normalize_selection_actuals(selection, scope, true);
  if (unit != nullptr) {
    for (auto& actual :
         selection.type.systemverilog_class_parameter_actuals) {
      if (!actual.type_actual || actual.type_actual->named_type.empty()
          || actual.type_actual->systemverilog_virtual_interface) {
        continue;
      }
      const auto name = named_type_name(*actual.type_actual);
      if (name.scoped()
          || std::ranges::none_of(unit->type_aliases,
              [&](const TypeAliasDeclaration& item) {
                return item.name == name.last();
              })) {
        continue;
      }
      auto anchored = std::make_shared<Type>(*actual.type_actual);
      const support::ScopedName path{{unit->name, name.last()}};
      set_systemverilog_type_name(*anchored, support::spelled(path));
      set_named_type(*anchored, path);
      actual.type_actual = std::move(anchored);
    }
  }
  alias.type.systemverilog_class_parameter_actuals
      = std::move(selection.type.systemverilog_class_parameter_actuals);
}
// A typedef of a procedural block or process (6.18), declared in `scope`:
// its class-scoped type and its actuals resolved there, then visible by name.
void Resolver::declare_typedef(TypeAliasDeclaration& alias, Scope& scope) {
  if (auto scoped = resolve_class_scoped_type(alias.type, scope)) {
    alias.type = std::move(*scoped);
  }
  resolve_typedef_actuals(alias, scope, nullptr);
  scope.aliases.insert_or_assign(alias.name, &alias.type);
}
// Before any use is resolved: the actuals of every typedef a use can name
// from another scope (a package's, the compilation unit's, a module's, and a
// member typedef of a class without parameters, 8.23) are resolved where
// the typedef is declared. A member typedef of a parameterized class names
// the parameters of each specialization; analysis binds those.
void Resolver::resolve_declared_typedef_actuals() {
  const std::function<void(SystemVerilogClassDeclaration&, const Scope&)>
      in_class = [&](SystemVerilogClassDeclaration& declaration,
                     const Scope& enclosing) {
        const auto scope = class_scope(enclosing, declaration);
        if (declaration.parameters.empty()) {
          for (auto& alias : declaration.type_aliases) {
            resolve_typedef_actuals(alias, scope, nullptr);
          }
        }
        for (auto& nested : declaration.nested_classes) {
          in_class(nested, scope);
        }
      };
  for (auto& declaration : design_.systemverilog_classes) {
    in_class(declaration, compilation_unit_class_scope(declaration));
  }
  for (auto& unit : design_.units) {
    if (unit.language != Language::SystemVerilog2017) continue;
    const auto scope = unit_scope(unit);
    const auto* const package
        = unit.kind == UnitKind::SystemVerilogPackage ? &unit : nullptr;
    for (auto& alias : unit.type_aliases) {
      resolve_typedef_actuals(alias, scope, package);
    }
    for (auto& declaration : unit.systemverilog_classes) {
      in_class(declaration, scope);
    }
    for_each_generate_class(unit,
        [&](SystemVerilogClassDeclaration& declaration,
            const support::ScopedName&) { in_class(declaration, scope); });
  }
}
// The scope a class of a compilation unit or package is declared in.
[[nodiscard]] Scope Resolver::compilation_unit_class_scope(
    const SystemVerilogClassDeclaration& declaration) {
  Scope scope{
      effective_library(declaration.library),
      declaration.compilation_unit_identity,
      declaration.identity_path,
      &declaration,
      {}};
  for (const auto& import : declaration.compilation_unit_imports) {
    scope.imports.push_back(&import);
  }
  // A compilation-unit class sees the compilation unit's objects (IEEE
  // 1800-2017 3.12.1), as the file's modules do.
  for (const auto& import : declaration.compilation_unit_imports) {
    if (!import.compilation_unit_package) continue;
    for (const auto& candidate : design_.units) {
      if (candidate.kind == UnitKind::SystemVerilogPackage
          && candidate.name == import.package
          && effective_library(candidate.library) == scope.library) {
        add_unit_objects(scope, candidate.signals, candidate.variables);
      }
    }
  }
  // A class declared in a package sees that package's imports.
  // Its identity is library, package (or unit), class.
  if (declaration.identity_path.size() >= 3U) {
    const auto& package = declaration.identity_path.components[1];
    for (const auto& unit : design_.units) {
      if (unit.kind == UnitKind::SystemVerilogPackage
          && unit.name == package
          && effective_library(unit.library) == scope.library) {
        for (const auto& import : unit.systemverilog_imports) {
          scope.imports.push_back(&import);
        }
        // The package's own functions are visible in its classes.
        scope.function_regions.push_back({&unit.functions,
            support::ScopedName{{scope.library, unit.name}}, &unit});
      }
    }
  }
  return scope;
}
// The scope of a design unit's own declarations: its imports, the
// compilation unit's objects, its parameters, ports and instances.
[[nodiscard]] Scope Resolver::unit_scope(const DesignUnit& unit) {
  Scope scope{
      effective_library(unit.library),
      unit.compilation_unit_identity,
      support::ScopedName{{effective_library(unit.library), unit.name}},
      nullptr,
      {}};
  scope.unit = &unit;
  scope.function_regions.push_back({&unit.functions, scope.lexical_path,
      unit.kind == UnitKind::SystemVerilogPackage ? &unit : nullptr});
  // Compilation-unit objects are visible to every unit of the file, and
  // the unit's own declarations hide them (IEEE 1800-2017 3.12.1).
  for (const auto& import : unit.systemverilog_imports) {
    scope.imports.push_back(&import);
  }
  for (const auto& import : unit.systemverilog_imports) {
    if (!import.compilation_unit_package) continue;
    for (const auto& candidate : design_.units) {
      if (candidate.kind == UnitKind::SystemVerilogPackage
          && candidate.name == import.package
          && effective_library(candidate.library)
              == effective_library(unit.library)) {
        add_unit_objects(scope, candidate.signals, candidate.variables);
      }
    }
  }
  add_objects(scope, unit.parameters);
  add_objects(scope, unit.ports);
  for (const auto& port : unit.ports) {
    if (!port.interface_type.empty()) {
      scope.interface_ports.insert(port.name);
    }
  }
  for (const auto& instance : unit.instances) {
    scope.instances.emplace(instance.name, instance.unit_name);
  }
  return scope;
}
// The scope of a class's members, inside `enclosing`: a property of the
// class or a base hides an object of the same name in an enclosing scope,
// such as the compilation unit (IEEE 1800-2017 8.5, 8.13, 23.9).
[[nodiscard]] Scope Resolver::class_scope(
    Scope enclosing, const SystemVerilogClassDeclaration& declaration) const {
  enclosing.class_owner = &declaration;
  enclosing.lexical_path = declaration.identity_path;
  enclosing.objects.hide_if([&](const std::string& name) {
    return find_property(declaration.canonical_identity, name).property
        != nullptr;
  });
  return enclosing;
}
void Resolver::run() {
  resolve_declared_typedef_actuals();
  // A DPI import's formal and result types are its declared data types
  // (IEEE 1800-2023 35.5.6). A type a class declares, `C::t` or
  // `p::C::t` (8.23), is the typedef of the class the qualifier selects
  // in the declaring scope (26.3). The type keeps its name and records
  // that class by identity, so analysis selects the class's own typedef.
  const auto anchor_dpi_import_types =
      [&](SystemVerilogDpiDeclaration& declaration, const Scope& scope) {
        if (declaration.direction != SystemVerilogDpiDirection::Import
            || !declaration.resolved_profile) {
          return;
        }
        const auto anchor = [&](Type& type) {
          if (type.systemverilog_type_scope.empty()) return;
          const auto owners =
              resolve_class_name(named_type_name(type).qualifier(), scope);
          // A type the class declares (or inherits); through a parameterized
          // class, the specializer selects it.
          if (owners.size() == 1U
              && (parameterized_class_member_type(type, scope)
                  || resolve_class_scoped_type(type, scope))) {
            type.systemverilog_type_scope = owners.front()->canonical_identity;
          }
        };
        auto& profile = *declaration.resolved_profile;
        if (profile.return_type) anchor(*profile.return_type);
        for (auto& formal : profile.formals) anchor(formal.type);
      };
  for (auto& declaration : design_.systemverilog_classes) {
    const auto scope = compilation_unit_class_scope(declaration);
    resolve_class(declaration, scope);
  }
  // Compilation-unit DPI imports see the packages imported where they are
  // declared and the classes of their compilation unit (3.12.1, 26.3).
  for (auto& declaration : design_.systemverilog_dpi_declarations) {
    const auto library = effective_library(declaration.library);
    // `$unit`, `$unit@<unit>`: one identifier, as class resolution names
    // the compilation unit's classes.
    std::string compilation_unit = "$unit";
    if (!declaration.compilation_unit_identity.empty()) {
      compilation_unit += "@" + declaration.compilation_unit_identity;
    }
    Scope scope{library, declaration.compilation_unit_identity,
        support::ScopedName{{library, std::move(compilation_unit)}}, nullptr,
        {}};
    for (const auto& import : declaration.compilation_unit_imports) {
      scope.imports.push_back(&import);
    }
    anchor_dpi_import_types(declaration, scope);
  }
  for (auto& unit : design_.units) {
    if (unit.language != Language::SystemVerilog2017) continue;
    auto scope = unit_scope(unit);
    // A specialization's parameter in a module constant, `C#(7)::v`.
    for (auto& parameter : unit.parameters) {
      if (parameter.kind == ParameterKind::Value) {
        resolve_module_constant(parameter.default_value, scope);
      } else if (parameter.default_type) {
        // `localparam type t = C#(8)::t;` names the specialization's type
        // (IEEE 1800-2017 8.25.1, 6.20.3).
        if (auto scoped
            = resolve_class_scoped_type(*parameter.default_type, scope)) {
          parameter.default_type = std::move(*scoped);
        }
      }
    }
    resolve_instance_overrides(unit.instances, scope);
    // A typedef of a class-scoped type (`typedef C#(8)::t t_t;`) names
    // the type of that class specialization (IEEE 1800-2017 8.25.1).
    resolve_scoped_types(unit.type_aliases, scope);
    resolve_scoped_types(unit.ports, scope);
    resolve_scoped_types(unit.signals, scope);
    resolve_scoped_types(unit.variables, scope);
    // Class constants in packed dimensions (`logic [C#(5)::b-1:0] v;`).
    const auto ranges = [&](auto& declarations) {
      for (auto& declaration : declarations) {
        resolve_range_constants(declaration.type, scope);
      }
    };
    ranges(unit.ports);
    ranges(unit.signals);
    ranges(unit.variables);
    ranges(unit.type_aliases);
    // A variable declared with a forward typedef (`typedef T; T v;`) takes
    // the type the later typedef gives it (IEEE 1800-2017 6.18), which
    // matters when that type is a string.
    const auto resolve_forward_string = [&](auto& objects) {
      for (auto& object : objects) {
        if (object.type.named_type.empty()
            || object.type.systemverilog_builtin
                == support::SystemVerilogBuiltinType::string
            || object.type.systemverilog_container) {
          continue;
        }
        const auto alias = std::ranges::find_if(unit.type_aliases,
            [&](const TypeAliasDeclaration& candidate) {
              return candidate.name == object.type.named_type;
            });
        if (alias != unit.type_aliases.end()
            && alias->type.systemverilog_builtin
                == support::SystemVerilogBuiltinType::string) {
          object.type = alias->type;
        }
      }
    };
    resolve_forward_string(unit.signals);
    resolve_forward_string(unit.variables);
    add_unit_objects(scope, unit.signals, unit.variables);
    // `$bits(h.p)` of a class handle's property is a constant: the
    // property's type width (IEEE 1800-2017 20.6.2). Resolve the operand
    // of such queries in parameter values once the unit's objects are in
    // scope.
    const auto resolve_bits_operands = [&](const auto& self,
                                           Expression& expression) -> void {
      if (expression.kind == ExpressionKind::Call
          && expression.text == "$bits" && expression.operands.size() == 1U
          && expression.operands.front().kind == ExpressionKind::Identifier
          && expression.operands.front().text.find('.')
              != std::string::npos) {
        (void)resolve_expression(expression.operands.front(), scope);
        return;
      }
      for (auto& operand : expression.operands) self(self, operand);
    };
    for (auto& parameter : unit.parameters) {
      if (parameter.kind == ParameterKind::Value) {
        resolve_bits_operands(resolve_bits_operands, parameter.default_value);
      }
    }
    for (auto& instance : unit.instances) {
      for (auto& override_value : instance.parameter_overrides) {
        if (!override_value.type_value) {
          resolve_bits_operands(resolve_bits_operands, override_value.value);
        }
      }
    }
    // An object of a named conditional generate block is visible as
    // `label.name` (IEEE 1800-2017 27.6).
    for (const auto& region : unit.generate_regions) {
      if (region.kind != GenerateKind::Conditional) continue;
      const auto add_labelled = [&](const std::string& label,
                                    const GenerateBody& body) {
        if (label.empty()) return;
        for (const auto& declaration : body.variables) {
          scope.objects.add(
              label + "." + declaration.name, declaration.type);
        }
      };
      add_labelled(region.then_scope, region.then_body);
      add_labelled(region.else_scope, region.else_body);
    }
    for (auto& variable : unit.variables) {
      if (variable.initializer) {
        resolve_typed_expression(
            *variable.initializer, scope, variable.type);
      }
    }
    for (auto& declaration : unit.systemverilog_classes) {
      resolve_class(declaration, scope);
    }
    for (auto& function : unit.functions) {
      resolve_function(function, scope);
    }
    for (auto& task : unit.tasks) resolve_task(task, scope);
    for (auto& declaration : unit.systemverilog_dpi_declarations) {
      anchor_dpi_import_types(declaration, scope);
    }
    for (auto& process : unit.processes) {
      auto process_scope = scope;
      process_scope.function_regions.push_back(
          {&process.functions, process_scope.lexical_path});
      for (auto& alias : process.type_aliases) {
        declare_typedef(alias, process_scope);
      }
      resolve_scoped_types(process.variables, process_scope);
      add_objects(process_scope, process.variables);
      for (auto& variable : process.variables) {
        if (variable.initializer) {
          resolve_typed_expression(
              *variable.initializer, process_scope, variable.type);
        }
      }
      for (auto& function : process.functions) {
        resolve_function(function, process_scope);
      }
      for (auto& sensitivity : process.sensitivities) {
        resolve_member_sensitivity(sensitivity, process_scope);
        resolve_expression(sensitivity.expression, process_scope);
        if (sensitivity.guard) {
          resolve_expression(*sensitivity.guard, process_scope);
        }
      }
      for (auto& statement : process.statements) {
        resolve_statement(statement, process_scope, std::nullopt);
      }
    }
    // Continuous assignments can call class methods (`assign c =
    // C#(3)::f(a);`, IEEE 1800-2017 8.10, 10.3), as in generate bodies.
    // Only those that name a class scope are visited; the resolver's
    // recursion is not needed for deep ordinary expressions.
    const auto names_class_scope = [](const Statement& statement) {
      std::vector<const Expression*> pending{
          &statement.target, &statement.value};
      while (!pending.empty()) {
        const auto* expression = pending.back();
        pending.pop_back();
        if ((expression->kind == ExpressionKind::Call
                || expression->kind == ExpressionKind::Identifier)
            && expression_scoped(*expression)) {
          return true;
        }
        for (const auto& operand : expression->operands) {
          pending.push_back(&operand);
        }
      }
      return false;
    };
    for (auto& statement : unit.concurrent_statements) {
      if (names_class_scope(statement)) {
        resolve_statement(statement, scope, std::nullopt);
      }
    }
    for (auto& region : unit.generate_regions) {
      resolve_generate_constants(region, scope);
      resolve_generate_body(region.then_body, scope, region.then_scope);
      resolve_generate_body(region.else_body, scope, region.else_scope);
      for (auto& alternative : region.alternatives) {
        resolve_generate_body(alternative.body, scope, alternative.scope);
      }
    }
  }
  hydrate_task_bodies();
}
void Resolver::collect(
    SystemVerilogClassDeclaration& declaration,
    const DesignUnit* unit) {
  classes_[declaration.canonical_identity] = &declaration;
  classes_by_path_[declaration.identity_path] = &declaration;
  // The design's own classes (no unit) are those of compilation units.
  if (unit == nullptr) compilation_unit_classes_.insert(&declaration);
  class_units_[declaration.canonical_identity] = unit;
  for (const auto& alias : declaration.type_aliases) {
    add_class_alias(declaration.identity_path.child(alias.name), alias.type);
  }
  for (auto& method : declaration.methods) {
    methods_[method.canonical_identity] = &method;
    method_owners_[method.canonical_identity] = &declaration;
  }
  for (auto& nested : declaration.nested_classes) {
    collect(nested, unit);
  }
}
void Resolver::append_lexical_type_aliases(
    Statement& statement,
    const SystemVerilogClassMethod& method,
    const SystemVerilogClassDeclaration& owner) const {
  const auto unit = class_units_.find(owner.canonical_identity);
  if (unit == class_units_.end() || unit->second == nullptr) {
    return;
  }
  std::set<support::ScopedName> required;
  const auto collect_type = [&](const auto& self, const Type& type) -> void {
    if (!type.named_type.empty()) {
      required.insert(named_type_name(type));
    }
    for (const auto& member : type.packed_members) {
      for (const auto& nested : member.nested_types) {
        self(self, nested);
      }
    }
    if (type.systemverilog_container) {
      for (const auto& element :
           type.systemverilog_container->element_types) {
        self(self, element);
      }
      if (type.systemverilog_container->associative_index_type) {
        self(
            self,
            *type.systemverilog_container->associative_index_type);
      }
    }
    for (const auto& actual :
         type.systemverilog_class_parameter_actuals) {
      if (actual.type_actual) {
        self(self, *actual.type_actual);
      }
    }
  };
  const auto collect_statements =
      [&](const auto& self,
          const std::vector<Statement>& statements) -> void {
        for (const auto& nested_statement : statements) {
          for (const auto& alias : nested_statement.type_aliases) {
            collect_type(collect_type, alias.type);
          }
          for (const auto& declaration :
               nested_statement.declarations) {
            collect_type(collect_type, declaration.type);
          }
          for (const auto& argument :
               nested_statement.class_method_arguments) {
            collect_type(collect_type, argument.type);
          }
          self(self, nested_statement.loop_updates);
          self(self, nested_statement.loop_initializations);
          self(self, nested_statement.statements);
          self(self, nested_statement.else_statements);
          for (const auto& alternative :
               nested_statement.case_alternatives) {
            self(self, alternative.statements);
          }
        }
      };
  collect_type(collect_type, method.return_type);
  for (const auto& argument : method.arguments) {
    collect_type(collect_type, argument.type);
  }
  for (const auto& variable : method.variables) {
    collect_type(collect_type, variable.type);
  }
  for (const auto& alias : method.type_aliases) {
    collect_type(collect_type, alias.type);
  }
  collect_statements(collect_statements, method.statements);

  std::map<support::ScopedName, const TypeAliasDeclaration*> aliases;
  for (const auto& alias : unit->second->type_aliases) {
    aliases.emplace(support::scoped_name(alias.name), &alias);
  }
  // A class typedef by the class's names as written in the unit (`C::t`,
  // `C::N::t`) and by its identity.
  const auto collect_class_aliases =
      [&](const auto& self,
          const SystemVerilogClassDeclaration& declaration,
          const support::ScopedName& lexical_name) -> void {
        const auto scoped_name = lexical_name.child(declaration.name);
        for (const auto& alias : declaration.type_aliases) {
          aliases.emplace(scoped_name.child(alias.name), &alias);
          aliases.emplace(declaration.identity_path.child(alias.name), &alias);
        }
        for (const auto& nested : declaration.nested_classes) {
          self(self, nested, scoped_name);
        }
      };
  for (const auto& declaration : unit->second->systemverilog_classes) {
    collect_class_aliases(collect_class_aliases, declaration, {});
  }
  std::set<support::ScopedName> processed;
  for (;;) {
    const auto next = std::ranges::find_if(
        required,
        [&](const support::ScopedName& name) {
          return !processed.contains(name);
        });
    if (next == required.end()) {
      break;
    }
    processed.insert(*next);
    const auto found = aliases.find(*next);
    if (found != aliases.end()) {
      statement.type_aliases.push_back(*found->second);
      collect_type(collect_type, found->second->type);
    }
  }
}
bool Resolver::hydrate_task_call(
    Statement& statement,
    std::set<std::string>& active,
    std::set<std::string>& expanded) {
  std::string_view canonical;
  if (statement.kind == StatementKind::TaskCall
      && (statement.task_marker == support::ExpressionMarker::sv_task
          || statement.task_marker
              == support::ExpressionMarker::sv_base_method
          || statement.task_marker
              == support::ExpressionMarker::sv_static_task)) {
    canonical = statement.task_marker_argument;
  } else {
    return false;
  }
  const std::string canonical_identity{canonical};
  const auto found = methods_.find(canonical_identity);
  if (found == methods_.end()) {
    return false;
  }
  const auto& method = *found->second;
  statement.class_method_arguments = method.arguments;
  auto call_site_aliases = std::move(statement.type_aliases);
  statement.type_aliases.clear();
  statement.declarations.clear();
  statement.statements.clear();
  if (active.contains(canonical_identity)
      || !expanded.insert(canonical_identity).second) {
    return true;
  }
  active.insert(canonical_identity);
  if (const auto owner = method_owners_.find(canonical_identity);
      owner != method_owners_.end()) {
    append_lexical_type_aliases(
        statement, method, *owner->second);
    for (const auto& parameter : owner->second->parameters) {
      if (parameter.kind == ParameterKind::Type
          && parameter.default_type) {
          statement.type_aliases.push_back(TypeAliasDeclaration {
              parameter.name,
              *parameter.default_type,
              parameter.span,
              { },
              TypeDeclarationKind::SystemVerilogTypedef,
              { },
              { },
              { },
              false });
      }
    }
    statement.type_aliases.insert(
        statement.type_aliases.end(),
        owner->second->type_aliases.begin(),
        owner->second->type_aliases.end());
  }
  statement.type_aliases.insert(
      statement.type_aliases.end(),
      method.type_aliases.begin(),
      method.type_aliases.end());
  statement.type_aliases.insert(
      statement.type_aliases.end(),
      std::make_move_iterator(call_site_aliases.begin()),
      std::make_move_iterator(call_site_aliases.end()));
  statement.declarations = method.variables;
  statement.statements = method.statements;
  hydrate_statements(statement.statements, active, expanded);
  active.erase(canonical_identity);
  return true;
}
void Resolver::hydrate_statements(
    std::vector<Statement>& statements,
    std::set<std::string>& active,
    std::set<std::string>& expanded) {
  if (!fsim::support::stack_growth_detail::has_room()) {
      return fsim::support::with_stack(
          [&] { return hydrate_statements(statements, active, expanded); });
  }
  for (auto& statement : statements) {
    if (hydrate_task_call(statement, active, expanded)) {
      continue;
    }
    hydrate_statements(statement.loop_updates, active, expanded);
    hydrate_statements(statement.loop_initializations, active, expanded);
    hydrate_statements(statement.statements, active, expanded);
    hydrate_statements(statement.else_statements, active, expanded);
    for (auto& alternative : statement.case_alternatives) {
      hydrate_statements(alternative.statements, active, expanded);
    }
  }
}
void Resolver::hydrate_task_bodies() {
  for (auto& unit : design_.units) {
    if (unit.language != Language::SystemVerilog2017) {
      continue;
    }
    for (auto& function : unit.functions) {
      std::set<std::string> active;
      std::set<std::string> expanded;
      hydrate_statements(function.statements, active, expanded);
    }
    for (auto& task : unit.tasks) {
      std::set<std::string> active;
      std::set<std::string> expanded;
      hydrate_statements(task.statements, active, expanded);
    }
    for (auto& process : unit.processes) {
      std::set<std::string> active;
      std::set<std::string> expanded;
      hydrate_statements(process.statements, active, expanded);
    }
  }
}
// The parameter overrides of a module, interface or program instance
// (IEEE 1800-2023 23.10): constants resolved in the instantiating scope, and
// a class-scoped name written as an actual (`m #(C#(8)::t)`, `m #(c8_t::t)`,
// `m #(C#(5)::p)`) a type or value actual of that class specialization.
void Resolver::resolve_instance_overrides(
    std::vector<Instance>& instances, const Scope& scope) {
  for (auto& instance : instances) {
    for (auto& override_value : instance.parameter_overrides) {
      resolve_module_constant(override_value.value, scope);
      // A class-scoped type actual (`m #(C#(8)::t) u ();`), including
      // one through a class typedef (`m #(c8_t::t) u ();`) that parses
      // as a scoped name.
      if (!override_value.type_value
          && override_value.value.kind == ExpressionKind::Identifier
          && expression_scoped(override_value.value)) {
        Type named;
        set_named_type(named, expression_scope_path(override_value.value));
        set_systemverilog_type_name(named, named.named_type);
        if (auto scoped = resolve_class_scoped_type(named, scope)) {
          override_value.type_value = std::move(*scoped);
        } else if (parameterized_class_member_type(named, scope)) {
          // Through a parameterized class or its typedef (`c8_t::t`):
          // a type, as written, which analysis binds there.
          override_value.type_value = std::move(named);
        }
      } else if (override_value.type_value) {
        if (auto scoped = resolve_class_scoped_type(
                *override_value.type_value, scope)) {
          override_value.type_value = std::move(*scoped);
        } else if (auto value = class_scoped_parameter_value(
                       *override_value.type_value, scope)) {
          // `m #(C#(5)::p)` names a parameter of the specialization, a
          // value actual (IEEE 1800-2017 8.25.1).
          override_value.value = std::move(*value);
          override_value.type_value.reset();
          substitute_class_parameter_references(override_value.value, scope);
        }
      }
    }
  }
}
void Resolver::resolve_generate_body(
    GenerateBody& body, const Scope& inherited, const std::string& label) {
  auto scope = inherited;
  // A generate block is a named scope (IEEE 1800-2017 27.3): its classes are
  // identified under the block, and lookups from inside walk outward.
  if (!label.empty()) {
    scope.lexical_path = scope.lexical_path.child(label);
  }
  scope.function_regions.push_back({&body.functions, scope.lexical_path});
  for (auto& constant : body.constants) {
    if (constant.kind == ParameterKind::Value) {
      resolve_module_constant(constant.default_value, scope);
    }
  }
  resolve_scoped_types(body.type_aliases, scope);
  for (auto& alias : body.type_aliases) {
    resolve_typedef_actuals(alias, scope, nullptr);
  }
  resolve_scoped_types(body.signals, scope);
  resolve_scoped_types(body.variables, scope);
  add_unit_objects(scope, body.signals, body.variables);
  for (auto& variable : body.variables) {
    if (variable.initializer) {
      resolve_typed_expression(
          *variable.initializer, scope, variable.type);
    }
  }
  for (auto& declaration : body.systemverilog_classes) {
    resolve_class(declaration, scope);
  }
  for (auto& function : body.functions) {
    resolve_function(function, scope);
  }
  for (auto& task : body.tasks) resolve_task(task, scope);
  for (auto& process : body.processes) {
    auto process_scope = scope;
    process_scope.function_regions.push_back(
        {&process.functions, process_scope.lexical_path});
    for (auto& alias : process.type_aliases) {
      declare_typedef(alias, process_scope);
    }
    resolve_scoped_types(process.variables, process_scope);
    add_objects(process_scope, process.variables);
    for (auto& variable : process.variables) {
      if (variable.initializer) {
        resolve_typed_expression(
            *variable.initializer, process_scope, variable.type);
      }
    }
    for (auto& function : process.functions) {
      resolve_function(function, process_scope);
    }
    for (auto& sensitivity : process.sensitivities) {
      resolve_member_sensitivity(sensitivity, process_scope);
      resolve_expression(sensitivity.expression, process_scope);
      if (sensitivity.guard) {
        resolve_expression(*sensitivity.guard, process_scope);
      }
    }
    for (auto& statement : process.statements) {
      resolve_statement(statement, process_scope, std::nullopt);
    }
  }
  for (auto& statement : body.concurrent_statements) {
    resolve_statement(statement, scope, std::nullopt);
  }
  resolve_instance_overrides(body.instances, scope);
  for (auto& region : body.generate_regions) {
    resolve_generate_constants(region, scope);
    resolve_generate_body(region.then_body, scope, region.then_scope);
    resolve_generate_body(region.else_body, scope, region.else_scope);
    for (auto& alternative : region.alternatives) {
      resolve_generate_body(alternative.body, scope, alternative.scope);
    }
  }
}
[[nodiscard]] const SystemVerilogClassDeclaration* Resolver::find_class(
    const std::string_view identity) const {
  const auto found = classes_.find(identity);
  return found == classes_.end() ? nullptr
                                 : find_class(found->second->identity_path);
}
// The class `path` identifies; a forward declaration (`typedef class C;`)
// completed by a typedef of a class names that class (IEEE 1800-2023 6.18).
[[nodiscard]] const SystemVerilogClassDeclaration* Resolver::find_class(
    const support::ScopedName& path) const {
  auto current = path;
  std::set<support::ScopedName> visited;
  while (visited.insert(current).second) {
    const auto found = classes_by_path_.find(current);
    if (found != classes_by_path_.end()
        && !found->second->is_forward_declaration) {
      return found->second;
    }
    const auto alias = class_aliases_.find(current);
    if (alias == class_aliases_.end()) {
      return found == classes_by_path_.end() ? nullptr : found->second;
    }
    const auto target = class_identity(*alias->second);
    const auto declared = target ? classes_.find(*target) : classes_.end();
    if (declared == classes_.end()) {
      return found == classes_by_path_.end() ? nullptr : found->second;
    }
    current = declared->second->identity_path;
  }
  return nullptr;
}
bool Resolver::check_member_visibility(
    const PropertyMatch& match, const Scope& scope,
    const std::string_view member, const SourceSpan& span) {
  if (match.property == nullptr || match.owner == nullptr
      || match.property->visibility == SystemVerilogClassVisibility::Public) {
    return true;
  }
  const auto* current = scope.class_owner;
  bool visible = false;
  if (current != nullptr) {
    if (match.property->visibility == SystemVerilogClassVisibility::Local) {
      visible = current->canonical_identity == match.owner->canonical_identity;
    } else {
      std::set<std::string> visited;
      for (const auto* candidate = current; candidate != nullptr
           && visited.insert(candidate->canonical_identity).second;
           candidate = find_base_class(*candidate)) {
        if (candidate->canonical_identity == match.owner->canonical_identity) {
          visible = true;
          break;
        }
      }
      // A nested class sees its enclosing class's members.
      if (!visible
          && current->identity_path.size() > match.owner->identity_path.size()
          && current->identity_path.starts_with(match.owner->identity_path)) {
        visible = true;
      }
    }
    if (!visible
        && match.property->visibility == SystemVerilogClassVisibility::Local
        && current->identity_path.size() > match.owner->identity_path.size()
        && current->identity_path.starts_with(match.owner->identity_path)) {
      visible = true;
    }
  }
  if (!visible) {
    diagnose(
        diagnostics_,
        "FSIM-SV-CLASS-028",
        std::string{match.property->visibility
                == SystemVerilogClassVisibility::Local
            ? "local"
            : "protected"}
            + " member '" + std::string{member} + "' of class '"
            + match.owner->canonical_identity + "' is not visible here",
        span);
  }
  return visible;
}

bool Resolver::class_assignable(
    const std::string_view from, const std::string_view to) const {
  std::set<std::string> visited;
  std::vector<const SystemVerilogClassDeclaration*> pending;
  const auto* start = find_class(from);
  const auto* target = find_class(to);
  // Only plain classes named by their own declarations are compared;
  // parameterized classes and typedef names are left to elaboration.
  const auto plain = [](const SystemVerilogClassDeclaration* declaration,
                         std::string_view identity) {
    return declaration != nullptr && declaration->parameters.empty()
        && declaration->canonical_identity == identity;
  };
  if (!plain(start, from) || !plain(target, to)
      || has_specialization_dependent_base(from)) {
    return true;
  }
  pending.push_back(start);
  while (!pending.empty()) {
    const auto* current = pending.back();
    pending.pop_back();
    if (current == nullptr || !current->parameters.empty()) {
      return true;
    }
    if (!visited.insert(current->canonical_identity).second) {
      continue;
    }
    if (current->canonical_identity == to) {
      return true;
    }
    if (current->base) {
      const auto* base = find_base_class(*current);
      // A base that depends on a parameter is not known here.
      if (base == nullptr) {
        return true;
      }
      pending.push_back(base);
    }
    if (!current->implemented_interfaces.empty()
        || !current->extended_interfaces.empty()) {
      return true;
    }
  }
  return false;
}
[[nodiscard]] const SystemVerilogClassDeclaration* Resolver::find_base_class(
    const SystemVerilogClassDeclaration& declaration) const {
  if (!declaration.base) return nullptr;
  if (!declaration.base->declaration_identity.empty()) {
    return find_class(declaration.base->declaration_identity);
  }
  const auto parameter = std::ranges::find(
      declaration.parameters,
      declaration.base->name,
      &ParameterDeclaration::name);
  if (parameter == declaration.parameters.end()
      || parameter->kind != ParameterKind::Type
      || !parameter->default_type) {
    return nullptr;
  }
  const auto identity = class_identity(*parameter->default_type);
  return identity ? find_class(*identity) : nullptr;
}
[[nodiscard]] bool Resolver::has_specialization_dependent_base(
    const std::string_view identity) const {
  std::set<std::string> visited;
  auto current = find_class(identity);
  // A class of another library (UVM) resolves at elaboration.
  if (current == nullptr) return true;
  while (current != nullptr
         && visited.insert(current->canonical_identity).second) {
    if (current->base) {
      const auto parameter = std::ranges::find(
          current->parameters,
          current->base->name,
          &ParameterDeclaration::name);
      if (parameter != current->parameters.end()
          && parameter->kind == ParameterKind::Type) {
        return true;
      }
    }
    const auto* const base = find_base_class(*current);
    if (current->base && base == nullptr) return true;
    current = base;
  }
  return false;
}
// The typedef `written` names among the members of class `identity` (when
// `own`) and of the classes it inherits them from, nearest first: its base
// chain and the interface classes it or they extend; an implemented
// interface class's typedefs are not inherited (IEEE 1800-2023 8.13,
// 8.26.3).
[[nodiscard]] const Type* Resolver::class_member_alias(
    const support::ScopedName& identity, const support::ScopedName& written,
    const bool own) const {
  std::deque<const SystemVerilogClassDeclaration*> pending;
  std::set<support::ScopedName> visited;
  if (const auto* start = find_class(identity)) pending.push_back(start);
  while (!pending.empty()) {
    const auto* current = pending.front();
    pending.pop_front();
    if (!visited.insert(current->identity_path).second) continue;
    if (own || current->identity_path != identity) {
      const auto found =
          class_aliases_.find(current->identity_path.joined(written));
      if (found != class_aliases_.end()) return found->second;
    }
    // The class's own base named by its type parameter (`extends B`) is
    // the one each specialization binds (IEEE 1800-2023 8.13, 8.25),
    // never B's default: analysis decides what the name denotes (gate BE
    // R5 F-BE-06).
    const bool dependent_base = current->identity_path == identity
        && current->base
        && std::ranges::any_of(current->parameters,
            [&](const ParameterDeclaration& parameter) {
              return parameter.kind == ParameterKind::Type
                  && parameter.name == current->base->name;
            });
    if (!dependent_base) {
      if (const auto* base = find_base_class(*current)) {
        pending.push_back(base);
      }
    }
    for (const auto& extended : current->extended_interfaces) {
      if (const auto* base = find_class(extended.declaration_identity)) {
        pending.push_back(base);
      }
    }
  }
  return nullptr;
}
bool Resolver::names_specialization(const Type& type) const {
  const auto* const declaration = type.systemverilog_class_declaration.empty()
      ? nullptr : find_class(class_declaration_path(type));
  if (declaration != nullptr && !declaration->parameters.empty()) return true;
  return type.systemverilog_container
      && std::ranges::any_of(type.systemverilog_container->element_types,
          [&](const Type& element) { return names_specialization(element); });
}
// Whether `written` is the class's own name (`C`, `p::C`), not a typedef's.
bool Resolver::names_class_itself(const support::ScopedName& declaration,
    const support::ScopedName& written) {
  return declaration.ends_with(written);
}
std::vector<SystemVerilogClassParameterActual> Resolver::base_class_actuals(
    const SystemVerilogClassDeclaration& declaration) const {
  if (declaration.base->typedef_path.empty()) {
    return declaration.base->parameter_actuals;
  }
  Type named;
  set_named_type(named, declaration.base->typedef_path);
  const auto alias =
      resolve_alias_type(named, declaration.identity_path.qualifier());
  std::vector<SystemVerilogClassParameterActual> actuals;
  for (const auto& actual : alias.systemverilog_class_parameter_actuals) {
    actuals.push_back({actual.name.value_or(std::string{}), actual.value,
        actual.type_actual ? std::optional<Type>{*actual.type_actual}
                           : std::nullopt,
        actual.span});
  }
  return actuals;
}
[[nodiscard]] Type Resolver::resolve_alias_type(Type type,
    support::ScopedName lexical, AliasOrigin* const origin) const {
  // The written name (`t`, `C::t`), looked up below each enclosing scope.
  const auto written = named_type_name(type);
  // A handle type named by its class needs no alias lookup; a typedef name
  // that also carries the class identity may denote an array of handles.
  const auto names_class = [&] {
    return names_class_itself(class_declaration_path(type), written);
  };
  if ((class_identity(type) && !type.systemverilog_container
          && names_class())
      || type.named_type.empty()) {
    return type;
  }
  // A type declared in a base class or an extended interface class is
  // visible in the derived class (IEEE 1800-2017 8.26.3).
  const auto inherited_alias = [&](const support::ScopedName& identity) {
    return class_member_alias(identity, written, false);
  };
  // A type parameter of a base class names the type the extends clause
  // binds to it, or its default (IEEE 1800-2017 8.13, 8.25).
  const auto inherited_parameter = [&](const support::ScopedName& identity)
      -> std::optional<Type> {
    // A parameter is named by one identifier.
    if (written.scoped()) return std::nullopt;
    const auto& name = written.last();
    const auto* current = find_class(identity);
    std::set<support::ScopedName> visited;
    while (current != nullptr && current->base
           && visited.insert(current->identity_path).second) {
      if (std::ranges::any_of(current->parameters,
              [&](const ParameterDeclaration& parameter) {
                return parameter.name == name;
              })) {
        return std::nullopt;
      }
      const auto* base = find_base_class(*current);
      if (base == nullptr) return std::nullopt;
      const auto formal = std::ranges::find(
          base->parameters, name, &ParameterDeclaration::name);
      if (formal == base->parameters.end()) {
        current = base;
        continue;
      }
      if (formal->kind != ParameterKind::Type) return std::nullopt;
      const auto index = static_cast<std::size_t>(
          std::distance(base->parameters.begin(), formal));
      const auto actuals = base_class_actuals(*current);
      const SystemVerilogClassParameterActual* actual = nullptr;
      for (std::size_t position = 0; position < actuals.size(); ++position) {
        if (actuals[position].name.empty()
                ? position == index
                : actuals[position].name == formal->name) {
          actual = &actuals[position];
          break;
        }
      }
      if (actual == nullptr) {
        return formal->default_type
            ? std::optional{resolve_alias_type(
                  *formal->default_type, base->identity_path)}
            : std::nullopt;
      }
      std::optional<Type> bound = actual->type_actual;
      if (!bound && actual->value.kind == ExpressionKind::Identifier) {
        bound = Type{};
        set_named_type(*bound, expression_scope_path(actual->value));
      }
      if (!bound) return std::nullopt;
      if (class_identity(*bound) || bound->named_type.empty()) return bound;
      // A class or typedef named in the derived class's scope.
      if (current->identity_path.scoped()) {
        if (const auto* named = find_class(current->identity_path.qualifier()
                    .joined(named_type_name(*bound)))) {
          return class_type(*named);
        }
      }
      auto resolved = resolve_alias_type(*bound, current->identity_path);
      if (!class_identity(resolved)
          && resolved.named_type == bound->named_type) {
        return std::nullopt;
      }
      return resolved;
    }
    return std::nullopt;
  };
  for (;;) {
    if (lexical.empty()) return type;
    auto alias = class_aliases_.find(lexical.joined(written));
    if (alias == class_aliases_.end()) {
      if (auto inherited = inherited_parameter(lexical)) {
        if (type.systemverilog_container) {
          auto& elements = type.systemverilog_container->element_types;
          if (elements.empty()) {
            elements.push_back(std::move(*inherited));
          } else {
            elements.front() = std::move(*inherited);
          }
          return type;
        }
        if (origin != nullptr) *origin = AliasOrigin::base_class;
        return std::move(*inherited);
      }
      if (const auto* inherited = inherited_alias(lexical)) {
        if (type.systemverilog_container) {
          auto& elements = type.systemverilog_container->element_types;
          if (elements.empty()) {
            elements.push_back(*inherited);
          } else {
            elements.front() = *inherited;
          }
          return type;
        }
        if (origin != nullptr) *origin = AliasOrigin::base_class;
        return *inherited;
      }
    }
    if (alias != class_aliases_.end()) {
      if (type.systemverilog_container) {
        auto& elements = type.systemverilog_container->element_types;
        if (elements.empty()) {
          elements.push_back(*alias->second);
        } else {
          elements.front() = *alias->second;
        }
        return type;
      }
      return *alias->second;
    }
    if (!lexical.scoped()) {
      // A compilation-unit typedef is visible to every unit of its file
      // (IEEE 1800-2017 3.12.1); its key is the library (the last scope
      // left) and the typedef's name.
      if (written.scoped()) return type;
      const Type* unique = nullptr;
      const auto candidates = compilation_unit_aliases_.find(
          { lexical.last(), written.last() });
      if (candidates != compilation_unit_aliases_.end()) {
        if (candidates->second.size() != 1U) return type;
        unique = candidates->second.front();
      }
      // Only a class typedef is resolved here; other compilation-unit
      // types keep their name for the HIR's own lookup.
      if (unique == nullptr || !class_identity(*unique)) return type;
      if (type.systemverilog_container) {
        auto& elements = type.systemverilog_container->element_types;
        if (elements.empty()) {
          elements.push_back(*unique);
        } else {
          elements.front() = *unique;
        }
        return type;
      }
      if (origin != nullptr) *origin = AliasOrigin::compilation_unit;
      return *unique;
    }
    lexical = lexical.qualifier();
  }
}
const Type* Resolver::imported_class_alias(
    const std::string_view name, const Scope& scope,
    const DesignUnit** const declaring) const {
  const Type* found = nullptr;
  for (const auto* import : scope.imports) {
    if (!import->name.empty() && import->name != name) continue;
    for (const auto& unit : design_.units) {
      if (unit.kind != UnitKind::SystemVerilogPackage
          || unit.name != import->package) {
        continue;
      }
      const auto alias = class_aliases_.find(support::ScopedName{
          {effective_library(unit.library), unit.name, std::string{name}}});
      if (alias == class_aliases_.end() || !class_identity(*alias->second)) {
        continue;
      }
      if (found != nullptr && found != alias->second) return nullptr;
      found = alias->second;
      if (declaring != nullptr) *declaring = &unit;
    }
  }
  return found;
}
std::optional<Type> Resolver::imported_class_alias_anchored(
    const std::string_view name, const Scope& scope) const {
  const DesignUnit* declaring = nullptr;
  const auto* imported = imported_class_alias(name, scope, &declaring);
  if (imported == nullptr) return std::nullopt;
  auto type = *imported;
  anchor_alias_actuals(type.systemverilog_class_parameter_actuals,
      support::ScopedName{{effective_library(declaring->library), declaring->name}});
  return type;
}
void Resolver::name_package_class_alias(
    Type& type, const Scope& scope) const {
  if (type.named_type.empty() || class_identity(type)
      || type.systemverilog_container || type.systemverilog_virtual_interface) {
    return;
  }
  const auto written = named_type_name(type);
  const Type* alias = nullptr;
  if (!written.scoped()) {
    // A declaration of the scope hides the import.
    if (scope.aliases.contains(written.last())
        || resolve_alias_type(type, scope.lexical_path).named_type
            != type.named_type) {
      return;
    }
    alias = imported_class_alias(written.last(), scope);
  } else if (written.size() == 2U) {
    for (const auto& unit : design_.units) {
      if (unit.kind != UnitKind::SystemVerilogPackage
          || unit.name != written.first()
          || effective_library(unit.library) != scope.library) {
        continue;
      }
      const auto found = class_aliases_.find(support::ScopedName{
          {effective_library(unit.library), unit.name, written.last()}});
      if (found != class_aliases_.end() && class_identity(*found->second)) {
        alias = found->second;
      }
      break;
    }
  }
  if (alias == nullptr || alias->systemverilog_container) return;
  name_class_typedef(type, *alias);
}
void Resolver::name_class_typedef(Type& type, const Type& alias) {
  set_class_declaration(type, class_declaration_path(alias));
  type.systemverilog_class_name = alias.systemverilog_class_name;
  type.systemverilog_class_parameter_actuals.clear();
  type.systemverilog_through_typedef = true;
}
const ParameterDeclaration* Resolver::class_type_parameter_binding(
    const std::string_view name, const Scope& scope) const {
  if (scope.class_owner == nullptr || scope.aliases.contains(name)
      || scope.imported_names.contains(name)) {
    return nullptr;
  }
  if (std::ranges::any_of(scope.class_owner->type_aliases,
          [&](const TypeAliasDeclaration& alias) {
            return alias.name == name;
          })) {
    return nullptr;
  }
  const auto parameter = std::ranges::find_if(
      scope.class_owner->parameters, [&](const ParameterDeclaration& item) {
        return item.kind == ParameterKind::Type && item.name == name;
      });
  return parameter == scope.class_owner->parameters.end() ? nullptr
                                                          : &*parameter;
}
void Resolver::name_virtual_interface(
    std::optional<Type>& type, const Scope& scope) const {
  if (!type || type->systemverilog_virtual_interface
      || type->systemverilog_container || type->named_type.empty()
      || class_identity(*type)) {
    return;
  }
  const auto* alias = &*type;
  support::ScopedName declaring;
  const auto* seen = &scope;
  Scope region;
  // A typedef names a type declared before it, so the chain ends (6.18).
  for (std::size_t depth = 0; depth < 64U; ++depth) {
    alias = scoped_typedef(named_type_name(*alias), *seen, class_aliases_,
        compilation_unit_aliases_, &declaring);
    if (alias == nullptr || alias->systemverilog_container) return;
    if (alias->systemverilog_virtual_interface) {
      type = *alias;
      return;
    }
    if (alias->named_type.empty()) return;
    // The typedef's own name is read where it is declared.
    if (!declaring.empty()) {
      region.library = scope.library;
      region.lexical_path = declaring;
      seen = &region;
      declaring = {};
    }
  }
}
bool Resolver::specialization_type(
    const Type& type, const Scope& scope) const {
  if (scope.class_owner == nullptr) return false;
  const auto* current = &type;
  const auto* owner = scope.class_owner;
  const auto type_parameter = [](const SystemVerilogClassDeclaration& of,
                                 const std::string_view name) {
    return std::ranges::any_of(of.parameters,
        [&](const ParameterDeclaration& item) {
          return item.kind == ParameterKind::Type && item.name == name;
        });
  };
  // A typedef names a type declared before it, so the chain ends (6.18).
  for (std::size_t depth = 0; depth < 64U; ++depth) {
    // A class an inherited typedef names is that of the base class's
    // specialization (8.13, 8.25).
    if (class_identity(*current)) return owner != scope.class_owner;
    if (current->systemverilog_container
        || !current->packed_members.empty() || current->named_type.empty()) {
      return false;
    }
    auto name = named_type_name(*current);
    if (name.empty()) return false;
    // `D::t` in class D: the type t it inherits (SourceEnvironment::
    // qualify_inherited_type).
    const bool inherited = owner == scope.class_owner && name.scoped()
        && name.qualifier() == support::ScopedName{{owner->name}};
    if (inherited) name = support::ScopedName{{name.last()}};
    if (owner == scope.class_owner
        ? class_type_parameter_binding(name.first(), scope) != nullptr
        : type_parameter(*owner, name.first())) {
      return true;
    }
    if (name.scoped()) return false;
    const Type* next = nullptr;
    if (const auto local = scope.aliases.find(name.last());
        owner == scope.class_owner && local != scope.aliases.end()) {
      next = local->second;
    } else {
      // The class's typedef of that name, or the nearest typedef or type
      // parameter it inherits (8.13); a base class compiled earlier declares
      // it where only analysis sees it.
      std::set<const SystemVerilogClassDeclaration*> visited;
      while (visited.insert(owner).second) {
        const auto alias = std::ranges::find(
            owner->type_aliases, name.last(), &TypeAliasDeclaration::name);
        if (alias != owner->type_aliases.end()) {
          next = &alias->type;
          break;
        }
        const auto* const base = find_base_class(*owner);
        if (base == nullptr) return inherited && owner->base.has_value();
        owner = base;
        if (type_parameter(*owner, name.last())) return true;
      }
    }
    if (next == nullptr) return false;
    current = next;
  }
  return false;
}
const PackedMember* Resolver::structure_member(
    const Type& type, const std::string_view member) const {
  // The type's own members: a typedef name is resolved where it is used
  // (scoped_structure_type), never by its spelling alone.
  const auto found = std::ranges::find(
      type.packed_members, member, &PackedMember::name);
  return found == type.packed_members.end() ? nullptr : &*found;
}
std::optional<Type> Resolver::structure_member_class_type(
    const Type& type, const std::string_view member,
    const Scope& scope) const {
  if (class_identity(type)) return std::nullopt;
  const auto* structure = &type;
  if (type.packed_members.empty()) {
    if (const auto* named = scoped_structure_type(written_type_name(type),
            scope, class_aliases_, compilation_unit_aliases_)) {
      structure = named;
    }
  }
  const auto* found = structure_member(*structure, member);
  if (found == nullptr) return std::nullopt;
  const auto name = member_type_name(*found);
  if (name.empty()) return std::nullopt;
  const auto classes = resolve_class_name(name, scope);
  if (classes.size() != 1U) return std::nullopt;
  return class_type(*classes.front());
}
std::optional<Type> Resolver::packed_member_type(
    const Type& type, const std::string_view member) const {
  const auto* found = structure_member(type, member);
  if (found == nullptr) return std::nullopt;
  // A nested structure member keeps its own members, so a further member
  // can be selected (`c.s.inner.id`, IEEE 1800-2017 7.2).
  if (found->nested_types.size() == 1U
      && !found->nested_types.front().packed_members.empty()) {
    return found->nested_types.front();
  }
  Type result;
  result.domain = found->domain;
  result.spelling = found->spelling;
  result.systemverilog_builtin = found->systemverilog_builtin;
  result.packed_range = found->packed_range;
  result.is_signed = found->is_signed;
  // A member of a named structure type (`inner_t inner`) keeps its type's
  // name as its spelling: the caller resolves it in its scope
  // (scoped_structure_type).
  return result;
}
const Type* Resolver::structure_type(
    const Type& type, const Scope& scope) const {
  if (!type.packed_members.empty()) return &type;
  return scoped_structure_type(written_type_name(type), scope,
      class_aliases_, compilation_unit_aliases_);
}
std::optional<Type> Resolver::structure_value_member_type(
    const Type& type, const std::string_view member, const Scope& scope) const {
  const Type* structure = &type;
  if (type.packed_members.empty()) {
    structure = scoped_structure_type(written_type_name(type), scope,
        class_aliases_, compilation_unit_aliases_);
    if (structure == nullptr) return std::nullopt;
  }
  auto result = packed_member_type(*structure, member);
  if (!result) return std::nullopt;
  // A member of a named structure type has that type's members (7.2, 6.18).
  if (result->packed_members.empty()) {
    if (const auto* named = scoped_structure_type(
            member_type_name(*structure_member(*structure, member)), scope,
            class_aliases_, compilation_unit_aliases_)) {
      result = *named;
    }
  }
  return result;
}
[[nodiscard]] Type Resolver::named_type_actual(
    const support::ScopedName& name, const Scope& scope) const {
  const auto classes = resolve_class_name(name, scope);
  if (classes.size() == 1U
      && (classes.front()->parameters.empty()
          || names_class_itself(classes.front()->identity_path, name))) {
    return class_type(*classes.front());
  }
  Type retained;
  set_systemverilog_type_name(retained, support::spelled(name));
  set_named_type(retained, name);
  // A typedef of a parameterized class (`D #(u_t)`, u_t a `C #(W)`) denotes
  // the specialization its declaration selects (IEEE 1800-2023 6.18, 8.25),
  // never the class's default one: the actual keeps the typedef's name. One
  // selected through a class (`K::k_t`) is the qualifier's to decide.
  if (!name.scoped()) {
    if (const auto alias = visible_class_typedef(name, scope);
        alias && !alias->systemverilog_container) {
      name_class_typedef(retained, *alias);
    }
  } else if (classes.size() == 1U) {
    name_package_class_alias(retained, scope);
  }
  return retained;
}
// A class constant named through the class scope operator (`C#(5)::b`,
// `u_t::W`, `P::C8::v`, `K::L`, with packed structure members `C::p.a.b`,
// 7.2.1): a value parameter or parameter property of the class the
// qualifier selects is that member of the selected specialization
// (IEEE 1800-2017 8.25, 8.25.1); its value is the specialization's, never
// the use site's. Procedural reads and module constants both mark it here.
Resolver::ClassConstantMark Resolver::mark_class_constant(
    Expression& expression, const Scope& scope, const std::size_t depth) {
  const auto name = expression_scope_path(expression);
  const auto& member = name.last();
  std::vector<std::string> selected;
  for (std::size_t position = name.size();
       position < expression.name_components.size(); ++position) {
    selected.push_back(expression.name_components[position].name);
  }
  const auto selection = resolve_class_selection(name.qualifier(), scope,
      expression.systemverilog_class_selection.get());
  if (selection && selection->declaration != nullptr) {
    const auto& owner = *selection->declaration;
    const auto match = find_property(owner.canonical_identity, member);
    const auto formal = std::ranges::find_if(owner.parameters,
        [&](const ParameterDeclaration& parameter) {
          return parameter.kind == ParameterKind::Value
              && parameter.name == member;
        });
    if ((match.property != nullptr && match.property->is_parameter)
        || (match.property == nullptr
            && formal != owner.parameters.end())) {
      const auto* declaring =
          match.property != nullptr ? match.owner : &owner;
      auto type = match.property != nullptr
          ? resolve_alias_type(match.property->declaration.type,
                declaring->identity_path)
          : formal->type;
      if (type.packed_members.empty()) {
        const Scope declared{
            effective_library(declaring->library),
            declaring->compilation_unit_identity,
            declaring->identity_path,
            declaring,
            {}};
        if (const auto* structure = scoped_structure_type(
                named_type_name(type), declared, class_aliases_,
          compilation_unit_aliases_)) {
          type = *structure;
        }
      }
      std::vector<Type> selected_types;
      for (const auto& field : selected) {
        const auto& container =
            selected_types.empty() ? type : selected_types.back();
        auto field_type = packed_member_type(container, field);
        if (!field_type) break;
        // A member of a named structure type (7.2, 6.18), seen from
        // the declaring class.
        if (field_type->packed_members.empty()) {
          const Scope declared{
              effective_library(declaring->library),
              declaring->compilation_unit_identity,
              declaring->identity_path,
              declaring,
              {}};
          if (const auto* structure = scoped_structure_type(
                  member_type_name(*structure_member(container, field)),
                  declared, class_aliases_,
          compilation_unit_aliases_)) {
            field_type = *structure;
          }
        }
        selected_types.push_back(std::move(*field_type));
      }
      if (selected_types.size() != selected.size()) {
        return {ClassConstantMark::Kind::unselected, std::nullopt};
      }
      const bool specialized
          = selects_specialization(name.qualifier(), *selection);
      expression.kind = ExpressionKind::Call;
      mark_expression(expression,
          support::ExpressionMarker::sv_static_property,
          support::spelled(declaring->identity_path.child(member)),
          declaring->canonical_identity, member);
      expression.operands.clear();
      // The selected class owns the constant: a specialization written or
      // named through a typedef, or a class without parameters of its own
      // (`B::LW` with `class B extends C #(4)` is C#(4)'s, 8.25). A
      // parameterized class's bare name in its body is the running one.
      if (specialized || owner.parameters.empty()) {
        expression.systemverilog_class_owner =
            std::make_shared<const Type>(selection_owner_type(
                *selection, expression.systemverilog_source_order,
                expression.span));
      }
      if (specialized) {
        resolve_class_owner_constants(expression, scope, depth);
      }
      retain_result_type(expression, type);
      for (std::size_t index = 0; index < selected.size(); ++index) {
        auto select = marked_expression(
            support::ExpressionMarker::sv_select, selected[index], {},
            expression.span);
        select.operands.push_back(std::move(expression));
        expression = std::move(select);
        retain_result_type(expression, selected_types[index]);
      }
      return {ClassConstantMark::Kind::marked,
          selected_types.empty() ? type : selected_types.back()};
    }
  }
  return {ClassConstantMark::Kind::none, std::nullopt};
}

void Resolver::resolve_class_scope_constants(
    Expression& expression, const Scope& scope, const std::size_t depth) {
  // $bits of a class-scoped data type is its width (IEEE 1800-2017 20.6.2).
  const auto* type_operand = expression.systemverilog_type_operand.get();
  if (expression.kind == ExpressionKind::Call && expression.text == "$bits"
      && ((type_operand != nullptr && named_type_scoped(*type_operand))
          || (expression.operands.size() == 1U
              && expression.operands.front().kind
                  == ExpressionKind::Identifier
              && expression_scoped(expression.operands.front())))) {
    Type named;
    if (type_operand != nullptr) {
      named = *type_operand;
    } else {
      set_named_type(named,
          expression_scope_path(expression.operands.front()));
      set_systemverilog_type_name(named, named.named_type);
      // `C#(6)::t` keeps its actuals (IEEE 1800-2017 8.25.1).
      if (const auto& selection
          = expression.operands.front().systemverilog_class_selection) {
        named.systemverilog_class_parameter_actuals
            = selection->systemverilog_class_parameter_actuals;
      }
    }
    if (const auto scoped = resolve_class_scoped_type(named, scope);
        scoped && !scoped->systemverilog_container) {
      if (const auto width = scoped->width()) {
        const auto span = expression.span;
        expression = Expression{
            ExpressionKind::IntegerLiteral, std::to_string(*width), {}, span};
        return;
      }
    }
  }
  // `C::p.a.b`: members of a packed structure class parameter (7.2.1):
  // the `::` part names the parameter, the members follow it.
  if (expression.kind == ExpressionKind::Identifier
      && expression_scoped(expression)) {
    switch (mark_class_constant(expression, scope, depth).kind) {
    case ClassConstantMark::Kind::marked:
      return;
    case ClassConstantMark::Kind::unselected:
      for (auto& operand : expression.operands) {
        resolve_class_scope_constants(operand, scope, depth + 1U);
      }
      return;
    case ClassConstantMark::Kind::none:
      break;
    }
  }
  // A static method of a class specialization (`C#(7)::f()`) is a
  // constant function call (IEEE 1800-2017 11.2.1, 8.25.1).
  if (expression.kind == ExpressionKind::Call
      && !expression.text.starts_with('$')
      && expression.marker == support::ExpressionMarker::none
      && expression.text.find('.') == std::string::npos) {
    const auto name = expression_scope_path(expression);
    if (name.scoped()
        && resolve_class_selection(name.qualifier(), scope,
            expression.systemverilog_class_selection.get())) {
      (void)resolve_expression(expression, scope);
      resolve_class_owner_constants(expression, scope, depth);
    }
  }
  for (auto& operand : expression.operands) {
    resolve_class_scope_constants(operand, scope, depth + 1U);
  }
}
// An event control on a member of a structure variable (`@(negedge
// s.clk)`) is an event expression on that member, not a hierarchical
// name (IEEE 1800-2017 9.4.2, 7.2).
void Resolver::resolve_member_sensitivity(
    Sensitivity& sensitivity, const Scope& scope) {
  resolve_class_member_sensitivity(sensitivity, scope);
  const auto& name = sensitivity.signal;
  const auto dot = name.find('.');
  if (dot == std::string::npos || dot == 0U || name.front() == '\\'
      || std::ranges::any_of(sensitivity.signal_components,
             [](const NameComponent& component) { return component.scoped; })
      || sensitivity.expression.valid()) {
    return;
  }
  const auto root = std::string_view{name}.substr(0U, dot);
  const auto* type = scope.objects.find(root);
  if (type == nullptr || scope.instances.contains(root)
      || scope.interface_ports.contains(root)
      || (type->packed_aggregate == PackedAggregateKind::None
          && type->named_type.empty())
      || !type->systemverilog_class_name.empty()
      || type->systemverilog_virtual_interface
      || type->systemverilog_container
      || (!type->named_type.empty()
          && !resolve_class_name(named_type_name(*type), scope).empty())) {
    return;
  }
  sensitivity.expression = Expression{
      ExpressionKind::Identifier, name, {}, sensitivity.span};
  sensitivity.expression.systemverilog_source_order
      = sensitivity.systemverilog_source_order;
  // The parser's components, so analysis records the object and its
  // members (gate BE H6: elaboration never splits the text).
  sensitivity.expression.name_components = sensitivity.signal_components;
  sensitivity.signal.clear();
}
// An event control on a property of a class object (`@(req.addr)`) or on a
// static property waits for the value to change, not for the handle (IEEE
// 1800-2023 9.4.2): it is an event expression. An event property, a member
// of a virtual interface and every other name stay direct controls.
void Resolver::resolve_class_member_sensitivity(
    Sensitivity& sensitivity, const Scope& scope) {
  const auto& name = sensitivity.signal;
  if (name.empty() || name.front() == '\\' || name == "*"
      || sensitivity.expression.valid()) {
    return;
  }
  Expression member{
      ExpressionKind::Identifier, name, {}, sensitivity.span};
  member.systemverilog_source_order = sensitivity.systemverilog_source_order;
  member.name_components = sensitivity.signal_components;
  const bool selected = name.find('.') != std::string::npos;
  if (!selected && !expression_scoped(member)) {
    // A property named by its simple name in a method (8.11).
    if (scope.class_owner == nullptr || !scope.method_body
        || scope.objects.contains(name)
        || find_property(scope.class_owner->canonical_identity, name)
                .property == nullptr) {
      return;
    }
    const auto match
        = find_property(scope.class_owner->canonical_identity, name);
    const auto type = resolve_alias_type(match.property->declaration.type,
        match.owner->identity_path);
    if (type.systemverilog_builtin != support::SystemVerilogBuiltinType::event
        && !type.systemverilog_virtual_interface) {
      sensitivity.expression = std::move(member);
      sensitivity.signal.clear();
    }
    return;
  }
  if (selected) {
    const auto root = std::string_view{name}.substr(0U, name.find('.'));
    if (scope.instances.contains(root)
        || scope.interface_ports.contains(root)) {
      return;
    }
  }
  auto resolved = member;
  auto type = resolve_expression(resolved, scope);
  name_virtual_interface(type, scope);
  const bool dependent = !type && resolved.kind == ExpressionKind::Call
      && resolved.marker == support::ExpressionMarker::sv_dependent_select;
  // The event a property of another property names (`@(h.next.done)`) is an
  // event expression too; one of a variable's own object stays direct.
  const bool nested = !resolved.operands.empty()
      && is_class_property_access(resolved.operands.front());
  if (!dependent
      && (!type || !is_class_property_access(resolved)
          || (!nested
              && type->systemverilog_builtin
                  == support::SystemVerilogBuiltinType::event)
          || type->systemverilog_virtual_interface)) {
    return;
  }
  sensitivity.expression = std::move(member);
  sensitivity.signal.clear();
  sensitivity.signal_components = { };
}
std::optional<Type> Resolver::package_class_object(
    const Expression& name, const Scope& scope) {
  const auto written = expression_scope_path(name);
  if (written.size() > 2U || name.name_components.size() > written.size()) {
    return std::nullopt;
  }
  const auto& object = written.last();
  const auto declared = [&](const std::string_view package)
      -> std::pair<const DesignUnit*, const Type*> {
    const auto found
        = packages_.find(std::pair{scope.library, std::string{package}});
    if (found == packages_.end() || found->second == nullptr) return {};
    const auto find_type = [&](const auto& objects) -> const Type* {
      const auto item = std::ranges::find_if(objects,
          [&](const auto& candidate) { return candidate.name == object; });
      return item == objects.end() ? nullptr : &item->type;
    };
    const auto* type = find_type(found->second->variables);
    if (type == nullptr) type = find_type(found->second->signals);
    return {found->second, type};
  };
  std::pair<const DesignUnit*, const Type*> selected{};
  if (written.size() == 2U) {
    selected = declared(written.first());
  } else {
    // An explicit import of the name, else the one package a wildcard
    // import makes it visible from (IEEE 1800-2023 26.3).
    for (const auto* import : scope.imports) {
      if (import->name != object) continue;
      selected = declared(import->package);
      if (selected.second == nullptr) return std::nullopt;
      break;
    }
    if (selected.second == nullptr) {
      for (const auto* import : scope.imports) {
        if (!import->name.empty()) continue;
        const auto found = declared(import->package);
        if (found.second == nullptr || found.second == selected.second) {
          continue;
        }
        if (selected.second != nullptr) return std::nullopt;
        selected = found;
      }
    }
  }
  if (selected.second == nullptr) return std::nullopt;
  Scope package_scope = scope;
  package_scope.library = effective_library(selected.first->library);
  package_scope.compilation_unit_identity
      = selected.first->compilation_unit_identity;
  package_scope.lexical_path = support::ScopedName{
      {package_scope.library, selected.first->name}};
  package_scope.class_owner = nullptr;
  package_scope.objects.clear();
  package_scope.instances.clear();
  auto type = resolve_alias_type(
      *selected.second, package_scope.lexical_path);
  type = canonicalize_selected_type(std::move(type), package_scope);
  if (class_identity(type)) return type;
  if (type.named_type.empty()) return std::nullopt;
  const auto declarations
      = resolve_class_name(named_type_name(type), package_scope);
  if (declarations.size() != 1U) return std::nullopt;
  auto handle = class_type(*declarations.front());
  handle.systemverilog_container = type.systemverilog_container;
  handle.systemverilog_class_parameter_actuals
      = type.systemverilog_class_parameter_actuals;
  handle.systemverilog_source_order = type.systemverilog_source_order;
  return handle;
}
// An actual of a class selection naming another class's constant
// (`D#(c13::b)::v`) is itself a class-scoped constant (IEEE 1800-2017
// 8.25.1).
void Resolver::resolve_class_owner_constants(
    Expression& expression, const Scope& scope, const std::size_t depth) {
  if (!expression.systemverilog_class_owner) return;
  auto owner = *expression.systemverilog_class_owner;
  for (auto& actual : owner.systemverilog_class_parameter_actuals) {
    if (actual.value.valid()) {
      resolve_class_scope_constants(actual.value, scope, depth + 1U);
    }
  }
  expression.systemverilog_class_owner
      = std::make_shared<const Type>(std::move(owner));
}
void Resolver::resolve_module_constant(
    Expression& expression, const Scope& scope) {
  substitute_class_parameter_references(expression, scope);
  resolve_class_scope_constants(expression, scope);
}
void Resolver::resolve_generate_constants(
    GenerateRegion& region, const Scope& scope) {
  resolve_module_constant(region.initial, scope);
  resolve_module_constant(region.condition, scope);
  resolve_module_constant(region.iteration, scope);
  for (auto& alternative : region.alternatives) {
    for (auto& choice : alternative.choices) {
      resolve_module_constant(choice.left, scope);
      if (choice.right) resolve_module_constant(*choice.right, scope);
    }
  }
}
void Resolver::resolve_range_constants(Type& type, const Scope& scope) {
  if (type.packed_range_expression) {
    resolve_module_constant(type.packed_range_expression->left, scope);
    resolve_module_constant(type.packed_range_expression->right, scope);
  }
  for (auto& range : type.systemverilog_packed_dimensions) {
    resolve_module_constant(range.left, scope);
    resolve_module_constant(range.right, scope);
  }
}
void Resolver::substitute_class_parameter_references(
    Expression& expression, const Scope& scope,
    std::vector<std::string> active) const {
  // `active` holds the references being replaced on the path to
  // `expression`; a value that refers back to one of them is a cycle and
  // stays unreplaced.
  if (expression.kind == ExpressionKind::Identifier
      && expression.systemverilog_class_selection
      && !expression.systemverilog_class_selection
              ->systemverilog_class_parameter_actuals.empty()) {
    const auto name = expression_scope_path(expression);
    if (name.scoped()) {
      const auto owners = resolve_class_name(name.qualifier(), scope);
      if (owners.size() == 1U) {
        if (auto value = class_specialization_parameter_value(*owners.front(),
                expression.systemverilog_class_selection
                    ->systemverilog_class_parameter_actuals,
                name.last(), &scope)) {
          if (std::ranges::find(active, expression.text) != active.end()) {
            return;
          }
          active.push_back(expression.text);
          const auto span = expression.span;
          expression = std::move(*value);
          expression.span = span;
          substitute_class_parameter_references(
              expression, scope, std::move(active));
          return;
        }
      }
    }
  }
  // `CFG::member` through `typedef C#(5) CFG;` (IEEE 1800-2017 8.25.1).
  if (expression.kind == ExpressionKind::Identifier
      && !expression.systemverilog_class_selection) {
    const auto name = expression_scope_path(expression);
    if (name.size() == 2U) {
      const auto alias_name = name.qualifier();
      const Type* alias{};
      for (auto lexical = scope.lexical_path; !lexical.empty();
           lexical = lexical.qualifier()) {
        if (const auto found = class_aliases_.find(lexical.joined(alias_name));
            found != class_aliases_.end()) {
          alias = found->second;
          break;
        }
      }
      const auto* const actuals = alias != nullptr
          ? class_specialization_actuals(*alias)
          : nullptr;
      if (actuals != nullptr) {
        const auto owners = resolve_class_name(written_type_name(*alias), scope);
        if (owners.size() == 1U) {
          if (auto value = class_specialization_parameter_value(
                  *owners.front(), *actuals, name.last(), &scope)) {
            if (std::ranges::find(active, expression.text) != active.end()) {
              return;
            }
            active.push_back(expression.text);
            const auto span = expression.span;
            expression = std::move(*value);
            expression.span = span;
            substitute_class_parameter_references(
                expression, scope, std::move(active));
            return;
          }
        }
      }
    }
  }
  for (auto& operand : expression.operands) {
    substitute_class_parameter_references(operand, scope, active);
  }
}
void Resolver::add_class_alias(support::ScopedName path, const Type& type) {
  const auto name = path.last();
  const auto [entry, inserted] = class_aliases_.try_emplace(std::move(path));
  if (!inserted && entry->second != nullptr
      && entry->second->systemverilog_container) {
    auto& named = container_aliases_by_name_[name];
    std::erase(named, entry->second);
  }
  entry->second = &type;
  if (type.systemverilog_container) {
    container_aliases_by_name_[name].push_back(&type);
  }
}
std::string Resolver::class_selection_spelling(const Type& selection) {
  // Display and identity text only: no reader takes it apart.
  auto spelling = selection.named_type + "#(";
  bool first = true;
  for (const auto& actual : selection.systemverilog_class_parameter_actuals) {
    spelling += first ? "" : ",";
    first = false;
    if (actual.name) spelling += "." + *actual.name + "(";
    spelling += actual.type_actual
        ? class_actual_type_spelling(*actual.type_actual)
        : actual.value.text;
    if (actual.name) spelling += ")";
  }
  return spelling + ")";
}
// The actuals of a class specialization when each is a positional literal
// or name (`C#(5)`, `C#(N)`), the actuals class_specialization_parameter_value
// binds; otherwise none.
const std::vector<SystemVerilogClassTypeActual>*
Resolver::class_specialization_actuals(const Type& type) {
  const auto& actuals = type.systemverilog_class_parameter_actuals;
  if (actuals.empty()) return nullptr;
  for (const auto& actual : actuals) {
    if (actual.name || actual.type_actual
        || (actual.value.kind != ExpressionKind::IntegerLiteral
            && actual.value.kind != ExpressionKind::Identifier)
        || !actual.value.operands.empty()) {
      return nullptr;
    }
  }
  return &actuals;
}
std::optional<Expression> Resolver::class_scoped_parameter_value(
    const Type& type, const Scope& scope) const {
  const auto name = named_type_name(type);
  if (!name.scoped()) return std::nullopt;
  const auto* const actuals = class_specialization_actuals(type);
  if (actuals == nullptr) return std::nullopt;
  const auto owners = resolve_class_name(name.qualifier(), scope);
  if (owners.size() != 1U) return std::nullopt;
  return class_specialization_parameter_value(*owners.front(), *actuals,
      name.last(), &scope);
}
std::optional<Expression> Resolver::class_specialization_parameter_value(
    const SystemVerilogClassDeclaration& owner,
    const std::vector<SystemVerilogClassTypeActual>& actuals,
    const std::string_view member, const Scope* scope) const {
  // The value an actual gives a value formal: a literal or a name, or, with
  // `scope`, a literal parameter of another specialization (`D#(C#(15)::b)`,
  // IEEE 1800-2023 8.25.1).
  const auto actual_expression = [&](const SystemVerilogClassTypeActual& actual)
      -> std::optional<Expression> {
    if (actual.type_actual) {
      // A name the parser read as a type is a value for a value formal.
      const auto& named = *actual.type_actual;
      if (scope != nullptr
          && !named.systemverilog_class_parameter_actuals.empty()) {
        auto value = class_scoped_parameter_value(named, *scope);
        if (!value || !value->operands.empty()
            || (value->kind != ExpressionKind::IntegerLiteral
                && value->kind != ExpressionKind::LogicLiteral)) {
          return std::nullopt;
        }
        return value;
      }
      if (named.named_type.empty() || named_type_scoped(named)) {
        return std::nullopt;
      }
      return Expression{ExpressionKind::Identifier, named.named_type, {},
          actual.span};
    }
    const auto& value = actual.value;
    if (!value.operands.empty()) return std::nullopt;
    if (value.kind == ExpressionKind::Identifier
        && value.systemverilog_class_selection) {
      const auto& selection = *value.systemverilog_class_selection;
      const auto name = expression_scope_path(value);
      if (scope == nullptr || !name.scoped()) {
        return std::nullopt;
      }
      const auto owners =
          resolve_class_name(named_type_name(selection), *scope);
      if (owners.size() != 1U) return std::nullopt;
      auto nested = class_specialization_parameter_value(*owners.front(),
          selection.systemverilog_class_parameter_actuals, name.last(), scope);
      if (!nested || !nested->operands.empty()
          || (nested->kind != ExpressionKind::IntegerLiteral
              && nested->kind != ExpressionKind::LogicLiteral)) {
        return std::nullopt;
      }
      return nested;
    }
    if (value.kind != ExpressionKind::Identifier
        && value.kind != ExpressionKind::IntegerLiteral
        && value.kind != ExpressionKind::LogicLiteral) {
      return std::nullopt;
    }
    return value;
  };
  // Each non-local formal takes the actual named for it, else the actual
  // at its position (8.25).
  std::map<std::string, Expression, std::less<>> values;
  std::size_t position{};
  for (const auto& parameter : owner.parameters) {
    if (parameter.local) continue;
    const SystemVerilogClassTypeActual* bound{};
    for (const auto& actual : actuals) {
      if (actual.name && *actual.name == parameter.name) bound = &actual;
    }
    if (bound == nullptr && position < actuals.size()
        && !actuals[position].name) {
      bound = &actuals[position];
    }
    ++position;
    if (bound != nullptr) {
      if (parameter.kind != ParameterKind::Value) continue;
      auto value = actual_expression(*bound);
      if (!value) return std::nullopt;
      values.insert_or_assign(parameter.name, std::move(*value));
    }
  }
  const auto selected = std::ranges::find_if(owner.parameters,
      [&](const ParameterDeclaration& parameter) {
        return parameter.kind == ParameterKind::Value
            && parameter.name == member;
      });
  // The parameters whose defaults are being substituted on the path; a
  // default that refers back to one of them has no value.
  std::vector<std::string> active_parameters;
  const auto substitute = [&](const auto& self, Expression value,
                              const std::size_t depth)
      -> std::optional<Expression> {
    // `Inner#(W)::v`: the specialization's literal actuals replace its
    // parameter names among a nested specialization's actuals.
    if (value.kind == ExpressionKind::Identifier
        && value.systemverilog_class_selection) {
      auto selection = *value.systemverilog_class_selection;
      bool replaced{};
      for (auto& actual : selection.systemverilog_class_parameter_actuals) {
        if (actual.type_actual || !actual.value.operands.empty()
            || actual.value.kind != ExpressionKind::Identifier) {
          continue;
        }
        if (const auto found = values.find(actual.value.text);
            found != values.end()
            && found->second.kind == ExpressionKind::IntegerLiteral) {
          actual.value.kind = ExpressionKind::IntegerLiteral;
          actual.value.text = found->second.text;
          replaced = true;
        }
      }
      if (replaced) {
        // The name keeps naming the specialization its actuals select.
        if (value.text.starts_with(selection.spelling)) {
          const auto rest = value.text.substr(selection.spelling.size());
          selection.spelling = class_selection_spelling(selection);
          value.text = selection.spelling + rest;
        }
        value.systemverilog_class_selection
            = std::make_shared<const Type>(std::move(selection));
      }
      return value;
    }
    // A sibling local parameter already resolved to the class's static
    // property (`C::base` of a static property read) names it again.
    if (value.kind == ExpressionKind::Call && value.operands.empty()
        && value.marker == support::ExpressionMarker::sv_static_property
        && value.marker_owner == owner.canonical_identity
        && !value.marker_member.empty()) {
      value = Expression{ExpressionKind::Identifier,
          value.marker_member, {}, value.span};
    }
    // `$bits(t)` of a typedef of the class body (`typedef logic [a-1:0]
    // t`) is the typedef's width under this specialization's parameters
    // (IEEE 1800-2023 20.6.2, 8.25); inlined outside the class, the name
    // would select another scope's type.
    if (value.kind == ExpressionKind::Call && value.text == "$bits"
        && value.operands.size() == 1U
        && value.operands.front().kind == ExpressionKind::Identifier) {
      const auto alias = std::ranges::find_if(owner.type_aliases,
          [&](const auto& candidate) {
            return candidate.name == value.operands.front().text;
          });
      if (alias != owner.type_aliases.end()) {
        const auto& type = alias->type;
        const bool vector = type.named_type.empty()
            && type.packed_members.empty() && !type.systemverilog_container
            && type.systemverilog_packed_dimensions.empty()
            && (type.domain == ValueDomain::Logic4
                || type.domain == ValueDomain::Bit2);
        const auto span = value.span;
        if (vector && type.packed_range_expression) {
          auto left = self(self, type.packed_range_expression->left, depth + 1U);
          auto right =
              self(self, type.packed_range_expression->right, depth + 1U);
          if (!left || !right) return std::nullopt;
          const auto length = [&](const Expression& high,
                                  const Expression& low) {
            return Expression{ExpressionKind::Binary, "+",
                {Expression{ExpressionKind::Binary, "-", {high, low}, span},
                    Expression{ExpressionKind::IntegerLiteral, "1", {}, span}},
                span};
          };
          return Expression{ExpressionKind::Call, "?:",
              {Expression{ExpressionKind::Binary, ">=", {*left, *right}, span},
                  length(*left, *right), length(*right, *left)},
              span};
        }
        if (vector) {
          if (const auto width = type.width()) {
            return Expression{ExpressionKind::IntegerLiteral,
                std::to_string(*width), {}, span};
          }
        }
        return std::nullopt;
      }
    }
    // `inner::v` through a class typedef of the class body (`typedef
    // A#(y + 1) inner`): the typedef's actuals fold under this
    // specialization's parameters and name the specialization whose
    // parameter is read (IEEE 1800-2023 8.25.1); inlined outside the
    // class, the typedef name would not resolve.
    if (const auto written = expression_scope_path(value);
        value.kind == ExpressionKind::Identifier && scope != nullptr
        && written.size() == 2U && !value.systemverilog_class_selection) {
      const auto alias = std::ranges::find_if(owner.type_aliases,
          [&](const auto& candidate) {
            return candidate.name == written.first();
          });
      if (alias != owner.type_aliases.end()) {
        const auto& type = alias->type;
        const auto base_path = type.systemverilog_class_name.empty()
            ? named_type_name(type)
            : support::scoped_name(type.systemverilog_class_name);
        if (base_path.empty()) return std::nullopt;
        const auto base = support::spelled(base_path);
        const auto fold = [](const auto& fold_self, const Expression& folded)
            -> std::optional<std::int64_t> {
          if (folded.kind == ExpressionKind::IntegerLiteral
              && folded.operands.empty() && !folded.text.empty()
              && std::ranges::all_of(folded.text, [](const char character) {
                   return std::isdigit(static_cast<unsigned char>(character))
                       != 0;
                 })
              && folded.text.size() < 18U) {
            return std::stoll(folded.text);
          }
          if (folded.kind != ExpressionKind::Binary
              || folded.operands.size() != 2U) {
            return std::nullopt;
          }
          const auto left = fold_self(fold_self, folded.operands[0]);
          const auto right = fold_self(fold_self, folded.operands[1]);
          if (!left || !right) return std::nullopt;
          if (folded.text == "+") return *left + *right;
          if (folded.text == "-") return *left - *right;
          if (folded.text == "*") return *left * *right;
          if (folded.text == "/" && *right != 0) return *left / *right;
          return std::nullopt;
        };
        std::string specialization = base + "#(";
        auto selection = std::make_shared<Type>();
        set_named_type(*selection, base_path);
        bool first = true;
        for (const auto& actual : type.systemverilog_class_parameter_actuals) {
          if (actual.type_actual) return std::nullopt;
          auto replaced = self(self, actual.value, depth + 1U);
          if (!replaced) return std::nullopt;
          const auto folded = fold(fold, *replaced);
          if (!folded) return std::nullopt;
          if (!first) specialization += ", ";
          first = false;
          specialization += actual.name
              ? "." + *actual.name + "(" + std::to_string(*folded) + ")"
              : std::to_string(*folded);
          auto& retained = selection->systemverilog_class_parameter_actuals
              .emplace_back(actual);
          retained.value = Expression{ExpressionKind::IntegerLiteral,
              std::to_string(*folded), {}, actual.value.span};
        }
        specialization += ")";
        const auto owners = resolve_class_name(base_path, *scope);
        if (owners.size() != 1U) return std::nullopt;
        const auto& member = written.last();
        if (value.name_components.size() <= written.size()) {
          return class_specialization_parameter_value(*owners.front(),
              selection->systemverilog_class_parameter_actuals, member, scope);
        }
        // `inner::p.a`: the member of a structure constant is selected
        // through the specialization the typedef names.
        selection->spelling = specialization;
        std::vector<NameComponent> components;
        for (std::size_t position = 0U; position < base_path.size();
             ++position) {
          components.push_back({base_path.components[position], position != 0U});
        }
        components.push_back({member, true});
        std::string text = specialization + "::" + member;
        for (std::size_t position = written.size();
             position < value.name_components.size(); ++position) {
          components.push_back(value.name_components[position]);
          text += "." + value.name_components[position].name;
        }
        value.text = std::move(text);
        value.name_components.assign(components.begin(), components.end());
        value.systemverilog_class_selection = std::move(selection);
        return value;
      }
    }
    // A member of a structure parameter (`c.depth`): its root is the
    // actual's name, or else the value is not substituted here.
    if (value.kind == ExpressionKind::Identifier
        && value.text.find('.') != std::string::npos) {
      const auto dot = value.text.find('.');
      const auto root = std::string_view{value.text}.substr(0U, dot);
      if (const auto found = values.find(root);
          found != values.end()
          && found->second.kind == ExpressionKind::Identifier) {
        value.text = found->second.text + value.text.substr(dot);
        return value;
      }
      const bool class_name = std::ranges::any_of(owner.parameters,
          [&](const ParameterDeclaration& candidate) {
            return candidate.name == root;
          }) || std::ranges::any_of(owner.properties,
          [&](const SystemVerilogClassProperty& candidate) {
            return candidate.is_parameter
                && candidate.declaration.name == root;
          });
      if (class_name) return std::nullopt;
      return value;
    }
    if (value.kind == ExpressionKind::Identifier) {
      if (const auto found = values.find(value.text); found != values.end()) {
        return found->second;
      }
      const auto parameter = std::ranges::find_if(owner.parameters,
          [&](const ParameterDeclaration& candidate) {
            return candidate.kind == ParameterKind::Value
                && candidate.name == value.text;
          });
      if (parameter != owner.parameters.end()) {
        if (std::ranges::find(active_parameters, value.text)
            != active_parameters.end()) {
          return std::nullopt;
        }
        active_parameters.push_back(value.text);
        auto replaced = self(self, parameter->default_value, depth + 1U);
        active_parameters.pop_back();
        return replaced;
      }
      // A sibling local parameter of the class body (8.25).
      const auto sibling = std::ranges::find_if(owner.properties,
          [&](const SystemVerilogClassProperty& candidate) {
            return candidate.is_parameter
                && candidate.declaration.name == value.text
                && candidate.declaration.initializer;
          });
      if (sibling != owner.properties.end()) {
        if (std::ranges::find(active_parameters, value.text)
            != active_parameters.end()) {
          return std::nullopt;
        }
        active_parameters.push_back(value.text);
        auto replaced = self(self, *sibling->declaration.initializer, depth + 1U);
        active_parameters.pop_back();
        return replaced;
      }
      return value;
    }
    for (auto& operand : value.operands) {
      auto replaced = self(self, std::move(operand), depth + 1U);
      if (!replaced) return std::nullopt;
      operand = std::move(*replaced);
    }
    return value;
  };
  if (selected == owner.parameters.end()) {
    // A local parameter of the class body is kept as a constant property.
    const auto property = std::ranges::find_if(owner.properties,
        [&](const SystemVerilogClassProperty& candidate) {
          return candidate.is_parameter
              && candidate.declaration.name == member;
        });
    if (property == owner.properties.end()
        || !property->declaration.initializer) {
      return std::nullopt;
    }
    // An assignment pattern takes its layout from the declared type (IEEE
    // 1800-2023 10.9); inlined bare it has none, so the constant is read
    // through the class instead.
    const auto aggregate = [](const auto& self_aggregate,
                              const Expression& candidate) -> bool {
      return candidate.kind == ExpressionKind::Aggregate
          || std::ranges::any_of(candidate.operands,
                 [&](const Expression& operand) {
                   return self_aggregate(self_aggregate, operand);
                 });
    };
    if (aggregate(aggregate, *property->declaration.initializer)) {
      return std::nullopt;
    }
    return substitute(substitute, *property->declaration.initializer, 0U);
  }
  if (const auto found = values.find(selected->name); found != values.end()) {
    return found->second;
  }
  if (!selected->default_value.valid()) return std::nullopt;
  return substitute(substitute, selected->default_value, 0U);
}
[[nodiscard]] std::optional<ClassSelection> Resolver::resolve_class_selection(
    const support::ScopedName& name, const Scope& scope,
    const Type* parsed) const {
  auto selection = resolve_own_class_selection(name, scope, parsed);
  if (!selection) return selection;
  // A class nested in a parameterized class is selected through a
  // specialization of the enclosing class (`baz#(bar_e)::Inner1`, IEEE
  // 1800-2017 8.23, 8.25.1); its actuals bind the enclosing formals, by
  // name.
  if (!name.scoped()) return selection;
  const auto prefix = name.qualifier();
  // The prefix's own specialization, as the parser read it.
  const Type* prefix_parsed =
      parsed_selection_link(parsed, prefix.size());
  if (prefix_parsed == nullptr) return selection;
  const auto owner = resolve_class_selection(prefix, scope, prefix_parsed);
  if (!owner
      || owner->declaration->identity_path.child(selection->declaration->name)
          != selection->declaration->identity_path) {
    return selection;
  }
  auto& actuals = selection->type.systemverilog_class_parameter_actuals;
  std::size_t next_positional{};
  for (const auto& actual :
       owner->type.systemverilog_class_parameter_actuals) {
    auto named = actual;
    if (!named.name) {
      if (next_positional >= owner->declaration->parameters.size()) break;
      named.name = owner->declaration->parameters[next_positional++].name;
    }
    if (std::ranges::any_of(actuals, [&](const auto& existing) {
          return existing.name == named.name;
        })) {
      continue;
    }
    actuals.push_back(std::move(named));
  }
  return selection;
}
bool Resolver::selects_specialization(
    const support::ScopedName& name, const ClassSelection& selection) {
  if (!selection.type.systemverilog_class_parameter_actuals.empty()
      || selection.written_specialization) {
    return true;
  }
  // `typedef C T; T::m` names the default specialization (8.25.1); the
  // class's own name names no specialization.
  return selection.declaration == nullptr || name.empty()
      || selection.named_through_typedef;
}
[[nodiscard]] std::optional<ClassSelection>
Resolver::resolve_own_class_selection(
    const support::ScopedName& written, const Scope& scope,
    const Type* parsed) const {
  const auto declarations = resolve_class_name(written, scope);
  if (declarations.size() != 1U) return std::nullopt;
  ClassSelection selection{
      declarations.front(), class_type(*declarations.front())};

  // A typedef of a specialization (`C::T`, `P::T` or `T`) supplies its
  // parameter values (IEEE 1800-2017 8.25.1).
  // Whether the parser read a `#(...)` after one of the first `count`
  // identifiers of this selection's scope chain.
  const auto specialized_within = [&](const std::size_t count) {
    for (const Type* link = parsed; link != nullptr;
         link = link->systemverilog_class_enclosing_selection.get()) {
      if (selection_link_size(*link) <= count) {
        return true;
      }
    }
    return false;
  };
  selection.written_specialization = specialized_within(written.size());
  std::optional<Type> alias_type;
  // Set when the typedef `written` names is the owner of the selection: its
  // class and actuals are the typedef declaration's, analysed where it is
  // declared (6.18, 8.23, 26.3).
  bool typedef_owner{};
  if (!selection.written_specialization && !written.scoped()) {
    // The typedef the name selects: local, of an enclosing scope, of the
    // compilation unit, inherited, or made visible by an import (3.12.1,
    // 8.26.3, 26.3), also of the class's default specialization.
    if (auto found = visible_class_typedef(written, scope)) {
      if (const auto identity = class_identity(*found);
          identity && *identity == selection.declaration->canonical_identity) {
        selection.named_through_typedef = true;
        typedef_owner = true;
        if (!found->systemverilog_class_parameter_actuals.empty()) {
          alias_type = std::move(*found);
        }
      }
    }
  } else if (written.scoped()) {
    const auto owner = written.qualifier();
    const auto& name = written.last();
    const auto owners = resolve_class_name(owner, scope);
    // `typedef C#(7) T; T::m` names the member through the specialization
    // the typedef denotes, so the member type binds C's parameters to the
    // typedef's actuals (IEEE 1800-2023 6.18, 8.25.1). T is looked up in the
    // scope as any type name is.
    if (owners.size() == 1U && !specialized_within(owner.size())
        && !owners.front()->parameters.empty()) {
      if (const auto typedef_type = visible_class_typedef(owner, scope);
          typedef_type
          && class_identity(*typedef_type)
              == owners.front()->canonical_identity
          && !typedef_type->systemverilog_class_parameter_actuals.empty()) {
        // Named as written (`T::t`): analysis binds the typedef T, whose
        // class and actuals the specializer takes from its declaration.
        Type scoped;
        set_named_type(scoped, written);
        set_systemverilog_type_name(scoped, scoped.named_type);
        selection.through_typedef = std::move(scoped);
        selection.named_through_typedef = true;
      }
    }
    // `C#(bit)::t` names the typedef through the specialization written
    // there, so the typedef's type binds C's parameters to those actuals,
    // as for a typedef of the specialization above (IEEE 1800-2023 6.18,
    // 8.25.1).
    if (!alias_type && owners.size() == 1U && specialized_within(owner.size())
        && class_aliases_.contains(owners.front()->identity_path.child(name))) {
      const Type* owner_parsed = parsed_selection_link(parsed, owner.size());
      const auto specialization = owner_parsed == nullptr
          ? std::optional<ClassSelection>{}
          : resolve_class_selection(owner, scope, owner_parsed);
      if (specialization
          && specialization->declaration == owners.front()
          && !specialization->type.systemverilog_class_parameter_actuals
                  .empty()) {
        Type scoped;
        set_named_type(scoped, owners.front()->identity_path.child(name));
        scoped.systemverilog_class_parameter_actuals
            = specialization->type.systemverilog_class_parameter_actuals;
        if (owners.front()->parameters.empty()) {
          alias_type = resolve_class_scoped_type(scoped, scope);
        } else {
          // Named as written (`C::t`, C's actuals beside it), as a
          // declaration of that type is, so that analysis binds its
          // typedef and qualifier class in this scope.
          set_named_type(scoped, named_type_name(*owner_parsed).child(name));
          set_systemverilog_type_name(scoped, scoped.named_type);
          selection.through_typedef = std::move(scoped);
        }
        selection.named_through_typedef = true;
      }
    }
    if (selection.through_typedef) return selection;
    if (alias_type || specialized_within(owner.size())) {
    } else if (owners.size() == 1U) {
      // A member typedef of the class or one it inherits (`p::D::c_t`,
      // 8.26.3).
      if (const auto* alias = class_member_alias(owners.front()->identity_path,
              support::ScopedName{{name}}, true)) {
        alias_type = *alias;
        selection.named_through_typedef = true;
        // A member typedef of a class with no parameters (`p::D::c_t`):
        // its actuals are constants of that class's scope (8.23).
        typedef_owner = owners.front()->parameters.empty();
      }
    } else if (!owner.scoped()) {
      for (const auto& unit : design_.units) {
        if (unit.name != owner.last()) continue;
        if (const auto alias = class_aliases_.find(support::ScopedName{
                {effective_library(unit.library), unit.name, name}});
            alias != class_aliases_.end()) {
          alias_type = *alias->second;
          selection.named_through_typedef = true;
          typedef_owner = true;
          break;
        }
      }
    }
  }
  if (typedef_owner) {
    auto named = class_type(*selection.declaration);
    set_named_type(named, written);
    set_systemverilog_type_name(named, named.named_type);
    selection.typedef_owner = std::move(named);
  }
  if (alias_type) {
    const auto identity = class_identity(*alias_type);
    if (identity && *identity == selection.declaration->canonical_identity) {
      selection.type = std::move(*alias_type);
      // A typedef owner's actuals belong to the typedef's scope (6.18):
      // they are not resolved again where the selection is written.
      if (!selection.typedef_owner) {
        normalize_selection_actuals(selection, scope);
      }
      return selection;
    }
  }

  // Actuals the parser kept as expressions and types bind as such, also
  // when they name enclosing parameters (`R#(logic [W-1:0])`, `R#(P#(T))`,
  // IEEE 1800-2017 8.25.1).
  if (parsed != nullptr && selection_link_size(*parsed) == written.size()
      && !parsed->systemverilog_class_parameter_actuals.empty()) {
    std::size_t next_positional{};
    for (const auto& actual : parsed->systemverilog_class_parameter_actuals) {
      std::size_t formal_index = next_positional++;
      if (actual.name) {
        const auto formal = std::ranges::find(
            selection.declaration->parameters, *actual.name,
            &ParameterDeclaration::name);
        if (formal == selection.declaration->parameters.end()) continue;
        formal_index = static_cast<std::size_t>(std::distance(
            selection.declaration->parameters.begin(), formal));
      }
      if (formal_index >= selection.declaration->parameters.size()) continue;
      const auto& formal = selection.declaration->parameters[formal_index];
      SystemVerilogClassTypeActual retained = actual;
      if (retained.type_actual
          && retained.type_actual->packed_range_expression) {
        // The range binds in the specialization that evaluates it
        // (`R#(logic [W-1:0])` in a class body, IEEE 1800-2017 8.25).
        auto unfolded = *retained.type_actual;
        unfolded.packed_range.reset();
        retained.type_actual = std::make_shared<Type>(std::move(unfolded));
      }
      if (formal.kind != ParameterKind::Type && retained.type_actual) {
        // A name read as a type is a value here; `D#(C#(9)::b)` names a
        // parameter of a class specialization (IEEE 1800-2017 8.25.1).
        if (auto value = class_scoped_parameter_value(
                *retained.type_actual, scope)) {
          retained.value = std::move(*value);
          substitute_class_parameter_references(retained.value, scope);
        } else {
          retained.value = Expression{ExpressionKind::Identifier,
              {}, {}, actual.span};
          set_expression_scoped_name(
              retained.value, named_type_name(*retained.type_actual));
          // `D#(D#(9)::v)` keeps the inner specialization's actuals.
          if (!retained.type_actual->systemverilog_class_parameter_actuals
                   .empty()) {
            auto owner_type = *retained.type_actual;
            if (named_type_scoped(owner_type)) {
              set_named_type(owner_type, named_type_name(owner_type).qualifier());
            }
            set_systemverilog_type_name(owner_type, owner_type.named_type);
            retained.value.systemverilog_class_selection
                = std::make_shared<const Type>(std::move(owner_type));
          }
        }
        retained.type_actual.reset();
      }
      if (formal.kind != ParameterKind::Type && !retained.value.valid()) {
        return std::nullopt;
      }
      selection.type.systemverilog_class_parameter_actuals.push_back(
          std::move(retained));
    }
    normalize_selection_actuals(selection, scope, true);
    return selection;
  }
  // A selection the parser read no actuals for (`C`, `C#()`) names the
  // default specialization (8.25).
  return selection;
}
void Resolver::resolve_class_scoped_members(
    Type& type, const Scope& scope) const {
  bool changed{};
  for (auto& member : type.packed_members) {
    for (auto& nested : member.nested_types) {
      if (auto scoped = resolve_class_scoped_type(nested, scope)) {
        nested = std::move(*scoped);
        member.domain = nested.domain;
        member.is_signed = nested.is_signed;
        changed = true;
      } else if (!nested.packed_members.empty()) {
        const auto before = nested.width();
        resolve_class_scoped_members(nested, scope);
        changed = changed || nested.width() != before;
      }
    }
  }
  if (!changed || type.packed_members.empty()
      || !type.systemverilog_packed_dimensions.empty()) {
    return;
  }
  const bool is_union = type.packed_aggregate == PackedAggregateKind::Union;
  if (!is_union && type.packed_aggregate != PackedAggregateKind::Struct) {
    return;
  }
  std::uint64_t total{};
  for (const auto& member : type.packed_members) {
    const auto width = member.width();
    if (!width || *width == 0U) return;
    total = is_union ? std::max(total, *width) : total + *width;
  }
  if (!is_union) {
    auto offset = total;
    for (auto& member : type.packed_members) {
      offset -= *member.width();
      member.lsb_offset = offset;
    }
  }
  type.packed_range = PackedRange{
      static_cast<std::int64_t>(total - 1U), 0, true};
}
[[nodiscard]] Type Resolver::canonicalize_selected_type(
    Type type, const Scope& scope) const {
  const auto outer_container = type.systemverilog_container;
  if (type.systemverilog_class_declaration.empty()
      && !type.named_type.empty()) {
    const auto declarations = resolve_class_name(named_type_name(type), scope);
    if (declarations.size() == 1U) {
      type = class_type(*declarations.front());
      if (outer_container) type.systemverilog_container = outer_container;
    }
  }
  if (type.systemverilog_container) {
    for (auto& element : type.systemverilog_container->element_types) {
      element = canonicalize_selected_type(std::move(element), scope);
    }
  }
  return type;
}
// A type parameter's actual named as an expression (`C#(D)`) denotes the
// named type (IEEE 1800-2017 8.25).
void Resolver::normalize_selection_actuals(
    ClassSelection& selection, const Scope& scope, const bool parsed) const {
  std::size_t next_positional{};
  for (auto& actual : selection.type.systemverilog_class_parameter_actuals) {
    std::size_t formal_index = next_positional++;
    if (actual.name) {
      const auto formal = std::ranges::find(
          selection.declaration->parameters, *actual.name,
          &ParameterDeclaration::name);
      if (formal == selection.declaration->parameters.end()) continue;
      formal_index = static_cast<std::size_t>(std::distance(
          selection.declaration->parameters.begin(), formal));
    }
    if (formal_index >= selection.declaration->parameters.size()) continue;
    const auto& formal = selection.declaration->parameters[formal_index];
    // `D#(C#(9)::b)` names a parameter of a class specialization: a value
    // actual of a value formal (IEEE 1800-2017 8.25.1).
    if (formal.kind == ParameterKind::Value && actual.type_actual) {
      if (auto value = class_scoped_parameter_value(
              *actual.type_actual, scope)) {
        actual.value = std::move(*value);
        actual.type_actual.reset();
        substitute_class_parameter_references(actual.value, scope);
      }
      continue;
    }
    if (formal.kind == ParameterKind::Type && !actual.type_actual
        && actual.value.valid()) {
      // A name the parser read as a value names a type here (8.25).
      actual.type_actual = std::make_shared<Type>(
          named_type_actual(expression_scope_path(actual.value), scope));
    } else if (actual.type_actual) {
      auto resolved = *actual.type_actual;
      // A virtual interface type (`C#(virtual I)`) names the interface,
      // not a type (25.9).
      if (resolved.systemverilog_class_declaration.empty()
          && !resolved.named_type.empty()
          && !resolved.systemverilog_virtual_interface) {
        resolved = named_type_actual(
            named_type_name(*actual.type_actual), scope);
      } else if (parsed && resolved.named_type.empty()
          && !resolved.packed_range_expression
          && resolved.systemverilog_packed_dimensions.empty()
          && !resolved.systemverilog_container
          && (resolved.systemverilog_builtin
                  == support::SystemVerilogBuiltinType::string
              || (support::systemverilog_integral(resolved.systemverilog_builtin)
                  && resolved.is_signed
                      == support::systemverilog_builtin_default_signed(
                             resolved.systemverilog_builtin)
                  && (!resolved.packed_range
                      || support::systemverilog_integer_atom(
                             resolved.systemverilog_builtin))))) {
        // A built-in type names its predefined type.
        Type builtin;
        if (resolved.systemverilog_builtin
            == support::SystemVerilogBuiltinType::string) {
          builtin = Type{ValueDomain::String, { }, std::nullopt, false};
          set_systemverilog_builtin_type(
              builtin, support::SystemVerilogBuiltinType::string);
        } else {
          (void)apply_systemverilog_integral_type(
              builtin, resolved.systemverilog_builtin);
        }
        resolved = std::move(builtin);
      }
      // A class specialization as the actual (`R#(P#(T))`) keeps its own
      // actuals, normalized in turn (IEEE 1800-2017 8.25).
      if (const auto* nested = resolved.systemverilog_class_declaration
                  .empty()
              ? nullptr
              : find_class(resolved.systemverilog_class_declaration);
          nested != nullptr
          && !actual.type_actual->systemverilog_class_parameter_actuals
                  .empty()) {
        ClassSelection inner{nested, std::move(resolved)};
        inner.type.systemverilog_class_parameter_actuals =
            actual.type_actual->systemverilog_class_parameter_actuals;
        normalize_selection_actuals(inner, scope, parsed);
        resolved = std::move(inner.type);
      }
      actual.type_actual = std::make_shared<Type>(std::move(resolved));
    }
  }
}
void Resolver::anchor_alias_actuals(
    std::vector<SystemVerilogClassTypeActual>& actuals,
    const support::ScopedName& declaring) const {
  const auto package = package_parameters_.find(declaring);
  if (package == package_parameters_.end()) return;
  // `P` or `P.m` naming a value parameter of the declaring package becomes
  // `pkg::P` (`pkg::P.m`): text and components alike.
  const auto qualify = [&](const auto& self, Expression& expression) -> void {
    if (expression.kind == ExpressionKind::Identifier) {
      if (expression_scoped(expression)) return;
      const auto& root = expression.name_components.empty()
          ? expression.text : expression.name_components.front().name;
      if (package->second.values.contains(root)) {
        std::vector<NameComponent> components{{package->second.name, false}};
        if (expression.name_components.empty()) {
          components.push_back({expression.text, true});
        } else {
          for (std::size_t position = 0U;
               position < expression.name_components.size(); ++position) {
            auto component = expression.name_components[position];
            if (position == 0U) component.scoped = true;
            components.push_back(std::move(component));
          }
        }
        expression.text = package->second.name + "::" + expression.text;
        expression.name_components.assign(components.begin(), components.end());
      }
      return;
    }
    for (auto& operand : expression.operands) self(self, operand);
  };
  for (auto& actual : actuals) {
    if (!actual.type_actual) qualify(qualify, actual.value);
  }
}
// The class typedef `name` denotes in `scope`: local, of an enclosing scope
// or the compilation unit, inherited, or made visible by an import (3.12.1,
// 6.18, 8.26.3, 26.3). One lookup for every selection through a typedef.
[[nodiscard]] std::optional<Type> Resolver::visible_class_typedef(
    const support::ScopedName& name, const Scope& scope) const {
  if (name.empty()) return std::nullopt;
  if (!name.scoped()) {
    if (const auto local = scope.aliases.find(name.last());
        local != scope.aliases.end()) {
      return *local->second;
    }
  }
  Type named;
  set_named_type(named, name);
  if (auto resolved = resolve_alias_type(named, scope.lexical_path);
      class_identity(resolved)) {
    return resolved;
  }
  if (name.scoped()) return std::nullopt;
  return imported_class_alias_anchored(name.last(), scope);
}
// A class typedef `C::t` of a class with no parameters: the type it
// renames, its declared dimensions holding elements of that type
// (`C::t x[string]`).
[[nodiscard]] static Type class_alias_type(
    const Type& type, const Type& alias_type) {
  auto resolved = alias_type;
  if (type.systemverilog_container && !resolved.systemverilog_container) {
    auto container = type.systemverilog_container;
    for (auto& element : container->element_types) {
      if (element.named_type == type.named_type) {
        auto actuals = element.systemverilog_class_parameter_actuals;
        element = resolved;
        if (element.systemverilog_class_parameter_actuals.empty()) {
          element.systemverilog_class_parameter_actuals = std::move(actuals);
        }
      }
    }
    resolved.systemverilog_container = std::move(container);
  }
  return resolved;
}
// Whether `type` is written `C::t`, `C#(...)::t` or `c_t::t` with C a
// parameterized class that declares or inherits a type t (a typedef or a
// nested class): which type it is, the specializer decides for the
// specialization selected (IEEE 1800-2023 8.23, 8.25.1).
[[nodiscard]] bool Resolver::parameterized_class_member_type(
    const Type& type, const Scope& scope) const {
  const auto written = named_type_name(type);
  if (!written.scoped()) return false;
  const auto owners = resolve_class_name(written.qualifier(), scope);
  if (owners.size() != 1U || owners.front()->parameters.empty()) return false;
  const support::ScopedName leaf{{written.last()}};
  return class_member_alias(owners.front()->identity_path, leaf, true)
      != nullptr
      || find_class(owners.front()->identity_path.joined(leaf)) != nullptr;
}
[[nodiscard]] std::optional<Type> Resolver::resolve_class_scoped_type(
    const Type& type, const Scope& scope) const {
  // `C::t` or `C #(...)::t`: a type declared in a class, specialized by the
  // selected class actuals (IEEE 1800-2017 8.25.1).
  const auto written = named_type_name(type);
  if (!written.scoped()) return std::nullopt;
  const auto owners = resolve_class_name(written.qualifier(), scope);
  if (owners.size() != 1U) return std::nullopt;
  // A typedef selected through a parameterized class (`C#(8)::t`,
  // `c8_t::t`, `C::t`) names the type in a specialization the semantic
  // specializer decides (owner Q-m45-25: one specializer): the reference
  // keeps the selection as written, which analysis binds; through a typedef
  // (`c8_t::t`, IEEE 1800-2023 6.18, 8.25.1) the specializer takes the
  // class and actuals from the typedef's declaration.
  if (!owners.front()->parameters.empty()) return std::nullopt;
  const auto& leaf = written.last();
  const auto alias =
      class_aliases_.find(owners.front()->identity_path.child(leaf));
  if (alias == class_aliases_.end()) {
    // A nested class, possibly inherited from a base (`Derived::Inner`).
    if (find_class(owners.front()->identity_path.child(leaf))) {
      return std::nullopt;
    }
    // A typedef a base class declares (IEEE 1800-2023 8.13); one a
    // parameterized base declares is in the base specialization the
    // extends clause selects, which the semantic resolver selects.
    std::set<support::ScopedName> visited;
    for (const auto* current = owners.front();
         current->base && visited.insert(current->identity_path).second;) {
      const auto* base = find_base_class(*current);
      if (base == nullptr) break;
      if (!base->parameters.empty()) return std::nullopt;
      const auto base_alias =
          class_aliases_.find(base->identity_path.child(leaf));
      if (base_alias != class_aliases_.end()) {
        return class_alias_type(type, *base_alias->second);
      }
      current = base;
    }
    const auto nested = resolve_class_name(written, scope);
    if (nested.size() != 1U) return std::nullopt;
    auto resolved = class_type(*nested.front());
    resolved.systemverilog_container = type.systemverilog_container;
    return resolved;
  }
  auto resolved = class_alias_type(type, *alias->second);
  // An enumeration typedef selected from a class (`C::t`, `C#(8)::t`)
  // denotes the type that class specialization declares (IEEE 1800-2023
  // 8.23, 8.25.1, 6.18): it keeps its name and the specialization's
  // actuals, so analysis selects the class's typedef and the value keeps
  // its literals and methods (6.19.5), not an anonymous copy whose hidden
  // typedef is visible only in the class (F-K-SV49).
  if (resolved.named_type.empty() && !resolved.enumeration_literals.empty()) {
    set_named_type(resolved, named_type_name(type));
    resolved.named_type_span = type.named_type_span;
    resolved.systemverilog_type_scope = type.systemverilog_type_scope;
    resolved.systemverilog_source_order = type.systemverilog_source_order;
    resolved.systemverilog_class_parameter_actuals =
        type.systemverilog_class_parameter_actuals;
  }
  return resolved;
}
[[nodiscard]] SystemVerilogClassMethod Resolver::canonical_selected_method(
    SystemVerilogClassMethod method, const SystemVerilogClassDeclaration& owner,
    const Scope& scope) const {
  // A name of the declaring class's type parameter denotes the
  // specialization's actual (IEEE 1800-2023 8.25), never a type of that
  // spelling visible where the method is called.
  const auto owner_parameter = [&](const Type& type) {
    return !type.named_type.empty() && !class_identity(type)
        && std::ranges::any_of(owner.parameters,
            [&](const ParameterDeclaration& parameter) {
              return parameter.kind == ParameterKind::Type
                  && parameter.name == type.named_type;
            });
  };
  method.return_type = owner_parameter(method.return_type)
      ? class_member_result_type(method.return_type, owner)
      : canonicalize_selected_type(std::move(method.return_type), scope);
  for (auto& argument : method.arguments) {
    if (!owner_parameter(argument.type)) {
      argument.type
          = canonicalize_selected_type(std::move(argument.type), scope);
    }
  }
  return method;
}
[[nodiscard]] std::string Resolver::selected_uvm_type_identity(
    const ClassSelection& selection) {
  for (const auto& actual :
       selection.type.systemverilog_class_parameter_actuals) {
    if (!actual.type_actual) continue;
    if (!actual.type_actual->systemverilog_class_declaration.empty()) {
      return "class:"
          + actual.type_actual->systemverilog_class_declaration;
    }
    if ((actual.type_actual->domain == ValueDomain::Integer
            || actual.type_actual->systemverilog_builtin
                == support::SystemVerilogBuiltinType::int_type
            || actual.type_actual->systemverilog_builtin
                == support::SystemVerilogBuiltinType::integer)
        && actual.type_actual->width() == 32U) {
      return "packed:int:32";
    }
    if (actual.type_actual->domain == ValueDomain::String) {
      return "string";
    }
    if (const auto width = actual.type_actual->width()) {
      return "packed:"
          + std::to_string(static_cast<unsigned>(
              actual.type_actual->domain))
          + ":" + std::to_string(*width);
    }
  }
  return {};
}
[[nodiscard]] std::shared_ptr<const Type> Resolver::selected_uvm_registry_type(
    const ClassSelection& selection) {
  const auto role = selection.declaration->uvm_role;
  if (role != support::UvmRole::object_registry
      && role != support::UvmRole::component_registry) {
    return {};
  }
  for (const auto& actual :
       selection.type.systemverilog_class_parameter_actuals) {
    if (!actual.type_actual) continue;
    if (actual.type_actual->systemverilog_class_declaration.empty()) return {};
    return std::make_shared<const Type>(*actual.type_actual);
  }
  return {};
}
[[nodiscard]] std::string Resolver::selected_uvm_intrinsic(
    const ClassSelection& selection,
    const std::string_view method) {
  // The library method the call names, by its recorded role.
  const auto& methods = selection.declaration->methods;
  const auto found = std::ranges::find(
      methods, method, &SystemVerilogClassMethod::name);
  const auto role = found == methods.end() ? support::UvmRole::none
                                           : found->uvm_role;
  const auto type_identity = selected_uvm_type_identity(selection);
  if (role == support::UvmRole::registry_create
      && type_identity.starts_with("class:")) {
    return "@uvm-registry-create:" + type_identity.substr(6U);
  }
  // The registry's `get` answers the class's type wrapper (IEEE
  // 1800.2-2020 8.2.4.2.1).
  if (role == support::UvmRole::registry_get
      && type_identity.starts_with("class:")) {
    return "@uvm-registry-get:" + type_identity.substr(6U);
  }
  // The singletons the library's package variables hold (`uvm_top`,
  // `uvm_cmdline_proc`, `uvm_test_done`, `uvm_resources`) are the objects the
  // native UVM services answer for: the getter returns the handle of the
  // run's one object of the class (`@uvm-singleton:<class>`).
  if (role == support::UvmRole::singleton_get) {
    return "@uvm-singleton:" + selection.declaration->canonical_identity;
  }
  // Only the library's own `set(cntxt, inst_name, field_name, value)` and
  // its siblings of uvm_config_db (IEEE 1800.2-2020 C.4.2).
  if (selection.declaration->uvm_role == support::UvmRole::config_db
      && !type_identity.empty()) {
    if (role == support::UvmRole::database_set)
      return "@uvm-config-db-set:" + type_identity;
    if (role == support::UvmRole::database_get)
      return "@uvm-config-db-get:" + type_identity;
    if (role == support::UvmRole::database_exists)
      return "@uvm-config-db-exists:" + type_identity;
  }
  return {};
}
[[nodiscard]] std::vector<const SystemVerilogClassDeclaration*>
Resolver::resolve_class_name(
    const support::ScopedName& name, const Scope& scope) const {
  // The written identifiers (`C`, `p::C`, `C::D`); a specialization's
  // actuals are not part of the name (IEEE 1800-2023 8.25.1).
  if (name.empty()) return {};
  std::vector<const SystemVerilogClassDeclaration*> matches;
  const auto append = [&](const auto& predicate) {
    for (const auto& [identity, declaration] : classes_by_path_) {
      if (predicate(identity, *declaration)
          && std::ranges::find(matches, declaration) == matches.end()) {
        matches.push_back(declaration);
      }
    }
  };
  if (const auto exact = find_class(name)) return {exact};
  // A typedef of a class declared in an enclosing block.
  if (!name.scoped()) {
    if (const auto alias = scope.aliases.find(name.last());
        alias != scope.aliases.end()) {
      if (const auto identity = class_identity(*alias->second)) {
        if (const auto declaration = find_class(*identity)) {
          return {declaration};
        }
      }
    }
  }
  if (name.scoped()) {
    const auto owners = resolve_class_name(name.qualifier(), scope);
    const auto& alias_name = name.last();
    for (const auto* owner : owners) {
      const auto alias =
          class_aliases_.find(owner->identity_path.child(alias_name));
      if (alias == class_aliases_.end()) {
        continue;
      }
      const auto identity = class_identity(*alias->second);
      if (identity) {
        if (const auto declaration = find_class(*identity)) {
          matches.push_back(declaration);
        }
      }
    }
    // `Derived::Inner` names a class or typedef that `Derived` inherits
    // from a base class (IEEE 1800-2017 8.13, 8.23).
    if (matches.empty()) {
      for (const auto* owner : owners) {
        std::set<support::ScopedName> visited;
        for (auto base = find_base_class(*owner);
             base != nullptr && matches.empty()
             && visited.insert(base->identity_path).second;
             base = find_base_class(*base)) {
          if (const auto nested =
                  find_class(base->identity_path.child(alias_name))) {
            matches.push_back(nested);
            break;
          }
          const auto alias =
              class_aliases_.find(base->identity_path.child(alias_name));
          if (alias != class_aliases_.end()) {
            if (const auto identity = class_identity(*alias->second)) {
              if (const auto declaration = find_class(*identity)) {
                matches.push_back(declaration);
              }
            }
          }
        }
      }
    }
    if (!matches.empty()) {
      std::ranges::sort(matches, {}, [](const auto* declaration) {
        return declaration->canonical_identity;
      });
      matches.erase(
          std::unique(matches.begin(), matches.end()),
          matches.end());
      return matches;
    }
  }
  // The enclosing scopes, innermost first.
  for (auto lexical = scope.lexical_path; !lexical.empty();
       lexical = lexical.qualifier()) {
    if (const auto direct = find_class(lexical.joined(name))) {
      return {direct};
    }
  }
  // A nested class inherited from a base class (IEEE 1800-2017 8.13, 8.23).
  if (!name.scoped()) {
    for (auto lexical = scope.lexical_path; !lexical.empty();
         lexical = lexical.qualifier()) {
      if (const auto* owner = find_class(lexical)) {
        std::set<support::ScopedName> visited;
        for (auto base = find_base_class(*owner);
             base != nullptr
             && visited.insert(base->identity_path).second;
             base = find_base_class(*base)) {
          if (const auto nested =
                  find_class(base->identity_path.joined(name))) {
            return {nested};
          }
        }
      }
    }
  }
  // A class made visible by a package import (IEEE 1800-2017 26.3).
  if (!name.scoped()) {
    append([&](const support::ScopedName& identity, const auto& declaration) {
      return declaration.name == name.last()
          && std::ranges::any_of(scope.imports, [&](const auto* import) {
               return (import->name.empty() || import->name == name.last())
                   && identity.scoped()
                   && identity.qualifier().ends_with(
                       support::scoped_name(import->package));
             });
    });
    if (!matches.empty()) return matches;
  }
  append([&](const support::ScopedName& identity, const auto& declaration) {
    if (declaration.library != scope.library) return false;
    if (name.scoped()) {
      return identity.size() > name.size() && identity.ends_with(name);
    }
    // Otherwise only the compilation unit's own `$unit` classes are
    // visible; a package class needs an import or `pkg::` (IEEE 1800-2017
    // 26.3, 3.12.1).
    return declaration.name == name.last()
        && declaration.compilation_unit_identity
            == scope.compilation_unit_identity
        && compilation_unit_classes_.contains(&declaration);
  });
  // A typedef of a class (`typedef C #(int) K;`) names that class in a
  // class scope resolution `K::f()` (IEEE 1800-2017 8.23, 6.18): the name
  // is looked up in the scope as any type name is.
  if (matches.empty() && !name.scoped()) {
    Type named;
    set_named_type(named, name);
    const auto resolved = resolve_alias_type(named, scope.lexical_path);
    auto identity = class_identity(resolved);
    // A typedef a package import makes visible (IEEE 1800-2017 26.3).
    if (!identity) {
      if (const auto* imported = imported_class_alias(name.last(), scope);
          imported != nullptr) {
        identity = class_identity(*imported);
      }
    }
    if (identity) {
      if (const auto declaration = find_class(*identity);
          declaration != nullptr) {
        matches.push_back(declaration);
      }
    }
  }
  std::ranges::sort(matches, {}, [](const auto* declaration) {
    return declaration->canonical_identity;
  });
  return matches;
}
[[nodiscard]] PropertyMatch Resolver::find_property(
    const std::string_view identity,
    const std::string_view name,
    const Type* receiver) const {
  std::set<std::string> visited;
  auto current = find_class(identity);
  const bool explicit_receiver = receiver != nullptr;
  while (current != nullptr
         && visited.insert(current->canonical_identity).second) {
    const auto property = std::ranges::find(
        current->properties,
        name,
        [](const SystemVerilogClassProperty& candidate) {
          return candidate.declaration.name;
        });
    if (property != current->properties.end()) {
      return {&*property, current};
    }
    if (explicit_receiver && type_parameter_base(*current)) {
      return {nullptr, nullptr, true};
    }
    current = find_base_class(*current);
  }
  return {};
}
[[nodiscard]] bool Resolver::dependent_member(
    const std::string_view identity, const std::string_view name) const {
  // A system_tf_identifier (`$bits`, `$display`; IEEE 1800-2023 5.6.3)
  // names a system task or function, never a member of a class (20.1).
  if (name.starts_with('$')) {
    return false;
  }
  // The built-in methods of every class, which no class overrides
  // (IEEE 1800-2023 18.6.1, 18.13).
  if (name == "randomize" || name == "srandom" || name == "get_randstate"
      || name == "set_randstate") {
    return false;
  }
  // The lookups through a handle stop at a base named by a type parameter
  // (find_property, find_methods): nothing before it declares the name.
  const Type handle{};
  return find_methods(identity, name, SystemVerilogClassMethodKind::Function)
             .empty()
      && find_methods(identity, name, SystemVerilogClassMethodKind::Task)
             .empty()
      && find_property(identity, name, &handle).dependent;
}
void Resolver::mark_dependent_method(
    Expression& expression, const std::string_view name, const Scope& scope) {
  expression.kind = ExpressionKind::Call;
  mark_expression(expression, support::ExpressionMarker::sv_dependent_method,
      std::string{name});
  for (std::size_t index = 1; index < expression.operands.size(); ++index) {
    resolve_expression(expression.operands[index], scope);
  }
}
void Resolver::mark_dependent_task(Statement& statement, std::string name,
    Expression receiver, const Scope& scope) {
  statement.kind = StatementKind::TaskCall;
  statement.task_name.clear();
  statement.task_marker = support::ExpressionMarker::sv_dependent_method;
  statement.task_marker_argument = std::move(name);
  for (auto& argument : statement.task_arguments) {
    resolve_expression(argument, scope);
  }
  statement.task_arguments.insert(
      statement.task_arguments.begin(), std::move(receiver));
  statement.task_argument_names.insert(
      statement.task_argument_names.begin(), std::string{});
}
[[nodiscard]] bool Resolver::type_parameter_base(
    const SystemVerilogClassDeclaration& declaration) {
  if (!declaration.base || !declaration.base->declaration_identity.empty()) {
    return false;
  }
  // The base's name is the class's own parameter (8.25).
  const auto parameter = std::ranges::find(
      declaration.parameters, declaration.base->name,
      &ParameterDeclaration::name);
  return parameter != declaration.parameters.end()
      && parameter->kind == ParameterKind::Type;
}
[[nodiscard]] ConstraintMatch Resolver::find_constraint(
    const std::string_view identity,
    const std::string_view name) const {
  std::set<std::string> visited;
  auto current = find_class(identity);
  while (current != nullptr
         && visited.insert(current->canonical_identity).second) {
    const auto constraint = std::ranges::find(
        current->constraints, name,
        &SystemVerilogClassConstraint::name);
    if (constraint != current->constraints.end()) {
      return {&*constraint, current};
    }
    current = find_base_class(*current);
  }
  return {};
}
[[nodiscard]] bool Resolver::can_access(
    const SystemVerilogClassVisibility visibility,
    const SystemVerilogClassDeclaration& owner,
    const Scope& scope) const {
  if (visibility == SystemVerilogClassVisibility::Public) return true;
  if (scope.class_owner == nullptr) return false;
  if (scope.class_owner->canonical_identity == owner.canonical_identity) {
    return true;
  }
  if (visibility == SystemVerilogClassVisibility::Local) return false;
  std::set<std::string> visited;
  auto current = scope.class_owner;
  while (current != nullptr
         && visited.insert(current->canonical_identity).second) {
    if (current->canonical_identity == owner.canonical_identity) return true;
    current = find_base_class(*current);
  }
  return false;
}
void Resolver::retain_result_type(
    Expression& expression, const Type& type) {
  const bool class_handle =
      !type.systemverilog_class_declaration.empty();
  expression.call_result_width = class_handle
      ? 64U
      : type.width().value_or(0);
  expression.call_result_domain = class_handle
      ? ValueDomain::Bit2
      : type.domain;
  expression.call_result_signed = class_handle
      ? false
      : type.is_signed;
  expression.systemverilog_scalar_kind = type.systemverilog_scalar;
}
[[nodiscard]] std::vector<MethodMatch> Resolver::find_methods(
    const std::string_view identity,
    const std::string_view name,
    const SystemVerilogClassMethodKind kind) const {
  std::set<std::string> visited;
  std::vector<MethodMatch> matches;
  auto current = find_class(identity);
  while (current != nullptr
         && visited.insert(current->canonical_identity).second) {
    for (const auto& method : current->methods) {
      if (method.name == name && method.kind == kind) {
        matches.push_back({&method, current});
      }
    }
    if (!matches.empty() || kind == SystemVerilogClassMethodKind::Constructor) {
      break;
    }
    // A method a base named by a type parameter would declare is the
    // specialization's (8.25): a dependent call (sv_dependent_method).
    if (type_parameter_base(*current)) {
      break;
    }
    current = find_base_class(*current);
  }
  if (!matches.empty() || kind == SystemVerilogClassMethodKind::Constructor) {
    return matches;
  }
  // An interface class inherits the prototypes of every interface class it
  // extends, not only the first (IEEE 1800-2017 8.26.3).
  std::vector<const SystemVerilogClassDeclaration*> pending;
  for (const auto& seen : visited) {
    if (const auto* declaration = find_class(seen)) {
      for (const auto& extended : declaration->extended_interfaces) {
        if (const auto* found = find_class(extended.declaration_identity)) {
          pending.push_back(found);
        }
      }
    }
  }
  for (std::size_t index = 0; index < pending.size() && matches.empty();
       ++index) {
    const auto* declaration = pending[index];
    if (!visited.insert(declaration->canonical_identity).second) continue;
    for (const auto& method : declaration->methods) {
      if (method.name == name && method.kind == kind) {
        matches.push_back({&method, declaration});
      }
    }
    if (const auto* base = find_base_class(*declaration)) {
      pending.push_back(base);
    }
    for (const auto& extended : declaration->extended_interfaces) {
      if (const auto* found = find_class(extended.declaration_identity)) {
        pending.push_back(found);
      }
    }
  }
  return matches;
}
Type Resolver::class_member_result_type(
    const Type& declared, const SystemVerilogClassDeclaration& owner) const {
  if (declared.named_type.empty() || class_identity(declared)
      || named_type_scoped(declared)
      || std::ranges::none_of(owner.parameters,
          [&](const ParameterDeclaration& parameter) {
            return parameter.kind == ParameterKind::Type
                && parameter.name == declared.named_type;
          })) {
    return declared;
  }
  auto qualified = declared;
  set_named_type(qualified, owner.identity_path.child(declared.named_type));
  qualified.systemverilog_type_scope = owner.canonical_identity;
  return qualified;
}
[[nodiscard]] std::optional<Type> Resolver::type_operator_type(
    const Expression& operand, const Scope& scope) {
  auto copy = operand;
  const auto reported = diagnostics_.size();
  auto type = resolve_expression(copy, scope);
  diagnostics_.erase(diagnostics_.begin()
      + static_cast<std::ptrdiff_t>(reported), diagnostics_.end());
  return type;
}
[[nodiscard]] std::optional<Type> Resolver::resolve_identifier(
    Expression& expression, const Scope& scope) {
  if (expression.text == "this" && scope.class_owner != nullptr) {
    auto type = class_type(*scope.class_owner);
    expression.nominal_type = type.systemverilog_class_declaration;
    return type;
  }
  if (expression.text == "super" && scope.class_owner != nullptr
      && scope.class_owner->base) {
    if (const auto base = find_base_class(*scope.class_owner)) {
      auto type = class_type(*base);
      if (const auto& named = scope.class_owner->base->typedef_path;
          !named.empty()) {
        type.systemverilog_through_typedef = true;
        set_named_type(type, named);
        set_systemverilog_type_name(type, type.named_type);
        expression.nominal_type = type.systemverilog_class_declaration;
        return type;
      }
      // `super` is the base specialization named in `extends B #(...)`
      // (IEEE 1800-2017 8.15, 8.25).
      for (const auto& actual : scope.class_owner->base->parameter_actuals) {
        SystemVerilogClassTypeActual converted;
        if (!actual.name.empty()) converted.name = actual.name;
        converted.value = actual.value;
        if (actual.type_actual) {
          converted.type_actual = std::make_shared<Type>(*actual.type_actual);
        }
        converted.span = actual.span;
        type.systemverilog_class_parameter_actuals.push_back(
            std::move(converted));
      }
      expression.nominal_type = type.systemverilog_class_declaration;
      return type;
    }
  }
  if (const auto* found = scope.objects.find(expression.text);
      found != nullptr) {
    const auto type = resolve_alias_type(*found, scope.lexical_path);
    if (const auto identity = class_identity(type)) {
      expression.nominal_type = *identity;
    }
    expression.systemverilog_scalar_kind =
        type.systemverilog_scalar;
    return type;
  }
  // A bare container property inherited from a base class (`s = new[3];`
  // in a derived method) is the object's own member (IEEE 1800-2017 8.13).
  if (scope.class_owner != nullptr && scope.method_body
      && expression.name_components.size() <= 1U
      && !expression_scoped(expression)) {
    const auto inherited = find_property(
        scope.class_owner->canonical_identity, expression.text);
    if (inherited.property != nullptr && inherited.owner != nullptr
        && inherited.owner != scope.class_owner
        && !inherited.property->is_static
        && inherited.property->declaration.type.systemverilog_container) {
      expression.text = "this." + expression.text;
      return resolve_identifier(expression, scope);
    }
  }

  // `v.rand_mode` and `c.constraint_mode` without parentheses query the
  // mode (IEEE 1800-2017 13.5.5, 18.8, 18.9).
  if (const auto mode_dot = expression.text.rfind('.');
      mode_dot != std::string::npos && mode_dot != 0U
      && (expression.text.ends_with(".rand_mode")
          || expression.text.ends_with(".constraint_mode"))) {
    Expression call{ExpressionKind::Call,
        expression.text.substr(mode_dot), {}, expression.span};
    call.operands.push_back(Expression{ExpressionKind::Identifier,
        expression.text.substr(0, mode_dot), {}, expression.span});
    expression = std::move(call);
    return resolve_call(expression, scope, std::nullopt,
        SystemVerilogScalarKind::None);
  }
  // A class handle may be a variable in a module-instance scope
  // (`m1.c.method()`, IEEE 1800-2017 23.8). Resolve only a path rooted at an
  // exact instance declared by the current unit and require unique unit and
  // declaration matches at every step. This supplies method selection with
  // the declared handle type; runtime reads still use the ordinary
  // hierarchical signal binding.
  // The class type of a variable declared in a module or interface unit,
  // resolved in that unit's scope (IEEE 1800-2017 23.8, 25.9).
  const auto unit_variable_class_type
      = [&](const DesignUnit& target, const std::string_view name,
            const std::vector<VariableDeclaration>* const scope_variables
            = nullptr) -> std::optional<Type> {
    const VariableDeclaration* variable = nullptr;
    for (const auto& candidate : scope_variables != nullptr
             ? *scope_variables : target.variables) {
      if (candidate.name != name) {
        continue;
      }
      if (variable != nullptr) {
        return std::nullopt;
      }
      variable = &candidate;
    }
    if (variable == nullptr) {
      return std::nullopt;
    }
    Scope declaration_scope = scope;
    declaration_scope.library = effective_library(target.library);
    declaration_scope.compilation_unit_identity
        = target.compilation_unit_identity;
    declaration_scope.lexical_path
        = support::ScopedName{{declaration_scope.library, target.name}};
    declaration_scope.class_owner = nullptr;
    declaration_scope.objects.clear();
    declaration_scope.instances.clear();
    auto type = resolve_alias_type(
        variable->type, declaration_scope.lexical_path);
    type = canonicalize_selected_type(std::move(type), declaration_scope);
    if (!class_identity(type) && !type.named_type.empty()) {
      const auto declarations
          = resolve_class_name(named_type_name(type), declaration_scope);
      if (declarations.size() == 1U) {
        auto selected_type = class_type(*declarations.front());
        selected_type.systemverilog_container = type.systemverilog_container;
        // The handle keeps the class parameter actuals it was declared with
        // (`C #(8) m`, IEEE 1800-2023 8.25).
        selected_type.systemverilog_class_parameter_actuals
            = type.systemverilog_class_parameter_actuals;
        selected_type.systemverilog_source_order
            = type.systemverilog_source_order;
        type = std::move(selected_type);
      }
    }
    // An array, queue or associative array of handles keeps its container
    // shape, so that an element selected from it (`s1.arr[1].get()`) is the
    // handle of the element class (IEEE 1800-2023 7.4, 8.4, 23.6).
    if (!class_identity(type)) {
      return std::nullopt;
    }
    return type;
  };
  const auto first_dot = expression.text.find('.');
  // A class handle of a package, named through its package or an import
  // (IEEE 1800-2023 26.3).
  if (first_dot == std::string::npos) {
    if (auto type = package_class_object(expression, scope)) {
      expression.nominal_type = *class_identity(*type);
      return type;
    }
  }
  if (first_dot != std::string::npos) {
    std::vector<std::string_view> components;
    std::string_view remaining { expression.text };
    while (true) {
      const auto separator = remaining.find('.');
      components.push_back(remaining.substr(0U, separator));
      if (separator == std::string_view::npos) {
        break;
      }
      remaining.remove_prefix(separator + 1U);
    }
    // `$root.t.i.c` and `t.i.c` inside module `t` name the same object as
    // `i.c` (IEEE 1800-2017 23.6, 23.3.1).
    const auto has_instance = [&](const std::string_view name) {
      return scope.instances.contains(std::string{name.substr(0U, name.find('['))});
    };
    // The innermost scope's own identifier.
    const auto own_unit = scope.lexical_path.empty()
        ? std::string{} : scope.lexical_path.last();
    if (components.size() >= 3U && components.front() == "$root") {
      components.erase(components.begin());
    }
    if (components.size() >= 3U && components.front() == own_unit
        && !has_instance(components.front())
        && has_instance(components[1])) {
      components.erase(components.begin());
    }
    // A path may also start at a top-level module, whose implicit instance
    // has the module's name (IEEE 1800-2017 23.3.1, 23.6).
    const bool rooted_at_module = components.size() >= 2U
        && !has_instance(components.front())
        && !scope.objects.contains(components.front())
        && std::ranges::count_if(design_.units, [&](const DesignUnit& unit) {
             return unit.name == components.front()
                 && unit.kind == UnitKind::VerilogModule
                 && effective_library(unit.library) == scope.library;
           }) == 1;
    if (components.size() >= 2U
        && (has_instance(components.front())
            || rooted_at_module)) {
      const auto select_unit = [&](const std::string_view unit_name,
                                   const std::string_view library)
          -> const DesignUnit* {
        const DesignUnit* selected = nullptr;
        for (const auto& candidate : design_.units) {
          if (candidate.name != unit_name
              || candidate.language != Language::SystemVerilog2017
              || effective_library(candidate.library) != library) {
            continue;
          }
          if (selected != nullptr) {
            return nullptr;
          }
          selected = &candidate;
        }
        return selected;
      };
      // An element of an instance array (`a[1]`) is named by the array's
      // name (IEEE 1800-2023 23.6, 23.3.2).
      const auto base_name = [](const std::string_view name) {
        return name.substr(0U, name.find('['));
      };
      const auto root_instance
          = scope.instances.find(std::string{base_name(components.front())});
      const DesignUnit* target = select_unit(
          root_instance != scope.instances.end()
              ? std::string_view { root_instance->second }
              : base_name(components.front()),
          scope.library);
      // The generate block (`g` or `g[0]`, 27.5) the path has entered, whose
      // declarations the final name selects among.
      const GenerateBody* body = nullptr;
      const auto enter_generate = [&](const std::vector<GenerateRegion>& regions,
                                      const std::string_view name)
          -> const GenerateBody* {
        const GenerateBody* found = nullptr;
        const auto consider = [&](const std::string& scope_name,
                                  const GenerateBody& candidate) {
          if (!scope_name.empty() && scope_name == base_name(name)) {
            found = found == nullptr ? &candidate : nullptr;
          }
        };
        for (const auto& region : regions) {
          consider(region.then_scope, region.then_body);
          consider(region.else_scope, region.else_body);
          for (const auto& alternative : region.alternatives) {
            consider(alternative.scope, alternative.body);
          }
        }
        return found;
      };
      for (std::size_t index = 1;
           target != nullptr && index + 1U < components.size(); ++index) {
        if (body == nullptr) {
          const Instance* child = nullptr;
          for (const auto& candidate : target->instances) {
            if (candidate.name != base_name(components[index])) {
              continue;
            }
            if (child != nullptr) {
              child = nullptr;
              break;
            }
            child = &candidate;
          }
          if (child != nullptr) {
            target = select_unit(child->unit_name,
                effective_library(target->library));
            continue;
          }
        }
        body = enter_generate(
            body != nullptr ? body->generate_regions
                            : target->generate_regions,
            components[index]);
        if (body == nullptr) {
          target = nullptr;
        }
      }
      if (target != nullptr) {
        if (auto type = unit_variable_class_type(*target, components.back(),
                body != nullptr ? &body->variables : nullptr)) {
          expression.nominal_type = *class_identity(*type);
          return type;
        }
      }
    }
  }

  const auto dot = expression.text.rfind('.');
  if (dot != std::string::npos) {
    Expression receiver{
        ExpressionKind::Identifier,
        expression.text.substr(0, dot),
        {},
        expression.span};
    // The receiver's identifiers are the name's but the last member.
    if (const auto& components = expression.name_components;
        components.size() >= 3U && !components.back().scoped) {
      receiver.name_components.assign(
          components.begin(), std::prev(components.end()));
    }
    // The receiver keeps the specialization the parser read in its scope
    // chain (`C#(virtual I)::vif.m`, IEEE 1800-2023 8.25.1); a member
    // selected with `.` follows the chain and carries none of its own.
    receiver.systemverilog_class_selection
        = expression.systemverilog_class_selection;
    // The receiver is the source's own prefix (`this` of `this.k`), so it
    // keeps the source token order the parser gave the name.
    receiver.systemverilog_source_order = expression.systemverilog_source_order;
    auto receiver_type = resolve_expression(receiver, scope);
    // A class handle declared in a package (`P::c.x`, 26.3).
    if (!receiver_type) {
      const auto receiver_path = expression_scope_path(receiver);
      if (receiver_path.size() == 2U
          && receiver.name_components.size() <= 2U) {
        const auto& package_name = receiver_path.first();
        const auto& object_name = receiver_path.last();
        for (const auto& candidate : design_.units) {
          if (candidate.kind != UnitKind::SystemVerilogPackage
              || candidate.name != package_name) {
            continue;
          }
          const auto find_type = [&](const auto& objects) -> const Type* {
            const auto found = std::ranges::find_if(objects,
                [&](const auto& object) { return object.name == object_name; });
            return found == objects.end() ? nullptr : &found->type;
          };
          const auto* object_type = find_type(candidate.variables);
          if (object_type == nullptr) {
            object_type = find_type(candidate.signals);
          }
          if (object_type != nullptr && !object_type->named_type.empty()) {
            Scope package_scope = scope;
            package_scope.lexical_path = support::ScopedName{
                {effective_library(candidate.library), candidate.name}};
            const auto declarations = resolve_class_name(
                named_type_name(*object_type), package_scope);
            if (declarations.size() == 1U) {
              receiver_type = class_type(*declarations.front());
            }
          }
        }
      }
    }
    // A typedef of a virtual interface type names that type (6.18, 25.9).
    name_virtual_interface(receiver_type, scope);
    // `vif.f` names a call of the interface's function `f` without
    // arguments (IEEE 1800-2017 13.5.5, 25.9).
    if (receiver_type && receiver_type->systemverilog_virtual_interface) {
      const auto member = expression.text.substr(dot + 1U);
      auto interface_name = receiver_type->named_type.empty()
          ? receiver_type->spelling : receiver_type->named_type;
      interface_name = interface_name.substr(0, interface_name.find('.'));
      const auto function = std::ranges::any_of(design_.units,
          [&](const DesignUnit& unit) {
            return unit.kind == UnitKind::SystemVerilogInterface
                && unit.name == interface_name
                && std::ranges::any_of(unit.functions,
                       [&](const FunctionDeclaration& candidate) {
                         return candidate.name == member;
                       });
          });
      if (function) {
        Expression call{ExpressionKind::Call, "." + member, {},
            expression.span};
        call.builtin_method = support::builtin_method_named(member);
        Expression handle{ExpressionKind::Identifier,
            expression.text.substr(0, dot), {}, expression.span};
        handle.systemverilog_class_selection
            = expression.systemverilog_class_selection;
        call.operands.push_back(std::move(handle));
        expression = std::move(call);
        return resolve_expression(expression, scope);
      }
      // `vif.c` reads a class handle the interface declares (25.9).
      for (const auto& unit : design_.units) {
        if (unit.kind != UnitKind::SystemVerilogInterface
            || unit.name != interface_name) {
          continue;
        }
        if (auto type = unit_variable_class_type(unit, member)) {
          expression.nominal_type = *class_identity(*type);
          return type;
        }
      }
      // `C#(virtual I)::vif.m`: a member of the interface a static class
      // property designates (8.9, 25.9), selected from the read handle.
      if (receiver.kind == ExpressionKind::Call
          && receiver.marker == support::ExpressionMarker::sv_static_property) {
        expression.kind = ExpressionKind::Call;
        mark_expression(
            expression, support::ExpressionMarker::sv_select, member);
        expression.operands = {std::move(receiver)};
        return std::nullopt;
      }
    }
    // A member of a packed structure class property (`c.p.a`, 7.2, 8.5).
    if (receiver_type && !class_identity(*receiver_type)
        && is_class_property_access(receiver)) {
      const auto member = expression.text.substr(dot + 1U);
      // A property of a named structure type (`s_t p`, 6.18): its members.
      const Type* structure_receiver = &*receiver_type;
      if (receiver_type->packed_members.empty()) {
        if (const auto* named = scoped_structure_type(
                written_type_name(*receiver_type), scope, class_aliases_,
                compilation_unit_aliases_)) {
          structure_receiver = named;
        }
      }
      auto type = packed_member_type(*structure_receiver, member);
      if (!type) {
        // A property whose type only a specialization decides (a class
        // type parameter's actual, 8.25): a dependent selection, which
        // each specialized unit binds.
        if (structure_receiver->packed_members.empty()
            && !receiver_type->systemverilog_virtual_interface) {
          expression.kind = ExpressionKind::Call;
          mark_expression(expression,
              support::ExpressionMarker::sv_dependent_select, member);
          expression.operands = {std::move(receiver)};
        }
        return std::nullopt;
      }
      // A member of a named structure type has that type's members
      // (IEEE 1800-2023 7.2, 6.18).
      if (type->packed_members.empty()) {
        if (const auto* structure = scoped_structure_type(
                member_type_name(*structure_member(*structure_receiver, member)),
                scope, class_aliases_, compilation_unit_aliases_)) {
          type = *structure;
        }
      }
      expression.kind = ExpressionKind::Call;
      mark_expression(expression, support::ExpressionMarker::sv_select, member);
      expression.operands = {std::move(receiver)};
      return type;
    }
    // A member of a variable typed by a type operator (a foreach loop
    // variable, IEEE 1800-2023 12.7.3, 6.23): its type is known once the
    // operand is typed, so the selection is dependent, and each
    // specialized unit binds it.
    // So is the type of a variable declared with a type the enclosing
    // class's specialization decides (`T x; x.f`, 8.25), and of a member
    // of such a member.
    if (receiver_type
        ? !class_identity(*receiver_type)
            && (receiver_type->systemverilog_type_of
                || specialization_type(*receiver_type, scope))
        : receiver.kind == ExpressionKind::Call
            && receiver.marker
                == support::ExpressionMarker::sv_dependent_select) {
      expression.kind = ExpressionKind::Call;
      mark_expression(expression,
          support::ExpressionMarker::sv_dependent_select,
          expression.text.substr(dot + 1U));
      expression.operands = {std::move(receiver)};
      return std::nullopt;
    }
    // A class handle member of an unpacked structure or tagged union
    // (`s.obj`) is a handle of that class (IEEE 1800-2023 7.2, 7.3.2).
    if (receiver_type && !class_identity(*receiver_type)) {
      if (auto type = structure_member_class_type(
              *receiver_type, expression.text.substr(dot + 1U), scope)) {
        expression.nominal_type = *class_identity(*type);
        return type;
      }
    }
    if (!receiver_type || !class_identity(*receiver_type)) return std::nullopt;
    const auto member = expression.text.substr(dot + 1U);
    const auto match = find_property(*class_identity(*receiver_type), member, &*receiver_type);
    if (match.property
        && !check_member_visibility(match, scope, member, expression.span)) {
      return std::nullopt;
    }
    // A local parameter of the object's class with a literal value,
    // `obj.X`, is that constant (IEEE 1800-2017 8.25, 6.20.4).
    if (match.property && match.property->is_parameter
        && match.property->declaration.initializer
        && match.property->declaration.type.enumeration_literals.empty()
        && (match.property->declaration.initializer->kind
                == ExpressionKind::IntegerLiteral
            || match.property->declaration.initializer->kind
                == ExpressionKind::LogicLiteral)) {
      const auto span = expression.span;
      expression = *match.property->declaration.initializer;
      expression.span = span;
      return match.property->declaration.type;
    }
    if (!match.property) {
      // A parameter of the object's class specialization, `obj.P`, denotes
      // its value (IEEE 1800-2017 8.25).
      if (const auto* owner = find_class(*class_identity(*receiver_type))) {
        const auto parameter = std::ranges::find_if(
            owner->parameters, [&](const ParameterDeclaration& candidate) {
              return candidate.kind == ParameterKind::Value
                  && candidate.name == member;
            });
        if (parameter != owner->parameters.end()) {
          // The parameter's value in the specialization the handle's
          // declared type names, read as `C#(...)::P` is.
          expression.kind = ExpressionKind::Call;
          mark_expression(expression,
              support::ExpressionMarker::sv_static_property,
              support::spelled(owner->identity_path.child(member)),
              owner->canonical_identity, member);
          expression.operands = {std::move(receiver)};
          keep_systemverilog_static_receiver(expression);
          const auto type = resolve_alias_type(
              parameter->type, owner->identity_path);
          retain_result_type(expression, type);
          return type;
        }
      }
      // `p.randomize` without parentheses calls the built-in method
      // (IEEE 1800-2017 13.5.5, 18.6.1).
      if (member == "randomize"
          && find_methods(*class_identity(*receiver_type), member,
                 SystemVerilogClassMethodKind::Function)
                 .empty()) {
        expression.kind = ExpressionKind::Call;
        expression.text = ".randomize";
        expression.operands = {std::move(receiver)};
        return resolve_call(expression, scope, std::nullopt,
            SystemVerilogScalarKind::None);
      }
      // A member the class inherits through a base named by a type
      // parameter: the one each specialization binds (8.25).
      if (match.dependent) {
        expression.kind = ExpressionKind::Call;
        mark_expression(expression,
            support::ExpressionMarker::sv_dependent_select,
            std::string{member});
        expression.operands = {std::move(receiver)};
        return std::nullopt;
      }
      const auto method = select_method(
          *class_identity(*receiver_type),
          member,
          SystemVerilogClassMethodKind::Function,
          0U,
          expression.span);
      if (method && method->method) {
        expression.kind = ExpressionKind::Call;
        if (method->method->is_static) {
          // A static method called through a handle (8.10), in the
          // handle's class specialization (8.25).
          mark_expression(expression,
              support::ExpressionMarker::sv_static_method,
              method->method->canonical_identity,
              method->owner->canonical_identity,
              method->method->name);
          expression.operands = {std::move(receiver)};
          keep_systemverilog_static_receiver(expression);
          retain_call_profile(expression, *method->method,
              expression.systemverilog_static_receiver);
        } else {
          mark_expression(expression, support::ExpressionMarker::sv_method,
              method->method->canonical_identity,
              method->owner->canonical_identity,
              method->method->name);
          expression.operands = {std::move(receiver)};
          retain_call_profile(expression, *method->method, true);
        }
        auto type = class_member_result_type(
            resolve_alias_type(method->method->return_type,
                method->owner->identity_path),
            *method->owner);
        retain_result_type(expression, type);
        if (const auto identity = class_identity(type)) {
          expression.nominal_type = *identity;
        }
        return type;
      }
      diagnose(
          diagnostics_,
          "FSIM-SV-CLASS-012",
          "class '" + *class_identity(*receiver_type)
              + "' has no visible property '" + member + "'",
          expression.span);
      return std::nullopt;
    }
    expression.kind = ExpressionKind::Call;
    auto type = class_member_result_type(
        resolve_alias_type(match.property->declaration.type,
            match.owner->identity_path),
        *match.owner);
    // A property declared with a type parameter of the receiver's class
    // keeps its declared type here: what it denotes is the
    // specialization's (IEEE 1800-2023 8.25), which each specialized unit
    // types, and a member selected from it is a dependent selection.
    if (match.property->is_static) {
      // A static property reached through an object handle denotes the
      // class's single storage (IEEE 1800-2017 8.9), the one of the
      // handle's specialization (8.25).
      mark_expression(expression,
          type.systemverilog_container
              ? support::ExpressionMarker::sv_static_container_property
              : support::ExpressionMarker::sv_static_property,
          support::spelled(match.owner->identity_path.child(member)),
          match.owner->canonical_identity, member);
      expression.operands = {std::move(receiver)};
      keep_systemverilog_static_receiver(expression);
    } else {
      mark_expression(expression,
          type.systemverilog_container
              ? support::ExpressionMarker::sv_container_property
              : support::ExpressionMarker::sv_property,
          support::spelled(match.owner->identity_path.child(member)),
          match.owner->canonical_identity, member);
      expression.operands = {std::move(receiver)};
    }
    retain_result_type(expression, type);
    if (const auto identity = class_identity(type)) {
      expression.nominal_type = *identity;
    }
    return type;
  }

  if (const auto written = expression_scope_path(expression);
      written.scoped()) {
    const auto owner_name = written.qualifier();
    // The member after `::`, with the members selected after it.
    auto member = written.last();
    for (std::size_t position = written.size();
         position < expression.name_components.size(); ++position) {
      member += "." + expression.name_components[position].name;
    }
    const auto owners = resolve_class_name(owner_name, scope);
    // Outside a class, the class scope operator needs a specialization of
    // a parameterized class, `C#(...)::name` (IEEE 1800-2017 8.25.1).
    const auto owner_selection = owners.size() == 1U
        ? resolve_own_class_selection(owner_name, scope, nullptr)
        : std::nullopt;
    if (owners.size() == 1U && scope.class_owner == nullptr
        && !expression.systemverilog_class_selection
        // A typedef of a specialization already supplies the values.
        && !(owner_selection && owner_selection->named_through_typedef)
        && std::ranges::any_of(
            owners.front()->parameters,
            [](const ParameterDeclaration& parameter) {
              return !parameter.local;
            })) {
      diagnose(
          diagnostics_,
          "FSIM-SV-CLASS-023",
          "class scope resolution of parameterized class '"
              + support::spelled(owner_name)
              + "' requires a parameter value assignment, as in '"
              + support::spelled(owner_name) + "#()::" + member + "'",
          expression.span);
      return std::nullopt;
    }
    // A value parameter or local parameter of a class, `C#(7)::v`,
    // `u_t::v`, `K::L` (IEEE 1800-2017 8.25, 8.25.1), names that member of
    // the selected specialization, as in a module constant.
    if (owners.size() == 1U) {
      if (auto marked = mark_class_constant(expression, scope, 0U);
          marked.kind == ClassConstantMark::Kind::marked) {
        return std::move(marked.type);
      }
    }
    if (owners.size() == 1U) {
      const auto match = find_property(
          owners.front()->canonical_identity, member);
      if (match.property && match.property->is_static) {
        auto type = resolve_alias_type(
            match.property->declaration.type,
            match.owner->identity_path);
        // The selected specialization owns the storage (IEEE 1800-2017
        // 8.25.1).
        const auto selection = resolve_class_selection(owner_name, scope,
            expression.systemverilog_class_selection.get());
        expression.kind = ExpressionKind::Call;
        mark_expression(expression,
            type.systemverilog_container
                ? support::ExpressionMarker::sv_static_container_property
                : support::ExpressionMarker::sv_static_property,
            support::spelled(match.owner->identity_path.child(member)),
            match.owner->canonical_identity, member);
        if (selection && selects_specialization(owner_name, *selection)) {
          expression.systemverilog_class_owner =
              std::make_shared<const Type>(selection_owner_type(
                  *selection, expression.systemverilog_source_order,
                  expression.span));
        }
        retain_result_type(expression, type);
        if (const auto identity = class_identity(type)) {
          expression.nominal_type = *identity;
        }
        return type;
      }
      // A static function with no arguments called without parentheses,
      // `C::f` (IEEE 1800-2017 13.4.5, 8.10).
      if (!match.property
          && !find_methods(owners.front()->canonical_identity, member,
                  SystemVerilogClassMethodKind::Function)
                  .empty()) {
        const auto method = select_method(owners.front()->canonical_identity,
            member, SystemVerilogClassMethodKind::Function, 0U,
            expression.span);
        if (method && method->method && method->method->is_static) {
          expression.kind = ExpressionKind::Call;
          mark_expression(expression,
              support::ExpressionMarker::sv_static_method,
              method->method->canonical_identity,
              method->owner->canonical_identity,
              method->method->name);
          expression.operands.clear();
          retain_call_profile(expression, *method->method, false);
          const auto type = resolve_alias_type(
              method->method->return_type,
              method->owner->identity_path);
          retain_result_type(expression, type);
          if (const auto identity = class_identity(type)) {
            expression.nominal_type = *identity;
          }
          return type;
        }
      }
    }
    // `C#(8)::t`, `M#(B)::t` (a typedef M inherits from its type
    // parameter's class): a member that is neither a property nor a method
    // names a type of the written specialization, which its readers
    // resolve with these actuals (IEEE 1800-2023 8.13, 8.23, 8.25.1; gate
    // BE R5 F-BE-06).
    if (owners.size() == 1U && !expression.systemverilog_class_owner
        && written.size() == expression.name_components.size()) {
      const auto& owner = *owners.front();
      if (!find_property(owner.canonical_identity, member).property
          && find_methods(owner.canonical_identity, member,
                 SystemVerilogClassMethodKind::Function).empty()
          && find_methods(owner.canonical_identity, member,
                 SystemVerilogClassMethodKind::Task).empty()) {
        const auto selection = resolve_class_selection(owner_name, scope,
            expression.systemverilog_class_selection.get());
        if (selection && selects_specialization(owner_name, *selection)) {
          expression.systemverilog_class_owner =
              std::make_shared<const Type>(selection_owner_type(
                  *selection, expression.systemverilog_source_order,
                  expression.span));
        }
      }
    }
  }

  if (scope.class_owner != nullptr) {
    const auto match = find_property(
        scope.class_owner->canonical_identity, expression.text);
    if (match.property
        && !check_member_visibility(
            match, scope, expression.text, expression.span)) {
      return std::nullopt;
    }
    if (match.property) {
      auto type = resolve_alias_type(
          match.property->declaration.type,
          match.owner->identity_path);
      // A property inherited from a base and typed by the base's type
      // parameter has the type the extends clause binds (IEEE 1800-2017
      // 8.13, 8.25).
      if (match.owner != scope.class_owner && !class_identity(type)
          && !type.named_type.empty()
          && std::ranges::any_of(match.owner->parameters,
              [&](const ParameterDeclaration& parameter) {
                return parameter.kind == ParameterKind::Type
                    && parameter.name == type.named_type;
              })) {
        auto bound = resolve_alias_type(match.property->declaration.type,
            scope.class_owner->identity_path);
        if (class_identity(bound) || bound.named_type != type.named_type) {
          type = std::move(bound);
        }
      }
      // In a method body, an unpacked array, queue or associative array
      // of values stays a name of the property, which the elaborated
      // method reads and writes as a container of the object.
      if (scope.method_body && !match.property->is_static
          && type.systemverilog_container && !class_identity(type)
          && (type.named_type.empty()
              || resolve_class_name(named_type_name(type), scope).empty())) {
        return type;
      }
      Expression receiver{
          ExpressionKind::Identifier, "this", {}, expression.span};
      receiver.nominal_type = scope.class_owner->canonical_identity;
      expression.kind = ExpressionKind::Call;
      mark_expression(expression,
          match.property->is_static
              ? (type.systemverilog_container
                     ? support::ExpressionMarker::sv_static_container_property
                     : support::ExpressionMarker::sv_static_property)
              : (type.systemverilog_container
                     ? support::ExpressionMarker::sv_container_property
                     : support::ExpressionMarker::sv_property),
          support::spelled(match.owner->identity_path.child(match.property->declaration.name)),
              match.owner->canonical_identity, match.property->declaration.name);
      if (!match.property->is_static) {
        expression.operands = {std::move(receiver)};
      }
      retain_result_type(expression, type);
      if (const auto identity = class_identity(type)) {
        expression.nominal_type = *identity;
      }
      return type;
    }
    // A nested class sees the static properties of its enclosing classes
    // (IEEE 1800-2017 8.23).
    for (auto enclosing = scope.class_owner->identity_path.qualifier();
         !enclosing.empty(); enclosing = enclosing.qualifier()) {
      const auto* outer_class = find_class(enclosing);
      if (outer_class == nullptr) break;
      const auto outer =
          find_property(outer_class->canonical_identity, expression.text);
      if (!outer.property) continue;
      if (!outer.property->is_static) break;
      const auto type = resolve_alias_type(
          outer.property->declaration.type, outer.owner->identity_path);
      expression.kind = ExpressionKind::Call;
      mark_expression(expression,
          type.systemverilog_container
              ? support::ExpressionMarker::sv_static_container_property
              : support::ExpressionMarker::sv_static_property,
          support::spelled(outer.owner->identity_path.child(outer.property->declaration.name)),
              outer.owner->canonical_identity, outer.property->declaration.name);
      retain_result_type(expression, type);
      if (const auto identity = class_identity(type)) {
        expression.nominal_type = *identity;
      }
      return type;
    }
  }
  return std::nullopt;
}
} // namespace fsim::frontend::class_resolution_detail

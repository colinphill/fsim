// SPDX-License-Identifier: Apache-2.0
#pragma once


#include "fsim/frontend/coverage_options.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/support/symbol.hpp"
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <cstddef>
#include <utility>

namespace fsim::frontend {
// The spelling of a type actual in a `C#(...)` selection
// (verilog_parser_expressions.cpp).
[[nodiscard]] std::string class_actual_type_spelling(const Type& type);
} // namespace fsim::frontend

namespace fsim::frontend::class_resolution_detail {

// Objects visible in a scope. A copied scope shares its source's layers;
// its first change adds a layer on top, so copying a scope per class,
// method, or process no longer copies every enclosing object's type.
class ScopeObjects {
 public:
  [[nodiscard]] const Type* find(std::string_view name) const {
    for (const auto* layer = top_.get(); layer != nullptr;
         layer = layer->parent.get()) {
      if (const auto found = layer->objects.find(name);
          found != layer->objects.end()) {
        return &found->second;
      }
      if (layer->hidden.contains(name)) return nullptr;
    }
    return nullptr;
  }
  [[nodiscard]] bool contains(std::string_view name) const {
    return find(name) != nullptr;
  }
  // Declares or redeclares `name` in this scope.
  void assign(std::string_view name, Type type) {
    auto& layer = writable();
    if (const auto hidden = layer.hidden.find(name);
        hidden != layer.hidden.end()) {
      layer.hidden.erase(hidden);
    }
    layer.objects.insert_or_assign(std::string{name}, std::move(type));
  }
  // Declares `name` unless an object of that name is already visible.
  void add(std::string_view name, Type type) {
    if (!contains(name)) assign(name, std::move(type));
  }
  // Hides every visible object whose name satisfies `hidden`.
  void hide_if(const std::function<bool(const std::string&)>& hidden) {
    std::set<std::string, std::less<>> names;
    std::set<std::string, std::less<>> shadowed;
    for (const auto* layer = top_.get(); layer != nullptr;
         layer = layer->parent.get()) {
      for (const auto& entry : layer->objects) {
        if (!shadowed.contains(entry.first)) names.insert(entry.first);
      }
      for (const auto& entry : layer->objects) shadowed.insert(entry.first);
      shadowed.insert(layer->hidden.begin(), layer->hidden.end());
    }
    std::vector<std::string> selected;
    for (const auto& name : names) {
      if (hidden(name)) selected.push_back(name);
    }
    if (selected.empty()) return;
    auto& layer = writable();
    for (auto& name : selected) {
      layer.objects.erase(name);
      layer.hidden.insert(std::move(name));
    }
  }
  void clear() { top_.reset(); }

 private:
  struct Layer {
    std::map<std::string, Type, std::less<>> objects;
    std::set<std::string, std::less<>> hidden;
    std::shared_ptr<const Layer> parent;
  };

  Layer& writable() {
    if (!top_ || top_.use_count() > 1) {
      auto layer = std::make_shared<Layer>();
      layer->parent = std::move(top_);
      top_ = std::move(layer);
    }
    // Unshared: no other scope can observe this layer changing.
    return const_cast<Layer&>(*top_);
  }

  std::shared_ptr<const Layer> top_;
};

// A declarative region's subroutines (a unit, package, generate block or
// process) and the lexical identity its declarations resolve in.
struct FunctionRegion {
  const std::vector<FunctionDeclaration>* functions{};
  // The region's lexical identity as identifiers (gate BE R5).
  support::ScopedName lexical_path;
  // The package declaring them; none for a unit's own regions.
  const DesignUnit* package{};
};

struct Scope {
  std::string library;
  std::string compilation_unit_identity;
  // The scope's lexical identity as identifiers (library, unit, enclosing
  // scopes), walked outward by dropping the last (gate BE R5).
  support::ScopedName lexical_path;
  const SystemVerilogClassDeclaration* class_owner{};
  ScopeObjects objects;
  // Module and interface instances of the enclosing unit, by instance name,
  // with the name of the instantiated unit.
  std::map<std::string, std::string, std::less<>> instances{};
  // Interface ports of the enclosing unit, which name interface
  // instances rather than data objects.
  std::set<std::string, std::less<>> interface_ports{};
  // Names that package imports of enclosing procedural blocks make
  // visible (IEEE 1800-2023 26.3).
  std::set<std::string, std::less<>> imported_names{};
  // Type aliases declared in enclosing procedural blocks, by name
  // (IEEE 1800-2017 6.18).
  std::map<std::string, const Type*, std::less<>> aliases{};
  // Statements of a method body (not property initializers or
  // constraints).
  bool method_body{};
  // Package imports visible in the enclosing unit or class's package
  // (IEEE 1800-2017 26.3).
  std::vector<const SystemVerilogImport*> imports{};
  // The design unit of a unit-level scope, whose subroutines are visible.
  const DesignUnit* unit{};
  // The regions whose functions a call names lexically, outermost first
  // (IEEE 1800-2023 23.9).
  std::vector<FunctionRegion> function_regions{};
  // The iterators over class handles that enclosing with clauses bind, each
  // with its elements' class (7.12.4).
  std::unordered_map<support::SymbolId, std::string, support::SymbolHash>
      iterators{};
};

struct PropertyMatch {
  const SystemVerilogClassProperty* property{};
  const SystemVerilogClassDeclaration* owner{};
  // No class before a base named by a type parameter (`extends T`)
  // declares the member: only a specialization decides it (8.25).
  bool dependent{};
};

struct ClassSelection {
  const SystemVerilogClassDeclaration* declaration{};
  Type type;
  // The selection is written as a specialization (`C#(...)`), also with no
  // actuals (`C#()`, IEEE 1800-2023 8.25.1).
  bool written_specialization{};
  // A class named through a typedef of a parameterized class's
  // specialization (`C#(A)::t`, `typedef C#(A) T; T::t`, IEEE 1800-2023
  // 6.18, 8.25.1): the typedef selection, `C::t` with C's actuals. The
  // semantic specializer decides the class it denotes (owner Q-m45-25);
  // a static member selection keeps it as its class owner.
  std::optional<Type> through_typedef{};
  // The typedef the selection names, when it is the owner (`c_t` local,
  // of an enclosing scope or the compilation unit, inherited, imported;
  // `p::c_t`; a member typedef of a class without parameters; IEEE 1800-2023
  // 6.18, 8.23, 26.3): named as written, the class set, no actuals. A static
  // member selection keeps it as its class owner, whose class and actuals
  // the typedef's own type gives (sv::owner_class_type), analysed where the
  // typedef is declared.
  std::optional<Type> typedef_owner{};
  // The selection names the class through a typedef, not by the class's own
  // name (8.25.1: `T::m` with `typedef C T;` names C's default
  // specialization; `C::m` names none).
  bool named_through_typedef{};
  // The type the typedef the selection names declares, for the library
  // services a selection names (library_selection_type) only: its actuals
  // are names of the typedef's scope, never stored with a selection.
  std::optional<Type> typedef_type{};
};

// The type whose actuals tell which native library service a selection
// names (`uvm_config_int`, a typedef of `uvm_config_db#(uvm_bitstream_t)`).
[[nodiscard]] inline const Type& library_selection_type(
    const ClassSelection& selection) {
  return selection.typedef_type ? *selection.typedef_type : selection.type;
}

// The class owner a static member selection written at source position
// `order` and `span` keeps for `selection`.
[[nodiscard]] inline Type selection_owner_type(const ClassSelection& selection,
    const std::uint64_t order, const SourceSpan& span) {
  if (selection.typedef_owner) {
    auto owner = *selection.typedef_owner;
    owner.systemverilog_source_order = order;
    owner.named_type_span = span;
    owner.systemverilog_through_typedef = true;
    return owner;
  }
  auto owner = selection.through_typedef ? *selection.through_typedef
                                         : selection.type;
  // The typedef a nested class's enclosing class is named through (`T::I`)
  // is the one visible at this selection.
  const auto place = [&](const auto& self, Type& type) -> void {
    if (!type.systemverilog_class_enclosing_selection) return;
    auto enclosing = *type.systemverilog_class_enclosing_selection;
    if (enclosing.systemverilog_through_typedef) {
      enclosing.systemverilog_source_order = order;
      enclosing.named_type_span = span;
    }
    self(self, enclosing);
    type.systemverilog_class_enclosing_selection
        = std::make_shared<const Type>(std::move(enclosing));
  };
  place(place, owner);
  return owner;
}

struct ConstraintMatch {
  const SystemVerilogClassConstraint* constraint{};
  const SystemVerilogClassDeclaration* owner{};
};

struct MethodMatch {
  const SystemVerilogClassMethod* method{};
  const SystemVerilogClassDeclaration* owner{};
};

[[nodiscard]] std::string effective_library(std::string_view library);
[[nodiscard]] std::optional<std::string> class_identity(const Type& type);
[[nodiscard]] Type class_type(
    const SystemVerilogClassDeclaration& declaration);
[[nodiscard]] Type chandle_type();
// A class property access, or a member selected from one (`c.p.a`).
[[nodiscard]] bool is_class_property_access(const Expression& expression);
[[nodiscard]] bool chandle(const std::optional<Type>& type);
void diagnose(
    std::vector<Diagnostic>& diagnostics,
    std::string code,
    std::string message,
    const SourceSpan& span);

class Resolver final {
 public:
  Resolver(ParsedDesign& design, std::vector<Diagnostic>& diagnostics);
  void run();

 private:
  void collect(
      SystemVerilogClassDeclaration& declaration,
      const DesignUnit* unit);
  void append_lexical_type_aliases(
      Statement& statement,
      const SystemVerilogClassMethod& method,
      const SystemVerilogClassDeclaration& owner) const;
  bool hydrate_task_call(
      Statement& statement,
      std::set<std::string>& active,
      std::set<std::string>& expanded);
  void hydrate_statements(
      std::vector<Statement>& statements,
      std::set<std::string>& active,
      std::set<std::string>& expanded);
  void hydrate_task_bodies();

  // Each declaration visible in `scope` with its declared type; one typed
  // `type(e)` has the type of `e` where it is declared (IEEE 1800-2023
  // 6.23), so `var type(this) self; self.k` selects a member.
  template <typename Declaration>
  void add_objects(
      Scope& scope, const std::vector<Declaration>& declarations) {
    for (const auto& declaration : declarations) {
      if (declaration.type.systemverilog_type_of) {
        if (auto operand = type_operator_type(
                *declaration.type.systemverilog_type_of, scope)) {
          scope.objects.assign(declaration.name, std::move(*operand));
          continue;
        }
      }
      scope.objects.assign(declaration.name, declaration.type);
    }
  }
  // A unit's nets and variables: one typed `type(e)` whose operand is
  // declared in the other list is typed once both are visible.
  template <typename Signals, typename Variables>
  void add_unit_objects(Scope& scope, const std::vector<Signals>& signals,
      const std::vector<Variables>& variables) {
    add_objects(scope, signals);
    add_objects(scope, variables);
    for (const auto& signal : signals) {
      if (signal.type.systemverilog_type_of) {
        if (auto operand = type_operator_type(
                *signal.type.systemverilog_type_of, scope)) {
          scope.objects.assign(signal.name, std::move(*operand));
        }
      }
    }
  }
  // The type of the operand of a type operator, typed by this resolver
  // for member selection only; the analysis typer decides and reports the
  // operator itself (systemverilog_expression_type).
  // The type of a member access whose member `owner` declares with
  // `declared` (resolved in `owner`): a type parameter of `owner` is
  // decided by each specialization (IEEE 1800-2023 8.25), so its name stays
  // qualified by `owner` (`C::T`, 8.23) and is never looked up where the
  // member is used.
  [[nodiscard]] Type class_member_result_type(
      const Type& declared, const SystemVerilogClassDeclaration& owner) const;
  [[nodiscard]] std::optional<Type> type_operator_type(
      const Expression& operand, const Scope& scope);

  // `type`, with each std class it names by a bare name that a class of the
  // design hides in `scope` replaced by that class (IEEE 1800-2023 26.7).
  [[nodiscard]] Type release_hidden_standard_class(
      Type type, const Scope& scope) const;
  template <typename Declaration>
  void release_hidden_standard_classes(
      std::vector<Declaration>& declarations, const Scope& scope) const {
    for (auto& declaration : declarations) {
      declaration.type
          = release_hidden_standard_class(std::move(declaration.type), scope);
    }
  }

  // Names the class of each declared type. A type selected through a class
  // (`C::t`, `C#(...)::t`) stays as it is written: analysis binds it.
  template <typename Declaration>
  void resolve_scoped_types(
      std::vector<Declaration>& declarations, const Scope& scope) const {
    release_hidden_standard_classes(declarations, scope);
    for (auto& declaration : declarations) {
      name_typedef_class(declaration.type, scope);
    }
  }
  // Gives a type named by a class typedef of a package, through an import or
  // as `p::t` (IEEE 1800-2023 26.3), or of a class (`C::t`, 8.23), the class
  // and specialization the typedef names.
  void name_typedef_class(Type& type, const Scope& scope) const;
  // `type`, written with the name of the class typedef `alias`: its class,
  // and no actuals (Type::systemverilog_through_typedef).
  static void name_class_typedef(Type& type, const Type& alias);
  [[nodiscard]] static bool names_class_itself(
      const support::ScopedName& declaration,
      const support::ScopedName& written);
  // Gives each class typedef of a package (`typedef C#(item) t;`) actuals
  // that mean the same wherever the typedef is used: the classes and types
  // its names denote in the package (6.18, 8.25, 26.3).
  void resolve_declared_typedef_actuals();
  void declare_typedef(TypeAliasDeclaration& alias, Scope& scope);
  void resolve_typedef_actuals(
      TypeAliasDeclaration& alias, const Scope& scope, const DesignUnit* unit);
  [[nodiscard]] Scope compilation_unit_class_scope(
      const SystemVerilogClassDeclaration& declaration);
  [[nodiscard]] Scope unit_scope(const DesignUnit& unit);
  [[nodiscard]] Scope class_scope(
      Scope enclosing, const SystemVerilogClassDeclaration& declaration) const;

  void resolve_generate_body(
      GenerateBody& body, const Scope& inherited, const std::string& label);
  // Whether `member.rand_mode` or `member.constraint_mode` in a method names
  // a random property or constraint block of the object itself.
  [[nodiscard]] bool this_mode_member(
      std::string_view call, const Scope& scope) const;
  [[nodiscard]] const SystemVerilogClassDeclaration* find_class(
      std::string_view identity) const;
  // The class whose identity is `path`.
  [[nodiscard]] const SystemVerilogClassDeclaration* find_class(
      const support::ScopedName& path) const;
  // Whether a handle of class `from` may be assigned to one of class `to`;
  // true when the relation cannot be determined.
  [[nodiscard]] bool class_assignable(
      std::string_view from, std::string_view to) const;
  [[nodiscard]] const SystemVerilogClassDeclaration* find_base_class(
      const SystemVerilogClassDeclaration& declaration) const;
  // Reports a local or protected member used where it is not visible
  // (IEEE 1800-2017 8.18); returns whether it is visible.
  bool check_member_visibility(const PropertyMatch& match, const Scope& scope,
      std::string_view member, const SourceSpan& span);
  [[nodiscard]] bool has_specialization_dependent_base(
      std::string_view identity) const;
  // Whether `declaration`'s base is named by one of its own type
  // parameters (`class C #(type T) extends T`, IEEE 1800-2023 8.25).
  [[nodiscard]] static bool type_parameter_base(
      const SystemVerilogClassDeclaration& declaration);
  // Whether no class of `identity`'s chain before a base named by a type
  // parameter declares a property or method `name`, and there is such a
  // base: the member is the one each specialization's base declares
  // (8.25, 8.13).
  [[nodiscard]] bool dependent_member(
      std::string_view identity, std::string_view name) const;
  // Marks the call `expression` (operands: receiver, then the arguments as
  // written) as a call of the method `name` only a specialization decides
  // (support::ExpressionMarker::sv_dependent_method); resolves the
  // arguments in `scope`.
  void mark_dependent_method(
      Expression& expression, std::string_view name, const Scope& scope);
  // The statement form: `statement` calls the task or function `name` on
  // `receiver` (`this` in the class's body) with its written arguments, as
  // the task form of a known method (sv_task) is written.
  void mark_dependent_task(Statement& statement, std::string name,
      Expression receiver, const Scope& scope);
  [[nodiscard]] const Type* class_member_alias(
      const support::ScopedName& identity, const support::ScopedName& written,
      bool own, const SystemVerilogClassDeclaration** declaring = nullptr)
      const;
  // Whether the class `identity` is parameterized or nested in one that is:
  // what it declares depends on the specialization selected (IEEE 1800-2023
  // 8.23, 8.25).
  [[nodiscard]] bool specialized_scope(support::ScopedName identity) const;
  // Where the declaration a name denotes was found.
  enum class AliasOrigin { lexical, base_class, compilation_unit };
  // `origin` receives where the typedef or type parameter was found.
  [[nodiscard]] Type resolve_alias_type(Type type,
      support::ScopedName lexical, AliasOrigin* origin = nullptr) const;
  // The same where `scope` sees it, a typedef of a class (`C::t`) included.
  [[nodiscard]] Type resolve_alias_type(Type type, const Scope& scope) const;
  [[nodiscard]] const Type* denoted_typedef(
      const Type& type, const Scope& scope) const;
  [[nodiscard]] const Type* scoped_typedef(const support::ScopedName& name,
      const Scope& scope, support::ScopedName* declaring = nullptr) const;
  [[nodiscard]] const Type* scoped_structure_type(
      const support::ScopedName& name, const Scope& scope) const;
  // Whether `type` is a handle of a parameterized class or an array of them:
  // its actuals are names of the scope that writes them, so the type is
  // never moved to another scope.
  [[nodiscard]] bool names_specialization(const Type& type) const;
  // The actuals of the class's base: those written in its extends clause, or
  // of the typedef named there (`extends u_t`, IEEE 1800-2023 6.18, 8.13).
  [[nodiscard]] std::vector<SystemVerilogClassParameterActual>
  base_class_actuals(const SystemVerilogClassDeclaration& declaration) const;
  // The class typedef a package import makes visible by its simple name
  // (IEEE 1800-2023 26.3, 6.18); null when no import, or more than one,
  // supplies it.
  [[nodiscard]] const Type* imported_class_alias(
      std::string_view name, const Scope& scope) const;
  // The member of a packed structure type selected by name, following a
  // typedef visible from the compilation unit.
  [[nodiscard]] std::optional<Type> packed_member_type(
      const Type& type, std::string_view member) const;
  // The member of a structure or union type, by name.
  [[nodiscard]] const PackedMember* structure_member(
      const Type& type, std::string_view member) const;
  // The type of member `member` of a value of type `type` that is a
  // structure or union, its named type resolved in `scope` (IEEE 1800-2023
  // 7.2, 6.18), its own named structure type followed; none when `type`
  // is no structure this scope decides or has no such member.
  [[nodiscard]] std::optional<Type> structure_value_member_type(
      const Type& type, std::string_view member, const Scope& scope) const;
  // The class type of a structure or union member holding a class handle.
  [[nodiscard]] std::optional<Type> structure_member_class_type(
      const Type& type, std::string_view member, const Scope& scope) const;
  // A type actual named by a type name: the class it names, else the type as
  // it is written.
  [[nodiscard]] Type named_type_actual(
      Type retained, const Scope& scope) const;
  void resolve_class_owner_constants(
      Expression& expression, const Scope& scope, std::size_t depth);
  // Whether a scoped name was marked as a class constant (its result type
  // with it), is one whose member selects name no packed member, or is none.
  struct ClassConstantMark {
    enum class Kind { none, unselected, marked };
    Kind kind{Kind::none};
    std::optional<Type> type;
  };
  [[nodiscard]] ClassConstantMark mark_class_constant(
      Expression& expression, const Scope& scope, std::size_t depth);
  // A class constant at a module constant site (`C#(5)::b`, `P::C::n`,
  // `CFG::w`) names that member of the selected specialization; the
  // elaboration-time evaluator binds the selection's actuals.
  void resolve_class_scope_constants(
      Expression& expression, const Scope& scope, std::size_t depth = 0U);
  void resolve_module_constant(Expression& expression, const Scope& scope);
  void resolve_generate_constants(GenerateRegion& region, const Scope& scope);
  void resolve_range_constants(Type& type, const Scope& scope);
  // `parsed` carries the selection's actuals as the parser read them; it
  // applies when its spelling is `spelling`.
  // `name` is the selection's identifiers (`C`, `p::C`, `C::D`); `parsed`
  // is the last `#(...)` the parser read in it, linked to the earlier ones
  // (systemverilog_class_enclosing_selection), each named by the
  // identifiers before it (gate BE R5).
  [[nodiscard]] std::optional<ClassSelection> resolve_class_selection(
      const support::ScopedName& name, const Scope& scope,
      const Type* parsed = nullptr) const;
  // Whether a class scope prefix denotes a specialization: one with
  // actuals, the explicit default `C#()` or a typedef. The unadorned name
  // of a parameterized class names its members in the specialization the
  // code runs in instead (IEEE 1800-2023 8.25.1).
  [[nodiscard]] static bool selects_specialization(
      const support::ScopedName& name, const ClassSelection& selection);
  // The selection with the selected class's own actuals only.
  [[nodiscard]] std::optional<ClassSelection> resolve_own_class_selection(
      const support::ScopedName& name, const Scope& scope,
      const Type* parsed) const;
  [[nodiscard]] Type canonicalize_selected_type(
      Type type, const Scope& scope) const;
  // The type parameter of the enclosing class that `name` denotes where it
  // is used, by the innermost declaration of the name (IEEE 1800-2023 6.18,
  // 8.25, 26.3): procedural typedefs and block imports hide the class's
  // members, and a class typedef hides nothing of its own class's
  // parameters (the names cannot both be declared there). Null when the
  // name denotes something else.
  [[nodiscard]] const ParameterDeclaration* class_type_parameter_binding(
      std::string_view name, const Scope& scope) const;
  // Replaces `type`, when it is a typedef of a virtual interface type that
  // `scope` sees, by that type (6.18, 25.9).
  void name_virtual_interface(
      std::optional<Type>& type, const Scope& scope) const;
  // Whether `type` is decided by the specialization of the enclosing class
  // (8.25): one of its type parameters (`T`), a type selected through one
  // (`T::t`), or a typedef of either.
  [[nodiscard]] bool specialization_type(
      const Type& type, const Scope& scope) const;
  // `parsed`: the actuals are as the parser read them, so built-in type
  // keywords still need their predefined types.
  void normalize_selection_actuals(ClassSelection& selection,
      const Scope& scope, bool parsed = false) const;
  void resolve_instance_overrides(
      std::vector<Instance>& instances, const Scope& scope);
  [[nodiscard]] bool class_member_type(
      const Type& type, const Scope& scope) const;
  [[nodiscard]] std::optional<Type> visible_class_typedef(
      const support::ScopedName& name, const Scope& scope) const;
  // The method with its types canonical in `scope`; a parameterized
  // class's specialization types it in the semantic specializer.
  [[nodiscard]] SystemVerilogClassMethod canonical_selected_method(
      SystemVerilogClassMethod method,
      const SystemVerilogClassDeclaration& owner, const Scope& scope) const;
  [[nodiscard]] static std::string selected_uvm_type_identity(
      const ClassSelection& selection);
  [[nodiscard]] static std::string selected_uvm_intrinsic(
      const ClassSelection& selection,
      std::string_view method);
  // The class type a UVM registry selection (`uvm_component_registry#(T)`)
  // creates, with its own parameter actuals: the specialization the type
  // expression denotes (IEEE 1800-2023 8.25, 6.22.1). Null when the
  // selection is not a registry of a class.
  [[nodiscard]] static std::shared_ptr<const Type> selected_uvm_registry_type(
      const ClassSelection& selection);
  [[nodiscard]] std::vector<const SystemVerilogClassDeclaration*>
  resolve_class_name(const support::ScopedName& name, const Scope& scope) const;
  // Drops the std process member marker of `process::m` when a class of
  // that name declared by the design is visible in `scope`.
  void release_hidden_process_member(
      Expression& expression, const Scope& scope) const;
  // The std class `type` names, or none when a class the design declares or
  // imports under that bare name is visible in `scope`.
  [[nodiscard]] support::SystemVerilogStandardClass visible_standard_class(
      const Type& type, const Scope& scope) const;
  // The function a plain call `name(...)` names lexically from `scope`
  // (IEEE 1800-2023 23.9, 26.3): declared in an enclosing region (innermost
  // first), else explicitly imported, else declared by exactly one
  // wildcard-imported package. None when no lexical declaration is (the
  // upward hierarchical search of 23.8 is elaboration's) or it is
  // ambiguous.
  struct VisibleFunction {
    const FunctionDeclaration* function{};
    FunctionRegion region;
  };
  [[nodiscard]] std::optional<VisibleFunction> visible_function(
      std::string_view name, const Scope& scope) const;
  // The result type of `call` when it is a plain call of a function the
  // caller names lexically, with the scope its declared types resolve in.
  struct PlainCallResult {
    Type type;
    Scope scope;
  };
  [[nodiscard]] std::optional<PlainCallResult> plain_call_result(
      const Expression& call, const Scope& scope) const;
  // The structure or union type `type` is, by its members or its name
  // (6.18); null when it is none.
  [[nodiscard]] const Type* structure_type(
      const Type& type, const Scope& scope) const;
  // Whether the design declares or imports a subroutine `name` visible in
  // `scope`.
  [[nodiscard]] bool design_subroutine_visible(
      std::string_view name, const Scope& scope) const;
  // With a receiver (a handle the lookup selects through), a base named by
  // a type parameter ends the lookup: a member it would declare is
  // dependent (PropertyMatch::dependent), which each specialization binds
  // (8.25). Without one (a name in the class's own body), the lookup goes
  // on into the parameter's default.
  [[nodiscard]] PropertyMatch find_property(
      std::string_view identity, std::string_view name,
      const Type* receiver = nullptr) const;
  [[nodiscard]] ConstraintMatch find_constraint(
      std::string_view identity, std::string_view name) const;
  [[nodiscard]] bool can_access(
      SystemVerilogClassVisibility visibility,
      const SystemVerilogClassDeclaration& owner,
      const Scope& scope) const;
  static void retain_result_type(Expression& expression, const Type& type);
  [[nodiscard]] std::vector<MethodMatch> find_methods(
      std::string_view identity,
      std::string_view name,
      SystemVerilogClassMethodKind kind) const;
  [[nodiscard]] std::optional<Type> resolve_identifier(
      Expression& expression, const Scope& scope);
  [[nodiscard]] std::optional<MethodMatch> select_method(
      std::string_view identity,
      std::string_view name,
      SystemVerilogClassMethodKind kind,
      std::size_t actual_count,
      const SourceSpan& span);
  static void retain_call_profile(
      Expression& expression,
      const SystemVerilogClassMethod& method,
      bool has_receiver);
  static void retain_task_profile(
      Statement& statement,
      const SystemVerilogClassMethod& method,
      const SystemVerilogClassDeclaration* owner = nullptr,
      const Type* receiver_type = nullptr);
  [[nodiscard]] std::optional<Type> resolve_call(
      Expression& expression,
      const Scope& scope,
      const std::optional<std::string>& expected_class,
      SystemVerilogScalarKind expected_scalar);
  void resolve_scope_inline_constraints(
      Expression& expression, const Scope& scope);
  std::optional<Type> resolve_expression(
      Expression& expression,
      const Scope& scope,
      const std::optional<std::string>& expected_class = std::nullopt,
      SystemVerilogScalarKind expected_scalar =
          SystemVerilogScalarKind::None);
  std::optional<Type> resolve_typed_expression(
      Expression& expression,
      const Scope& scope,
      const Type& expected);
  void resolve_task_call(Statement& statement, const Scope& scope);
  // A covergroup of an object's class (IEEE 1800-2023 19.4), or its coverage
  // declaration item - 1: the selections that are its handle and the object.
  struct ClassCovergroupItem {
    Expression handle;
    Expression object;
    const SystemVerilogCovergroupDeclaration* covergroup{};
    std::uint32_t item{};
  };
  struct ClassCovergroupOption {
    Expression handle;
    std::uint32_t item{};
    SystemVerilogCoverageOption option{};
  };
  struct Selection {
    Expression object;
    std::string member;
    // The member is named alone: the object is the one a method runs in.
    bool implicit{};
  };
  [[nodiscard]] static std::optional<Selection> written_selection(
      const Expression& expression);
  [[nodiscard]] static std::optional<Selection> member_selection(
      const Expression& expression, const Scope& scope);
  [[nodiscard]] std::optional<ClassCovergroupItem> class_covergroup_item(
      const Expression& receiver, const Scope& scope);
  [[nodiscard]] std::optional<ClassCovergroupOption> class_covergroup_option(
      const Expression& expression, const Scope& scope);
  [[nodiscard]] std::optional<std::pair<Expression, std::string>>
  class_covergroup_call(const Expression& receiver, std::string_view name,
      const Scope& scope);
  // Makes the call `.m(...)` of `o.cg` or `o.cg.c` the call of the method of
  // the class that is it (class_covergroup_call); any other call is kept.
  void name_class_covergroup_method(Expression& call, const Scope& scope);
  // The same for a type's `C::cg::get_coverage()`.
  void name_class_covergroup_type_method(
      Expression& call, const Scope& scope);
  void resolve_member_sensitivity(
      Sensitivity& sensitivity, const Scope& scope);
  // As resolve_member_sensitivity, for a property of a class object or a
  // static property.
  void resolve_class_member_sensitivity(
      Sensitivity& sensitivity, const Scope& scope);
  // The type of the package variable or signal of a class type that the
  // name `p::g`, or a simple name an import makes visible, denotes.
  [[nodiscard]] std::optional<Type> package_class_object(
      const Expression& name, const Scope& scope);
  void resolve_statement(
      Statement& statement,
      const Scope& inherited_scope,
      const std::optional<std::string>& return_class,
      SystemVerilogScalarKind return_scalar =
          SystemVerilogScalarKind::None);
  // resolve_statement's own work, out of its recursive frame: the scope of
  // the statement's declarations, the statement before its loop updates
  // (false when it was rewritten and is done), and the rest before its
  // child statements.
  std::unique_ptr<Scope> declare_statement_scope(
      Statement& statement, const Scope& inherited_scope);
  bool resolve_statement_head(
      Statement& statement,
      const Scope& scope,
      const std::optional<std::string>& return_class,
      SystemVerilogScalarKind return_scalar);
  void resolve_statement_tail(Statement& statement, const Scope& scope);
  void resolve_function(FunctionDeclaration& function, Scope scope);
  void resolve_task(TaskDeclaration& task, Scope scope);
  void resolve_class(
      SystemVerilogClassDeclaration& declaration, const Scope& enclosing);

  ParsedDesign& design_;
  std::vector<Diagnostic>& diagnostics_;
  std::map<std::string, SystemVerilogClassDeclaration*, std::less<>> classes_;
  std::map<std::string, const DesignUnit*, std::less<>> class_units_;
  // By identity: the classes, and each unit's, package's and class's
  // typedefs (gate BE R5: keyed by identifiers).
  std::map<support::ScopedName, SystemVerilogClassDeclaration*>
      classes_by_path_;
  std::map<support::ScopedName, const Type*> class_aliases_;
  // The typedefs with unpacked dimensions in class_aliases_, by their own
  // identifier: a compilation-unit typedef found by name alone.
  std::map<std::string, std::vector<const Type*>, std::less<>>
      container_aliases_by_name_;
  // The classes of a compilation-unit scope ($unit, IEEE 1800-2023
  // 3.12.1) and the classes nested in them.
  std::set<const SystemVerilogClassDeclaration*> compilation_unit_classes_;
  // The typedefs of the compilation-unit packages by library and name.
  std::map<std::pair<std::string, std::string>, std::vector<const Type*>>
      compilation_unit_aliases_;
  // The value name a name the parser read as a type stands for (`C#(5)::p`,
  // IEEE 1800-2023 8.25.1), when it is a value parameter or local parameter
  // of the class it names.
  [[nodiscard]] std::optional<Expression> class_value_name(const Type& named,
      const SourceSpan& span, const Scope& scope) const;
  [[nodiscard]] static Expression type_name_as_value(
      const Type& named, const SourceSpan& span);
  // Records the typedef `path` in class_aliases_ (and, with unpacked
  // dimensions, in container_aliases_by_name_).
  void add_class_alias(support::ScopedName path, const Type& type);
  // The array typedef `named_type` names from `lexical`, walking outward,
  // then the unique compilation-unit typedef of that name.
  [[nodiscard]] const Type* container_alias(
      support::ScopedName lexical, const support::ScopedName& named_type) const;
  std::map<std::string, SystemVerilogClassMethod*, std::less<>> methods_;
  std::map<std::string, SystemVerilogClassDeclaration*, std::less<>>
      method_owners_;
  // SystemVerilog packages by (library, name); null when two are.
  std::map<std::pair<std::string, std::string>, const DesignUnit*, std::less<>>
      packages_;
  // Each region's functions by name, indexed on its first lookup; null
  // when the region declares two definitions of the name.
  mutable std::map<const std::vector<FunctionDeclaration>*,
      std::map<std::string, const FunctionDeclaration*, std::less<>>>
      function_region_index_;
};

} // namespace fsim::frontend::class_resolution_detail

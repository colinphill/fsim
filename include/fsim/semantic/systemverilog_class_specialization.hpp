// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/systemverilog_type_descriptor.hpp"

#include <cstddef>
#include <functional>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::semantic {
class SpecializedHirUnit;
}

namespace fsim::semantic::sv {

enum class ClassSpecializationErrorKind : std::uint8_t {
    duplicate_declaration,
    unknown_declaration,
    forward_declaration,
    inheritance_cycle,
    unknown_parameter,
    duplicate_parameter,
    mixed_parameter_style,
    missing_parameter,
    incompatible_actual,
    unresolved_constant,
    unresolved_member,
    incompatible_relation,
    ambiguous_interface,
    unsupported_parameterized_class_handle,
    layout_overflow,
    // A value parameter's actual, or its default, does not fold to a
    // constant (IEEE 1800-2023 8.25, 6.20.2).
    nonconstant_actual,
    nonconstant_default,
    // A property's specialized type has no finite layout.
    infinite_layout,
    // The virtual-method slot numbers are exhausted.
    slot_overflow,
};

struct ClassSpecializationError {
    ClassSpecializationErrorKind kind {
        ClassSpecializationErrorKind::unresolved_member
    };
    std::string declaration_identity;
    SourceSpanId source;
    std::string message;

    friend bool operator==(const ClassSpecializationError&,
        const ClassSpecializationError&) = default;
};

/// One explicit root-specialization request. Empty requests cause each
/// concrete class to be materialized with its defaults. Relation actuals are
/// always taken directly from the owning class HIR.
struct ClassSpecializationRequest {
    std::string declaration_identity;
    std::vector<ActualAssociation> actuals;
    SourceSpanId source;
};

/// The type of an integral value and its 64-bit pattern; no pattern for a
/// value with x or z bits or one that needs more than 64 bits.
struct ClassIntegralValue {
    std::optional<std::int64_t> value;
    std::uint32_t width { };
    bool signed_value { };
};

/// The integral value in a parameter's canonical identity (`value{...}`);
/// none for a value of another kind. Its width and sign are the parameter's
/// only when that takes the type of its value (6.20.2).
[[nodiscard]] std::optional<ClassIntegralValue> class_identity_integral(
    std::string_view canonical_identity);

/// How a constraint reads the value of a parameter that takes the type of its
/// value (6.20.2). The solver computes an operator in the width of its
/// operands, not in that of the expression around it (11.6.1), extends each
/// operand by its own sign (against 11.8.2), and holds a constant in one
/// 64-bit word. So a narrow value is read at 32 bits, where `~U` compared with
/// an int is right, and a negative one as its bits, which is right in an
/// unsigned expression and not in a signed one.
[[nodiscard]] ClassIntegralValue solver_constant(ClassIntegralValue value);

struct SpecializedClassParameter {
    DeclarationId declaration;
    std::string name;
    bool type_parameter { };
    std::string display_identity;
    std::string canonical_identity;
    std::optional<ExpressionId> expression;
    // The pool literal `expression` names, as kind and canonical text, when
    // the parameter is bound to one (Hir::intern_constant). The pool's ids are
    // valid in the producing process only: a saved specialization keeps this
    // constant, and loading interns it again (reintern_class_constants).
    ExpressionKind constant_kind { ExpressionKind::invalid };
    std::string constant_text;
    // The value of a value parameter, when it is a known integral one.
    std::optional<ClassIntegralValue> integral;
    // The instantiating specialization's parameters and localparams that
    // `expression` reads (`Cls #(PMINUS1 + 1)` in a parameterized class).
    std::vector<std::pair<DeclarationId, ExpressionId>> context_bindings;
    std::optional<TypeReference> type;
    SourceSpanId source;
    OriginId origin;
};

struct SpecializedClassRelation {
    std::string declaration_identity;
    std::string specialization_identity;
    SourceSpanId source;
    OriginId origin;
};

struct SpecializedClassProperty {
    DeclarationId declaration;
    std::string name;
    std::string canonical_identity;
    std::string owner_identity;
    // The specialization of the class that declares the property, which
    // gives its type (IEEE 1800-2023 8.25); kept by every derived
    // specialization that inherits it.
    std::string owner_specialization;
    TypeReference type;
    std::optional<ExpressionId> initializer;
    std::size_t bit_offset { };
    std::size_t bit_width { };
    ClassVisibility visibility { ClassVisibility::public_access };
    ClassRandomKind random_kind { ClassRandomKind::none };
    bool static_storage { };
    bool constant { };
    bool parameter { };
    SourceSpanId source;
    OriginId origin;
    std::vector<std::uint64_t> enumeration_domain { };
    // The property's role in the governed UVM library
    // (ClassProperty::uvm_role).
    support::UvmRole uvm_role { };
};

/// How a kept foreach statement of a method body iterates each position in
/// the specialization (the foreach plan, IEEE 1800-2023 12.7.3): the class
/// body executor iterates from it.
struct SpecializedForeachPlan {
    StatementId statement;
    std::vector<SystemVerilogForeachForm> positions;
};

struct SpecializedClassMethod {
    DeclarationId declaration;
    std::string name;
    std::string canonical_identity;
    std::string owner_identity;
    std::string declared_profile_identity;
    std::string callable_identity;
    ClassMethodKind kind { ClassMethodKind::function };
    ClassVisibility visibility { ClassVisibility::public_access };
    std::optional<std::uint32_t> virtual_slot;
    std::optional<TypeReference> return_type;
    std::vector<DeclarationId> formals;
    std::vector<TypeReference> formal_types;
    std::vector<DeclarationId> local_declarations;
    std::vector<StatementId> statements;
    // The plan of each foreach statement of the body, by statement id.
    std::vector<SpecializedForeachPlan> foreach_plans;
    bool static_method { };
    bool virtual_method { };
    bool pure { };
    bool final_method { };
    bool external { };
    bool defined { true };
    // The method's role in the governed UVM library (ClassMethod::uvm_role).
    support::UvmRole uvm_role { };
    SourceSpanId source;
    OriginId origin;
};

struct SpecializedClassConstraint {
    std::string name;
    std::string selected_identity;
    bool mode_enabled { true };
    SourceSpanId source;
    OriginId origin;
};

struct SpecializedClassCovergroup {
    std::string canonical_identity;
    std::string runtime_identity_prefix;
    SourceSpanId source;
    OriginId origin;
};

/// Parser-independent, in-memory specialization of one compiled class. Every
/// executable body and member remains referenced by its existing HIR ID.
struct ClassSpecialization {
    ScopeId declaration_scope;
    std::string declaration_identity;
    // The class's own identifier (ClassDeclaration::name): readers never
    // split declaration_identity (gate BE R5).
    std::string name;
    std::string specialization_identity;
    std::vector<SpecializedClassParameter> parameters;
    std::optional<SpecializedClassRelation> base;
    std::vector<SpecializedClassRelation> interfaces;
    std::vector<SpecializedClassProperty> properties;
    std::vector<SpecializedClassMethod> methods;
    std::vector<SpecializedClassConstraint> constraints;
    std::vector<SpecializedClassCovergroup> covergroups;
    std::vector<std::string> source_dependencies;
    std::size_t instance_bit_width { };
    std::size_t static_property_count { };
    // Every parameter takes its default: the specialization a bare class
    // name denotes.
    bool default_specialization { };
    // The loop-generate iteration this specialization belongs to, as
    // (genvar, value) pairs outermost first. A class declared in a generate
    // block is a distinct type in each generated scope (IEEE 1800-2017
    // 27.4, 8.2), whose members see that scope's genvar values.
    std::vector<std::pair<std::string, std::string>> generate_environment;
    // The declaration's role in the governed UVM library
    // (ClassDeclaration::uvm_role).
    support::UvmRole uvm_role { };
    SourceSpanId source;
    OriginId origin;
};

/// The generate_environment entry naming the instance of the module,
/// interface or program that declares a class: each instance has a class of
/// its own (IEEE 1800-2023 6.22, 8.25). Its value is the instance path.
inline constexpr std::string_view class_instance_environment { "$instance" };

/// Whether `specialization` has static properties of its own rather than
/// the bare declaration's: a parameterized class, or the class of one
/// generated scope or design element instance (IEEE 1800-2023 6.22, 8.25).
[[nodiscard]] inline bool has_own_static_storage(
    const ClassSpecialization& specialization) noexcept
{
    return !specialization.parameters.empty()
        || !specialization.generate_environment.empty();
}

/// The specialization a generated one (`C<...>#gen{...}`, the class of a
/// generated scope or design element instance) is made from, whose member
/// bindings it shares; `specialization_identity` itself when it is not
/// generated (IEEE 1800-2023 6.22, 27.4).
[[nodiscard]] std::string_view generated_specialization_source(
    std::string_view specialization_identity);

/// One class declaration's constraints with every name bound in each
/// specialization deriving the class (IEEE 1800-2023 18.5, 8.13):
/// ConstraintExpression::bindings, and the rewrites the bindings decide (an
/// array's `size` call, a union member's part-select).
struct ClassConstraintBindings {
    // The declaration's position in Hir::classes().
    std::size_t class_position { };
    std::vector<ClassConstraint> constraints;
};

struct ClassSpecializationResult {
    std::vector<ClassSpecialization> specializations;
    std::vector<ClassSpecializationError> errors;
    // The specialization a declaration's parameterized class type selects
    // (`Box#(7) a;`), by declaration.
    std::vector<std::pair<DeclarationId, std::string>>
        declaration_specializations;
    // The specialization a static member selection's class names
    // (`Box#(7)::f()`), by expression.
    std::vector<std::pair<ExpressionId, std::string>>
        expression_specializations;
    // specialize_classes_binding_constraints: each class with constraints.
    std::vector<ClassConstraintBindings> constraint_bindings;

    [[nodiscard]] bool ok() const noexcept { return errors.empty(); }
    [[nodiscard]] const ClassSpecialization* find(
        const std::string_view specialization_identity) const noexcept
    {
        for (const auto& specialization : specializations) {
            if (specialization.specialization_identity
                == specialization_identity) {
                return &specialization;
            }
        }
        return nullptr;
    }
};

/// Dense number of one specialization in a ClassSpecializationIndex.
using ClassSpecializationId = std::uint32_t;

/// The value of one class-type actual in the design element instance being
/// lowered, folded there (`C #(N) c;` in a module with parameter `N`, IEEE
/// 1800-2023 8.25, 23.2.2). `logic` marks a four-state value, whose `text` is
/// a based literal (`4'b10x1`), `string` a string value, whose `text` is its
/// decoded bytes, `real` a real value, whose `text` is a decimal that reads
/// back as the same double (IEEE 1800-2023 6.12); otherwise `text` is the
/// decimal integer. The
/// specialization binds the class parameter to a literal the design's pool
/// holds for the value (Hir::intern_constant), so the binding reads the same
/// in every unit.
///
/// A type actual written as a dependent name (`E #(V::t)`, V a type
/// parameter of the instance bound to a class, IEEE 1800-2023 8.25.1) has
/// `type` instead of a value: the type the name denotes in the instance
/// (CompiledDesignResolver::systemverilog_dependent_type, resolved in the
/// unit the class's actuals derive), `scope_class` the class type V denotes
/// there and `scoped_typedef` the typedef selected from it. The
/// specialization binds the parameter to the typedef of the specialization
/// of `scope_class`: a typedef that renames a type under the canonical
/// identity that type gets when the typedef is selected through a class type
/// parameter (`C #(type X) ... E #(X::t)`); a structure or union the class
/// declares, a type of that specialization (8.25), under an identity naming
/// the specialization.
struct ClassInstanceActual {
    ExpressionId expression;
    bool logic { };
    bool string { };
    bool real { };
    std::string text;
    std::optional<TypeReference> type { };
    std::optional<TypeReference> scope_class { };
    TypeId scoped_typedef { };
    std::optional<ClassIntegralValue> integral { };
    /// Whether the parameter has the type of its value (6.20.2), which its
    /// identity then names too.
    bool untyped { };
    /// The value as it is shown; `text` when empty.
    std::string display { };
};

/// The value the name or constant expression `expression` of a design element
/// has in the instance `unit`, for a parameter of type `declared` converted to
/// it (IEEE 1800-2023 6.20.2, 10.8); none where it does not fold there.
[[nodiscard]] std::optional<ClassInstanceActual> class_instance_value(
    const SpecializedHirUnit& unit, ExpressionId expression,
    const TypeReference* declared);

/// class_instance_value in the scope of a class of `unit` whose parameters
/// `actuals` binds (IEEE 1800-2023 8.25).
[[nodiscard]] std::optional<ClassInstanceActual> class_scope_value(
    const SpecializedHirUnit& unit, ExpressionId expression,
    std::span<const SpecializedHirActualIdentity> actuals,
    const TypeReference* declared);

/// The typed constant evaluator, which elaboration provides: the integral or
/// real value of an expression, converted to `declared` when given.
using SystemVerilogTypedConstant = std::optional<ClassInstanceActual> (*)(
    const SpecializedHirUnit& unit, ExpressionId expression,
    const TypeReference* declared);
void set_systemverilog_typed_constant(
    SystemVerilogTypedConstant evaluator) noexcept;

/// The actuals of the class-handle type `type` (nested class-type actuals
/// included) that read parameters of the design element instance `unit`, by
/// their expression alone (the specializer asks class_values_in for the
/// value, in the type of the parameter), and its type actuals named through a
/// type parameter of the instance (ClassInstanceActual::type). Empty when no
/// actual reads one.
[[nodiscard]] std::vector<ClassInstanceActual> class_instance_actuals(
    const SpecializedHirUnit& unit, const TypeReference& type);

/// `specializations` as they are saved: ids of pooled constants removed
/// (the constant itself stays in each parameter), since such an id is valid
/// only in the process that interned it.
[[nodiscard]] std::vector<ClassSpecialization> portable_class_specializations(
    std::span<const ClassSpecialization> specializations);

/// Intern again the constants the saved parameters hold, giving each its id
/// in `hir`'s pool of this process.
void reintern_class_constants(
    std::span<ClassSpecialization> specializations, const Hir& hir);

class ClassSpecializationIndex;

/// Makes one compiled design of the records a loaded design keeps apart.
using WholeDesign = std::function<CompiledDesign()>;

/// The value a constant expression of a design element has in the instance
/// whose code is elaborated (class_scope_value there), the parameters of the
/// class that reads it bound to the actuals.
using ClassInstanceValue
    = std::function<std::optional<ClassInstanceActual>(ExpressionId,
        std::span<const SpecializedHirActualIdentity>,
        const TypeReference* declared)>;

/// The values instance `unit`, which outlives the result, gives the constants
/// its classes read (IEEE 1800-2023 23.10); with a class's identity, empty when
/// `unit` does not declare it.
[[nodiscard]] ClassInstanceValue class_values_in(
    const SpecializedHirUnit& unit);
[[nodiscard]] ClassInstanceValue class_values_in(
    const SpecializedHirUnit& unit, std::string_view declaration_identity);

/// The specialization class type `named` names in the design element instance
/// `unit` (IEEE 1800-2023 6.18, 8.25, 23.10), its names read in running
/// specialization `context`. Without `or_running`, none for a type that
/// depends neither on the instance nor on a class it is selected from.
[[nodiscard]] std::optional<ClassSpecializationId> specialize_in_instance(
    ClassSpecializationIndex& index, const SpecializedHirUnit& unit,
    const TypeReference& named, std::optional<ClassSpecializationId> context,
    SourceSpanId source, bool or_running);

/// Where a write on an analysis imp of the governed UVM library goes: its
/// write calls `m_imp.write(t)` (IEEE 1800.2-2020 12.2.10.2.2), with m_imp
/// of the imp's IMP type, so the method is the one that member selection
/// resolves to in the class the specialization binds IMP to (IEEE 1800-2023
/// 8.25, 8.20: an override in a class derived from IMP's runs only when the
/// resolved method is virtual).
struct AnalysisImpDelivery {
    /// The imp's implementing-object property (`m_imp`).
    std::string target_property;
    /// The method `m_imp.write` resolves to, as the IMP class sees it.
    DeclarationId declaration;
    std::string method_identity;
    std::string owner_identity;
    /// The specialization of the IMP class.
    ClassSpecializationId implementing { };
    bool virtual_method { };
};

/// One design's class specializations, computed once, with the lookups
/// lowering needs: by identity, by declaration or static selection, the
/// base chain and the derived set.
class ClassSpecializationIndex final {
public:
    /// Specialize the classes of a compiled design, which must outlive the
    /// index: it materializes further specializations on demand.
    explicit ClassSpecializationIndex(const CompiledDesign& design);
    /// As above for a loaded design, which keeps the records apart.
    ClassSpecializationIndex(
        const Model& semantics, const Hir& hir, WholeDesign whole);
    explicit ClassSpecializationIndex(ClassSpecializationResult result);
    ~ClassSpecializationIndex();
    ClassSpecializationIndex(const ClassSpecializationIndex&) = delete;
    ClassSpecializationIndex& operator=(
        const ClassSpecializationIndex&) = delete;

    [[nodiscard]] const ClassSpecializationResult& result() const noexcept;
    [[nodiscard]] std::size_t size() const noexcept
    {
        return result().specializations.size();
    }
    /// References are invalidated by specialize().
    [[nodiscard]] const ClassSpecialization& at(
        ClassSpecializationId id) const
    {
        return result().specializations.at(id);
    }
    /// The specialization a class-handle type names, its actuals evaluated
    /// in the parameter environment of specialization `context` (none:
    /// constant actuals only); materialized when new.
    /// `instance_actuals` give the values of the actuals that read the
    /// parameters of the instantiating design element, in that instance;
    /// `instance_value` the value there of any name of that design element
    /// the class's own declarations read.
    [[nodiscard]] std::optional<ClassSpecializationId> specialize(
        const TypeReference& type,
        std::optional<ClassSpecializationId> context,
        SourceSpanId source = { },
        std::span<const ClassInstanceActual> instance_actuals = { },
        const ClassInstanceValue& instance_value = { });
    [[nodiscard]] std::optional<ClassSpecializationId> find(
        std::string_view specialization_identity) const;
    /// The specialization a bare class name denotes.
    [[nodiscard]] std::optional<ClassSpecializationId> default_for(
        std::string_view declaration_identity) const;
    /// The specialization a parameterized class type of a declaration
    /// selects (`Box#(7) a;`).
    [[nodiscard]] std::optional<ClassSpecializationId> for_declaration(
        DeclarationId declaration) const;
    /// The specialization a static member selection names
    /// (`Box#(7)::f()`).
    [[nodiscard]] std::optional<ClassSpecializationId> for_expression(
        ExpressionId expression) const;
    /// The names whose values distinguish the classes of a class
    /// declaration: class_instance_environment for a class declared in a
    /// module, interface or program, then the genvars of the loop generates
    /// enclosing it, outermost first; empty for a class of a package or
    /// compilation unit outside every loop generate.
    [[nodiscard]] std::span<const std::string> generate_iterators(
        std::string_view declaration_identity) const;
    /// The class of the generated scope or design element instance
    /// `environment` names (the genvar values and instance path of the scope
    /// in which the class is used), made from `base_specialization` (the
    /// default specialization when empty); none when the class is not
    /// scope-specific or the environment lacks one of its names, or it reads
    /// parameters of the design element that declares it and `instance` is no
    /// unit of that. Materialized when new.
    [[nodiscard]] std::optional<ClassSpecializationId> specialize_generated(
        std::string_view declaration_identity,
        std::span<const std::pair<std::string, std::string>> environment,
        std::string_view base_specialization = { },
        const SpecializedHirUnit* instance = nullptr);
    /// The specialization an identity made by specialize_generated names,
    /// rebuilt from the identity alone (a loaded design names it).
    [[nodiscard]] std::optional<ClassSpecializationId>
    specialize_generated_identity(std::string_view specialization_identity);
    /// Whether a saved design carries `id`: the values an instance gives its
    /// parameters are not the analysed design's, so the run cannot make it,
    /// nor the class of an instance or generated scope made from it, again.
    [[nodiscard]] bool made_in_elaboration(ClassSpecializationId id) const;
    /// Every iteration-specific specialization of a declaration.
    [[nodiscard]] std::vector<ClassSpecializationId> generated_specializations(
        std::string_view declaration_identity) const;
    /// Whether `id` runs under bindings of its own (class parameters or a
    /// generate iteration) rather than the bare declaration's.
    [[nodiscard]] bool bound(ClassSpecializationId id) const;
    /// Whether `id` or a class of its base chain has parameters (IEEE
    /// 1800-2023 8.25, 8.13): its members run in a class unit whose actual
    /// identities bind them (unit_actual_identities).
    [[nodiscard]] bool parameterized(ClassSpecializationId id) const;
    /// The actual identity a class unit gives value parameter `parameter`,
    /// the one a module parameter of that value gets (svconst-v3, which
    /// elaboration encodes); none keeps the parameter's canonical identity,
    /// which no evaluator decodes, beside its actual expression.
    using ParameterIdentity = std::function<std::optional<std::string>(
        const SpecializedClassParameter& parameter)>;
    /// The actuals of the class unit of `id` (gate BD2 K4): for `id` and
    /// then each base, its parameters, then the formals of the
    /// instantiating context its parameters' actuals read
    /// (context_bindings); a formal bound twice keeps its first actual. A
    /// type parameter binds its type; a value parameter its actual
    /// expression, with the identity `value` gives it. A class localparam
    /// has none: the unit evaluates its initializer, which reads the
    /// parameters (8.25). Empty unless parameterized(id).
    [[nodiscard]] std::vector<SpecializedHirActualIdentity>
    unit_actual_identities(ClassSpecializationId id,
        const ParameterIdentity& value = { }) const;
    [[nodiscard]] std::optional<ClassSpecializationId> base(
        ClassSpecializationId id) const;
    /// The specialization in `id`'s base chain (itself included) whose
    /// class is `declaration_identity`.
    [[nodiscard]] std::optional<ClassSpecializationId> ancestor(
        ClassSpecializationId id,
        std::string_view declaration_identity) const;
    /// Every specialization that derives from `id`, directly or not.
    [[nodiscard]] std::span<const ClassSpecializationId> derived(
        ClassSpecializationId id) const;
    /// The method `declaration` as specialization `id` sees it, inherited
    /// entries included.
    [[nodiscard]] const SpecializedClassMethod* method(
        ClassSpecializationId id, DeclarationId declaration) const;
    /// The property `declaration` as specialization `id` holds it,
    /// inherited entries included.
    [[nodiscard]] const SpecializedClassProperty* property(
        ClassSpecializationId id, DeclarationId declaration) const;
    /// The method a write on `id`, a specialization of the library's
    /// analysis imp (support::UvmRole::analysis_imp), delivers to; none for
    /// another class, or when the IMP actual declares no such method.
    /// Resolved once per specialization (the IMP class is materialized
    /// when new).
    [[nodiscard]] std::optional<AnalysisImpDelivery> analysis_imp_delivery(
        ClassSpecializationId id);

private:
    struct Live;
    void index_from(std::size_t first);
    // Verify mode: the lookup maps equal a fresh index_from (gate BD2 K6).
    void verify_built();

    std::unique_ptr<Live> live_;
    // How many specializations the analysed design alone makes.
    std::size_t analysed_ { };
    ClassSpecializationResult frozen_;
    std::map<std::string, ClassSpecializationId, std::less<>> by_identity_;
    std::map<std::string, ClassSpecializationId, std::less<>> defaults_;
    std::map<DeclarationId, ClassSpecializationId> declarations_;
    std::map<ExpressionId, ClassSpecializationId> expressions_;
    std::vector<std::optional<ClassSpecializationId>> bases_;
    std::vector<std::vector<ClassSpecializationId>> derived_;
    // The position of each property in its specialization's properties.
    std::map<std::pair<ClassSpecializationId, DeclarationId>, std::size_t>
        properties_;
    std::map<ClassSpecializationId, std::optional<AnalysisImpDelivery>>
        analysis_imp_deliveries_;
};

/// Materialize default and explicitly requested SystemVerilog class
/// specializations exclusively from a compiled design. Results and errors are
/// canonicalized independently of request and HIR storage order.
[[nodiscard]] ClassSpecializationResult specialize_classes(
    const CompiledDesign& design,
    std::span<const ClassSpecializationRequest> requests = { });

/// specialize_classes for a loaded design, which keeps the records apart.
[[nodiscard]] ClassSpecializationResult specialize_classes(
    const Model& semantics, const Hir& hir, WholeDesign whole);

/// specialize_classes(design) that also binds the names of every class
/// constraint in each specialization deriving its class
/// (ClassSpecializationResult::constraint_bindings): a property, a member
/// reached through it, a class parameter's value, a foreach iterator, a
/// method, and else what scope lookup from the class finds (IEEE 1800-2023
/// 18.5, 8.13, 8.25, 23.9, 26.3).
[[nodiscard]] ClassSpecializationResult specialize_classes_binding_constraints(
    const CompiledDesign& design);

} // namespace fsim::semantic::sv

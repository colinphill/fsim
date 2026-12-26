// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/shared_cache_lock.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace fsim::semantic {

namespace detail {

/// Convert one nonnegative VHDL real physical magnitude to its rounded
/// primary-unit integer value using exact decimal arithmetic.
[[nodiscard]] std::optional<std::uint64_t> decimal_physical_magnitude(
    std::string_view text, std::uint64_t scale);

/// Overload selections of VHDL operators in constant evaluation, by
/// expression, for one specialization (defined with the evaluator).
struct VhdlOperatorSelectionMemo;

/// Resolutions and constant values of one specialization that read only the
/// compiled design and its overlay (src/semantic/resolution_memo.hpp).
struct ResolutionMemo;

/// The units one specialization derives for the class parameter actuals
/// of class scopes (SpecializedHirUnit::with_class_scope_actuals).
struct ClassScopeUnits;

} // namespace detail

/// A fully known VHDL packed vector produced by bounded constant evaluation.
/// `bits` are ordered from the left bound through the right bound.
/// An array value of BIT or STD_ULOGIC elements and its index range: the
/// bounds alone tell no direction of a value of one element or none.
struct SpecializedHirVhdlPackedValue {
    std::string bits;
    std::int64_t left_bound { };
    std::int64_t right_bound { };
    bool descending { };

    friend bool operator==(const SpecializedHirVhdlPackedValue&,
        const SpecializedHirVhdlPackedValue&) = default;
};

/// A statically evaluated record value whose elements are all integer or
/// enumeration scalars, in element declaration order.
struct SpecializedHirVhdlRecordValue {
    TypeId record_type;
    std::vector<std::int64_t> elements;

    friend bool operator==(const SpecializedHirVhdlRecordValue&,
        const SpecializedHirVhdlRecordValue&) = default;
};

/// A bounded, statically evaluated one-dimensional array whose element type
/// is the predefined VHDL BOOLEAN type. The array and element identities are
/// retained separately from the values so a Boolean array cannot be
/// reinterpreted as a packed logic vector or as another nominal array type.
struct SpecializedHirVhdlBooleanArrayValue {
    TypeId array_type;
    TypeId element_type;
    std::int64_t left_bound { };
    std::int64_t right_bound { };
    bool descending { };
    bool null_range { };
    std::vector<std::uint8_t> elements;

    friend bool operator==(const SpecializedHirVhdlBooleanArrayValue&,
        const SpecializedHirVhdlBooleanArrayValue&) = default;
};

// What an actual's canonical identity encodes, recorded where the identity
// is produced so that no consumer reads it back from the identity's text
// (owner 12-06, REPLAN R1): a resolved constant value (VHDL scalar, real,
// composite or Boolean-array constant; SystemVerilog constant, scalar or
// string), a complete SystemVerilog type, or anything else (an expression,
// declaration, callable, package or partial identity). `unclassified`
// marks a producer that records no form for an identity that may encode a
// value or type (it then shares no template entry); verify mode accepts it
// and rejects an `other` the identity's encoding contradicts.
enum class SpecializedHirActualForm : std::uint8_t {
    other,
    value,
    type,
    unclassified,
    // A VHDL scalar generic whose value a process template's lowering
    // defers to run time (REPLAN R5 S3, class specializations only): the
    // actual holds no value (empty identity, no expression, no value
    // fields), so no evaluator folds it; each instance loads its own value.
    // Never in a specialization that elaborates declarations, never saved.
    run_time,
};

struct SpecializedHirActualIdentity {
    DeclarationId declaration;
    std::string identity;
    // Non-owning semantic target retained for callable and package actuals.
    // It is deliberately separate from identity: cache keys remain based on
    // the canonical identity while direct HIR lowering can follow the bound
    // declaration without reconstructing it from syntax or parsing strings.
    std::optional<DeclarationId> actual_declaration { };
    // Some actuals, including constrained VHDL types and wide SystemVerilog
    // constants, cannot be executed from their canonical identity alone.
    // Retain the non-owning compiled-HIR expression for specialization and
    // lowering without decoding the cache-key identity.
    std::optional<ExpressionId> actual_expression { };
    // Type actuals remain HIR records, not identity strings. Keeping the
    // selected type beside the deterministic cache-key component lets
    // specialization resolve declaration layouts without reparsing either
    // source spelling or the identity serialization.
    std::optional<sv::TypeReference> systemverilog_type { };
    std::optional<vhdl::SubtypeIndication> vhdl_type { };
    // Retain the association-owned span so legality checks can distinguish
    // constraints written on this actual from constraints inherited through
    // its named subtype. This is non-owning compiled-HIR provenance.
    SourceSpanId source { };
    // A transient, subtype-checked packed VHDL value for this formal. It is
    // not part of `identity` or the specialization cache key; it lets the
    // target unit evaluate lexical references to packed generic actuals
    // without re-evaluating a parent expression in the child's context.
    std::optional<SpecializedHirVhdlPackedValue> vhdl_packed_value { };
    // A typed Boolean array actual is kept as Boolean elements with its
    // nominal array identity and bounds. It is not encoded as packed bits.
    std::optional<SpecializedHirVhdlBooleanArrayValue>
        vhdl_boolean_array_value { };
    // A record actual of scalar elements, evaluated in the parent so the
    // target unit can select its elements (IEEE 1076-2008 6.5.6.2, 8.3).
    std::optional<SpecializedHirVhdlRecordValue> vhdl_record_value { };
    // A composite actual that is globally but not locally static, evaluated
    // when the parent region was elaborated (IEEE 1076-2008 14.4.2.1): its
    // bits, leftmost first. The target unit reads the generic from a
    // read-only signal that holds them; the bits are also in `identity`.
    std::optional<std::string> vhdl_elaborated_bits { };
    // The subtype an unconstrained composite formal takes from such an
    // elaborated actual (IEEE 1076-2008 6.5.6.2, 5.3.2.2): the formal's
    // type mark with the actual's index ranges. The specialization gives
    // the formal's declaration this subtype; its bounds are in `identity`.
    std::optional<vhdl::SubtypeIndication> vhdl_elaborated_subtype { };
    // A parameter of another unit that a type actual's declaration depends
    // on (`.T(d_t)` with `typedef logic [W-1:0] d_t;` in a parameterized
    // parent): the parent's value, so the type's shape evaluates in this
    // unit as it does in the parent (IEEE 1800-2017 6.20.3). Not a formal
    // of this unit.
    bool type_context { };
    // The static value of a subprogram formal that a derived parameter
    // specialization fixes (SpecializedHirUnit::with_parameter_bindings):
    // `identity` is the decimal value the unit's evaluator holds, for an
    // enumeration formal its position as is (not the bit an elaboration
    // identity gives a STD_ULOGIC '0' or '1'). No actual expression, never
    // an elaboration actual, never a specialization-cache key component.
    bool parameter_value { };
    // What `identity` encodes (SpecializedHirActualForm).
    SpecializedHirActualForm form { };

    friend bool operator==(const SpecializedHirActualIdentity&,
        const SpecializedHirActualIdentity&) = default;
};

/// One subprogram formal a derived parameter specialization fixes
/// (SpecializedHirUnit::with_parameter_bindings). A formal is dynamically
/// elaborated (IEEE 1076-2008 14.6, 9.4.3), so fixing it is exact only for
/// the activations whose actuals give it this value or shape.
struct SpecializedHirParameterBinding {
    /// A formal of a callable: of its body or of its profile (a package
    /// declaration's subprogram declaration).
    DeclarationId formal;
    /// The formal's static value as the unit's evaluator holds it: an
    /// integer, or an enumeration value's position, for STD_ULOGIC too
    /// (evaluate_integral_expression then gives '0' and '1' as 0 and 1 and
    /// no value for the other seven, 16.7). Only for a formal of the
    /// constant class (6.5.2: mode in).
    std::optional<std::int64_t> value;
    /// The subtype the formal takes from its actual (5.3.2.2 e) 3)): the
    /// formal's own type mark with the actual's index ranges and element
    /// constraints. It replaces the formal's declared subtype.
    std::optional<vhdl::SubtypeIndication> subtype;
};

struct SpecializedHirNamedIdentity {
    std::string name;
    std::string identity;
    /// The VHDL generate parameter (IEEE 1076-2008 11.8) this value binds:
    /// a nested generate's parameter may have the name of an enclosing
    /// one, which it hides (12.3), so VHDL reads bind by declaration. None
    /// for a SystemVerilog genvar, bound by its name (IEEE 1800-2023 27.4).
    std::optional<DeclarationId> declaration { };

    friend bool operator==(const SpecializedHirNamedIdentity&,
        const SpecializedHirNamedIdentity&) = default;
};

/// Encode an already-decoded SystemVerilog string as a stable specialization
/// identity. The byte count and hexadecimal payload preserve embedded NULs
/// without retaining source spelling or parser-owned expression records.
[[nodiscard]] std::string systemverilog_string_identity(
    std::string_view bytes);
/// The bytes of a `systemverilog_string_identity`, or nothing for any other
/// identity.
[[nodiscard]] std::optional<std::string> parse_systemverilog_string_identity(
    std::string_view identity);

enum class SpecializedHirAssociationSurface : std::uint8_t {
    parameters,
    ports,
};

enum class SpecializedHirAssociationKind : std::uint8_t {
    expression,
    type,
    default_value,
    open,
};

/// One actual after named/positional association has been resolved against a
/// compiled target's parameter, generic, or port surface. The identity is a
/// deterministic, parser-independent specialization-key component. It is
/// empty only for open/default associations.
struct SpecializedHirAssociationBinding {
    DeclarationId formal;
    SpecializedHirAssociationKind kind {
        SpecializedHirAssociationKind::expression
    };
    std::optional<ExpressionId> expression;
    std::optional<DeclarationId> actual_declaration { };
    std::optional<sv::TypeReference> systemverilog_type { };
    std::optional<vhdl::SubtypeIndication> vhdl_type { };
    std::string identity;
    SourceSpanId source;
    // Whether a named association gave the actual (IEEE 1800-2023 23.10.2.2,
    // 37.28 vpiConnByName).
    bool named { };
    // A `.*` association (IEEE 1800-2023 23.3.2.4): the actual is the
    // formal's own name, an object (actual_declaration) or, for an
    // interface port without one, the interface instance of that name
    // elaboration finds by occurrence (23.9).
    bool wildcard { };
    // What `identity` encodes (SpecializedHirActualForm).
    SpecializedHirActualForm form { };

    friend bool operator==(const SpecializedHirAssociationBinding&,
        const SpecializedHirAssociationBinding&) = default;
};

enum class SpecializedHirAssociationDiagnostic : std::uint8_t {
    invalid_actual,
    ambiguous_name,
    duplicate_actual,
    association_order,
    subtype_constraint,
    missing_type_actual,
    type_actual_for_value_parameter,
    value_actual_for_type_parameter,
    // Packed dimensions over a type whose actual is no packed type (7.4.1).
    type_actual_not_packed,
    callable_result_profile,
    callable_name_required,
    callable_no_match,
    callable_ambiguous,
    callable_body_missing,
    callable_impure,
    callable_wrong_kind,
    callable_scoped,
    callable_language_mismatch,
    package_language_mismatch,
    callable_time_dependent,
    // A direct entity instantiation retargeted by a project binding analysis
    // does not apply (owner decision 11-24) relies on the box default of a
    // formal generic subprogram of its target entity; the default analysis
    // stored is the one decided for the written entity's formal (IEEE
    // 1076-2019 6.5.6.2).
    callable_box_default_retargeted,
};

struct SpecializedHirAssociationIssue {
    SpecializedHirAssociationDiagnostic diagnostic {
        SpecializedHirAssociationDiagnostic::invalid_actual
    };
    std::string message;
    SourceSpanId source;
    std::optional<DeclarationId> formal;
    std::optional<bool> callable_function;
};

struct SpecializedHirAssociationResult {
    std::vector<SpecializedHirAssociationBinding> bindings;
    // Association validation is intentionally non-fatal: valid bindings are
    // retained so callers can still specialize defaults and report all
    // independent errors in one elaboration pass. The legacy singular fields
    // retain the first issue for callers that have not adopted accumulation.
    std::vector<SpecializedHirAssociationIssue> issues;
    std::string error;
    SourceSpanId error_source;
    std::optional<DeclarationId> error_formal;

    [[nodiscard]] explicit operator bool() const noexcept
    {
        return error.empty();
    }
};

/// One selected VHDL generate-body occurrence. The region remains owned by
/// CompiledDesign; the occurrence contributes only hierarchy-local identity
/// bindings and its deterministic path within the selected unit.
struct SpecializedVhdlGenerateOccurrence {
    const vhdl::GenerateRegion* region { };
    std::string relative_path;
    std::optional<std::int64_t> iteration;
    std::vector<SpecializedHirNamedIdentity> hierarchy_identities;
    /// The position, in the result, of the occurrence of the generate
    /// statement body that encloses this one; none in the unit itself.
    std::optional<std::size_t> parent;
};

struct SpecializedVhdlGenerateResult {
    std::vector<SpecializedVhdlGenerateOccurrence> occurrences;
    std::string diagnostic_code;
    std::string error;
    SourceSpanId error_source;

    [[nodiscard]] explicit operator bool() const noexcept
    {
        return error.empty();
    }
};

/// The actual identities of a specialization overlay. Every derived
/// specialization (generate occurrences, with_overlay results, template and
/// class caches) copies its overlay while the actuals rarely change, so
/// copies share one vector and a mutation detaches it. find() answers from
/// an index by declaration, built once per shared vector on the first
/// lookup after a mutation.
class SpecializedHirActualIdentities {
public:
    using value_type = SpecializedHirActualIdentity;
    using size_type = std::size_t;
    using iterator = std::vector<value_type>::iterator;
    using const_iterator = std::vector<value_type>::const_iterator;

    SpecializedHirActualIdentities() = default;

    [[nodiscard]] bool empty() const noexcept { return values().empty(); }
    [[nodiscard]] size_type size() const noexcept { return values().size(); }
    [[nodiscard]] const value_type* data() const noexcept
    {
        return values().data();
    }
    [[nodiscard]] const value_type& operator[](
        const size_type index) const noexcept
    {
        return values()[index];
    }
    [[nodiscard]] const value_type& front() const { return values().front(); }
    [[nodiscard]] const value_type& back() const { return values().back(); }
    [[nodiscard]] const_iterator begin() const noexcept
    {
        return values().begin();
    }
    [[nodiscard]] const_iterator end() const noexcept
    {
        return values().end();
    }
    [[nodiscard]] operator const std::vector<value_type>&() const noexcept
    {
        return values();
    }
    /// The first actual identity (table order) whose formal is
    /// `declaration`, or null.
    [[nodiscard]] const value_type* find(DeclarationId declaration) const;
    /// Replace the first identity of `value`'s formal, or append it when
    /// there is none (the index is kept).
    void set(value_type value);

    [[nodiscard]] value_type& operator[](const size_type index)
    {
        return writable()[index];
    }
    [[nodiscard]] iterator begin() { return writable().begin(); }
    [[nodiscard]] iterator end() { return writable().end(); }
    void push_back(value_type value)
    {
        writable().push_back(std::move(value));
    }
    template <typename Iterator>
    void assign(const Iterator first, const Iterator last)
    {
        writable().assign(first, last);
    }

    friend bool operator==(const SpecializedHirActualIdentities& first,
        const SpecializedHirActualIdentities& second)
    {
        return first.values_ == second.values_
            || first.values() == second.values();
    }

private:
    // Position of the first identity of each formal, by declaration id.
    using Index = std::unordered_map<std::uint32_t, std::uint32_t>;
    // The shared vector and its index. The index is built by the first
    // find() after a mutation (readers race only to publish one copy) and
    // dropped by writable().
    struct Storage {
        std::vector<value_type> values;
        mutable std::atomic<const Index*> index { nullptr };

        Storage() = default;
        Storage(const Storage& other)
            : values { other.values }
        {
        }
        Storage& operator=(const Storage&) = delete;
        ~Storage() { delete index.load(); }
    };

    [[nodiscard]] const std::vector<value_type>& values() const noexcept
    {
        static const std::vector<value_type> empty_values;
        return values_ == nullptr ? empty_values : values_->values;
    }
    [[nodiscard]] std::vector<value_type>& writable()
    {
        if (values_ == nullptr) {
            values_ = std::make_shared<Storage>();
        } else if (values_.use_count() != 1) {
            values_ = std::make_shared<Storage>(*values_);
        } else {
            delete values_->index.exchange(nullptr);
        }
        return values_->values;
    }

    std::shared_ptr<Storage> values_;
};

/// Unit-scoped specialization inputs and the residual HIR records affected by
/// them. This overlay owns only canonical actual identities and semantic IDs;
/// the selected unit and its HIR remain owned by CompiledDesign.
struct SpecializedHirOverlay {
    UnitId unit;
    ScopeId scope;
    Language language { Language::system_verilog };
    SpecializedHirActualIdentities actual_identities;
    // Hierarchy-local constants, such as an iterative-generate variable, are
    // named because they intentionally have no declaration identity in the
    // immutable compiled HIR. They are an in-memory specialization input and
    // never become a second owning IR; the persisted lowered-body cache
    // spells them (name, canonical identity, declaration) in the key of a
    // body shared by an overlay class (owner Q-R8-2, 12-12).
    std::vector<SpecializedHirNamedIdentity> hierarchy_identities;
    std::vector<ExpressionId> residual_expressions;
    std::vector<DeclarationId> dependent_generates;

    friend bool operator==(const SpecializedHirOverlay&,
        const SpecializedHirOverlay&) = default;
};

enum class SpecializedHirConstantEffectSeverity : std::uint8_t {
    note,
    warning,
    error,
    failure,
};

/// One ordered, parser-independent side effect emitted while evaluating a
/// SystemVerilog constant callable. Informational effects do not invalidate
/// the value; error and failure effects are translated to elaboration
/// diagnostics by the caller.
struct SpecializedHirConstantEffect {
    SpecializedHirConstantEffectSeverity severity {
        SpecializedHirConstantEffectSeverity::error
    };
    std::string code;
    std::string message;
    SourceSpanId source;
};

/// A subtype check a folded VHDL call still owes at run time (IEEE
/// 1076-2008 4.2.2.2, 14.6): its scalar actual, read where the folded
/// expression is evaluated, belongs to the formal's range low..high.
struct SpecializedHirDeferredActualCheck {
    ExpressionId actual;
    std::int64_t low { };
    std::int64_t high { };
};

using SpecializedHirIntegralBinding =
    std::function<std::optional<ExpressionId>(DeclarationId)>;

/// A bounded one-dimensional VHDL array whose elements are packed values.
/// `elements` are ordered from the outer left bound through the right bound;
/// each element retains its own packed bounds and the array's element domain.
struct SpecializedHirVhdlPackedArrayValue {
    std::int64_t left_bound { };
    std::int64_t right_bound { };
    bool descending { };
    vhdl::ValueDomain element_domain { vhdl::ValueDomain::unknown };
    std::vector<SpecializedHirVhdlPackedValue> elements;

    friend bool operator==(const SpecializedHirVhdlPackedArrayValue&,
        const SpecializedHirVhdlPackedArrayValue&) = default;
};

/// Integral or packed VHDL value returned by typed constant evaluation.
using SpecializedHirVhdlConstantValue =
    std::variant<std::int64_t, SpecializedHirVhdlPackedValue>;

class SpecializedHirUnit;

/// The shared SystemVerilog constant evaluator, which elaboration provides.
/// Each function returns nothing for an expression that is not a constant of
/// the kind asked for.
struct SystemVerilogConstantEvaluator {
    /// An integral value.
    std::optional<std::int64_t> (*integral)(
        const SpecializedHirUnit& unit, ExpressionId expression) { };
    /// An integral value where `binding` names the actual of a parameter.
    std::optional<std::int64_t> (*bound_integral)(
        const SpecializedHirUnit& unit, ExpressionId expression,
        const SpecializedHirIntegralBinding& binding) { };
    /// The integral value of a parameter or enumeration literal in its
    /// declared type (IEEE 1800-2023 6.20.2, 6.19).
    std::optional<std::int64_t> (*declaration)(
        const SpecializedHirUnit& unit, DeclarationId declaration) { };
    /// The bits of an integral value, the most significant first.
    std::optional<std::string> (*bits)(
        const SpecializedHirUnit& unit, ExpressionId expression) { };
    /// Whether a generate condition holds, x and z being false (27.5, 12.4).
    std::optional<bool> (*holds)(
        const SpecializedHirUnit& unit, ExpressionId condition) { };
    /// The bits of a case expression and its items in the type they are
    /// compared in (12.5).
    std::optional<std::vector<std::string>> (*case_values)(
        const SpecializedHirUnit& unit,
        std::span<const ExpressionId> expressions) { };
    /// The integral value of each element of an unpacked array from the left
    /// bound, for an actual that is no pattern or name, such as a constant
    /// function call (13.4.3, 23.10).
    std::optional<std::vector<std::int64_t>> (*array)(
        const SpecializedHirUnit& unit, ExpressionId expression) { };
    /// The canonical identity of one element of an unpacked array actual in
    /// the formal's element type, for elements that are not all 64-bit
    /// integers (real, string, wide or structure elements, 6.20.2).
    std::optional<std::string> (*element)(const SpecializedHirUnit& unit,
        ExpressionId expression, const sv::TypeReference& element_type) { };
    /// The characters of an expression of type string or made of string
    /// literals (6.16, 5.9); none for any other expression.
    std::optional<std::string> (*string)(
        const SpecializedHirUnit& unit, ExpressionId expression) { };
    /// The characters of a constant of type string or initialized with string
    /// literals.
    std::optional<std::string> (*string_declaration)(
        const SpecializedHirUnit& unit, DeclarationId declaration) { };
    /// The severity tasks the constant functions of an expression run, in the
    /// order they run (13.4.3, 20.10).
    std::vector<SpecializedHirConstantEffect> (*effects)(
        const SpecializedHirUnit& unit, ExpressionId expression) { };
    /// The same of statements; none when one is no constant severity task.
    std::optional<std::vector<SpecializedHirConstantEffect>> (
        *statement_effects)(const SpecializedHirUnit& unit,
        std::span<const StatementId> statements) { };
};
/// `evaluator` stays valid for the life of the program.
void set_systemverilog_constant_evaluator(
    const SystemVerilogConstantEvaluator* evaluator) noexcept;

namespace detail {

/// A lazily built cache that a SpecializedHirUnit and all its copies share,
/// including copies taken before the cache is built: copying allocates the
/// slot the copies then hold in common. detach() gives this unit a fresh,
/// empty slot and leaves its copies the old one.
template <typename T>
class SharedCacheSlot {
public:
    SharedCacheSlot() = default;
    SharedCacheSlot(const SharedCacheSlot& other) : slot_(other.shared()) { }
    SharedCacheSlot(SharedCacheSlot&&) noexcept = default;
    SharedCacheSlot& operator=(const SharedCacheSlot& other)
    {
        slot_ = other.shared();
        return *this;
    }
    SharedCacheSlot& operator=(SharedCacheSlot&&) noexcept = default;
    ~SharedCacheSlot() = default;

    [[nodiscard]] std::shared_ptr<T>& get() const { return *shared(); }
    void detach() noexcept { slot_.reset(); }

private:
    [[nodiscard]] const std::shared_ptr<std::shared_ptr<T>>& shared() const
    {
        SharedCacheLock lock { shared_cache_creation_mutex() };
        if (!slot_) {
            slot_ = std::make_shared<std::shared_ptr<T>>();
        }
        return slot_;
    }

    mutable std::shared_ptr<std::shared_ptr<T>> slot_;
};

/// An ordered replacement list that a SpecializedHirUnit and its derivatives
/// share until one of them inserts: mutate() gives the writer a private copy
/// when the list is shared. Readers see an empty list until the first insert.
template <typename T>
class SharedRecords {
public:
    [[nodiscard]] const std::vector<T>& get() const noexcept
    {
        static const std::vector<T> none;
        return records_ ? *records_ : none;
    }

    [[nodiscard]] std::vector<T>& mutate()
    {
        if (!records_) {
            records_ = std::make_shared<std::vector<T>>();
        } else if (records_.use_count() > 1) {
            records_ = std::make_shared<std::vector<T>>(*records_);
        }
        return *records_;
    }

private:
    std::shared_ptr<std::vector<T>> records_;
};

} // namespace detail

/// Mutable, unit-scoped HIR replacements for one specialization. Records not
/// replaced here remain owned by, and are resolved through, the immutable
/// CompiledDesign supplied at construction. Replacements never allocate new
/// semantic identities.
class SpecializedHirUnit {
public:
    /// Derived data a client caches for this exact specialization (for
    /// example elaboration's constant memo). Copies share it, even when it is
    /// built after the copy; replace() detaches it, and a unit
    /// with_parameter_bindings derives starts without one. It is not part of
    /// the specialization's value.
    [[nodiscard]] std::shared_ptr<void>& client_cache() const
    {
        return client_cache_.get();
    }

    /// The constant evaluator's operator overload selections for this exact
    /// specialization. Copies share them; replace() and select_generate()
    /// detach them. A unit with_parameter_bindings derives shares them: its
    /// formals keep their type marks, and a selection depends only on types.
    [[nodiscard]] detail::VhdlOperatorSelectionMemo&
    vhdl_operator_selections() const;

    /// Resolutions and constant values of this exact specialization. Copies
    /// share them; replace() and select_generate() detach them, and a unit
    /// with_parameter_bindings derives starts with its own.
    [[nodiscard]] detail::ResolutionMemo& resolution_memo() const;
    /// Shares `donor`'s resolution and operator-selection memos, as a copy
    /// of it would. Only for a unit made from the same design unit and an
    /// overlay equal to the donor's up to association provenance, before
    /// either was changed: its resolutions then compute what the donor's do.
    void share_resolution_memos(const SpecializedHirUnit& donor);

    /// The memo this generate iteration shares with the other iterations of
    /// its generate bodies (with_hierarchy_identities), whose overlays differ
    /// only in the generate parameters' values; null outside an iteration.
    /// It holds only resolutions those values cannot change.
    [[nodiscard]] detail::ResolutionMemo* iteration_family_memo()
        const noexcept
    {
        return iteration_family_memo_.get();
    }

    [[nodiscard]] const CompiledDesign& design() const noexcept;
    [[nodiscard]] const SpecializedHirOverlay& specialization() const noexcept;
    [[nodiscard]] UnitId unit() const noexcept;
    [[nodiscard]] ScopeId scope() const noexcept;
    [[nodiscard]] Language language() const noexcept;
    /// Whether this specialization replaces any VHDL type definition, so
    /// a replacement may carry a name the design's type index lacks.
    [[nodiscard]] bool replaces_vhdl_types() const noexcept
    {
        return !vhdl_types_.get().empty();
    }

    /// Evaluate the bounded integral HIR subset in this specialization. Name
    /// references use actual_identities before declaration defaults, so a
    /// child association depending on a parent actual is evaluated once per
    /// parent specialization without consulting syntax storage.
    [[nodiscard]] std::optional<std::int64_t>
    evaluate_integral_expression(ExpressionId expression) const;

    /// Evaluate one integral expression with an explicit, caller-owned
    /// formal-to-actual context. The context is consulted only for selected
    /// VHDL names that are not already active evaluated locals.
    [[nodiscard]] std::optional<std::int64_t>
    evaluate_integral_expression(
        ExpressionId expression,
        const SpecializedHirIntegralBinding& binding) const;

    /// As evaluate_integral_expression, where a VHDL call of the expression
    /// whose value does not depend on a scalar actual read at run time
    /// still folds: the actual's formal subtype check that the call would
    /// make is returned in `checks`, for the caller to make where it
    /// evaluates the expression (Q-R36-1). Only a call the expression
    /// evaluates whenever it is evaluated (not under a short-circuit or
    /// conditional operand), and only its own actuals, defer a check.
    [[nodiscard]] std::optional<std::int64_t>
    evaluate_integral_expression_deferring_checks(ExpressionId expression,
        std::vector<SpecializedHirDeferredActualCheck>& checks) const;

    /// Evaluate a bound of a VHDL range as a position in its type (IEEE
    /// 1076-2019 5.2.1) where the integral evaluation gives something else:
    /// a character literal at its position in the type its context gave it
    /// (9.3.2), and a STD_ULOGIC-valued attribute such as `X01Z'LEFT` at its
    /// position (the integral evaluation encodes '0' and '1' as BIT values
    /// and no other STD_ULOGIC value). No value for any other expression,
    /// whose integral evaluation is its position. `binding` is as for
    /// evaluate_integral_expression, or null.
    [[nodiscard]] std::optional<std::int64_t>
    evaluate_vhdl_position(
        ExpressionId expression,
        const SpecializedHirIntegralBinding* binding = nullptr) const;

    /// Evaluate the bounded pure VHDL constant subset while preserving
    /// packed-vector width and index bounds. Unsupported or runtime-dependent
    /// expressions return no value.
    [[nodiscard]] std::optional<SpecializedHirVhdlConstantValue>
    evaluate_vhdl_constant_expression(ExpressionId expression) const;

    /// Whether the index range that a constant of an unconstrained
    /// one-dimensional array subtype takes from its value descends (IEEE
    /// 1076-2008 5.3.2.2); none for another declaration and for a value only
    /// elaboration gives. With `elements`, the range of the value's elements
    /// that many array levels down, which all have one subtype.
    [[nodiscard]] std::optional<bool> vhdl_constant_descending(
        DeclarationId constant, std::size_t elements = 0U) const;

    /// Whether a VHDL expression is a value of IEEE.STD_LOGIC_1164's
    /// STD_ULOGIC or a subtype of it (IEEE 1076-2019 16.7), whose integral
    /// value is its position in STD_ULOGIC.
    [[nodiscard]] bool vhdl_std_ulogic_expression(ExpressionId expression) const;

    /// Evaluate one bounded one-dimensional array of packed VHDL constants.
    /// Unsupported shapes, mismatched bounds, and partially initialized
    /// arrays return no value. Elements are ordered from the declared left
    /// index through the right index.
    [[nodiscard]] std::optional<SpecializedHirVhdlPackedArrayValue>
    evaluate_vhdl_packed_array_expression(ExpressionId expression) const;

    /// Evaluate a record value whose elements are all integer or
    /// enumeration scalars. Other values return no value.
    [[nodiscard]] std::optional<SpecializedHirVhdlRecordValue>
    evaluate_vhdl_record_expression(ExpressionId expression) const;

    /// An enumeration literal or physical unit of a VHDL type in this
    /// specialization's view (a replaced type's own copy).
    struct VhdlTypeMember {
        const vhdl::TypeDefinition* type { };
        std::size_t position { };
    };
    /// The enumeration literals declared by `literal`, or spelled `spelling`
    /// (identifiers ignoring ASCII case, character literals exactly), in HIR
    /// type order.
    [[nodiscard]] std::vector<VhdlTypeMember>
    vhdl_enumeration_literals_declared_by(DeclarationId literal) const;
    [[nodiscard]] std::vector<VhdlTypeMember>
    vhdl_enumeration_literals_spelled(std::string_view spelling) const;
    /// The physical units declared by `unit`, or named `name` ignoring ASCII
    /// case, in HIR type order.
    [[nodiscard]] std::vector<VhdlTypeMember>
    vhdl_physical_units_declared_by(DeclarationId unit) const;
    [[nodiscard]] std::vector<VhdlTypeMember>
    vhdl_physical_units_named(std::string_view name) const;

    /// The protected type declaration (form protected_type) or body (form
    /// protected_body) that pairs with a protected type, by the link the
    /// analysis stores on the body (its base type mark, IEEE 1076-2019
    /// 5.6.3; each 4.9 copy has its own). Null when none, or several bodies
    /// complete the type.
    [[nodiscard]] const vhdl::TypeDefinition* vhdl_protected_counterpart(
        const vhdl::TypeDefinition& type, vhdl::TypeForm form) const;

    /// Whether a subtype is a one-dimensional array of the predefined
    /// BOOLEAN type, proven from retained type identity or an unshadowed
    /// compiler-owned STD.STANDARD spelling.
    [[nodiscard]] bool is_vhdl_boolean_array_subtype(
        const vhdl::SubtypeIndication& subtype, ScopeId use_scope) const;

    /// Evaluate a bounded Boolean array expression and apply its expected
    /// subtype. Positional Boolean aggregates, array concatenation, and pure
    /// function results are supported; dynamic or nominally incompatible
    /// expressions return no value.
    [[nodiscard]] std::optional<SpecializedHirVhdlBooleanArrayValue>
    evaluate_vhdl_boolean_array_expression(ExpressionId expression,
        const vhdl::SubtypeIndication& expected_subtype,
        ScopeId use_scope) const;

    /// Evaluate and coerce a bounded packed-vector VHDL constant declaration
    /// to its effective subtype. Unsupported or mismatched values return no
    /// value.
    [[nodiscard]] std::optional<SpecializedHirVhdlPackedValue>
    evaluate_vhdl_packed_value_declaration(
        DeclarationId declaration) const;

    /// Evaluate and coerce a VHDL constant declaration to its effective
    /// declared subtype before projecting a bounded packed array. Runtime,
    /// malformed, or partially initialized declarations return no value.
    [[nodiscard]] std::optional<SpecializedHirVhdlPackedArrayValue>
    evaluate_vhdl_packed_array_declaration(
        DeclarationId declaration) const;

    /// Whether a SystemVerilog constant condition holds; an x or z value is
    /// false (IEEE 1800-2017 12.4, 27.5). A missing result means the
    /// expression depends on runtime state and cannot select a generate
    /// alternative.
    [[nodiscard]] std::optional<bool>
    evaluate_systemverilog_truth_expression(
        ExpressionId expression) const;

    /// What a case generate compares: a key for the case expression (the
    /// first of `expressions`) and for each item, equal where the item
    /// matches. The items are types, values or strings (27.5, 6.23).
    [[nodiscard]] std::optional<std::vector<std::string>>
    systemverilog_case_keys(std::span<const ExpressionId> expressions) const;

    /// Evaluate a SystemVerilog constant while preserving four-state bits.
    /// This is used by case-generate validation, where X and Z are legal
    /// selector and choice values even though they are not integral values.
    [[nodiscard]] std::optional<std::string>
    evaluate_systemverilog_bits_expression(
        ExpressionId expression) const;

    /// The matching identity of a `type(...)` operator expression (IEEE
    /// 1800-2017 6.23, 6.22.1); nullopt for any other expression.
    [[nodiscard]] std::optional<std::string>
    systemverilog_type_identity(ExpressionId expression) const;

    /// Evaluate the packed bit width of a type in this specialization.
    /// Parameterized ranges and packed members use this unit's actuals.
    [[nodiscard]] std::optional<std::size_t>
    evaluate_systemverilog_type_width(const sv::TypeReference& type) const;

    /// The severity tasks the constant functions a SystemVerilog expression
    /// calls run, in the order they run, also for a repeated call.
    [[nodiscard]] std::vector<SpecializedHirConstantEffect>
    systemverilog_constant_effects(ExpressionId expression) const;

    /// Execute the constant statement subset retained directly by a program
    /// unit. These statements are elaboration actions, not runtime processes.
    [[nodiscard]] std::optional<
        std::vector<SpecializedHirConstantEffect>>
    evaluate_systemverilog_program_statements(
        std::span<const StatementId> statements) const;

    /// Evaluate one integral parameter, generic, or local constant after
    /// applying the declaration's specialized width and signedness.
    [[nodiscard]] std::optional<std::int64_t>
    evaluate_integral_declaration(DeclarationId declaration) const;

    /// Evaluate the bounded string HIR subset in this specialization. The
    /// result contains decoded bytes, including embedded NULs, rather than a
    /// source spelling or serialized expression identity.
    [[nodiscard]] std::optional<std::string>
    evaluate_string_expression(ExpressionId expression) const;

    /// Evaluate a static VHDL REAL-class expression (IEEE 1076-2008 5.2.5,
    /// 9.4): literals, conversions, arithmetic, named constants and
    /// generics, and the IEEE.MATH_REAL functions. No value for anything
    /// else.
    [[nodiscard]] std::optional<double>
    evaluate_vhdl_real_expression(ExpressionId expression) const;

    /// Evaluate one string parameter, generic, or local constant using
    /// canonical actual identities before its compiled-HIR initializer.
    [[nodiscard]] std::optional<std::string>
    evaluate_string_declaration(DeclarationId declaration) const;

    /// The element values an instance gave an unpacked array parameter
    /// (IEEE 1800-2017 6.20.2), leftmost element first through every
    /// dimension; nullopt when the parameter keeps its default.
    [[nodiscard]] std::optional<std::vector<std::int64_t>>
    systemverilog_array_actual(DeclarationId declaration) const;

    /// The element identities of an instance's unpacked array parameter
    /// actual, leftmost element first: a decimal 64-bit integer, or for a
    /// typed actual (real, string, wide or structure elements) the
    /// canonical constant of the element. nullopt when the parameter keeps
    /// its default.
    [[nodiscard]] std::optional<std::vector<std::string>>
    systemverilog_array_elements(DeclarationId declaration) const;

    /// Return the deterministic specialization identity for a VHDL callable
    /// or package-instance declaration. Generic subprogram instances retain
    /// their template and generic-map identities instead of degrading to the
    /// spelling of a name expression.
    [[nodiscard]] std::optional<std::string>
    vhdl_declaration_identity(DeclarationId declaration) const;

    /// Units whose source contributes to a bound VHDL callable or package
    /// actual. This includes separate package bodies and the packages they
    /// depend on, so native-code cache keys invalidate with callable bodies.
    [[nodiscard]] std::vector<UnitId>
    vhdl_declaration_dependency_units(DeclarationId declaration) const;

    /// Derive a working specialization for one hierarchy occurrence. This is
    /// used to evaluate and lower a generate template independently for each
    /// genvar value while retaining the template's compiled-HIR identities.
    [[nodiscard]] SpecializedHirUnit with_hierarchy_identities(
        std::span<const SpecializedHirNamedIdentity> identities) const;

    /// Derive a hierarchy-local working specialization with additional
    /// generic actuals. VHDL block interfaces use this path because their
    /// formals are declarations inside the selected architecture rather than
    /// members of the design-unit generic surface.
    [[nodiscard]] SpecializedHirUnit with_local_actual_identities(
        std::span<const SpecializedHirActualIdentity> actuals) const;

    /// with_local_actual_identities for the class parameter actuals of a
    /// class scope (`X::name` through type parameter X bound to a class,
    /// IEEE 1800-2017 8.25.1), kept with this unit: each list of actuals
    /// derives one unit, whose own memo then holds the resolutions made in
    /// it (gate BD2 K4: no binding frame). Copies share the derived units;
    /// replace() and select_generate() drop them, like resolution_memo().
    [[nodiscard]] std::shared_ptr<const SpecializedHirUnit>
    with_class_scope_actuals(
        std::span<const SpecializedHirActualIdentity> actuals) const;

    /// Derive a VHDL specialization in which subprogram formals have fixed
    /// subtypes or static values (a derived parameter specialization). The
    /// result copies this unit: its generate selection and instance tables
    /// are taken as they are (no generate condition can name a formal), and
    /// it shares this unit's replacement records. Subtypes go to a parameter
    /// layer that find_declaration consults first; values become actual
    /// identities with no actual expression (parameter_value). A formal may
    /// belong to any unit, such as a package or package body, not only to
    /// this unit's own units. Nothing when the unit is not VHDL, the list is
    /// empty, or a binding is not a formal of a callable, fixes nothing,
    /// fixes a formal this unit (or the list) already fixes, gives a value
    /// to a formal not of the constant class, or gives a subtype with
    /// another type mark than the formal's.
    [[nodiscard]] std::optional<SpecializedHirUnit> with_parameter_bindings(
        std::span<const SpecializedHirParameterBinding> bindings) const;

    [[nodiscard]] std::span<const DeclarationId>
    selected_generates() const noexcept;
    /// The SystemVerilog generate blocks this specialization's decided
    /// conditions leave out (IEEE 1800-2023 27.5): a conditional generate's
    /// arm not taken, a case generate's alternatives not selected. A block
    /// whose condition stays undecided (one naming a loop genvar) is in
    /// neither list.
    [[nodiscard]] std::span<const DeclarationId>
    unselected_generates() const noexcept;
    [[nodiscard]] bool select_generate(DeclarationId declaration);
    /// Whether `scope` is in no VHDL generate arm this specialization leaves
    /// out (IEEE 1076-2008 14.5.3).
    [[nodiscard]] bool vhdl_scope_elaborated(ScopeId scope) const noexcept;
    /// The conditions, selectors and choices that decided VHDL generate
    /// statements: evaluated even where their arm is left out.
    [[nodiscard]] std::span<const ExpressionId>
    vhdl_generate_expressions() const noexcept;
    /// The truth of a VHDL condition (IEEE 1076-2008 9.2.9).
    [[nodiscard]] std::optional<std::int64_t> evaluate_vhdl_condition(
        ExpressionId expression) const;

    [[nodiscard]] bool replace(sv::Declaration replacement);
    [[nodiscard]] bool replace(vhdl::Declaration replacement);
    [[nodiscard]] bool replace(sv::TypeDefinition replacement);
    [[nodiscard]] bool replace(vhdl::TypeDefinition replacement);
    [[nodiscard]] bool replace(sv::Expression replacement);
    [[nodiscard]] bool replace(vhdl::Expression replacement);
    [[nodiscard]] bool replace(sv::Statement replacement);
    [[nodiscard]] bool replace(vhdl::Statement replacement);
    [[nodiscard]] bool replace(sv::Process replacement);
    [[nodiscard]] bool replace(vhdl::Process replacement);
    [[nodiscard]] bool replace(sv::Instance replacement);
    [[nodiscard]] bool replace(vhdl::Instance replacement);

    [[nodiscard]] std::optional<CompiledDeclarationView>
    find_declaration(DeclarationId id) const noexcept;
    [[nodiscard]] std::optional<CompiledTypeView>
    find_type(TypeId id) const noexcept;
    [[nodiscard]] std::optional<CompiledExpressionView>
    find_expression(ExpressionId id) const;
    [[nodiscard]] std::optional<CompiledStatementView>
    find_statement(StatementId id) const noexcept;
    [[nodiscard]] std::optional<CompiledProcessView>
    find_process(ProcessId id) const noexcept;
    [[nodiscard]] std::optional<CompiledInstanceView>
    find_instance(InstanceId id) const noexcept;
    [[nodiscard]] std::optional<CompiledInstanceView>
    find_instance(ScopeId scope, std::string_view name) const noexcept;

    /// Instance identities declared by the selected unit and any unit that
    /// contributes to its specialization (for example, a VHDL entity paired
    /// with the selected architecture), including instances recursively owned
    /// by nested generate regions. IDs are stable and sorted.
    [[nodiscard]] std::span<const InstanceId>
    instance_ids() const noexcept;

    /// Effective, non-owning HIR records for instance_ids(). Replacement
    /// records shadow their immutable CompiledDesign records.
    [[nodiscard]] std::vector<CompiledInstanceView> instances() const;

    /// Instance identities active for this specialization. Unit-direct
    /// instances are always present. Resolved generate regions contribute
    /// only their selected branch; a generate whose residual expression is
    /// not supported yet conservatively contributes its complete subtree.
    [[nodiscard]] std::span<const InstanceId>
    active_instance_ids() const noexcept;

    /// Effective, non-owning HIR records for active_instance_ids().
    [[nodiscard]] std::vector<CompiledInstanceView> active_instances() const;

    /// Instance identities declared directly in one generate region. Nested
    /// regions have independent declaration identities and are queried
    /// separately. IDs are stable and sorted.
    [[nodiscard]] std::span<const InstanceId>
    generate_instance_ids(DeclarationId declaration) const noexcept;

    /// Union of the direct instances owned by selected_generates(). Selecting
    /// a parent does not implicitly select a dependent nested alternative.
    [[nodiscard]] std::span<const InstanceId>
    selected_generate_instance_ids() const noexcept;

    /// Effective, non-owning HIR records for generate_instance_ids().
    [[nodiscard]] std::vector<CompiledInstanceView>
    generate_instances(DeclarationId declaration) const;

    /// Effective, non-owning HIR records for
    /// selected_generate_instance_ids().
    [[nodiscard]] std::vector<CompiledInstanceView>
    selected_generate_instances() const;

    [[nodiscard]] std::span<const sv::Declaration>
    systemverilog_declarations() const noexcept;
    /// Whether a replacement SystemVerilog declaration has another name
    /// than the declaration it replaces; name lookups by the compiled
    /// design's scope and name index then also scan the replacements.
    [[nodiscard]] bool renames_systemverilog_declarations() const noexcept
    {
        return renames_systemverilog_declarations_;
    }
    [[nodiscard]] std::span<const vhdl::Declaration>
    vhdl_declarations() const noexcept;
    /// The formals a derived parameter specialization replaces
    /// (with_parameter_bindings), sorted by id; find_declaration consults
    /// them before vhdl_declarations().
    [[nodiscard]] std::span<const vhdl::Declaration>
    vhdl_parameter_declarations() const noexcept;
    [[nodiscard]] std::span<const sv::TypeDefinition>
    systemverilog_types() const noexcept;
    [[nodiscard]] std::span<const vhdl::TypeDefinition>
    vhdl_types() const noexcept;
    [[nodiscard]] std::span<const sv::Expression>
    systemverilog_expressions() const noexcept;
    [[nodiscard]] std::span<const vhdl::Expression>
    vhdl_expressions() const noexcept;
    [[nodiscard]] std::span<const sv::Statement>
    systemverilog_statements() const noexcept;
    [[nodiscard]] std::span<const vhdl::Statement>
    vhdl_statements() const noexcept;
    [[nodiscard]] std::span<const sv::Process>
    systemverilog_processes() const noexcept;
    [[nodiscard]] std::span<const vhdl::Process>
    vhdl_processes() const noexcept;
    [[nodiscard]] std::span<const sv::Instance>
    systemverilog_instances() const noexcept;
    [[nodiscard]] std::span<const vhdl::Instance>
    vhdl_instances() const noexcept;

private:
    // The record the dependent member selection `record`
    // (sv_dependent_select) denotes in this unit, bound once and kept in
    // the resolution memo (IEEE 1800-2023 8.25); null when it binds
    // nothing here.
    [[nodiscard]] const sv::Expression* bound_dependent_select(
        const sv::Expression& record) const;
    // The task call the dependent method call statement `record`
    // (task_marker sv_dependent_method) denotes in this unit, bound once
    // and kept in the resolution memo; null when it binds nothing here.
    [[nodiscard]] const sv::Statement* bound_dependent_task(
        const sv::Statement& record) const;
    // This unit with another overlay and the same replacement records.
    [[nodiscard]] SpecializedHirUnit with_overlay(
        SpecializedHirOverlay overlay) const;

    struct GenerateInstances {
        DeclarationId declaration;
        std::vector<InstanceId> instances;
    };

    SpecializedHirUnit(const CompiledDesign& design,
        SpecializedHirOverlay specialization,
        std::vector<UnitId> replacement_units,
        bool validated_lookup_indexes,
        std::shared_ptr<detail::VhdlInitializerMemoContext>
            initializer_memo_context = { });

    friend struct SpecializedHirUnitFactory;

    const CompiledDesign* design_ { };
    std::shared_ptr<detail::VhdlInitializerMemoContext>
        initializer_memo_context_;
    detail::SharedCacheSlot<void> client_cache_;
    detail::SharedCacheSlot<detail::VhdlOperatorSelectionMemo>
        vhdl_operator_selections_;
    detail::SharedCacheSlot<detail::ResolutionMemo> resolution_memo_;
    detail::SharedCacheSlot<detail::ClassScopeUnits> class_scope_units_;
    std::shared_ptr<detail::ResolutionMemo> iteration_family_memo_;
    // True only when construction received ValidatedCompiledDesign's proof
    // that the immutable design's non-owning indexes are current (carried
    // to derived units; record lookups no longer depend on it, gate BD2 E3).
    bool validated_lookup_indexes_ { };
    SpecializedHirOverlay specialization_;
    std::vector<UnitId> replacement_units_;
    std::vector<DeclarationId> selected_generates_;
    std::vector<DeclarationId> unselected_generates_;
    std::unordered_map<std::uint32_t, bool> vhdl_generate_scopes_;
    std::vector<ExpressionId> vhdl_generate_decided_;
    std::vector<InstanceId> instance_ids_;
    std::vector<InstanceId> active_instance_ids_;
    std::vector<GenerateInstances> generate_instances_;
    std::vector<InstanceId> selected_generate_instance_ids_;
    detail::SharedRecords<sv::Declaration> systemverilog_declarations_;
    bool renames_systemverilog_declarations_ { };
    detail::SharedRecords<vhdl::Declaration> vhdl_declarations_;
    // Subprogram formals a derived parameter specialization replaces
    // (with_parameter_bindings), sorted by id. A layer of its own, so the
    // base's vhdl_declarations_ stay shared and a formal of another unit
    // (a package's) needs no replacement unit.
    detail::SharedRecords<vhdl::Declaration> vhdl_parameter_declarations_;
    detail::SharedRecords<sv::TypeDefinition> systemverilog_types_;
    detail::SharedRecords<vhdl::TypeDefinition> vhdl_types_;
    detail::SharedRecords<sv::Expression> systemverilog_expressions_;
    detail::SharedRecords<vhdl::Expression> vhdl_expressions_;
    detail::SharedRecords<sv::Statement> systemverilog_statements_;
    detail::SharedRecords<vhdl::Statement> vhdl_statements_;
    detail::SharedRecords<sv::Process> systemverilog_processes_;
    detail::SharedRecords<vhdl::Process> vhdl_processes_;
    detail::SharedRecords<sv::Instance> systemverilog_instances_;
    detail::SharedRecords<vhdl::Instance> vhdl_instances_;
};

/// Construct a parser-independent specialization overlay for one compiled
/// unit. Actual declarations must belong to the selected unit's parameter or
/// generic surface. A VHDL architecture also admits its primary entity's
/// generics and includes that entity when collecting dependent HIR records.
[[nodiscard]] std::optional<SpecializedHirOverlay>
make_specialized_hir_overlay(
    const CompiledDesign& design,
    UnitId selected_unit,
    std::span<const SpecializedHirActualIdentity> actuals);

/// Resolve elaboration identity bookkeeping against the selected compiled-HIR
/// surface. Canonical identities take precedence over fallback display values;
/// entries that are not parameters or generics of the selected unit are
/// ignored. This intentionally excludes local parameters, specparams, and
/// local package instances without losing mixed value/non-value actuals.
[[nodiscard]] std::optional<SpecializedHirOverlay>
make_specialized_hir_overlay(
    const CompiledDesign& design,
    UnitId selected_unit,
    std::span<const SpecializedHirNamedIdentity> canonical_actuals,
    std::span<const SpecializedHirNamedIdentity> fallback_actuals);

/// Resolve one compiled instance's actual list against a compiled target.
/// Named and positional rules are applied in source order. A VHDL
/// architecture draws its generic/port surface from its primary entity.
/// Parent-dependent integral expressions are evaluated through parent when
/// available; other residuals receive a deterministic structural identity.
[[nodiscard]] SpecializedHirAssociationResult
resolve_specialized_hir_associations(
    const CompiledDesign& design,
    UnitId target_unit,
    CompiledInstanceView instance,
    SpecializedHirAssociationSurface surface,
    const SpecializedHirUnit* parent = nullptr);

/// Resolve a defparam's redefinition of `parameter`, a parameter declared in
/// a named block, task or function of the target unit (IEEE 1800-2017
/// 23.10.1), as the instance's one parameter actual.
[[nodiscard]] SpecializedHirAssociationResult
resolve_specialized_hir_scoped_parameter_association(
    const CompiledDesign& design,
    UnitId target_unit,
    DeclarationId parameter,
    CompiledInstanceView instance,
    const SpecializedHirUnit* parent = nullptr);

/// Resolve one retained VHDL block's generic map against the generic
/// declarations owned by that block. The returned bindings can be attached
/// to a hierarchy-local working specialization without promoting the block
/// to a second owning unit IR.
[[nodiscard]] SpecializedHirAssociationResult
resolve_specialized_hir_vhdl_block_associations(
    const CompiledDesign& design,
    const vhdl::GenerateRegion& block,
    const SpecializedHirUnit& parent);

/// Resolve a component instantiation's generic map against `generics` of the
/// component's generic clause, which a binding indication's generic map reads
/// (IEEE 1076-2019 7.3.2, 14.5.4).
[[nodiscard]] SpecializedHirAssociationResult
resolve_specialized_hir_vhdl_component_associations(
    const CompiledDesign& design,
    const vhdl::Instance& instance,
    std::span<const DeclarationId> generics,
    const SpecializedHirUnit& parent);

/// Resolve a VHDL package instantiation's generic map against the generic
/// declarations of its template package (IEEE 1076-2008 4.9), for a
/// hierarchy-local working specialization of the instance's objects.
[[nodiscard]] SpecializedHirAssociationResult
resolve_specialized_hir_vhdl_package_associations(
    const CompiledDesign& design,
    const vhdl::Declaration& instance,
    const vhdl::Unit& template_package,
    const SpecializedHirUnit& parent);

/// Evaluate every VHDL generate owned by the selected unit and expose its
/// selected body occurrences in hierarchy order. Iterative regions produce
/// one occurrence per genvar value; each occurrence retains the complete set
/// of enclosing hierarchy identities so callers can derive a working HIR
/// specialization with with_hierarchy_identities(). No HIR record is copied
/// or reconstructed from syntax.
[[nodiscard]] SpecializedVhdlGenerateResult
specialize_vhdl_generate_occurrences(const SpecializedHirUnit& unit);

/// Construct an empty working replacement overlay using the same validated,
/// canonical specialization metadata as make_specialized_hir_overlay().
[[nodiscard]] std::optional<SpecializedHirUnit>
make_specialized_hir_unit(
    const CompiledDesign& design,
    UnitId selected_unit,
    std::span<const SpecializedHirActualIdentity> actuals);
[[nodiscard]] std::optional<SpecializedHirUnit>
make_specialized_hir_unit(
    const CompiledDesign& design,
    UnitId selected_unit,
    std::span<const SpecializedHirNamedIdentity> canonical_actuals,
    std::span<const SpecializedHirNamedIdentity> fallback_actuals);
/// Construct a specialization after the caller has validated and frozen the
/// compiled design for one elaboration. This preserves the checked public
/// entry point while avoiding repeated whole-design validation per occurrence.
[[nodiscard]] std::optional<SpecializedHirUnit>
make_specialized_hir_unit(
    const ValidatedCompiledDesign& design,
    UnitId selected_unit,
    std::span<const SpecializedHirActualIdentity> actuals);
[[nodiscard]] std::optional<SpecializedHirUnit>
make_specialized_hir_unit(
    const ValidatedCompiledDesign& design,
    UnitId selected_unit,
    std::span<const SpecializedHirNamedIdentity> canonical_actuals,
    std::span<const SpecializedHirNamedIdentity> fallback_actuals);
std::optional<SpecializedHirUnit> make_specialized_hir_unit(
    CompiledDesign&&,
    UnitId,
    std::span<const SpecializedHirActualIdentity>) = delete;
std::optional<SpecializedHirUnit> make_specialized_hir_unit(
    CompiledDesign&&,
    UnitId,
    std::span<const SpecializedHirNamedIdentity>,
    std::span<const SpecializedHirNamedIdentity>) = delete;

} // namespace fsim::semantic

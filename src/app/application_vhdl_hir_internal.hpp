// SPDX-License-Identifier: Apache-2.0
#pragma once


#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include <functional>
#include <map>
#include <string_view>
#include <tuple>
#include <vector>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>

namespace fsim::app::application_detail {
namespace vh = semantic::vhdl;

/// The operator identity of an HIR expression (gate BD2 E7.0): the
/// operator the parser assigned to the front-end node (frontend
/// Expression::vhdl_operator), copied as range_direction is. Both HIR
/// builders store it through this one function, `output.kind` and
/// `output.text` set. Under FSIM_VERIFY_LOOKUP_INDEXES=1 it checks the one
/// invariant of the identity: the stored operator is the one the text
/// spells (vh::operator_symbol_agrees_with_text), so a node made without
/// the parser's operator (a missed synthesizer) aborts here.
inline void store_operator_symbol(
    vh::Expression& output, const frontend::Expression& input)
{
    output.operator_symbol = input.vhdl_operator;
    if (semantic::lookup_verify_enabled()
        && !vh::operator_symbol_agrees_with_text(output)) {
        semantic::lookup_mismatch(
            "VHDL HIR builder: Expression::operator_symbol (the parser's "
            "operator) and the operator its text spells");
    }
}

[[nodiscard]] vh::UnitKind vhdl_unit_kind(frontend::UnitKind kind) noexcept;
[[nodiscard]] vh::Direction vhdl_direction(
    frontend::PortDirection direction) noexcept;
[[nodiscard]] vh::ObjectClass vhdl_object_class(
    frontend::InterfaceObjectClass object_class) noexcept;

class VhdlHirBuilder final {

public:
    VhdlHirBuilder(semantic::Model& model, vh::Hir& hir);

    void add_design(const frontend::ParsedDesign& parsed);

private:
    struct Pending {
        std::string_view physical_source;
        std::size_t offset { };
        std::size_t category { };
        std::size_t index { };
        std::function<semantic::DeclarationId()> build;
    };

    // Low-level source, expression, delay, and type projection helpers are
    // implemented together in application_vhdl_hir_projection.cpp.
    [[nodiscard]] semantic::SourceSpanId source(
        const frontend::SourceSpan& span);

    [[nodiscard]] semantic::OriginId origin(
        const semantic::SourceSpanId span,
        const semantic::OriginId parent,
        const std::string_view detail);

    [[nodiscard]] semantic::UnitId scope_unit(
        const semantic::ScopeId scope) const;

    // The generate parameter `name` of the iterative generate region
    // `scope` (IEEE 1076-2019 11.8), in force from `span`'s start.
    [[nodiscard]] semantic::DeclarationId add_generate_parameter(
        const std::string_view name, const frontend::SourceSpan& span,
        const semantic::ScopeId scope, const semantic::OriginId parent,
        std::string_view written_spelling);

    [[nodiscard]] vh::Name name(
        const std::string_view spelling,
        const frontend::SourceSpan& span,
        const semantic::ScopeId scope);

    // A name an expression writes, as written: name analysis and typing
    // decide what it denotes (K3; no same-scope pre-selection).
    [[nodiscard]] vh::Name written_name(
        const std::string_view spelling,
        const frontend::SourceSpan& span);

    [[nodiscard]] std::optional<semantic::ExpressionId> expression(
        const frontend::Expression& value,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] vh::ExpressionKind expression_kind(
        const frontend::Expression& expression) const noexcept;

    [[nodiscard]] vh::DelayValue delay_value(
        std::uint64_t magnitude,
        std::uint64_t divisor,
        const std::string& unit,
        const std::optional<frontend::Expression>& input_expression,
        const frontend::SourceSpan& span,
        semantic::ScopeId scope,
        semantic::OriginId parent);

    [[nodiscard]] vh::Delay delay(
        const frontend::Delay& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);

    [[nodiscard]] vh::DisconnectionSpecification disconnection_specification(
        const frontend::VhdlDisconnectionSpecification& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);

    void add_disconnection_specifications(
        const std::vector<frontend::VhdlDisconnectionSpecification>& inputs,
        semantic::ScopeId scope,
        semantic::OriginId parent,
        std::vector<vh::DisconnectionSpecification>& output);

    [[nodiscard]] semantic::TypeId find_type(
        const semantic::ScopeId scope,
        const std::string_view name_value,
        const std::optional<semantic::SourceSpanId> exact_source = std::nullopt,
        bool* ambiguous = nullptr)
        const noexcept;

    [[nodiscard]] semantic::ValueId find_value(
        const semantic::ScopeId scope,
        const std::string_view name_value,
        const semantic::SourceSpanId exact_source) const noexcept;

    [[nodiscard]] semantic::TypeReference type_reference(
        const frontend::Type& type,
        const frontend::SourceSpan& fallback,
        const semantic::ScopeId scope);

    [[nodiscard]] vh::RangeConstraint concrete_range(
        const frontend::IntegerRange& range,
        const vh::RangeKind kind,
        const semantic::SourceSpanId span) const;

    [[nodiscard]] vh::RangeConstraint concrete_range(
        const frontend::EnumerationRange& range,
        const semantic::SourceSpanId span) const;

    [[nodiscard]] static std::optional<std::int64_t> static_integer(
        const frontend::Expression& expression);

    template <typename RangeExpression>
    [[nodiscard]] vh::RangeConstraint expression_range(
        const RangeExpression& range,
        const vh::RangeKind kind,
        const semantic::ScopeId scope,
        const semantic::OriginId parent)
    {
        const auto left = static_integer(range.left);
        const auto right = static_integer(range.right);
        bool from_bounds { };
        if constexpr (requires { range.direction_from_bounds; }) {
            from_bounds = range.direction_from_bounds;
        }
        const bool descending = from_bounds && left && right
            ? *left > *right
            : range.descending;
        const bool null = !from_bounds && left && right
            && (descending ? *left < *right : *left > *right);
        return {
            kind,
            left,
            right,
            expression(range.left, scope, parent),
            expression(range.right, scope, parent),
            descending,
            null,
            source(range.span),
            from_bounds,
        };
    }

    [[nodiscard]] vh::SubtypeIndication subtype(
        const frontend::Type& type,
        const frontend::SourceSpan& fallback,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);
    // subtype() without the written type mark.
    [[nodiscard]] vh::SubtypeIndication subtype_indication(
        const frontend::Type& type,
        const frontend::SourceSpan& fallback,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] vh::AliasSignature signature(
        const frontend::VhdlAliasSignature& input,
        const frontend::SourceSpan& fallback,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_declaration_record(
        const semantic::ScopeId scope,
        const vh::DeclarationForm form,
        const semantic::DeclarationKind common_kind,
        const std::string_view declaration_name,
        const frontend::SourceSpan& frontend_span,
        const semantic::OriginId parent,
        std::string_view written_spelling);
    void verify_written_spelling(std::string_view declaration_name,
        const frontend::SourceSpan& frontend_span,
        std::string_view written_spelling) const;

    [[nodiscard]] vh::Declaration& declaration(
        const semantic::DeclarationId id);

    [[nodiscard]] semantic::TypeId ensure_type(
        const std::string_view type_name,
        const semantic::ScopeId scope,
        const semantic::TypeKind kind,
        const vh::SubtypeIndication& base,
        const semantic::SourceSpanId span,
        const semantic::OriginId declaration_origin);

    [[nodiscard]] semantic::ValueId ensure_value(
        const std::string_view value_name,
        const semantic::ScopeId scope,
        const semantic::ValueKind kind,
        const vh::SubtypeIndication& value_type,
        const semantic::SourceSpanId span,
        const semantic::OriginId declaration_origin);

    [[nodiscard]] vh::TypeForm type_form(
        const frontend::TypeDeclarationKind kind) const noexcept;

    [[nodiscard]] semantic::DeclarationId add_mode_view_declaration(
        const frontend::TypeAliasDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_type_declaration(
        const frontend::TypeAliasDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    void add_type_payload(
        const frontend::TypeAliasDeclaration& input,
        vh::TypeDefinition& output,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    void add_predefined_attributes(
        const frontend::Type& input,
        vh::TypeDefinition& output) const;

    void add_array_payload(
        const frontend::Type& input,
        vh::TypeDefinition& output,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    void add_record_payload(
        const frontend::Type& input,
        vh::TypeDefinition& output,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    void add_indirect_type_payload(
        const frontend::Type& input,
        vh::TypeDefinition& output,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    void add_protected_payload(
        const frontend::Type& input,
        vh::TypeDefinition& output,
        const semantic::DeclarationId owner,
        const semantic::ScopeId parent_scope,
        const semantic::OriginId parent_origin);

    template <typename Input>
    [[nodiscard]] semantic::DeclarationId add_object(
        const Input& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent,
        const vh::DeclarationForm form,
        const semantic::DeclarationKind declaration_kind,
        const semantic::ValueKind value_kind,
        const vh::ObjectClass object_class,
        const vh::Direction direction,
        const std::optional<frontend::Expression>& initializer)
    {
        const auto id = add_declaration_record(scope, form,
            declaration_kind, input.name, input.span, parent,
            input.vhdl_spelling);
        auto& output = declaration(id);
        output.subtype = subtype(input.type, input.span, scope, output.origin);
        output.object_class = object_class;
        output.direction = direction;
        output.declared_value = ensure_value(
            input.name,
            scope,
            value_kind,
            *output.subtype,
            output.source,
            output.origin);
        if (initializer) {
            output.initializer = expression(*initializer, scope, output.origin);
        }
        return id;
    }

    template <typename Input>
    void attach_interface_view(
        const semantic::DeclarationId id,
        const Input& input,
        const semantic::ScopeId scope)
    {
        if (!input.vhdl_mode_view) {
            return;
        }
        vh::ModeViewInterfaceProfile profile;
        profile.form = input.vhdl_mode_view->kind
                == frontend::VhdlModeViewIndicationKind::array
            ? vh::ModeViewElementForm::array_view
            : vh::ModeViewElementForm::record_view;
        profile.view = name(
            input.vhdl_mode_view->view,
            input.vhdl_mode_view->span,
            scope);
        profile.explicit_subtype = input.vhdl_mode_view->explicit_subtype;
        profile.converse = input.vhdl_mode_view->converse;
        declaration(id).interface_view = std::move(profile);
    }

    [[nodiscard]] semantic::DeclarationId add_parameter(
        const frontend::ParameterDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);
    // Declares each anonymous part of `owner` (IEEE 1076-2019 6.5.3) as an
    // interface_type_part of `scope` and gives the part a mark selecting it.
    void add_interface_type_parts(vh::SubtypeIndication& owner,
        const frontend::Type& written, semantic::ScopeId scope,
        semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_signal(
        const frontend::SignalDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_variable(
        const frontend::VariableDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_alias(
        const frontend::SignalAliasDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] std::vector<vh::Association> associations(
        const std::vector<frontend::ParameterOverride>& inputs,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] std::vector<vh::Association> associations(
        const std::vector<frontend::PortConnection>& inputs,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::InstanceId add_instance(
        const frontend::Instance& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);

    [[nodiscard]] semantic::ScopeId nested_scope(
        const semantic::ScopeId parent_scope,
        const std::string_view scope_name,
        const semantic::SourceSpanId span,
        const semantic::OriginId scope_origin,
        semantic::ScopeRole role = semantic::ScopeRole::named,
        std::string_view spelling = {});

    [[nodiscard]] semantic::DeclarationId add_function_argument(
        const frontend::FunctionArgument& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_procedure_argument(
        const frontend::ProcedureArgument& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    template <typename Range, typename Builder>
    void add_children(
        const Range& inputs,
        const semantic::ScopeId scope,
        const semantic::OriginId parent,
        std::vector<semantic::DeclarationId>& children,
        Builder builder)
    {
        for (const auto& input : inputs) {
            children.push_back((this->*builder)(input, scope, parent));
        }
    }

    [[nodiscard]] semantic::DeclarationId add_function(
        const frontend::FunctionDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_procedure(
        const frontend::ProcedureDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    void add_statement_regions(
        const std::span<const frontend::Statement> statements,
        const semantic::ScopeId enclosing_scope,
        const semantic::OriginId enclosing_origin);

    [[nodiscard]] semantic::DeclarationId add_component_port(
        const frontend::VhdlComponentPort& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_component(
        const frontend::VhdlComponentDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_package_instance(
        const frontend::PackageInstantiation& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_local_package(
        const frontend::DesignUnit& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_attribute(
        const frontend::VhdlAttributeDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_group(
        const frontend::VhdlGroupDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_generic_function_instance(
        const frontend::GenericSubprogramInstantiation& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_generic_procedure_instance(
        const frontend::GenericSubprogramInstantiation& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_generic_function_template(
        const frontend::GenericFunctionTemplate& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] semantic::DeclarationId add_generic_procedure_template(
        const frontend::GenericProcedureTemplate& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] vh::BindingIndication binding(
        const frontend::VhdlBindingIndication& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] vh::ComponentConfiguration component_configuration(
        const frontend::VhdlComponentConfiguration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    [[nodiscard]] vh::BlockConfiguration block_configuration(
        const frontend::VhdlBlockConfiguration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent);

    void queue_body_declarations(
        const frontend::GenerateBody& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent,
        std::vector<semantic::DeclarationId>& declarations);

    void queue_vhdl_local_declarations(
        std::span<const frontend::ParameterDeclaration> constants,
        std::span<const frontend::TypeAliasDeclaration> type_aliases,
        std::span<const frontend::SignalAliasDeclaration> signal_aliases,
        std::span<const frontend::PackageInstantiation> package_instances,
        std::span<const frontend::FunctionDeclaration> functions,
        std::span<const frontend::ProcedureDeclaration> procedures,
        std::span<const frontend::VariableDeclaration> variables,
        std::span<const frontend::VhdlAttributeDeclaration> attributes,
        std::span<const frontend::VhdlGroupDeclaration> groups,
        std::optional<std::string_view> omitted_type_alias,
        semantic::ScopeId scope,
        semantic::OriginId parent,
        std::vector<semantic::DeclarationId>& declarations,
        std::span<const frontend::GenericSubprogramInstantiation>
            function_instances = { },
        std::span<const frontend::GenericSubprogramInstantiation>
            procedure_instances = { },
        std::span<const frontend::DesignUnit> local_packages = { });

    void add_generate_body(
        const frontend::GenerateBody& input,
        vh::GenerateRegion& output);

    [[nodiscard]] semantic::ProcessId add_process_skeleton(
        const frontend::Process& input,
        const semantic::ScopeId parent_scope,
        const semantic::OriginId parent_origin);

    // `alternative_region`: the region of an else, elsif or case alternative of
    // the generate statement in `parent_scope` (ScopeRole::generate_alternative).
    [[nodiscard]] vh::GenerateRegion add_generate(
        const frontend::GenerateRegion& input,
        const semantic::ScopeId parent_scope,
        const semantic::OriginId parent_origin,
        bool alternative_region = false);

    [[nodiscard]] vh::PslExpressionClass psl_expression_class(
        const frontend::VhdlPslExpressionClass kind) const noexcept;

    [[nodiscard]] vh::PslTemporalOperatorKind psl_operator_kind(
        const frontend::VhdlPslTemporalOperatorKind kind) const noexcept;

    [[nodiscard]] std::vector<std::string> psl_token_texts(
        const std::vector<frontend::Token>& tokens) const;

    [[nodiscard]] vh::PslClock psl_clock(
        const frontend::VhdlPslClock& input);

    [[nodiscard]] vh::PslAnalyzedExpression psl_expression(
        const frontend::VhdlPslAnalyzedExpression& input);

    void add_unit(
        const frontend::DesignUnit& input,
        const semantic::UnitId unit_id);

    void add_unit_declarations(
        const frontend::DesignUnit& input,
        vh::Unit& output);

    void queue_unit_declarations(
        const frontend::DesignUnit& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent,
        std::vector<semantic::DeclarationId>& declarations);

    void link_deferred_package_constants(
        const frontend::ParsedDesign& parsed);

    void rebuild_overload_sets();

    semantic::Model& model_;

    vh::Hir& hir_;

    // Seeded in semantic-value order; ensure_value appends only after adding
    // a new value, and try_emplace keeps the original first-match winner.
    using ValueLookupKey = std::tuple<semantic::ScopeId,
        semantic::SourceSpanId, std::string>;
    std::map<ValueLookupKey, semantic::ValueId> values_by_lookup_key_;

    // The unit being projected is not published into hir_ until all of its
    // declarations are complete.  Keep a non-owning view of that local unit
    // so type projection can honor its already-converted context clauses.
    const vh::Unit* current_unit_ { };

    frontend::VhdlStandard current_vhdl_standard_ {
        frontend::VhdlStandard::Vhdl2008
    };

    // Verify mode only (FSIM_VERIFY_LOOKUP_INDEXES=1): the identifier tokens
    // of the unit being projected and its span, against which
    // add_declaration_record checks each declaration's written identifier
    // (gate BD2 m44, F-K-V152).
    std::vector<std::pair<std::size_t, std::string>> verify_identifiers_;
    frontend::SourceSpan verify_unit_span_;

    bool profile_compatible_ { true };

    // BD2 E1 R2 (W5): structure-local lookup maps over the tables this
    // builder appends to (model_ and hir_ are being built, so no design
    // accessor applies). Each table is indexed lazily from the first
    // position not yet indexed (catch_up_*), which is exact because the
    // keyed fields (name, scope, source, unit library/kind/names) are set
    // before a record is appended and never rewritten while building.
    using PositionList = std::vector<std::uint32_t>;
    struct LookupKey {
        std::uint32_t first { };
        std::uint32_t second { };
        std::string name;
        [[nodiscard]] friend bool operator==(
            const LookupKey&, const LookupKey&) = default;
    };
    struct LookupKeyHash {
        [[nodiscard]] std::size_t operator()(const LookupKey& key) const noexcept
        {
            return std::hash<std::string> { }(key.name)
                ^ (static_cast<std::size_t>(key.first) * 0x9e3779b97f4a7c15ULL)
                ^ (static_cast<std::size_t>(key.second) << 17U);
        }
    };
    struct LocalLookups {
        std::size_t model_types { };
        std::unordered_map<std::string, PositionList> model_types_by_name;
        std::unordered_map<LookupKey, PositionList, LookupKeyHash>
            model_types_by_scope_name;
        std::unordered_map<LookupKey, PositionList, LookupKeyHash>
            model_types_by_source_name;
        std::size_t model_units { };
        std::unordered_map<std::string, PositionList> model_units_by_name;
        std::size_t model_instances { };
        std::unordered_map<LookupKey, semantic::InstanceId, LookupKeyHash>
            model_instance_by_key;
        std::size_t hir_units { };
        std::unordered_map<std::string, PositionList> hir_units_by_name;
        std::unordered_map<std::string, PositionList> hir_units_by_lower_name;
        std::size_t hir_declarations { };
        std::unordered_map<std::string, PositionList> hir_declarations_by_name;
        std::unordered_map<LookupKey, PositionList, LookupKeyHash>
            hir_declarations_by_scope_name;
    };
    mutable LocalLookups lookups_;
    void catch_up_model_types() const;
    void catch_up_model_units() const;
    void catch_up_model_instances() const;
    void catch_up_hir_units() const;
    void catch_up_hir_declarations() const;
        [[nodiscard]] const PositionList& positions_or_empty(
        const std::unordered_map<std::string, PositionList>& map,
        const std::string& key) const noexcept
    {
        static const PositionList none;
        const auto found = map.find(key);
        return found == map.end() ? none : found->second;
    }
    [[nodiscard]] const PositionList& positions_or_empty(
        const std::unordered_map<LookupKey, PositionList, LookupKeyHash>& map,
        const LookupKey& key) const noexcept
    {
        static const PositionList none;
        const auto found = map.find(key);
        return found == map.end() ? none : found->second;
    }
};

// The pathname of an external name's path node (IEEE 1076-2008 8.7), from
// the components the parser records (gate BE H6); nullopt for any other
// node or a generate index literal that is not a decimal integer.
[[nodiscard]] std::optional<semantic::vhdl::ExternalPathname>
vhdl_external_pathname(const frontend::Expression& path);

} // namespace fsim::app::application_detail

// SPDX-License-Identifier: Apache-2.0
#include "application_design_artifact_codec_internal.hpp"

#include "fsim/app/artifact_schema.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_identifier.hpp"

namespace fsim::app {
namespace codec_detail {

#if defined(FSIM_DESIGN_ARTIFACT_CODEC_SV_HIR) \
    || defined(FSIM_DESIGN_ARTIFACT_CODEC_VHDL_HIR)
    template <typename Id>
    bool valid_vhdl_hir_id(const Id id, const semantic::Model& semantics)
    {
        if (!id.valid()) {
            return true;
        }
        if constexpr (std::same_as<Id, semantic::SourceFileId>) {
            return id.value() < semantics.source_files().size();
        } else if constexpr (std::same_as<Id, semantic::ExpansionId>) {
            return id.value() < semantics.expansions().size();
        } else if constexpr (std::same_as<Id, semantic::SourceSpanId>) {
            return id.value() < semantics.source_spans().size();
        } else if constexpr (std::same_as<Id, semantic::OriginId>) {
            return id.value() < semantics.origins().size();
        } else if constexpr (std::same_as<Id, semantic::ScopeId>) {
            return id.value() < semantics.scopes().size();
        } else if constexpr (std::same_as<Id, semantic::UnitId>) {
            return id.value() < semantics.units().size();
        } else if constexpr (std::same_as<Id, semantic::DeclarationId>) {
            return id.value() < semantics.declarations().size();
        } else if constexpr (std::same_as<Id, semantic::TypeId>) {
            return id.value() < semantics.types().size();
        } else if constexpr (std::same_as<Id, semantic::ValueId>) {
            return id.value() < semantics.values().size();
        } else if constexpr (std::same_as<Id, semantic::ExpressionId>) {
            return id.value() < semantics.expression_identities().size();
        } else if constexpr (std::same_as<Id, semantic::StatementId>) {
            return id.value() < semantics.statement_identities().size();
        } else if constexpr (std::same_as<Id, semantic::ProcessId>) {
            return id.value() < semantics.process_identities().size();
        } else if constexpr (std::same_as<Id, semantic::InstanceId>) {
            return id.value() < semantics.instances().size();
        } else {
            return true;
        }
    }

    inline bool valid_mode_view_record_elements(
        const std::vector<semantic::vhdl::ModeViewElement>& elements)
    {
        std::vector<bool> covered(elements.size());
        for (const auto& element : elements) {
            if (!element.record_element
                || *element.record_element >= covered.size()
                || covered[*element.record_element]) {
                return false;
            }
            covered[*element.record_element] = true;
        }
        return true;
    }

    // `limit`: the running stack's room limit (stack_growth room_limit),
    // read once per walk and per new segment; 0 reads it.
    template <typename T>
    bool valid_vhdl_hir_links(
        const T& value,
        const semantic::Model& semantics,
        std::uintptr_t limit = 0U)
    {
        using Value = std::remove_cv_t<T>;
        // Nested values continue on a new stack segment when the stack is
        // nearly used up, so the nesting depth is bounded by memory. A
        // scalar or string does not nest (deep dive F3).
        if constexpr (!(std::is_arithmetic_v<Value> || std::is_enum_v<Value>
                          || std::same_as<Value, std::string>)) {
            if (limit == 0U) {
                limit = support::stack_growth_detail::room_limit();
            }
            if (!support::stack_growth_detail::has_room(limit)) {
                return support::with_stack([&] {
                    return valid_vhdl_hir_links(value, semantics,
                        support::stack_growth_detail::room_limit());
                });
            }
        }
        if constexpr (requires { value.generated_text; }) {
            if (!semantic::sv::generated_text_kind_valid(
                    value.generated_text)) {
                return false;
            }
        }
        if constexpr (requires { value.output_generated_text; }) {
            if (!semantic::sv::generated_text_kind_valid(
                    value.output_generated_text)) {
                return false;
            }
        }
        if constexpr (std::same_as<Value, semantic::sv::SvaMarker>) {
            if (!support::sva_outcome_valid(value.kind, value.outcome)) {
                return false;
            }
        }
        // A composed mode view names each element of its record type once
        // (IEEE 1076-2019 6.5.2): its elements' record element positions
        // (ModeViewElement::record_element) are below the number of
        // elements and distinct; a nested view's elements are a composed
        // view's.
        if constexpr (std::same_as<Value, semantic::vhdl::ModeViewProfile>
            || std::same_as<Value, semantic::vhdl::ModeViewInterfaceProfile>) {
            if (value.composition
                    == semantic::vhdl::ModeViewCompositionState::complete
                && !valid_mode_view_record_elements(value.elements)) {
                return false;
            }
        }
        if constexpr (std::same_as<Value, semantic::vhdl::ModeViewElement>) {
            if (!value.elements.empty()
                && !valid_mode_view_record_elements(value.elements)) {
                return false;
            }
        }
        // A typed STD.REFLECTION method call (2019 16.12) names a row of
        // the served method table.
        if constexpr (std::same_as<Value, semantic::vhdl::Expression>) {
            if (value.served_method
                && support::vhdl_reflection_method(*value.served_method)
                    == nullptr) {
                return false;
            }
            for (auto rows = value.served_receiver_methods; rows != 0U; rows >>= 16U) {
                const auto row = static_cast<std::uint16_t>(rows);
                if (!value.served_method || row == 0U
                    || support::vhdl_reflection_method(
                           static_cast<std::uint16_t>(row - 1U)) == nullptr) {
                    return false;
                }
            }
            // A record element position is stored only in a group of the
            // individual associations of a record formal (6.5.7.1).
            if ((value.kind != semantic::vhdl::ExpressionKind::aggregate
                    || value.marker
                        != support::ExpressionMarker::vhdl_formal_subelements)
                && std::ranges::any_of(value.associations,
                    [](const semantic::vhdl::AggregateAssociation& association) {
                        return association.record_element.has_value();
                    })) {
                return false;
            }
        }
        // A use clause `L.P.all` stores the denotation of its prefix with
        // the prefix's part count (Name::selected_parts; IEEE 1076-2019
        // 12.4): below the name's part count. A library clause's or a
        // context reference's name stores no prefix.
        if constexpr (std::same_as<Value, semantic::vhdl::ContextItem>) {
            for (const auto& name : value.selected_names) {
                if (name.selected_parts != 0U
                    && (value.kind != semantic::vhdl::ContextKind::use_clause
                        || name.selected_parts
                            >= support::split_vhdl_selected_name(name.text()).size())) {
                    return false;
                }
            }
        }
        // A context item name's anchored selection is a slot of the unit
        // itself (item 0); a selection's part has no overload position,
        // and an instance's component name selection has part 0.
        if constexpr (std::same_as<Value, semantic::vhdl::AnchoredReference>) {
            using Slot = semantic::vhdl::AnchoredSlot;
            if ((value.slot == Slot::context_name_selected
                    || value.slot == Slot::context_name_overload)
                && (value.item != 0U
                    || (value.slot == Slot::context_name_selected
                        && semantic::vhdl::context_part_overload(value.part) != 0U))) {
                return false;
            }
            if (value.slot == Slot::instance_target_selected && value.part != 0U) {
                return false;
            }
        }
        if constexpr (std::same_as<Value, semantic::sv::SourceToken>) {
            return value.source.valid()
                && value.source.value() < semantics.source_spans().size()
                && value.kind <= static_cast<std::uint16_t>(
                    frontend::TokenKind::EndOfFile)
                && (value.generated_text
                        == semantic::sv::GeneratedTextKind::none
                    || value.kind == static_cast<std::uint16_t>(
                        frontend::TokenKind::StringLiteral));
        } else if constexpr (
            std::same_as<Value, semantic::sv::GeneratedTextKind>) {
            return semantic::sv::generated_text_kind_valid(value);
        } else if constexpr (DenseId<Value>) {
            return valid_vhdl_hir_id(value, semantics);
        } else if constexpr (std::is_enum_v<Value>) {
            return valid_archive_enum(value);
        } else if constexpr (
            std::is_arithmetic_v<Value> || std::same_as<Value, std::string>
            || std::same_as<Value, std::filesystem::path>
            || std::same_as<Value, runtime::PackedLogic4>
            || std::same_as<Value, support::SymbolId>) {
            return true;
        } else if constexpr (IsVector<Value>::value
            || IsSpan<Value>::value || IsArray<Value>::value) {
            return std::ranges::all_of(value, [&](const auto& item) {
                return valid_vhdl_hir_links(item, semantics, limit);
            });
        } else if constexpr (IsOptional<Value>::value) {
            return !value
                || valid_vhdl_hir_links(*value, semantics, limit);
        } else if constexpr (IsVariant<Value>::value) {
            return std::visit(
                [&](const auto& item) {
                    return valid_vhdl_hir_links(item, semantics, limit);
                },
                value);
        } else if constexpr (IsPair<Value>::value) {
            return valid_vhdl_hir_links(value.first, semantics, limit)
                && valid_vhdl_hir_links(value.second, semantics, limit);
        } else if constexpr (IsSharedPtr<Value>::value) {
            return !value
                || valid_vhdl_hir_links(*value, semantics, limit);
        } else if constexpr (StorageWrapper<Value>) {
            return valid_vhdl_hir_links(value.storage, semantics, limit);
        } else if constexpr (requires { archive_fields(value); }) {
            bool valid = true;
            std::apply(
                [&](const auto&... fields) {
                    ((valid = valid
                             && valid_vhdl_hir_links(fields, semantics, limit)),
                        ...);
                },
                archive_fields(value));
            return valid;
        } else if constexpr (std::is_aggregate_v<Value>) {
            bool valid = true;
            boost::pfr::for_each_field(value, [&](const auto& field) {
                valid = valid
                    && valid_vhdl_hir_links(field, semantics, limit);
            });
            return valid;
        } else {
            return false;
        }
    }

    template <typename Records, typename Projection>
    bool unique_required_ids(const Records& records, Projection projection)
    {
        std::set<std::uint32_t> identities;
        return std::ranges::all_of(records, [&](const auto& record) {
            const auto id = std::invoke(projection, record);
            return id.valid() && identities.insert(id.value()).second;
        });
    }

    template <typename Records>
    auto validation_span(const Records& records)
    {
        using Record = typename Records::value_type;
        if constexpr (requires { records.source(); }) {
            return records.source();
        } else {
            return std::span<const Record> {
                records.data(), records.size() };
        }
    }

#endif

#if defined(FSIM_DESIGN_ARTIFACT_CODEC_VHDL_HIR)
    template <typename State>
    bool valid_vhdl_hir_state(
        const State& state,
        const semantic::Model& semantics)
    {
        return valid_vhdl_hir_links(state, semantics)
            && semantic::vhdl::top_level_hir_collections_well_formed(
                semantics,
                { state.declarations, state.overload_sets,
                    state.instances })
            && unique_required_ids(state.units, &semantic::vhdl::Unit::id)
            && unique_required_ids(
                state.declarations, &semantic::vhdl::Declaration::id)
            && unique_required_ids(state.types, &semantic::vhdl::TypeDefinition::id)
            && unique_required_ids(
                state.expressions, &semantic::vhdl::Expression::id)
            && unique_required_ids(
                state.statements, &semantic::vhdl::Statement::id)
            && unique_required_ids(state.processes, &semantic::vhdl::Process::id);
    }

#endif

#if defined(FSIM_DESIGN_ARTIFACT_CODEC_SV_HIR)
    template <typename State>
    std::string systemverilog_hir_state_error(
        const State& state,
        const semantic::Model& semantics)
    {
        const auto invalid_record = [&](const auto& records,
                                        const std::string_view name)
            -> std::string {
            for (std::size_t index { }; index < records.size(); ++index) {
                if (!valid_vhdl_hir_links(records[index], semantics)) {
                    if constexpr (std::same_as<
                                      std::remove_cvref_t<decltype(
                                          records[index])>,
                                      semantic::sv::Declaration>) {
                        std::size_t field_index { };
                        std::optional<std::size_t> invalid_field;
                        boost::pfr::for_each_field(
                            records[index], [&](const auto& field) {
                                if (!invalid_field
                                    && !valid_vhdl_hir_links(
                                        field, semantics)) {
                                    invalid_field = field_index;
                                }
                                ++field_index;
                        });
                        if (invalid_field) {
                            constexpr std::array declaration_field_names {
                                "id", "scope", "form", "name", "source",
                                "origin", "declared_type", "declared_value",
                                "type", "default_type", "initializer",
                                "delay", "drive_zero", "drive_one",
                                "charge_strength", "charge_decay",
                                "direction", "const_reference",
                                "static_reference", "interface_type",
                                "modport", "lifetime", "nested_scope",
                                "callable", "children", "statements",
                                "array_parameter", "array_local_parameter",
                                "local_type_parameter", "uvm_role",
                                "synthesized",
                            };
                            const auto field_name
                                = *invalid_field
                                      < declaration_field_names.size()
                                ? declaration_field_names[*invalid_field]
                                : "unknown";
                            return std::string { name } + " record "
                                + std::to_string(index) + " field "
                                + std::to_string(*invalid_field) + " ("
                                + field_name + ")"
                                + " has invalid links, enums, or origins";
                        }
                    }
                    return std::string { name } + " record "
                        + std::to_string(index)
                        + " has invalid links, enums, or origins";
                }
            }
            return { };
        };
        for (const auto& error : {
                 invalid_record(state.units, "unit"),
                 invalid_record(state.declarations, "declaration"),
                 invalid_record(state.types, "type"),
                 invalid_record(state.expressions, "expression"),
                 invalid_record(state.statements, "statement"),
                 invalid_record(state.processes, "process"),
                 invalid_record(state.classes, "class"),
                 invalid_record(state.instances, "instance"),
                 invalid_record(state.udps, "UDP"),
                 invalid_record(state.dpi_declarations, "DPI"),
                 invalid_record(
                     state.covergroup_instances, "covergroup instance") }) {
            if (!error.empty()) {
                return error;
            }
        }
        for (std::size_t index { }; index < state.statements.size(); ++index) {
            const auto& statement = state.statements[index];
            if (statement.imports.empty()) {
                continue;
            }
            if (statement.kind != semantic::sv::StatementKind::block
                || !statement.nested_scope) {
                return "block imports are attached to a statement without a "
                       "nested block scope";
            }
            for (const auto& import : statement.imports) {
                if (import.package.spelling.empty()
                    || import.wildcard == import.member.has_value()
                    || (import.member
                        && import.member->spelling.empty())) {
                    return "block imports contain an invalid package/member "
                           "selection";
                }
            }
        }
        if (!semantic::sv::top_level_hir_collections_well_formed(
                semantics,
                { validation_span(state.instances),
                    validation_span(state.udps),
                    validation_span(state.dpi_declarations),
                    validation_span(state.covergroup_instances) })) {
            return "top-level instance, UDP, DPI, or coverage records are invalid";
        }
        if (auto error = semantic::sv::class_hir_error(
                semantics, validation_span(state.units),
                validation_span(state.declarations),
                validation_span(state.statements),
                validation_span(state.classes));
            !error.empty()) {
            return error;
        }
        if (!unique_required_ids(state.units, &semantic::sv::Unit::id)) {
            return "unit IDs are missing or duplicated";
        }
        if (!unique_required_ids(
                state.declarations, &semantic::sv::Declaration::id)) {
            return "declaration IDs are missing or duplicated";
        }
        if (!unique_required_ids(
                state.types, &semantic::sv::TypeDefinition::id)) {
            return "type IDs are missing or duplicated";
        }
        if (!unique_required_ids(
                state.expressions, &semantic::sv::Expression::id)) {
            return "expression IDs are missing or duplicated";
        }
        if (!unique_required_ids(
                state.statements, &semantic::sv::Statement::id)) {
            return "statement IDs are missing or duplicated";
        }
        if (!unique_required_ids(
                state.processes, &semantic::sv::Process::id)) {
            return "process IDs are missing or duplicated";
        }
        for (const auto& unit : state.units) {
            if (!unit.port_slots) {
                continue;
            }
            std::unordered_map<std::string_view, std::size_t> slot_counts;
            for (const auto& slot : *unit.port_slots) {
                if (slot) {
                    ++slot_counts[*slot];
                }
            }
            for (const auto& [name, count] : slot_counts) {
                if (name.empty() || count != 1U) {
                    return "unit port slots contain an empty or duplicate "
                           "port name";
                }
            }
            std::unordered_map<std::string_view, std::size_t> declared_ports;
            for (const auto id : unit.declarations) {
                const auto declaration = std::ranges::find(
                    state.declarations, id,
                    &semantic::sv::Declaration::id);
                if (declaration != state.declarations.end()
                    && (*declaration).scope == unit.scope
                    && (*declaration).form
                        == semantic::sv::DeclarationForm::port) {
                    ++declared_ports[(*declaration).name];
                }
            }
            if (declared_ports.size() != slot_counts.size()) {
                return "unit port slots do not name every port declaration";
            }
            for (const auto& [name, count] : declared_ports) {
                const auto slot = slot_counts.find(name);
                if (count != 1U || slot == slot_counts.end()
                    || slot->second != 1U) {
                    return "unit port slots disagree with port declarations";
                }
            }
        }
        return { };
    }

    template <typename State>
    bool valid_systemverilog_hir_state(
        const State& state,
        const semantic::Model& semantics)
    {
        return systemverilog_hir_state_error(state, semantics).empty();
    }

#endif


} // namespace codec_detail

using namespace codec_detail;

#if defined(FSIM_DESIGN_ARTIFACT_CODEC_SV_HIR)
namespace codec_detail {

std::optional<std::string> serialize_systemverilog_constraint_hir_state(
    const SystemVerilogConstraintHirView& state,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics)
{
    if (const auto error = systemverilog_hir_state_error(
            state, semantics);
        !error.empty()) {
        diagnostics.error(
            std::string { kCode },
            "SystemVerilog HIR state is structurally invalid: " + error);
        return std::nullopt;
    }
    return serialize(
        "FSIMSVCH", kSystemVerilogConstraintHirStateSchema,
        state, diagnostics);
}

} // namespace codec_detail

std::optional<std::string> serialize_systemverilog_constraint_hir_state(
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics)
{
    const SystemVerilogConstraintHirView state {
        hir.units(),
        hir.declarations(),
        hir.types(),
        hir.expressions(),
        hir.statements(),
        hir.processes(),
        hir.classes(),
        hir.instances(),
        hir.udps(),
        hir.dpi_declarations(),
        hir.covergroup_instances()
    };
    return codec_detail::serialize_systemverilog_constraint_hir_state(
        state, semantics, diagnostics);
}

std::optional<semantic::sv::Hir>
deserialize_systemverilog_constraint_hir_state(
    const std::string_view bytes,
    std::string source_name,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics)
{
    return translate_decode_allocation_failure<semantic::sv::Hir>(
        source_name, diagnostics, [&] {
            auto budget = DecodeBudget::for_payload(bytes.size());
            return deserialize_systemverilog_constraint_hir_state_with_budget(
                bytes, source_name, semantics, diagnostics, budget);
        });
}

namespace codec_detail {

std::optional<semantic::sv::Hir>
deserialize_systemverilog_constraint_hir_state_with_budget(
    const std::string_view bytes,
    std::string source_name,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics,
    DecodeBudget& budget)
{
    auto state = deserialize<SystemVerilogConstraintHirState>(
        "FSIMSVCH", kSystemVerilogConstraintHirStateSchema,
        bytes, std::move(source_name), diagnostics, &budget);
    // A trusted load skips the structural checks the producer ran before
    // serializing the state (FSIM_VERIFY_ARTIFACT=1 keeps them).
    if (!state
        || (!semantic::TrustedCompiledHirLoad::active()
            && !valid_systemverilog_hir_state(*state, semantics))) {
        if (state && !diagnostics.has_error()) {
            diagnostics.error(
                std::string { kCode },
                "SystemVerilog HIR state is structurally invalid");
        }
        return std::nullopt;
    }
    semantic::sv::Hir hir;
    hir.mutable_units() = std::move(state->units);
    hir.mutable_declarations() = std::move(state->declarations);
    hir.mutable_types() = std::move(state->types);
    hir.mutable_expressions() = std::move(state->expressions);
    hir.mutable_statements() = std::move(state->statements);
    hir.mutable_processes() = std::move(state->processes);
    hir.mutable_classes() = std::move(state->classes);
    hir.mutable_instances() = std::move(state->instances);
    hir.mutable_udps() = std::move(state->udps);
    hir.mutable_dpi_declarations() = std::move(state->dpi_declarations);
    hir.mutable_covergroup_instances()
        = std::move(state->covergroup_instances);
    return hir;
}

} // namespace codec_detail

#endif

#if defined(FSIM_DESIGN_ARTIFACT_CODEC_VHDL_HIR)
namespace codec_detail {

std::optional<std::string> serialize_vhdl_hir_state(
    const VhdlHirView& state,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics)
{
    if (!valid_vhdl_hir_state(state, semantics)) {
        diagnostics.error(
            std::string { kCode },
            "VHDL/PSL HIR state is structurally inconsistent with semantic state");
        return std::nullopt;
    }
    return serialize("FSIMVHIR", kVhdlHirStateSchema, state, diagnostics);
}

} // namespace codec_detail

std::optional<std::string> serialize_vhdl_hir_state(
    const semantic::vhdl::Hir& hir,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics)
{
    const VhdlHirView state {
        hir.units(),
        hir.declarations(),
        hir.types(),
        hir.overload_sets(),
        hir.expressions(),
        hir.statements(),
        hir.processes(),
        hir.instances()
    };
    return codec_detail::serialize_vhdl_hir_state(
        state, semantics, diagnostics);
}

std::optional<semantic::vhdl::Hir> deserialize_vhdl_hir_state(
    const std::string_view bytes,
    std::string source_name,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics)
{
    return translate_decode_allocation_failure<semantic::vhdl::Hir>(
        source_name, diagnostics, [&] {
            auto budget = DecodeBudget::for_payload(bytes.size());
            return deserialize_vhdl_hir_state_with_budget(
                bytes, source_name, semantics, diagnostics, budget);
        });
}

namespace codec_detail {

std::optional<semantic::vhdl::Hir> deserialize_vhdl_hir_state_with_budget(
    const std::string_view bytes,
    std::string source_name,
    const semantic::Model& semantics,
    diagnostic::Engine& diagnostics,
    DecodeBudget& budget)
{
    auto state = deserialize<VhdlHirState>(
        "FSIMVHIR", kVhdlHirStateSchema, bytes, std::move(source_name),
        diagnostics, &budget);
    // Trusted loads skip the structural walk; verify mode keeps it.
    if (!state
        || (!elaboration::detail::TrustedArtifactLoad::active()
            && !valid_vhdl_hir_state(*state, semantics))) {
        if (state && !diagnostics.has_error()) {
            diagnostics.error(
                std::string { kCode },
                "VHDL/PSL HIR state is structurally inconsistent with semantic state");
        }
        return std::nullopt;
    }
    semantic::vhdl::Hir hir;
    hir.mutable_units() = std::move(state->units);
    hir.mutable_declarations() = std::move(state->declarations);
    hir.mutable_types() = std::move(state->types);
    hir.mutable_overload_sets() = std::move(state->overload_sets);
    hir.mutable_expressions() = std::move(state->expressions);
    hir.mutable_statements() = std::move(state->statements);
    hir.mutable_processes() = std::move(state->processes);
    hir.mutable_instances() = std::move(state->instances);
    return hir;
}

} // namespace codec_detail

#endif

namespace codec_detail {

// Writes the FSIMCHIR bundle in one pass: each inner state goes straight into
// the outer buffer behind a patched u64 length (the layout of a u64-prefixed
// string), followed by the dependencies and references.
std::optional<std::string> serialize_compiled_hir_bundle_parts(
    const semantic::Model& semantics,
    const SystemVerilogConstraintHirView& systemverilog,
    const VhdlHirView& vhdl,
    const std::span<const semantic::CompiledDependency> dependencies,
    const std::span<const semantic::CompiledReference> references,
    diagnostic::Engine& diagnostics,
    const bool check_states)
{
    const auto records = model_records_view(semantics);
    constexpr std::string_view magic = "FSIMCHIR";
    std::size_t capacity = add_serialization_capacity(
        add_serialization_capacity(magic.size(), sizeof(std::uint32_t)),
        add_serialization_capacity(
            serialization_capacity_hint(dependencies),
            serialization_capacity_hint(references)));
    for (const auto hint : { serialization_capacity_hint(records),
             serialization_capacity_hint(systemverilog),
             serialization_capacity_hint(vhdl) }) {
        capacity = add_serialization_capacity(
            capacity, add_serialization_capacity(
                          sizeof(std::uint64_t) + 8U + sizeof(std::uint32_t),
                          hint));
    }
    Writer writer { capacity };
    writer.raw(magic);
    writer.write(kCompiledHirBundleSchema);
    const auto write_inner = [&](const std::string_view inner_magic,
                                 const std::uint32_t schema,
                                 const auto& value) {
        const auto at = writer.begin_length_prefixed();
        writer.raw(inner_magic);
        writer.write(schema);
        writer.write(value);
        if (!writer.failure().empty()) {
            diagnostics.error(std::string { kCode }, writer.failure());
            return false;
        }
        writer.end_length_prefixed(at);
        return true;
    };
    bool ok = portable_semantics(semantics.source_files(), diagnostics)
        && write_inner("FSIMSEM1", kSemanticStateSchema, records);
    if (const auto error = check_states
            ? systemverilog_hir_state_error(systemverilog, semantics)
            : std::string { };
        !error.empty()) {
        diagnostics.error(
            std::string { kCode },
            "SystemVerilog HIR state is structurally invalid: " + error);
        ok = false;
    } else if (ok) {
        ok = write_inner("FSIMSVCH", kSystemVerilogConstraintHirStateSchema,
            systemverilog);
    }
    if (check_states && !valid_vhdl_hir_state(vhdl, semantics)) {
        diagnostics.error(
            std::string { kCode },
            "VHDL/PSL HIR state is structurally inconsistent with semantic state");
        ok = false;
    } else if (ok) {
        ok = write_inner("FSIMVHIR", kVhdlHirStateSchema, vhdl);
    }
    if (!ok) {
        return std::nullopt;
    }
    writer.write(dependencies);
    writer.write(references);
    if (!writer.failure().empty()) {
        diagnostics.error(std::string { kCode }, writer.failure());
        return std::nullopt;
    }
    return std::move(writer).finish();
}

namespace {

// Discards what is written, counting it: the size of a nested state, found
// before the state is streamed after its length prefix.
class CountingBuffer final : public std::streambuf {
public:
    [[nodiscard]] std::uint64_t count() const noexcept { return count_; }

protected:
    std::streamsize xsputn(const char*, const std::streamsize size) override
    {
        count_ += static_cast<std::uint64_t>(size);
        return size;
    }
    int_type overflow(const int_type character) override
    {
        if (!traits_type::eq_int_type(character, traits_type::eof())) {
            ++count_;
        }
        return traits_type::not_eof(character);
    }

private:
    std::uint64_t count_ { };
};

// Passes what is written on to `target`, counting it.
class ForwardingCounter final : public std::streambuf {
public:
    explicit ForwardingCounter(std::streambuf* const target) noexcept
        : target_(target)
    {
    }
    [[nodiscard]] std::uint64_t count() const noexcept { return count_; }

protected:
    std::streamsize xsputn(const char* const data, const std::streamsize size) override
    {
        const auto written = target_->sputn(data, size);
        count_ += static_cast<std::uint64_t>(written);
        return written;
    }
    int_type overflow(const int_type character) override
    {
        if (traits_type::eq_int_type(character, traits_type::eof())) {
            return traits_type::not_eof(character);
        }
        if (traits_type::eq_int_type(target_->sputc(traits_type::to_char_type(character)),
                traits_type::eof())) {
            return traits_type::eof();
        }
        ++count_;
        return character;
    }
    int sync() override { return target_->pubsync(); }

private:
    std::streambuf* target_;
    std::uint64_t count_ { };
};

// The bytes serialize_compiled_hir_bundle_parts makes, streamed (C4): the
// semantic and SystemVerilog states are small and encoded in memory for
// their length prefixes; the VHDL state, the largest, is sized by a counting
// pass and then written straight to `output`, never held whole.
bool stream_compiled_hir_bundle_parts(
    const semantic::Model& semantics,
    const SystemVerilogConstraintHirView& systemverilog,
    const VhdlHirView& vhdl,
    const std::span<const semantic::CompiledDependency> dependencies,
    const std::span<const semantic::CompiledReference> references,
    std::ostream& output,
    diagnostic::Engine& diagnostics,
    const bool check_states)
{
    const auto records = model_records_view(semantics);
    if (!portable_semantics(semantics.source_files(), diagnostics)) {
        return false;
    }
    if (const auto error = check_states
            ? systemverilog_hir_state_error(systemverilog, semantics)
            : std::string { };
        !error.empty()) {
        diagnostics.error(
            std::string { kCode },
            "SystemVerilog HIR state is structurally invalid: " + error);
        return false;
    }
    if (check_states && !valid_vhdl_hir_state(vhdl, semantics)) {
        diagnostics.error(
            std::string { kCode },
            "VHDL/PSL HIR state is structurally inconsistent with semantic state");
        return false;
    }
    const auto failed = [&](const Writer& writer) {
        if (!writer.failure().empty()) {
            diagnostics.error(std::string { kCode }, writer.failure());
            return true;
        }
        return false;
    };
    // Each inner state is encoded twice: once into a counter for its length
    // prefix, then straight into the output (C4: none of the three is held
    // whole; cr_fc's semantic state alone held 50 MB at the elaboration's
    // peak). The bytes streamed are counted again on the way out, so a
    // length prefix that does not match them is never published.
    const auto stream_state = [&](const auto& write_state) {
        CountingBuffer counted;
        std::ostream counting { &counted };
        {
            Writer counter { &counting, nullptr };
            write_state(counter);
            (void)counter.complete();
            if (failed(counter)) {
                return false;
            }
        }
        const auto size = counted.count();
        {
            Writer prefix { &output, nullptr };
            prefix.u64(size);
            (void)prefix.complete();
            if (failed(prefix)) {
                return false;
            }
        }
        ForwardingCounter forwarded { output.rdbuf() };
        std::ostream forwarding { &forwarded };
        Writer state { &forwarding, nullptr };
        write_state(state);
        (void)state.complete();
        if (failed(state)) {
            return false;
        }
        if (!forwarding || forwarded.count() != size) {
            diagnostics.error(std::string { kCode },
                "compiled HIR bundle state size changed while streaming");
            return false;
        }
        return true;
    };
    {
        Writer head { &output, nullptr };
        head.raw("FSIMCHIR");
        head.write(kCompiledHirBundleSchema);
        (void)head.complete();
        if (failed(head)) {
            return false;
        }
    }
    if (!stream_state([&](Writer& writer) {
            writer.raw("FSIMSEM1");
            writer.write(kSemanticStateSchema);
            writer.write(records);
        })
        || !stream_state([&](Writer& writer) {
               writer.raw("FSIMSVCH");
               writer.write(kSystemVerilogConstraintHirStateSchema);
               writer.write(systemverilog);
           })
        || !stream_state([&](Writer& writer) {
               writer.raw("FSIMVHIR");
               writer.write(kVhdlHirStateSchema);
               writer.write(vhdl);
           })) {
        return false;
    }
    Writer tail { &output, nullptr };
    tail.write(dependencies);
    tail.write(references);
    (void)tail.complete();
    return !failed(tail) && static_cast<bool>(output);
}

std::optional<std::string> serialize_design_hir_bundle(
    const semantic::CompiledDesign& design,
    diagnostic::Engine& diagnostics,
    const bool check)
{
    if (check && !design.valid()) {
        diagnostics.error(
            std::string { kCode },
            "compiled HIR bundle is structurally invalid");
        return std::nullopt;
    }
    const SystemVerilogConstraintHirView systemverilog {
        design.systemverilog_hir.units(),
        design.systemverilog_hir.declarations(),
        design.systemverilog_hir.types(),
        design.systemverilog_hir.expressions(),
        design.systemverilog_hir.statements(),
        design.systemverilog_hir.processes(),
        design.systemverilog_hir.classes(),
        design.systemverilog_hir.instances(),
        design.systemverilog_hir.udps(),
        design.systemverilog_hir.dpi_declarations(),
        design.systemverilog_hir.covergroup_instances()
    };
    const VhdlHirView vhdl {
        design.vhdl_hir.units(),
        design.vhdl_hir.declarations(),
        design.vhdl_hir.types(),
        design.vhdl_hir.overload_sets(),
        design.vhdl_hir.expressions(),
        design.vhdl_hir.statements(),
        design.vhdl_hir.processes(),
        design.vhdl_hir.instances()
    };
    return serialize_compiled_hir_bundle_parts(
        design.semantics, systemverilog, vhdl, design.dependencies(),
        design.references(), diagnostics, check);
}

bool stream_design_hir_bundle(
    const semantic::CompiledDesign& design,
    std::ostream& output,
    diagnostic::Engine& diagnostics,
    const bool check)
{
    if (check && !design.valid()) {
        diagnostics.error(
            std::string { kCode },
            "compiled HIR bundle is structurally invalid");
        return false;
    }
    const SystemVerilogConstraintHirView systemverilog {
        design.systemverilog_hir.units(),
        design.systemverilog_hir.declarations(),
        design.systemverilog_hir.types(),
        design.systemverilog_hir.expressions(),
        design.systemverilog_hir.statements(),
        design.systemverilog_hir.processes(),
        design.systemverilog_hir.classes(),
        design.systemverilog_hir.instances(),
        design.systemverilog_hir.udps(),
        design.systemverilog_hir.dpi_declarations(),
        design.systemverilog_hir.covergroup_instances()
    };
    const VhdlHirView vhdl {
        design.vhdl_hir.units(),
        design.vhdl_hir.declarations(),
        design.vhdl_hir.types(),
        design.vhdl_hir.overload_sets(),
        design.vhdl_hir.expressions(),
        design.vhdl_hir.statements(),
        design.vhdl_hir.processes(),
        design.vhdl_hir.instances()
    };
    return stream_compiled_hir_bundle_parts(design.semantics, systemverilog,
        vhdl, design.dependencies(), design.references(), output, diagnostics,
        check);
}

} // namespace

} // namespace codec_detail

std::optional<std::string> serialize_compiled_hir_bundle(
    const semantic::CompiledDesign& design,
    diagnostic::Engine& diagnostics)
{
    return codec_detail::serialize_design_hir_bundle(
        design, diagnostics, true);
}

std::optional<std::string> serialize_elaborated_compiled_hir_bundle(
    const semantic::CompiledDesign& design,
    diagnostic::Engine& diagnostics)
{
    // Elaboration consumed validated inputs; the walks are a verify-mode net.
    return codec_detail::serialize_design_hir_bundle(design, diagnostics,
        elaboration::detail::TrustedArtifactLoad::verify_requested());
}

bool serialize_elaborated_compiled_hir_bundle(
    const semantic::CompiledDesign& design,
    std::ostream& output,
    diagnostic::Engine& diagnostics)
{
    return codec_detail::stream_design_hir_bundle(design, output, diagnostics,
        elaboration::detail::TrustedArtifactLoad::verify_requested());
}

std::optional<semantic::CompiledDesign> deserialize_compiled_hir_bundle(
    const std::string_view bytes,
    std::string source_name,
    diagnostic::Engine& diagnostics)
{
    return translate_decode_allocation_failure<semantic::CompiledDesign>(
        source_name, diagnostics, [&] {
            auto budget = DecodeBudget::for_payload(bytes.size());
            return deserialize_compiled_hir_bundle_with_budget(
                bytes, source_name, diagnostics, budget);
        });
}

std::optional<semantic::CompiledDesign>
deserialize_compiled_hir_bundle_without_vhdl(
    const std::string_view bytes,
    std::string source_name,
    diagnostic::Engine& diagnostics)
{
    return translate_decode_allocation_failure<semantic::CompiledDesign>(
        source_name, diagnostics, [&] {
            auto budget = DecodeBudget::for_payload(bytes.size());
            return deserialize_compiled_hir_bundle_with_budget(
                bytes, source_name, diagnostics, budget, false);
        });
}

std::optional<std::string_view> compiled_hir_bundle_vhdl_state(
    const std::string_view bytes)
{
    codec_detail::Reader reader { bytes };
    std::uint32_t schema { };
    std::string_view semantic_state;
    std::string_view systemverilog_hir_state;
    std::string_view vhdl_hir_state;
    if (!reader.raw("FSIMCHIR") || !reader.read(schema)
        || schema != kCompiledHirBundleSchema
        || !reader.string_slice(semantic_state)
        || !reader.string_slice(systemverilog_hir_state)
        || !reader.string_slice(vhdl_hir_state)) {
        return std::nullopt;
    }
    return vhdl_hir_state;
}

std::optional<std::vector<semantic::sv::Expression>>
deserialize_trusted_systemverilog_hir_expressions(
    const std::string_view bundle,
    std::string source_name,
    diagnostic::Engine& diagnostics)
{
    // The bundle's layout (serialize_compiled_hir_bundle_parts): the
    // SystemVerilog state is the second inner state.
    codec_detail::Reader reader { bundle };
    std::uint32_t schema { };
    std::string_view semantic_state;
    std::string_view systemverilog_state;
    if (!reader.raw("FSIMCHIR") || !reader.read(schema)
        || schema != kCompiledHirBundleSchema
        || !reader.string_slice(semantic_state)
        || !reader.string_slice(systemverilog_state)) {
        return std::nullopt;
    }
    return translate_decode_allocation_failure<std::vector<semantic::sv::Expression>>(
        source_name, diagnostics,
        [&]() -> std::optional<std::vector<semantic::sv::Expression>> {
            auto budget = DecodeBudget::for_payload(systemverilog_state.size());
            auto state = codec_detail::deserialize<codec_detail::SystemVerilogConstraintHirState>(
                "FSIMSVCH", kSystemVerilogConstraintHirStateSchema, systemverilog_state,
                source_name + ":systemverilog-hir", diagnostics, &budget);
            if (!state) {
                return std::nullopt;
            }
            return std::move(state->expressions);
        });
}

std::optional<semantic::vhdl::Hir> deserialize_trusted_vhdl_hir_state(
    const std::string_view state,
    std::string source_name,
    diagnostic::Engine& diagnostics)
{
    return translate_decode_allocation_failure<semantic::vhdl::Hir>(
        source_name, diagnostics, [&]() -> std::optional<semantic::vhdl::Hir> {
            auto budget = DecodeBudget::for_payload(state.size());
            // Trusted: the semantic model is only read by the structural
            // checks, which a trusted load skips.
            const elaboration::detail::TrustedArtifactLoad trusted;
            const semantic::Model unread;
            return codec_detail::deserialize_vhdl_hir_state_with_budget(
                state, source_name + ":vhdl-hir", unread, diagnostics, budget);
        });
}

std::optional<std::string> compiled_hir_bundle_outdated(
    const std::string_view bytes)
{
    // Only the identity headers are read: the bundle's own, then each
    // length-prefixed inner state's magic and schema.
    using codec_detail::Reader;
    Reader reader { bytes };
    std::uint32_t schema { };
    if (!reader.raw("FSIMCHIR") || !reader.read(schema)) {
        return std::nullopt;
    }
    if (schema != kCompiledHirBundleSchema) {
        return "compiled-HIR bundle schema " + std::to_string(schema)
            + ", this build reads " + std::to_string(kCompiledHirBundleSchema);
    }
    struct Inner {
        std::string_view magic;
        std::string_view label;
        std::uint32_t required;
    };
    for (const auto& inner : { Inner { "FSIMSEM1", "semantic", kSemanticStateSchema },
             Inner { "FSIMSVCH", "SystemVerilog HIR",
                 kSystemVerilogConstraintHirStateSchema },
             Inner { "FSIMVHIR", "VHDL HIR", kVhdlHirStateSchema } }) {
        std::string_view slice;
        if (!reader.string_slice(slice)) {
            return std::nullopt;
        }
        Reader state { slice };
        std::uint32_t found { };
        if (!state.raw(inner.magic) || !state.read(found)) {
            return std::nullopt;
        }
        if (found != inner.required) {
            return std::string { inner.label } + " schema " + std::to_string(found)
                + ", this build reads " + std::to_string(inner.required);
        }
    }
    return std::nullopt;
}

namespace codec_detail {

std::optional<semantic::CompiledDesign>
deserialize_compiled_hir_bundle_with_budget(
    const std::string_view bytes,
    const std::string& source_name,
    diagnostic::Engine& diagnostics,
    DecodeBudget& budget,
    const bool decode_vhdl)
{
    // Layout written by serialize_compiled_hir_bundle_parts; the three inner
    // states are read as views of the input instead of copies.
    Reader reader { bytes, &budget };
    std::uint32_t schema { };
    std::string_view semantic_state;
    std::string_view systemverilog_hir_state;
    std::string_view vhdl_hir_state;
    CompiledHirBundleDecoded state;
    if (!reader.raw("FSIMCHIR") || !reader.read(schema)
        || schema != kCompiledHirBundleSchema
        || !reader.string_slice(semantic_state)
        || !reader.string_slice(systemverilog_hir_state)
        || !reader.string_slice(vhdl_hir_state)
        || !reader.read(state.dependencies)
        || !reader.read(state.references) || reader.remaining() != 0) {
        auto message = reader.failure();
        if (message.empty() && schema != kCompiledHirBundleSchema) {
            message = diagnostic::unsupported_artifact_identity(
                "design state FSIMCHIR",
                "schema " + std::to_string(schema),
                "schema " + std::to_string(kCompiledHirBundleSchema),
                "compiled-HIR bundle");
        } else if (message.empty()) {
            message = "design state contains trailing bytes";
        }
        diagnostics.error(
            std::string { kCode }, std::move(message),
            { std::string { source_name }, { 1, 1, 0 }, { 1, 1, 0 } });
        return std::nullopt;
    }
    auto semantics = deserialize_semantic_state_with_budget(
        semantic_state, source_name + ":semantics", diagnostics, budget);
    if (!semantics) {
        return std::nullopt;
    }
    auto systemverilog
        = deserialize_systemverilog_constraint_hir_state_with_budget(
        systemverilog_hir_state,
        source_name + ":systemverilog-hir", *semantics, diagnostics, budget);
    auto vhdl = decode_vhdl
        ? deserialize_vhdl_hir_state_with_budget(
              vhdl_hir_state,
              source_name + ":vhdl-hir", *semantics, diagnostics, budget)
        : std::optional<semantic::vhdl::Hir> { semantic::vhdl::Hir { } };
    if (!systemverilog || !vhdl) {
        return std::nullopt;
    }
    semantic::CompiledDesign design {
        std::move(*semantics),
        std::move(*systemverilog),
        std::move(*vhdl),
        std::move(state.dependencies),
        std::move(state.references),
    };
    if (decode_vhdl && !elaboration::detail::TrustedArtifactLoad::active()
        && !design.valid()) {
        diagnostics.error(
            std::string { kCode },
            "compiled HIR bundle is structurally invalid");
        return std::nullopt;
    }
    return design;
}

} // namespace codec_detail

} // namespace fsim::app

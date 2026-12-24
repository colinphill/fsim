// SPDX-License-Identifier: Apache-2.0
#include "application_compiled_environment.hpp"
#include "fsim/frontend/coverage_options.hpp"
#include "application_internal.hpp"

namespace fsim::app::application_detail {

SystemVerilogCoverageHirInventory systemverilog_coverage_hir_inventory(
    const semantic::sv::Hir& hir)
{
    SystemVerilogCoverageHirInventory inventory;
    for (const auto& unit : hir.units()) {
        for (const auto& declaration : unit.coverage) {
            inventory.declarations.push_back(&declaration);
        }
    }
    for (const auto& owner : hir.classes()) {
        for (const auto& declaration : owner.covergroups) {
            inventory.declarations.push_back(&declaration);
        }
    }
    // Stable: among equal identities the first in table order (units, then
    // classes) stays first, as the Hir-walking finds answer.
    std::ranges::stable_sort(
        inventory.declarations, { },
        [](const semantic::sv::CovergroupDeclaration* declaration) {
            return declaration->canonical_identity;
        });
    inventory.instances = hir.covergroup_instances();
    return inventory;
}

const semantic::sv::CovergroupDeclaration*
find_systemverilog_covergroup_declaration(
    const SystemVerilogCoverageHirInventory& inventory,
    const std::string_view canonical_identity) noexcept
{
    const auto found = std::ranges::lower_bound(
        inventory.declarations, canonical_identity, { },
        [](const semantic::sv::CovergroupDeclaration* declaration) {
            return std::string_view { declaration->canonical_identity };
        });
    return found == inventory.declarations.end()
            || (*found)->canonical_identity != canonical_identity
        ? nullptr
        : *found;
}

const semantic::sv::CovergroupInstance*
find_systemverilog_covergroup_instance(
    const SystemVerilogCoverageHirInventory& inventory,
    const std::string_view runtime_identity) noexcept
{
    const auto found = std::ranges::find(
        inventory.instances, runtime_identity,
        &semantic::sv::CovergroupInstance::runtime_identity);
    return found == inventory.instances.end() ? nullptr : &*found;
}

namespace {

class CoverageProjection {
public:
    explicit CoverageProjection(const semantic::Model& semantics)
        : semantics_ { semantics }
    {
    }

    CoverageProjection(
        const semantic::sv::Hir& hir,
        const semantic::Model& semantics)
        : hir_ { &hir }
        , semantics_ { semantics }
    {
    }

    [[nodiscard]] frontend::SystemVerilogCoverageState project(
        const runtime::SystemVerilogCoverageState& runtime_state) const
    {
        frontend::SystemVerilogCoverageState state;
        const auto inventory = systemverilog_coverage_hir_inventory(*hir_);
        state.declarations.reserve(runtime_state.declarations.size());
        for (const auto& reference : runtime_state.declarations) {
            const auto* const definition
                = find_systemverilog_covergroup_declaration(
                    inventory, reference.definition);
            if (definition == nullptr) {
                continue;
            }
            state.declarations.push_back(project_declaration(*definition));
            state.declarations.back().canonical_identity
                = reference.canonical_identity;
            // The live type options (IEEE 1800-2023 19.7.1).
            const auto found = std::ranges::find(runtime_state.type_options,
                reference.canonical_identity,
                &runtime::SystemVerilogCovergroupTypeOptionState::
                    declaration_identity);
            state.type_options.push_back(
                found != runtime_state.type_options.end()
                    ? found->options
                    : frontend::systemverilog_covergroup_initial_type_options(
                          state.declarations.back()));
        }
        state.instances.reserve(runtime_state.instances.size());
        for (const auto& instance : runtime_state.instances) {
            state.instances.push_back(project_instance(instance));
            if (const auto* options = systemverilog_covergroup_option_state(
                    runtime_state, instance.runtime_identity)) {
                state.instances.back().options = *options;
            }
        }
        std::ranges::sort(
            state.instances, { },
            &frontend::SystemVerilogCovergroupInstance::runtime_identity);
        state.aliases = runtime_state.aliases;
        frontend::refresh_systemverilog_coverage_reports(state);
        return state;
    }

    [[nodiscard]] frontend::SourceSpan span(
        const semantic::SourceSpanId id) const
    {
        return frontend_source_span(semantics_, id);
    }

    [[nodiscard]] frontend::Token token(
        const semantic::sv::SourceToken& input) const
    {
        return frontend_source_token(semantics_, input);
    }

    [[nodiscard]] std::vector<frontend::Token> tokens(
        const std::span<const semantic::sv::SourceToken> input) const
    {
        std::vector<frontend::Token> output;
        output.reserve(input.size());
        for (const auto& item : input) {
            output.push_back(token(item));
        }
        return output;
    }

    [[nodiscard]] frontend::Token name_token(
        const std::string& name,
        const semantic::SourceSpanId source) const
    {
        return {
            frontend::TokenKind::Identifier,
            name,
            span(source),
            { }
        };
    }

    [[nodiscard]] frontend::StandardRevision revision(
        const std::string_view standard) const noexcept
    {
        if (standard == "2005") {
            return frontend::StandardRevision::SystemVerilog2005;
        }
        if (standard == "2009") {
            return frontend::StandardRevision::SystemVerilog2009;
        }
        if (standard == "2012") {
            return frontend::StandardRevision::SystemVerilog2012;
        }
        if (standard == "2023") {
            return frontend::StandardRevision::SystemVerilog2023;
        }
        return frontend::StandardRevision::SystemVerilog2017;
    }

    [[nodiscard]] frontend::SystemVerilogCovergroupFormal project_formal(
        const semantic::sv::CovergroupFormal& input) const
    {
        frontend::SystemVerilogCovergroupFormal output;
        output.direction
            = static_cast<frontend::PortDirection>(input.direction);
        output.const_ref = input.const_reference;
        output.type_tokens = tokens(input.type_tokens);
        output.name = input.name;
        output.name_token = name_token(input.name, input.name_source);
        output.name_span = span(input.name_source);
        output.default_tokens = tokens(input.default_tokens);
        output.span = span(input.source);
        return output;
    }

    [[nodiscard]] frontend::SystemVerilogCovergroupOptionAssignment
    project_option(
        const semantic::sv::CovergroupOptionAssignment& input) const
    {
        frontend::SystemVerilogCovergroupOptionAssignment output;
        output.scope = static_cast<
            frontend::SystemVerilogCovergroupOptionScope>(input.scope);
        output.name = input.name;
        output.name_token = name_token(input.name, input.name_source);
        output.name_span = span(input.name_source);
        output.value_tokens = tokens(input.value_tokens);
        output.evaluated_value = input.evaluated_value;
        output.evaluated_real_bits = input.evaluated_real_bits;
        output.evaluated_text = input.evaluated_text;
        output.inherited = input.inherited;
        output.span = span(input.source);
        return output;
    }

    [[nodiscard]] frontend::SystemVerilogCoverageBinValue project_value(
        const semantic::sv::CoverageBinValue& input) const
    {
        frontend::SystemVerilogCoverageBinValue output;
        output.tokens = tokens(input.tokens);
        output.exact_value = input.exact_value;
        output.range_left = input.range_left;
        output.range_right = input.range_right;
        output.wildcard_value = input.wildcard_value;
        output.wildcard_mask = input.wildcard_mask;
        output.width = input.width;
        output.wildcard = input.wildcard;
        output.span = span(input.source);
        output.exact_bits = input.exact_bits;
        output.exact_unknown_bits = input.exact_unknown_bits;
        output.range_left_bits = input.range_left_bits;
        output.range_right_bits = input.range_right_bits;
        output.wildcard_value_bits = input.wildcard_value_bits;
        output.wildcard_mask_bits = input.wildcard_mask_bits;
        output.exact_signed = input.exact_signed;
        output.range_left_signed = input.range_left_signed;
        output.range_right_signed = input.range_right_signed;
        output.exact_real_bits = input.exact_real_bits;
        output.range_left_real_bits = input.range_left_real_bits;
        output.range_right_real_bits = input.range_right_real_bits;
        output.range_left_inclusive = input.range_left_inclusive;
        output.range_right_inclusive = input.range_right_inclusive;
        output.range_left_open = input.range_left_open;
        output.range_right_open = input.range_right_open;
        return output;
    }

    [[nodiscard]] frontend::SystemVerilogCoverageTransitionSequence
    project_transition(
        const semantic::sv::CoverageTransitionSequence& input) const
    {
        frontend::SystemVerilogCoverageTransitionSequence output;
        output.span = span(input.source);
        output.steps.reserve(input.steps.size());
        for (const auto& input_step : input.steps) {
            frontend::SystemVerilogCoverageTransitionStep step;
            step.span = span(input_step.source);
            step.repetition.kind = static_cast<
                frontend::SystemVerilogCoverageTransitionRepetitionKind>(
                    input_step.repetition.kind);
            step.repetition.minimum = input_step.repetition.minimum;
            step.repetition.maximum = input_step.repetition.maximum;
            step.repetition.span = span(input_step.repetition.source);
            step.values.reserve(input_step.values.size());
            for (const auto& value : input_step.values) {
                step.values.push_back(project_value(value));
            }
            output.steps.push_back(std::move(step));
        }
        output.delays.reserve(input.delays.size());
        for (const auto& input_delay : input.delays) {
            output.delays.push_back({
                input_delay.minimum,
                input_delay.maximum,
                span(input_delay.source)
            });
        }
        return output;
    }

    [[nodiscard]] frontend::SystemVerilogCoverageBin project_bin(
        const semantic::sv::CoverageBin& input) const
    {
        frontend::SystemVerilogCoverageBin output;
        output.kind = static_cast<frontend::SystemVerilogCoverageBinKind>(
            input.kind);
        output.selection
            = static_cast<frontend::SystemVerilogCoverageBinSelection>(
                input.selection);
        output.name = input.name;
        output.name_token = name_token(input.name, input.source);
        output.declaration_index
            = static_cast<std::size_t>(input.declaration_index);
        output.source_name = input.source_name;
        if (input.array_index) {
            output.array_index
                = static_cast<std::size_t>(*input.array_index);
        }
        if (input.declared_array_size) {
            output.declared_array_size
                = static_cast<std::size_t>(*input.declared_array_size);
        }
        output.wildcard = input.wildcard;
        output.values.reserve(input.values.size());
        for (const auto& value : input.values) {
            output.values.push_back(project_value(value));
        }
        output.transitions.reserve(input.transitions.size());
        for (const auto& transition : input.transitions) {
            output.transitions.push_back(project_transition(transition));
        }
        output.cross_selection_tokens = tokens(
            input.cross_selection_tokens);
        output.with_tokens = tokens(input.with_tokens);
        output.with_span = span(input.with_source);
        output.iff_tokens = tokens(input.iff_tokens);
        output.iff_span = span(input.iff_source);
        output.weight = input.weight;
        output.goal = input.goal;
        output.at_least = input.at_least;
        output.span = span(input.source);
        return output;
    }

    [[nodiscard]] frontend::SystemVerilogCoverageDeclaration project_item(
        const semantic::sv::CoverageItem& input) const
    {
        frontend::SystemVerilogCoverageDeclaration output;
        output.kind = static_cast<
            frontend::SystemVerilogCoverageDeclarationKind>(input.kind);
        output.name = input.name;
        output.name_token = name_token(input.name, input.name_source);
        output.name_span = span(input.name_source);
        output.explicit_name = input.explicit_name;
        output.declaration_index
            = static_cast<std::size_t>(input.declaration_index);
        output.origin_covergroup_identity
            = input.origin_covergroup_identity;
        output.inherited = input.inherited;
        output.sampled_scalar_kind
            = static_cast<frontend::SystemVerilogScalarKind>(
                input.sampled_scalar_kind);
        output.effective_real_interval_bits
            = input.effective_real_interval_bits;
        output.expression_tokens = tokens(input.expression_tokens);
        output.expression_span = span(input.expression_source);
        output.cross_operands.reserve(input.cross_operands.size());
        for (const auto& operand : input.cross_operands) {
            frontend::SystemVerilogCoverageCrossOperand projected;
            projected.name = operand.target.spelling;
            projected.tokens = tokens(operand.tokens);
            projected.span = span(operand.source);
            if (operand.resolved_declaration_index) {
                projected.resolved_declaration_index
                    = static_cast<std::size_t>(
                        *operand.resolved_declaration_index);
            }
            projected.implicit_coverpoint = operand.implicit_coverpoint;
            output.cross_operands.push_back(std::move(projected));
        }
        output.iff_tokens = tokens(input.iff_tokens);
        output.iff_span = span(input.iff_source);
        output.body_tokens = tokens(input.body_tokens);
        output.body_span = span(input.body_source);
        output.option_assignments.reserve(input.option_assignments.size());
        for (const auto& option : input.option_assignments) {
            output.option_assignments.push_back(project_option(option));
        }
        output.effective_weight = input.effective_weight;
        output.effective_goal = input.effective_goal;
        output.effective_at_least = input.effective_at_least;
        output.bins.reserve(input.bins.size());
        for (const auto& bin : input.bins) {
            output.bins.push_back(project_bin(bin));
        }
        output.references.reserve(input.references.size());
        for (const auto& reference : input.references) {
            output.references.push_back({
                static_cast<
                    frontend::SystemVerilogCoverageReferenceKind>(
                        reference.kind),
                reference.target.spelling,
                tokens(reference.tokens),
                span(reference.source)
            });
        }
        output.span = span(input.source);
        return output;
    }

    [[nodiscard]] frontend::SystemVerilogCovergroupDeclaration
    project_declaration(
        const semantic::sv::CovergroupDeclaration& input) const
    {
        frontend::SystemVerilogCovergroupDeclaration output;
        output.owner_kind = static_cast<
            frontend::SystemVerilogCovergroupOwnerKind>(input.owner_kind);
        output.standard_revision = revision(input.standard);
        output.name = input.name;
        output.extends_parent = input.extends_parent;
        output.resolved_base_identity = input.resolved_base_identity;
        output.owner_identity = input.owner_identity;
        output.canonical_identity = input.canonical_identity;
        output.specialization_identity = input.specialization_identity;
        output.runtime_identity_prefix = input.runtime_identity_prefix;
        output.name_token = name_token(input.name, input.name_source);
        output.name_span = span(input.name_source);
        output.header_tokens = tokens(input.header_tokens);
        output.header_span = span(input.header_source);
        output.formals.reserve(input.formals.size());
        for (const auto& formal : input.formals) {
            output.formals.push_back(project_formal(formal));
        }
        if (input.sampling) {
            frontend::SystemVerilogCovergroupSampling sampling;
            sampling.kind = static_cast<
                frontend::SystemVerilogCovergroupSamplingKind>(
                    input.sampling->kind);
            sampling.tokens = tokens(input.sampling->tokens);
            sampling.formals.reserve(input.sampling->formals.size());
            for (const auto& formal : input.sampling->formals) {
                sampling.formals.push_back(project_formal(formal));
            }
            sampling.span = span(input.sampling->source);
            output.sampling = std::move(sampling);
        }
        output.body_tokens = tokens(input.body_tokens);
        output.body_span = span(input.body_source);
        output.option_assignments.reserve(input.option_assignments.size());
        for (const auto& option : input.option_assignments) {
            output.option_assignments.push_back(project_option(option));
        }
        output.effective_instance_weight
            = input.effective_instance_weight;
        output.effective_instance_goal = input.effective_instance_goal;
        output.effective_type_weight = input.effective_type_weight;
        output.effective_type_goal = input.effective_type_goal;
        output.effective_per_instance = input.effective_per_instance;
        output.effective_merge_instances = input.effective_merge_instances;
        output.effective_cross_retain_auto_bins
            = input.effective_cross_retain_auto_bins;
        output.effective_real_interval_bits
            = input.effective_real_interval_bits;
        output.coverage_declarations.reserve(input.items.size());
        for (const auto& item : input.items) {
            output.coverage_declarations.push_back(project_item(item));
        }
        output.end_name = input.end_name;
        if (input.end_name) {
            output.end_name_token = name_token(
                *input.end_name, input.end_name_source);
        }
        output.end_name_span = span(input.end_name_source);
        output.span = span(input.source);
        return output;
    }

    [[nodiscard]] frontend::SystemVerilogCovergroupInstance project_instance(
        const semantic::sv::CovergroupInstance& input) const
    {
        frontend::SystemVerilogCovergroupInstance output;
        output.name = input.name;
        output.owner_identity = input.owner_identity;
        output.declaration_identity = input.declaration_identity;
        output.specialization_identity = input.specialization_identity;
        output.runtime_identity = input.runtime_identity;
        output.initial_option_state.reserve(input.initial_option_state.size());
        for (const auto& option : input.initial_option_state) {
            output.initial_option_state.push_back(project_option(option));
        }
        support::copy_covergroup_run_state(output, input);
        output.class_member_template = input.class_member_template;
        output.span = span(input.source);
        return output;
    }

    const semantic::sv::Hir* hir_ { };
    const semantic::Model& semantics_;
};

} // namespace

runtime::SystemVerilogCoverageState make_systemverilog_coverage_state(
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics,
    const std::span<const elaboration::SystemVerilogCovergroupOccurrence>
        occurrences)
{
    runtime::SystemVerilogCoverageState state;
    const auto inventory = systemverilog_coverage_hir_inventory(hir);
    state.declarations.reserve(inventory.declarations.size());
    for (const auto* declaration : inventory.declarations) {
        state.declarations.push_back({ declaration->canonical_identity,
            declaration->canonical_identity, { } });
        // Each covergroup type starts with its definition's type options
        // (IEEE 1800-2023 19.7.1).
        state.type_options.push_back({ declaration->canonical_identity,
            frontend::systemverilog_covergroup_initial_type_options(
                project_systemverilog_covergroup_declaration(
                    *declaration, semantics)) });
    }
    // Each instance, and the name its options start with (19.7): an
    // occurrence's copy is named by its hierarchical name.
    std::vector<std::pair<semantic::sv::CovergroupInstance, std::string>>
        named;
    named.reserve(inventory.instances.size() + occurrences.size());
    for (const auto& instance : inventory.instances) {
        // A class's covergroup has the objects `new` makes (19.4).
        if (instance.class_member_template) {
            continue;
        }
        bool copied = false;
        for (const auto& occurrence : occurrences) {
            if (occurrence.template_identity != instance.runtime_identity) {
                continue;
            }
            copied = true;
            auto copy = instance;
            copy.runtime_identity = occurrence.runtime_identity;
            named.emplace_back(std::move(copy), occurrence.hierarchical_name);
        }
        if (!copied) {
            named.emplace_back(
                instance, instance.owner_identity + "." + instance.name);
        }
    }
    std::ranges::sort(named, { }, [](const auto& entry) -> const std::string& {
        return entry.first.runtime_identity;
    });
    state.instances.reserve(named.size());
    for (const auto& entry : named) {
        state.instances.push_back(entry.first);
    }
    // Each instance starts with its definition's constant options (IEEE
    // 1800-2023 19.7); its construction makes the others.
    state.options.reserve(state.instances.size());
    for (std::size_t index { }; index < state.instances.size(); ++index) {
        const auto& instance = state.instances[index];
        runtime::SystemVerilogCovergroupOptionState options;
        options.runtime_identity = instance.runtime_identity;
        const auto* const found_declaration
            = find_systemverilog_covergroup_declaration(
                inventory, instance.declaration_identity);
        if (const auto* declaration = found_declaration) {
            options.options = frontend::systemverilog_covergroup_initial_options(
                project_systemverilog_covergroup_declaration(
                    *declaration, semantics),
                named[index].second);
        }
        state.options.push_back(std::move(options));
    }
    refresh_systemverilog_coverage_reports(state, hir, semantics);
    return state;
}

SystemVerilogCovergroupObjectTemplates
systemverilog_covergroup_object_templates(
    const SystemVerilogCoverageHirInventory& inventory,
    const semantic::Model& semantics)
{
    SystemVerilogCovergroupObjectTemplates result;
    for (const auto& instance : inventory.instances) {
        const auto* const declaration = instance.class_member_template
            ? find_systemverilog_covergroup_declaration(
                  inventory, instance.declaration_identity)
            : nullptr;
        if (declaration != nullptr) {
            result.try_emplace(declaration,
                SystemVerilogCovergroupObjectTemplate { &instance,
                    frontend::systemverilog_covergroup_initial_options(
                        project_systemverilog_covergroup_declaration(
                            *declaration, semantics),
                        instance.owner_identity + "." + instance.name) });
        }
    }
    return result;
}

std::string systemverilog_covergroup_type_identity(
    const std::string& definition, const std::string& class_specialization)
{
    return class_specialization.empty()
        ? definition
        : definition + "@" + class_specialization;
}

bool add_systemverilog_covergroup_type(
    runtime::SystemVerilogCoverageState& state,
    const std::string& definition, const std::string& class_specialization,
    const SystemVerilogCoverageHirInventory& inventory,
    const semantic::Model& semantics)
{
    const auto* const declaration
        = find_systemverilog_covergroup_declaration(inventory, definition);
    if (declaration == nullptr) {
        return false;
    }
    const auto identity = systemverilog_covergroup_type_identity(
        definition, class_specialization);
    state.declarations.push_back(
        { identity, definition, class_specialization });
    state.type_options.push_back({ identity,
        frontend::systemverilog_covergroup_initial_type_options(
            project_systemverilog_covergroup_declaration(
                *declaration, semantics)) });
    return true;
}

void add_systemverilog_covergroup_object(
    runtime::SystemVerilogCoverageState& state,
    const SystemVerilogCovergroupObjectTemplate& made_from,
    const std::string& type)
{
    // Its position tells an object of the type from the others.
    auto object = *made_from.instance;
    object.runtime_identity += "#" + std::to_string(state.instances.size());
    object.declaration_identity = type;
    state.options.push_back({ object.runtime_identity, made_from.options });
    state.instances.push_back(std::move(object));
}

namespace {

    // The covergroup types of a run state, by the identity that names them in
    // it.
    using CovergroupTypes = std::unordered_map<std::string_view,
        const runtime::SystemVerilogCoverageDeclarationReference*>;

    // Nothing when a type has no identity or two have the same.
    std::optional<CovergroupTypes> covergroup_types(
        const runtime::SystemVerilogCoverageState& state)
    {
        CovergroupTypes result;
        for (const auto& declaration : state.declarations) {
            if (declaration.canonical_identity.empty()
                || !result.try_emplace(declaration.canonical_identity,
                              &declaration).second) {
                return std::nullopt;
            }
        }
        return result;
    }

    bool same_covergroup_types(
        const CovergroupTypes& left, const CovergroupTypes& right)
    {
        return left.size() == right.size()
            && std::ranges::all_of(left, [&](const auto& type) {
                   return right.contains(type.first);
               });
    }

    // Adds to `state` the types of class specializations `source` has beyond
    // those of the design; false when either state has no valid types.
    bool add_saved_covergroup_types(
        runtime::SystemVerilogCoverageState& state,
        const runtime::SystemVerilogCoverageState& source,
        const SystemVerilogCoverageHirInventory& inventory,
        const semantic::Model& semantics)
    {
        std::vector<const runtime::SystemVerilogCoverageDeclarationReference*>
            missing;
        const auto known = covergroup_types(state);
        if (!known) {
            return false;
        }
        for (const auto& declaration : source.declarations) {
            if (!declaration.class_specialization.empty()
                && !known->contains(declaration.canonical_identity)) {
                missing.push_back(&declaration);
            }
        }
        return std::ranges::all_of(missing, [&](const auto* const declaration) {
            return add_systemverilog_covergroup_type(state,
                declaration->definition, declaration->class_specialization,
                inventory, semantics);
        });
    }

    // Adds to `state` the objects `source`, whose types are `types`, has
    // beyond the instances of its design, which come first and in the same
    // order in both.
    bool add_saved_covergroup_objects(
        runtime::SystemVerilogCoverageState& state,
        const runtime::SystemVerilogCoverageState& source,
        const CovergroupTypes& types,
        const SystemVerilogCoverageHirInventory& inventory,
        const semantic::Model& semantics)
    {
        if (source.instances.size() <= state.instances.size()) {
            return true;
        }
        const auto templates
            = systemverilog_covergroup_object_templates(inventory, semantics);
        while (state.instances.size() < source.instances.size()) {
            const auto& identity
                = source.instances[state.instances.size()].declaration_identity;
            const auto type = types.find(identity);
            const auto made_from = type == types.end()
                ? templates.end()
                : templates.find(find_systemverilog_covergroup_declaration(
                      inventory, type->second->definition));
            if (made_from == templates.end()) {
                return false;
            }
            add_systemverilog_covergroup_object(
                state, made_from->second, identity);
        }
        return true;
    }

} // namespace

frontend::SystemVerilogCovergroupInstanceOptions*
systemverilog_covergroup_option_state(
    runtime::SystemVerilogCoverageState& state, const std::string_view identity)
{
    const auto found = std::ranges::find(state.options, identity,
        &runtime::SystemVerilogCovergroupOptionState::runtime_identity);
    return found == state.options.end() ? nullptr : &found->options;
}

const frontend::SystemVerilogCovergroupInstanceOptions*
systemverilog_covergroup_option_state(
    const runtime::SystemVerilogCoverageState& state,
    const std::string_view identity)
{
    const auto found = std::ranges::find(state.options, identity,
        &runtime::SystemVerilogCovergroupOptionState::runtime_identity);
    return found == state.options.end() ? nullptr : &found->options;
}

frontend::SystemVerilogCovergroupDeclaration
project_systemverilog_covergroup_declaration(
    const semantic::sv::CovergroupDeclaration& declaration,
    const semantic::Model& semantics)
{
    return CoverageProjection { semantics }
        .project_declaration(declaration);
}

frontend::SystemVerilogCovergroupInstance
project_systemverilog_covergroup_instance(
    const semantic::sv::CovergroupInstance& instance,
    const semantic::Model& semantics)
{
    return CoverageProjection { semantics }
        .project_instance(instance);
}

frontend::SystemVerilogCoverageState project_systemverilog_coverage_state(
    const runtime::SystemVerilogCoverageState& state,
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics)
{
    return CoverageProjection { hir, semantics }.project(state);
}

void refresh_systemverilog_coverage_reports(
    runtime::SystemVerilogCoverageState& state,
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics)
{
    state.reports = project_systemverilog_coverage_state(
        state, hir, semantics).reports;
}

bool restore_systemverilog_coverage_state(
    runtime::SystemVerilogCoverageState& destination,
    const runtime::SystemVerilogCoverageState& source,
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics,
    std::string& error)
{
    // The occurrences the saved state has copies for: a copy keeps its
    // compiled instance's owner, name and specialization, and its identity
    // ends as the compiled one's does after the owner.
    std::vector<elaboration::SystemVerilogCovergroupOccurrence> occurrences;
    for (const auto& saved : source.instances) {
        for (const auto& compiled : hir.covergroup_instances()) {
            if (compiled.class_member_template
                || compiled.runtime_identity == saved.runtime_identity
                || compiled.owner_identity != saved.owner_identity
                || compiled.name != saved.name
                || compiled.specialization_identity
                    != saved.specialization_identity
                || compiled.declaration_identity
                    != saved.declaration_identity
                || !compiled.runtime_identity.starts_with(
                    compiled.owner_identity + ".")) {
                continue;
            }
            const auto suffix = std::string_view { compiled.runtime_identity }
                                    .substr(compiled.owner_identity.size());
            if (saved.runtime_identity.size() > suffix.size()
                && saved.runtime_identity.ends_with(suffix)) {
                const auto path = saved.runtime_identity.substr(
                    0U, saved.runtime_identity.size() - suffix.size());
                occurrences.push_back({ compiled.runtime_identity,
                    saved.runtime_identity, path + "." + compiled.name });
            }
        }
    }
    auto restored = make_systemverilog_coverage_state(
        hir, semantics, occurrences);
    const auto source_types = covergroup_types(source);
    if (!source_types) {
        error = "coverage state has duplicate declaration identities";
        return false;
    }
    const auto inventory = systemverilog_coverage_hir_inventory(hir);
    const bool added = add_saved_covergroup_types(
        restored, source, inventory, semantics);
    const auto restored_types = covergroup_types(restored);
    if (!added || !restored_types
        || !same_covergroup_types(*source_types, *restored_types)) {
        error = "coverage state describes a different declaration model";
        return false;
    }
    if (!add_saved_covergroup_objects(
            restored, source, *source_types, inventory, semantics)
        || source.instances.size() != restored.instances.size()) {
        error = "coverage state describes a different instance model";
        return false;
    }
    std::set<std::string, std::less<>> source_instances;
    for (const auto& source_instance : source.instances) {
        if (source_instance.runtime_identity.empty()
            || !source_instances.insert(
                source_instance.runtime_identity).second) {
            error = "coverage state has duplicate instance identities";
            return false;
        }
        auto destination_instance = std::ranges::find(
            restored.instances, source_instance.runtime_identity,
            &semantic::sv::CovergroupInstance::runtime_identity);
        if (destination_instance == restored.instances.end()
            || destination_instance->declaration_identity
                != source_instance.declaration_identity
            || destination_instance->name != source_instance.name
            || destination_instance->owner_identity
                != source_instance.owner_identity
            || destination_instance->specialization_identity
                != source_instance.specialization_identity
            || destination_instance->class_member_template
                != source_instance.class_member_template) {
            error = "coverage state describes a different instance model";
            return false;
        }
        support::copy_covergroup_run_state(
            *destination_instance, source_instance);
    }
    // The instance options, one per instance (19.7).
    if (source.options.size() != restored.options.size()) {
        error = "coverage state describes a different option model";
        return false;
    }
    for (const auto& source_options : source.options) {
        auto* options = systemverilog_covergroup_option_state(
            restored, source_options.runtime_identity);
        if (options == nullptr
            || options->items.size() != source_options.options.items.size()) {
            error = "coverage state describes a different option model";
            return false;
        }
        *options = source_options.options;
    }
    // The type options, one per declaration (19.7.1).
    if (source.type_options.size() != restored.type_options.size()) {
        error = "coverage state describes a different type option model";
        return false;
    }
    for (const auto& source_options : source.type_options) {
        const auto found = std::ranges::find(restored.type_options,
            source_options.declaration_identity,
            &runtime::SystemVerilogCovergroupTypeOptionState::
                declaration_identity);
        if (found == restored.type_options.end()
            || found->options.items.size()
                != source_options.options.items.size()) {
            error = "coverage state describes a different type option model";
            return false;
        }
        found->options = source_options.options;
    }
    restored.aliases = source.aliases;
    refresh_systemverilog_coverage_reports(restored, hir, semantics);
    destination = std::move(restored);
    error.clear();
    return true;
}

bool merge_systemverilog_coverage_state(
    runtime::SystemVerilogCoverageState& destination,
    const runtime::SystemVerilogCoverageState& source,
    const semantic::sv::Hir& hir,
    semantic::Model& semantics,
    std::string& error)
{
    // Two runs may have constructed covergroups of different class
    // specializations: each side takes the other's types.
    if (!covergroup_types(destination) || !covergroup_types(source)) {
        error = "coverage state has duplicate declaration identities";
        return false;
    }
    const auto inventory = systemverilog_coverage_hir_inventory(hir);
    auto complete_source = source;
    const bool added = add_saved_covergroup_types(
                           destination, source, inventory, semantics)
        && add_saved_covergroup_types(
            complete_source, destination, inventory, semantics);
    const auto destination_types = covergroup_types(destination);
    const auto source_types = covergroup_types(complete_source);
    if (!added || !destination_types || !source_types
        || !same_covergroup_types(*destination_types, *source_types)) {
        error = "coverage database describes a different declaration model";
        return false;
    }
    if (!add_saved_covergroup_objects(
            destination, source, *source_types, inventory, semantics)) {
        error = "coverage database describes a different instance model";
        return false;
    }
    auto destination_adapter = project_systemverilog_coverage_state(
        destination, hir, semantics);
    const auto source_adapter = project_systemverilog_coverage_state(
        complete_source, hir, semantics);
    if (!frontend::merge_systemverilog_coverage_state(
            destination_adapter, source_adapter, error)) {
        return false;
    }
    for (const auto& instance : destination_adapter.instances) {
        auto destination_instance = std::ranges::find(
            destination.instances, instance.runtime_identity,
            &semantic::sv::CovergroupInstance::runtime_identity);
        if (destination_instance == destination.instances.end()) {
            error = "coverage database merge produced an unknown instance";
            return false;
        }
        support::copy_covergroup_run_state(*destination_instance, instance);
    }
    destination.reports = std::move(destination_adapter.reports);
    error.clear();
    return true;
}

} // namespace fsim::app::application_detail

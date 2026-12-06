// SPDX-License-Identifier: Apache-2.0
// The concurrent-property monitor calls of a generated assertion process
// (IEEE 1800-2017 16.14): the tick call (site, plan, guard_count, guards,
// start, disabled, bounds..., witnesses... [, wake, abort, flags, ticks...])
// and the outcome call (site),
// and the local-variable requests of a tick (IEEE 1800-2023 16.10):
// the request call (site, r), the local call (site, r, k) and
// the answer call (site, r, value), and the queued subroutine calls of a
// tick (16.11): the queued call (site). See runtime::simir::SvaOperation.
#include "lowerer_internal.hpp"

#include "fsim/semantic/sva_plan.hpp"

#include <algorithm>
#include <bit>
#include <utility>

namespace fsim::elaboration {

std::optional<RegisterId> Lowerer::lower_hir_sva_call(
    const semantic::sv::Expression& call,
    const std::size_t expected_width)
{
    const bool tick = call.marker == support::ExpressionMarker::sva_tick;
    const bool request = call.marker == support::ExpressionMarker::sva_request;
    const bool local = call.marker == support::ExpressionMarker::sva_local;
    const bool answer = call.marker == support::ExpressionMarker::sva_answer;
    const bool queued_call
        = call.marker == support::ExpressionMarker::sva_call;
    const auto malformed = [&] {
        report("FSIM-ELAB-SVA-001",
            "the generated concurrent-property monitor call is malformed",
            hir_source_span(call.source));
        return std::optional<RegisterId> { };
    };
    const std::size_t operands = tick ? 6U
        : request                     ? 2U
        : local || answer             ? 3U
                                      : 1U;
    if (call.operands.size() < operands
        || (!tick && call.operands.size() != operands)) {
        return malformed();
    }
    const auto site = hir_constant_integer(call.operands[0]);
    if (!site || *site < 0) {
        return malformed();
    }
    SvaOperation operation;
    operation.kind = tick ? SvaKind::tick
        : request         ? SvaKind::request
        : local           ? SvaKind::local
        : answer          ? SvaKind::answer
        : queued_call     ? SvaKind::call
                          : SvaKind::outcome;
    operation.site = static_cast<std::uint32_t>(*site);
    std::size_t result_width = 32U;
    if (request || local || answer) {
        // The request number reads the process's own loop variable.
        const auto number = lower_hir_expression(call.operands[1], 32U);
        if (!number) {
            return std::nullopt;
        }
        operation.start = register_width(*number) == 32U
            ? *number
            : resize_register(*number, 32U, false);
        if (local) {
            const auto found = sva_local_widths_.find(operation.site);
            const auto index = hir_constant_integer(call.operands[2]);
            if (found == sva_local_widths_.end() || !index || *index < 0
                || static_cast<std::size_t>(*index) >= found->second.size()) {
                return malformed();
            }
            operation.guard_count = static_cast<std::uint32_t>(*index);
            result_width = found->second[operation.guard_count];
        }
        if (answer && hir_expression_is_string(call.operands[2], hir_process_scope_)) {
            // A string local's value is answered as its number in the
            // site's string table, which a new value joins.
            const auto text = lower_hir_string_expression(call.operands[2]);
            if (!text) {
                return std::nullopt;
            }
            const auto table = sva_string_table(operation.site);
            const auto known = allocate_register(32U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(
                ContainerExists { known, table.numbers, *text, true });
            const auto present = resize_register(known, 1U, false);
            const auto branch = process_.operations.size();
            process_.operations.emplace_back(Branch { });
            const auto missing
                = static_cast<InstructionIndex>(process_.operations.size());
            const auto next = allocate_register(32U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(ContainerSize { next, table.numbers });
            ContainerWrite numbered { table.numbers, *text, next };
            numbered.string_index = true;
            process_.operations.emplace_back(std::move(numbered));
            ContainerStringWrite value { table.values, next, *text, false,
                false, false, { }, false };
            process_.operations.emplace_back(std::move(value));
            const auto joined
                = static_cast<InstructionIndex>(process_.operations.size());
            process_.operations[branch] = Branch { present, joined, missing,
                UnknownBranchPolicy::when_false };
            const auto found = allocate_register(32U, frontend::ValueDomain::Bit2);
            ContainerRead read { found, table.numbers, *text };
            read.string_index = true;
            process_.operations.emplace_back(std::move(read));
            operation.guards = found;
            operation.guard_count = 32U;
        } else if (answer) {
            // A real local's value is answered as its bits (16.10).
            const auto value = lower_hir_expression(call.operands[2], 0U,
                hir_systemverilog_scalar_kind(call.operands[2]));
            if (!value) {
                return std::nullopt;
            }
            operation.guards = *value;
            operation.guard_count
                = static_cast<std::uint32_t>(register_width(*value));
        }
    }
    if (tick) {
        const auto plan
            = specialized_hir_unit_->find_expression(call.operands[1]);
        const auto count = hir_constant_integer(call.operands[2]);
        if (!plan || plan->systemverilog == nullptr
            || plan->systemverilog->kind
                != semantic::sv::ExpressionKind::string_literal
            || !plan->systemverilog->decoded_string || !count
            || *count < 0) {
            return malformed();
        }
        operation.plan = *plan->systemverilog->decoded_string;
        operation.guard_count = static_cast<std::uint32_t>(*count);
        auto decoded = semantic::sva::decode(operation.plan);
        const auto operand_count = decoded
            ? 6U + std::size_t { decoded->bounds } + decoded->locals.size()
            : std::size_t { };
        // The wake group: the wake bit, the abort net, the flags, then one
        // tick bit per clock of a plan whose clocks report their ticks so.
        const auto tick_bits = decoded
            ? std::max<std::size_t>(1U, decoded->clock_guards.size())
            : std::size_t { };
        if (!decoded
            || (call.operands.size() != operand_count
                && call.operands.size() != operand_count + 3U + tick_bits)) {
            return malformed();
        }
        const auto guard_width
            = std::max<std::size_t>(operation.guard_count, 1U);
        const auto guards = lower_hir_expression(call.operands[3], guard_width);
        // The start operand is a procedural assertion's enable, which its
        // procedure set in this time step (16.14.6.2): its current value,
        // not its sampled one. The disable condition reads current values
        // too (IEEE 1800-2023 16.12: "not sampled"; 16.9.3).
        const auto sampled = std::exchange(
            sample_concurrent_assertion_reads_, false);
        const auto start = lower_hir_expression(call.operands[4], 1U);
        const auto disabled = lower_hir_expression(call.operands[5], 1U);
        sample_concurrent_assertion_reads_ = sampled;
        if (!guards || !start || !disabled) {
            return std::nullopt;
        }
        const auto sized = [&](const RegisterId value, const std::size_t width) {
            return register_width(value) == width
                ? value
                : resize_register(value, width, false);
        };
        operation.guards = sized(*guards, guard_width);
        operation.start = sized(*start, 1U);
        operation.disabled = sized(*disabled, 1U);
        // A disabled operand that is a signal is the directive's disable
        // net, which the engine watches between the ticks (16.12).
        if (const auto net = hir_direct_signal(call.operands[5])) {
            operation.disable_signal = SignalRef::direct(*net);
        }
        // The bounds, the local variables' witnesses, then (for a monitor
        // that also evaluates between its clock ticks) the wake bit, the
        // abort net, the monitor flags and the tick bit.
        const auto witnesses = 6U + std::size_t { decoded->bounds };
        const auto wake_at = witnesses + decoded->locals.size();
        for (std::size_t index = 6U; index < witnesses; ++index) {
            const auto bound = lower_hir_expression(call.operands[index], 64U);
            if (!bound) {
                return std::nullopt;
            }
            operation.bounds.push_back(sized(*bound, 64U));
        }
        if (call.operands.size() == wake_at + 3U + tick_bits) {
            // The wake bit the engine toggles to wake the monitor at the
            // start of a time step without a clock tick, and the abort net
            // whose changes make it do so (16.12.14); a literal names none.
            if (const auto wake = hir_direct_signal(call.operands[wake_at])) {
                operation.wake_signal = SignalRef::direct(*wake);
            }
            if (const auto abort
                = hir_direct_signal(call.operands[wake_at + 1U])) {
                operation.abort_signal = SignalRef::direct(*abort);
            }
            const auto flags = hir_constant_integer(call.operands[wake_at + 2U]);
            if (!flags || *flags < 0 || *flags > 0xff) {
                return malformed();
            }
            operation.monitor_flags = static_cast<std::uint8_t>(*flags);
            // Each clock's tick guard is the tick bit its clock process
            // sets in the time step (16.13): its current value, not its
            // sampled one, replaces the guard's bit.
            for (std::size_t clock = 0; clock < decoded->clock_guards.size();
                 ++clock) {
                const auto& operand = call.operands[wake_at + 3U + clock];
                if (!hir_direct_signal(operand)) {
                    continue;
                }
                const auto at = decoded->clock_guards[clock];
                const auto reads = std::exchange(
                    sample_concurrent_assertion_reads_, false);
                const auto ticked = lower_hir_expression(operand, 1U);
                sample_concurrent_assertion_reads_ = reads;
                if (!ticked || at >= operation.guard_count) {
                    return malformed();
                }
                const auto replaced = allocate_register(
                    register_width(operation.guards),
                    frontend::ValueDomain::Logic4);
                process_.operations.emplace_back(Insert { replaced,
                    operation.guards, sized(*ticked, 1U), at });
                operation.guards = replaced;
            }
        }
        // Each local variable's witness is a variable of its type (16.10):
        // the plan takes the type's width, which sizes the local's words in
        // the monitor's threads and the process's local reads.
        if (!decoded->locals.empty()) {
            auto& widths = sva_local_widths_[operation.site];
            auto& kinds = sva_local_kinds_[operation.site];
            widths.clear();
            kinds.clear();
            for (std::size_t index = 0; index < decoded->locals.size(); ++index) {
                const auto& operand = call.operands[witnesses + index];
                const auto kind = hir_systemverilog_scalar_kind(operand);
                if (kind == frontend::SystemVerilogScalarKind::Chandle) {
                    // A local's type is one 16.6 allows in an assertion
                    // expression, which excludes chandle (16.10). The
                    // site's local reads still find a width, so the error
                    // is reported once.
                    widths.assign(decoded->locals.size(), 64U);
                    kinds.assign(decoded->locals.size(),
                        frontend::SystemVerilogScalarKind::None);
                    report("FSIM-ELAB-SVA-002",
                        "a local variable of a concurrent property has the "
                        "chandle type, which assertion expressions shall not "
                        "reference (IEEE 1800-2023 16.6, 16.10)",
                        hir_source_span(call.source));
                    return std::nullopt;
                }
                kinds.push_back(kind);
                std::uint32_t width = 32U;
                if (hir_expression_is_string(operand, hir_process_scope_)) {
                    // A string local holds its value's number (16.10).
                    sva_string_locals_.emplace(operation.site,
                        static_cast<std::uint32_t>(index));
                    static_cast<void>(sva_string_table(operation.site));
                } else {
                    const auto witness = lower_hir_expression(operand, 0U, kind);
                    if (!witness) {
                        return std::nullopt;
                    }
                    width = static_cast<std::uint32_t>(register_width(*witness));
                }
                decoded->locals[index].width = width;
                widths.push_back(width);
            }
            operation.plan = semantic::sva::encode(*decoded);
        }
    }
    operation.result = allocate_register(result_width,
        local ? frontend::ValueDomain::Logic4 : frontend::ValueDomain::Integer);
    const auto result = operation.result;
    process_.operations.emplace_back(std::move(operation));
    return expected_width != 0U && expected_width != result_width
        ? resize_register(result, expected_width, !local)
        : result;
}

const Lowerer::SvaStringTable& Lowerer::sva_string_table(
    const std::uint32_t site)
{
    const auto [entry, inserted] = sva_string_tables_.try_emplace(site);
    if (inserted) {
        ContainerType numbers;
        numbers.element_kind = ContainerElementKind::Packed;
        numbers.element_width = 32U;
        numbers.two_state = true;
        numbers.associative = true;
        numbers.string_indices = true;
        ContainerType values;
        values.element_kind = ContainerElementKind::String;
        values.associative = true;
        values.index_width = 32U;
        values.two_state_indices = true;
        values.signed_indices = false;
        entry->second = SvaStringTable { allocate_container_register(numbers),
            allocate_container_register(values) };
    }
    return entry->second;
}

std::optional<StringRegisterId> Lowerer::lower_hir_sva_string_local(
    const semantic::sv::Expression& call)
{
    const auto site = call.operands.size() == 3U
        ? hir_constant_integer(call.operands[0])
        : std::nullopt;
    const auto index = call.operands.size() == 3U
        ? hir_constant_integer(call.operands[2])
        : std::nullopt;
    if (!site || !index || *site < 0 || *index < 0
        || !sva_string_locals_.contains({ static_cast<std::uint32_t>(*site),
            static_cast<std::uint32_t>(*index) })) {
        report("FSIM-ELAB-SVA-001",
            "the generated concurrent-property monitor call is malformed",
            hir_source_span(call.source));
        return std::nullopt;
    }
    // The local's words hold its value's number in the site's string
    // table (lower_hir_sva_call).
    const auto number = lower_hir_sva_call(call, 32U);
    if (!number) {
        return std::nullopt;
    }
    const auto& table = sva_string_table(static_cast<std::uint32_t>(*site));
    const auto destination = allocate_string_register();
    ContainerStringRead read { destination, table.values, *number, false,
        false, false, { } };
    process_.operations.emplace_back(std::move(read));
    return destination;
}

std::optional<RegisterId> Lowerer::lower_hir_assertion_control_call(
    const semantic::sv::Expression& call)
{
    const auto type = call.operands.size() == 3U
        ? hir_constant_integer(call.operands[0])
        : std::nullopt;
    const auto directive = call.operands.size() == 3U
        ? hir_constant_integer(call.operands[1])
        : std::nullopt;
    const auto name = call.operands.size() == 3U
        ? specialized_hir_unit_->find_expression(call.operands[2])
        : std::nullopt;
    if (!type || !directive || *type <= 0 || *directive < 0 || !name
        || name->systemverilog == nullptr
        || name->systemverilog->kind
            != semantic::sv::ExpressionKind::string_literal
        || !name->systemverilog->decoded_string) {
        report("FSIM-ELAB-SVA-001",
            "the generated assertion control call is malformed",
            hir_source_span(call.source));
        return std::nullopt;
    }
    return lower_assertion_control_read(static_cast<std::uint32_t>(*type),
        static_cast<std::uint32_t>(*directive),
        hir_assertion_control_name(*name->systemverilog->decoded_string));
}

RegisterId Lowerer::lower_assertion_control_read(const std::uint32_t type,
    const std::uint32_t directive, const HirAssertionControlName& name)
{
    ProcessAssertionControls::Site key { type, directive, name.blocks,
        name.label };
    const auto [found, inserted] = assertion_control_site_numbers_.try_emplace(
        key, static_cast<std::uint32_t>(assertion_control_site_numbers_.size()));
    if (inserted) {
        auto& sites = hir_process_assertion_controls().sites;
        if (sites.size() != found->second) {
            throw std::logic_error {
                "assertion control sites are numbered out of order"
            };
        }
        sites.push_back(std::move(key));
    }
    SvaOperation operation;
    operation.kind = SvaKind::control;
    operation.site = found->second;
    operation.result = allocate_register(32U, frontend::ValueDomain::Bit2);
    const auto result = operation.result;
    process_.operations.emplace_back(std::move(operation));
    return result;
}

ProcessAssertionControls& Lowerer::hir_process_assertion_controls()
{
    return hir_assertion_controls_;
}

HirAssertionControlName Lowerer::hir_assertion_control_name(
    const std::string_view label) const
{
    HirAssertionControlName result;
    // The task or function and the named blocks around the assertion.
    if (active_hir_callable_
        && *active_hir_callable_ < hir_callable_frames_.size()
        && specialized_hir_unit_ != nullptr) {
        const auto declaration = specialized_hir_unit_->find_declaration(
            hir_callable_frames_[*active_hir_callable_].declaration);
        if (declaration && declaration->systemverilog != nullptr
            && !declaration->systemverilog->name.empty()) {
            result.blocks.push_back(declaration->systemverilog->name);
        }
    }
    // The process's scope is its instance or generate block, never a block
    // of its own: every named block is a component (9.3.5).
    result.blocks.insert(result.blocks.end(), hir_named_blocks_.begin(),
        hir_named_blocks_.end());
    // An unlabelled assertion (empty label) has no name a list item can
    // select, but the scopes above it still do (20.11).
    result.label = std::string { label };
    return result;
}

bool Lowerer::hir_assertion_control_list_items(
    const std::span<const semantic::sv::TaskAssociation> arguments,
    const std::string_view task,
    std::vector<ProcessAssertionControls::Item>& items)
{
    const auto& occurrences = design_.occurrences_;
    for (const auto& argument : arguments) {
        const auto reject = [&] {
            report("FSIM-ELAB-SVASSERT-005",
                std::string { task }
                    + " list items must name scopes or assertions (IEEE "
                      "1800-2023 20.11)",
                hir_source_span(argument.source));
            return false;
        };
        const auto expression = argument.actual
            ? specialized_hir_unit_->find_expression(*argument.actual)
            : std::nullopt;
        const auto* const name
            = expression ? expression->systemverilog : nullptr;
        if (name == nullptr
            || (name->kind != semantic::sv::ExpressionKind::name
                && name->kind != semantic::sv::ExpressionKind::index)) {
            return reject();
        }
        // The components as analysis recorded them (gate BE H3): a dotted
        // name or selects over one (`u[1].blk.a`), else one simple name.
        semantic::sv::HierarchicalName reference;
        if (name->hierarchical) {
            reference = *name->hierarchical;
        } else {
            // One name, or an element of an instance array or loop generate
            // with no member after it (`g[1]`, `u[0][1]`): its selects,
            // outermost last.
            const semantic::sv::Expression* base = name;
            std::vector<semantic::ExpressionId> selects;
            while (base->kind == semantic::sv::ExpressionKind::index
                && base->operands.size() == 2U) {
                selects.insert(selects.begin(), base->operands[1]);
                const auto operand
                    = specialized_hir_unit_->find_expression(base->operands[0]);
                if (!operand || operand->systemverilog == nullptr) {
                    return reject();
                }
                base = operand->systemverilog;
            }
            if (base->kind != semantic::sv::ExpressionKind::name
                || base->hierarchical || !base->referenced_name
                || base->referenced_name->spelling.empty()) {
                return reject();
            }
            reference.components.push_back(
                { *base->referenced_name, std::move(selects) });
        }
        const auto indices = hir_hierarchical_component_indices(reference);
        if (!indices || reference.components.empty()) {
            return reject();
        }
        ProcessAssertionControls::Item item;
        for (std::size_t position = 0U; position < reference.components.size();
             ++position) {
            if (!item.text.empty()) {
                item.text += '.';
            }
            item.text += reference.components[position].name.spelling;
            for (const auto index : (*indices)[position]) {
                item.text += '[' + std::to_string(index) + ']';
            }
        }
        // The longest leading components that name a scope of the
        // hierarchy (an instance or generate block, 23.6), looked up as a
        // hierarchical name is (23.8); the rest name blocks, a task or
        // function, or an assertion below it.
        // A named block's or task's own storage scope (block_scope,
        // callable) is no base: controls name blocks and tasks below the
        // process's instance or generate block.
        std::size_t named = reference.components.size();
        std::optional<OccurrenceId> base;
        for (; named != 0U; --named) {
            base = hir_hierarchical_prefix_occurrence(
                reference, named, *indices);
            if (base) {
                const auto kind = occurrences.at(*base).kind;
                if (kind == OccurrenceKind::root
                    || kind == OccurrenceKind::instance
                    || kind == OccurrenceKind::generate_block
                    || kind == OccurrenceKind::package) {
                    break;
                }
                base.reset();
            }
        }
        if (base) {
            item.bases.push_back(*base);
        } else {
            // No leading component names an instance or generate block:
            // the names are searched below the calling scope, then the
            // scopes around it (23.8).
            for (auto scope = occurrence_; scope;
                 scope = occurrences.at(*scope).parent) {
                item.bases.push_back(*scope);
            }
        }
        for (std::size_t position = base ? named : 0U;
             position < reference.components.size(); ++position) {
            // A block, task or assertion takes no select.
            if (!(*indices)[position].empty()) {
                return reject();
            }
            item.names.push_back(reference.components[position].name.spelling);
        }
        items.push_back(std::move(item));
    }
    return true;
}

InstructionIndex Lowerer::emit_assertion_control_gate(
    const RegisterId word, const std::uint32_t bit)
{
    const auto selected = allocate_register(1U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(Extract { selected, word,
        static_cast<std::uint32_t>(std::countr_zero(bit)), 1U });
    const auto gate = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch { selected,
        static_cast<InstructionIndex>(gate + 1U), 0U,
        UnknownBranchPolicy::when_false });
    return gate;
}

void Lowerer::patch_assertion_control_gate(
    const InstructionIndex gate, const InstructionIndex target)
{
    if (auto* const branch = runtime::simir::operation_get_if<Branch>(
            &process_.operations[gate])) {
        branch->when_false = target;
    }
}

void Lowerer::emit_violation_report(const std::uint32_t type,
    std::string message, const frontend::SourceSpan& span)
{
    // The statement may sit in a function a deferred assertion's action
    // arguments call: that assertion's pending handoff stays as it was.
    auto phase = std::exchange(deferred_assertion_action_phase_, std::nullopt);
    auto handoff
        = std::exchange(deferred_assertion_action_handoff_, std::nullopt);
    auto effects = std::exchange(deferred_assertion_action_effects_, { });
    auto control_in_force
        = std::exchange(deferred_assertion_control_, std::nullopt);
    // Off and Kill stop new reports; a Kill also flushes the queued ones
    // that have not matured (20.11), which the handoff's maturity gate
    // tells from the Kill count the word held when the report was queued.
    const auto name = hir_assertion_control_name({ });
    const auto control = lower_assertion_control_read(type, 0U, name);
    const auto on_gate
        = emit_assertion_control_gate(control, semantic::sva::control_on);
    deferred_assertion_control_
        = DeferredAssertionControl { type, 0U, name, control };
    deferred_assertion_action_phase_ = runtime::SchedulerPhase::observed;
    emit_deferred_assertion_action_effect(Report {
        std::move(message),
        runtime::simir::AssertionSeverity::warning,
        runtime_source_location(span),
    });
    (void)finish_deferred_assertion_action_handoff();
    patch_assertion_control_gate(on_gate,
        static_cast<InstructionIndex>(process_.operations.size()));
    deferred_assertion_action_phase_ = phase;
    deferred_assertion_action_handoff_ = handoff;
    deferred_assertion_action_effects_ = std::move(effects);
    deferred_assertion_control_ = std::move(control_in_force);
}

} // namespace fsim::elaboration

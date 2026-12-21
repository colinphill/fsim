// SPDX-License-Identifier: Apache-2.0
#include "lowerer_driver_regions.hpp"
#include "lowerer_internal.hpp"

#include "fsim/runtime/output_format.hpp"
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "fsim/support/stack_growth.hpp"

#include <source_location>
#include <set>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <typeinfo>
#include <functional>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <map>
#include <mutex>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fsim::elaboration {
namespace {

// Summed over the lowering threads; each thread nests its own entries.
struct LoweringEntryTotals {
    std::mutex mutex;
    std::array<std::size_t, 2> calls { };
    std::array<double, 2> milliseconds { };
    // Outermost process entries that added signals, containers, strings,
    // generated processes, requested package objects, reached a design write
    // (the parallel stage's serial fallback), and any of them.
    std::array<std::size_t, 7> allocating { };
    std::unordered_map<std::uint64_t, double> lowerer_process_ms;
};

LoweringEntryTotals& lowering_entry_totals() noexcept
{
    static LoweringEntryTotals totals;
    return totals;
}

thread_local std::size_t lowering_entry_depth { };

std::atomic<std::uint64_t> lowerer_profile_serials { };

thread_local bool design_writes_refused { };
thread_local std::size_t design_writes { };

bool lowering_entry_profile_enabled() noexcept
{
    static const bool enabled = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
    return enabled;
}

} // namespace

DesignWriteRefusalScope::DesignWriteRefusalScope() noexcept
    : previous_ { design_writes_refused }
{
    design_writes_refused = true;
}

DesignWriteRefusalScope::~DesignWriteRefusalScope()
{
    design_writes_refused = previous_;
}

void note_design_write()
{
    ++design_writes;
    if (design_writes_refused) {
        throw DesignWriteRefused { };
    }
}

std::size_t design_writes_noted() noexcept
{
    return design_writes;
}

std::uint64_t next_lowerer_profile_serial() noexcept
{
    return lowerer_profile_serials.fetch_add(1U, std::memory_order_relaxed);
}

ScopedLoweringEntryProfile::ScopedLoweringEntryProfile(
    const Kind kind, const Lowerer& lowerer) noexcept
    : kind_ { kind }
    , lowerer_ { lowerer }
{
    if (!lowering_entry_profile_enabled()) {
        return;
    }
    outermost_ = lowering_entry_depth++ == 0U;
    if (outermost_) {
        allocations_ = lowerer_.profile_allocation_counts();
        start_ = std::chrono::steady_clock::now();
    }
}

ScopedLoweringEntryProfile::~ScopedLoweringEntryProfile()
{
    if (!lowering_entry_profile_enabled()) {
        return;
    }
    --lowering_entry_depth;
    if (outermost_) {
        const auto elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start_)
                                 .count();
        const auto index = static_cast<std::size_t>(kind_);
        const auto after = lowerer_.profile_allocation_counts();
        auto& totals = lowering_entry_totals();
        const std::lock_guard lock { totals.mutex };
        ++totals.calls[index];
        totals.milliseconds[index] += elapsed;
        if (kind_ == Kind::process) {
            totals.lowerer_process_ms[lowerer_.profile_serial()] += elapsed;
            bool any { };
            for (std::size_t kind { }; kind < after.size(); ++kind) {
                if (after[kind] != allocations_[kind]) {
                    ++totals.allocating[kind];
                    any = true;
                }
            }
            totals.allocating[6] += any ? 1U : 0U;
        }
    }
}

void ScopedLoweringEntryProfile::report_and_reset()
{
    if (!lowering_entry_profile_enabled()) {
        return;
    }
    auto& totals = lowering_entry_totals();
    const std::lock_guard lock { totals.mutex };
    std::cerr << "fsim-profile: hierarchy-lowering calls="
              << totals.calls[0] + totals.calls[1]
              << " ms=" << totals.milliseconds[0] + totals.milliseconds[1]
              << " process_calls=" << totals.calls[0]
              << " process_ms=" << totals.milliseconds[0]
              << " actual_calls=" << totals.calls[1]
              << " actual_ms=" << totals.milliseconds[1]
              << " process_allocating=" << totals.allocating[6]
              << " signals=" << totals.allocating[0]
              << " containers=" << totals.allocating[1]
              << " strings=" << totals.allocating[2]
              << " generated=" << totals.allocating[3]
              << " packages=" << totals.allocating[4]
              << " design_writes=" << totals.allocating[5] << '\n';
    std::vector<double> per_lowerer;
    per_lowerer.reserve(totals.lowerer_process_ms.size());
    for (const auto& [serial, milliseconds] : totals.lowerer_process_ms) {
        per_lowerer.push_back(milliseconds);
    }
    std::ranges::sort(per_lowerer, std::greater { });
    std::array<double, 8> workers { };
    for (const auto milliseconds : per_lowerer) {
        *std::ranges::min_element(workers) += milliseconds;
    }
    std::cerr << "fsim-profile: hierarchy-lowering-chains lowerers="
              << per_lowerer.size() << " largest_ms="
              << (per_lowerer.empty() ? 0.0 : per_lowerer.front())
              << " makespan8_ms=" << *std::ranges::max_element(workers)
              << '\n';
    totals.lowerer_process_ms.clear();
    totals.calls = { };
    totals.milliseconds = { };
    totals.allocating = { };
}

namespace {

void relocate_instruction_targets(
    Operation& operation,
    const InstructionIndex insertion)
{
    const auto relocate = [insertion](InstructionIndex& target) {
        if (target >= insertion) {
            ++target;
        }
    };
    if (auto* jump = operation_get_if<Jump>(&operation)) {
        relocate(jump->target);
        return;
    }
    if (auto* branch = operation_get_if<Branch>(&operation)) {
        relocate(branch->when_true);
        relocate(branch->when_false);
        return;
    }
    if (auto* call = operation_get_if<Call>(&operation)) {
        if (call->target != 0U) {
            relocate(call->target);
        }
        relocate(call->return_target);
        return;
    }
    if (auto* wait = operation_get_if<WaitOn>(&operation)) {
        if (wait->timeout_origin) {
            relocate(*wait->timeout_origin);
        }
        return;
    }
    if (auto* fork = operation_get_if<Fork>(&operation)) {
        for (auto& target : fork->branches) {
            relocate(target);
        }
        return;
    }
    if (auto* disable = operation_get_if<DisableFork>(&operation)) {
        if (disable->site) {
            relocate(*disable->site);
        }
        return;
    }
    if (auto* disable = operation_get_if<DisableBlock>(&operation)) {
        relocate(disable->begin);
        relocate(disable->end);
    }
}

} // namespace

Lowerer::Lowerer(
    ElaboratedDesign& design,
    const SignalBindings& signals,
    const ReadOnlySignalBindings& read_only_signals,
    const StringObjectBindings& string_objects,
    const ReadOnlyStringBindings& read_only_string_objects,
    const ContainerObjectBindings& container_objects,
    const ReadOnlyContainerBindings& read_only_container_objects,
    std::vector<Diagnostic>& diagnostics)
    : design_(design)
    , signals_(signals)
    , read_only_signals_(read_only_signals)
    , string_objects_(string_objects)
    , read_only_string_objects_(read_only_string_objects)
    , container_objects_(container_objects)
    , read_only_container_objects_(read_only_container_objects)
    , diagnostics_(diagnostics)
{
}

void Lowerer::set_systemverilog_program_owner(
    const std::optional<std::uint32_t> owner) noexcept
{
    systemverilog_program_owner_ = owner;
}

void Lowerer::set_hir_code_coverage_context(
    const CoverageHirContext* coverage, const bool module,
    CoverageFsmDrafts* const fsm_drafts) noexcept
{
    coverage_hir_context_ = module ? coverage : nullptr;
    coverage_fsm_drafts_ = coverage_hir_context_ != nullptr ? fsm_drafts
                                                           : nullptr;
}

void Lowerer::set_hir_code_coverage_active(const bool active) noexcept
{
    coverage_hir_process_active_ = active;
}

void Lowerer::record_vpi_callee(const bool statement, const std::uint32_t id,
    const semantic::DeclarationId declaration,
    const InterfaceReceiver& receiver, const semantic::OriginId dpi)
{
    if (hierarchy_.empty() || (!declaration.valid() && !dpi.valid())) {
        return;
    }
    // The instance path as hir_callee_unit resolves the receiver.
    std::string instance;
    if (!receiver.empty()) {
        instance = receiver.path_from(hierarchy_);
    }
    VpiCalleeInfo callee { statement, id, declaration, std::move(instance), dpi };
    // A group the lowered-body cache records replays it (REPLAN R8).
    if (hir_shared_nesting_ != nullptr
        && hir_shared_nesting_->recording != nullptr) {
        hir_shared_nesting_->recording->vpi_callees.push_back(callee);
    }
    design_.record_vpi_callee(hierarchy_, std::move(callee));
}

std::vector<Lowerer::GeneratedProcess> Lowerer::take_generated_processes()
{
    return std::exchange(generated_processes_, { });
}

RegisterId Lowerer::allocate_register(
    const std::size_t width,
    const frontend::ValueDomain domain)
{
    const auto id = next_register_++;
    register_widths_.push_back(width);
    register_domains_.push_back(domain);
    return id;
}

RegisterId Lowerer::load_constant(
    PackedLogic4 value, const frontend::ValueDomain domain)
{
    const auto target = allocate_register(value.width(), domain);
    process_.operations.emplace_back(LoadConstant { target, std::move(value) });
    return target;
}

RegisterId Lowerer::load_integer(const std::int64_t value,
    const std::size_t width, const frontend::ValueDomain domain)
{
    return load_constant(integer_value(value, width), domain);
}

StringRegisterId Lowerer::allocate_string_register()
{
    return next_string_register_++;
}

ContainerRegisterId Lowerer::allocate_container_register(
    const ContainerType& type)
{
    const auto id = next_container_register_++;
    process_.container_register_types.push_back(type);
    return id;
}

std::size_t Lowerer::register_width(const RegisterId id) const
{
    return register_widths_.at(static_cast<std::size_t>(id));
}

frontend::ValueDomain Lowerer::register_domain(
    const RegisterId id) const
{
    return register_domains_.at(static_cast<std::size_t>(id));
}

std::optional<RegisterId> Lowerer::discrete_position_register(const RegisterId value)
{
    const auto domain = register_domain(value);
    if (domain == frontend::ValueDomain::Integer) {
        return register_width(value) == 32U ? value : resize_register(value, 32U, true);
    }
    // An enumeration value (BOOLEAN, CHARACTER, a declared one) is its
    // position, unsigned (audit r45 A4: a view with enumeration bounds known
    // only at run time had no captured range and no attributes).
    if (domain != frontend::ValueDomain::Bit2 && domain != frontend::ValueDomain::Boolean) {
        return std::nullopt;
    }
    const auto widened = resize_register(value, 32U, false);
    const auto position = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(CopyRegister { position, widened });
    return position;
}

RegisterId Lowerer::resize_register(
    const RegisterId source,
    const std::size_t width,
    const bool sign_extend)
{
    const auto source_width = register_width(source);
    if (source_width == width) {
        return source;
    }
    const auto domain = register_domain(source);
    const auto destination = allocate_register(width, domain);
    if (width < source_width) {
        process_.operations.emplace_back(Extract {
            destination,
            source,
            0,
            static_cast<std::uint32_t>(width),
        });
        return destination;
    }
    const auto extension_width = width - source_width;
    RegisterId extension { };
    if (sign_extend) {
        extension = allocate_register(1U, domain);
        process_.operations.emplace_back(Extract {
            extension,
            source,
            static_cast<std::uint32_t>(source_width - 1U),
            1U,
        });
    } else {
        extension = allocate_register(
            extension_width, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(LoadConstant {
            extension,
            unsigned_value(0U, extension_width),
        });
    }
    std::vector<RegisterId> operands;
    if (sign_extend) {
        operands.assign(extension_width, extension);
    } else {
        operands.push_back(extension);
    }
    operands.push_back(source);
    process_.operations.emplace_back(Concatenate {
        destination,
        std::move(operands),
        static_cast<std::uint32_t>(width),
    });
    return destination;
}

RegisterId Lowerer::convert_to_two_state(const RegisterId source)
{
    if (is_two_state_domain(register_domain(source))) {
        return source;
    }
    const auto destination = allocate_register(
        register_width(source), frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(ConvertToTwoState {
        destination,
        source,
    });
    return destination;
}

runtime::simir::ValueKind Lowerer::program_register_kind(
    const frontend::ValueDomain domain) const
{
    return process_.scheduling_domain == ProcessSchedulingDomain::systemverilog
        ? ValueKind::logic4 : value_kind(domain);
}

RegisterId Lowerer::convert_register_domain(
    const RegisterId source, const frontend::ValueDomain domain)
{
    const auto from = register_domain(source);
    if (from == domain) {
        return source;
    }
    const auto destination = allocate_register(register_width(source), domain);
    emit_register_conversion(destination, source);
    return destination;
}

void Lowerer::emit_register_conversion(
    const RegisterId destination, const RegisterId source)
{
    // The two-state types of VHDL have no unknown value to convert.
    if (language_ != frontend::Language::Vhdl2008
        && is_two_state_domain(register_domain(destination))
        && !is_two_state_domain(register_domain(source))) {
        process_.operations.emplace_back(ConvertToTwoState { destination, source });
    } else {
        process_.operations.emplace_back(CopyRegister { destination, source });
    }
}

void Lowerer::emit_dynamic_extract(const RegisterId destination,
    const RegisterId source, const runtime::simir::DynamicIndex& selection)
{
    if (language_ == frontend::Language::Vhdl2008
        || !is_two_state_domain(register_domain(destination))) {
        process_.operations.emplace_back(DynamicExtract { destination, source, selection });
        return;
    }
    const auto selected = allocate_register(1U, frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(DynamicExtract { selected, source, selection });
    emit_register_conversion(destination, selected);
}

RegisterId Lowerer::container_element_value(const RegisterId source,
    const ContainerType& type, const std::span<const std::uint32_t> members)
{
    const auto* element = &type;
    for (const auto member : members) {
        if (element->element_kind != runtime::simir::ContainerElementKind::Aggregate
            || member >= element->element_types.size()) {
            return source;
        }
        element = &element->element_types[member];
    }
    return element->element_kind == runtime::simir::ContainerElementKind::Packed
            && element->two_state && !is_two_state_domain(register_domain(source))
        ? convert_register_domain(source, frontend::ValueDomain::Bit2)
        : source;
}

void Lowerer::verify_two_state_writes() const
{
    if (!semantic::lookup_verify_enabled()
        || language_ == frontend::Language::Vhdl2008) {
        return;
    }
    const auto four_state = [&](const RegisterId reg) {
        return reg < register_domains_.size()
            && !is_two_state_domain(register_domains_[reg]);
    };
    // A constant without x or z needs no conversion.
    std::vector<std::uint8_t> unknown(register_domains_.size(), 0U);
    for (const auto& operation : process_.operations) {
        runtime::simir::visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, LoadConstant>) {
                if (op.destination < unknown.size() && runtime::simir::has_unknown_bits(op.value)) {
                    unknown[op.destination] = 1U;
                }
            } else if constexpr (requires { op.destination; }) {
                if constexpr (std::is_same_v<std::decay_t<decltype(op.destination)>, RegisterId>) {
                    if (op.destination < unknown.size()) {
                        unknown[op.destination] = 1U;
                    }
                }
            }
        }, operation);
    }
    // The operation checked, and what last wrote the value it reads.
    std::size_t position { };
    const auto mismatch = [&](const char* const what, const RegisterId source) {
        std::string writers;
        for (std::size_t index { }; index < process_.operations.size(); ++index) {
            runtime::simir::visit_operation([&](const auto& op) {
                if constexpr (requires { op.destination; }) {
                    if constexpr (std::is_same_v<
                                      std::decay_t<decltype(op.destination)>,
                                      RegisterId>) {
                        if (op.destination == source) {
                            writers += ' ' + std::to_string(index) + ':'
                                + typeid(op).name();
                        }
                    }
                }
            }, process_.operations[index]);
        }
        std::fprintf(stderr,
            "%s: process '%s' operation %zu reads register %u, written by%s\n",
            what, process_.name.c_str(), position,
            static_cast<unsigned>(source), writers.c_str());
        semantic::lookup_mismatch(what);
    };
    const auto check = [&](const runtime::simir::ContainerType* type,
                           const std::span<const std::uint32_t> members,
                           const RegisterId source) {
        for (const auto member : members) {
            if (type->element_kind != runtime::simir::ContainerElementKind::Aggregate
                || member >= type->element_types.size()) {
                return;
            }
            type = &type->element_types[member];
        }
        if (type->element_kind == runtime::simir::ContainerElementKind::Packed
            && type->two_state && four_state(source) && unknown[source] != 0U) {
            mismatch(
                "a four-state value stored in a two-state container element",
                source);
        }
    };
    const auto& types = process_.container_register_types;
    for (const auto& operation : process_.operations) {
        runtime::simir::visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, CopyRegister> || std::is_same_v<T, Extract>) {
                if (op.source < unknown.size() && op.destination < register_domains_.size()
                    && !four_state(op.destination) && four_state(op.source)
                    && unknown[op.source] != 0U) {
                    mismatch(
                        "a four-state value copied to a two-state register",
                        op.source);
                }
            } else if constexpr (std::is_same_v<T, Binary>) {
                // A comparison of x gives x as well, except case equality
                // and the matching of casez and casex items, whose results
                // are always known.
                if (op.destination < register_domains_.size() && !four_state(op.destination)
                    && op.operation != BinaryOperator::case_equal
                    && op.operation != BinaryOperator::casez_equal
                    && op.operation != BinaryOperator::casex_equal
                    && ((op.lhs < unknown.size() && four_state(op.lhs) && unknown[op.lhs] != 0U)
                        || (op.rhs < unknown.size() && four_state(op.rhs)
                            && unknown[op.rhs] != 0U))) {
                    mismatch("a four-state operation with a two-state result",
                        op.lhs);
                }
            } else if constexpr (std::is_same_v<T, ContainerWrite>) {
                check(&types[op.target], { }, op.source);
            } else if constexpr (std::is_same_v<T, PushContainer>) {
                check(&types[op.target], { }, op.source);
            } else if constexpr (std::is_same_v<T, ContainerAggregateWrite>) {
                check(&types[op.target], op.members, op.source);
            } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
                if (op.levels.empty() && op.object < design_.container_objects_.size()) {
                    check(&design_.container_objects_[op.object].initial_value.type,
                        op.members, op.source);
                }
            }
        }, operation);
        ++position;
    }
}

RegisterId Lowerer::extract_member_value(const RegisterId whole,
    const std::uint32_t offset, const std::uint32_t width,
    const frontend::ValueDomain domain)
{
    const auto whole_domain = register_domain(whole);
    // The two-state types of VHDL have no unknown value to convert.
    const bool to_two_state = language_ != frontend::Language::Vhdl2008
        && is_two_state_domain(domain) && !is_two_state_domain(whole_domain);
    const auto extracted
        = allocate_register(width, to_two_state ? whole_domain : domain);
    process_.operations.emplace_back(Extract {
        extracted,
        whole,
        offset,
        width,
    });
    if (!to_two_state) {
        return extracted;
    }
    const auto converted = convert_to_two_state(extracted);
    if (register_domain(converted) == domain) {
        return converted;
    }
    const auto destination = allocate_register(width, domain);
    process_.operations.emplace_back(CopyRegister { destination, converted });
    return destination;
}

void Lowerer::initialize_delayed_net_driver(const SignalId signal,
    const std::size_t offset, const std::size_t width,
    const bool continuous_assignment)
{
    // A net driven by a delayed continuous assignment reads X until the
    // first delayed value matures (IEEE 1800-2017 10.3.3): its undriven
    // (Z) bits start unknown, without a value change at time zero.
    if (!continuous_assignment || signal >= design_.signals_.size()) {
        return;
    }
    guard_design_write();
    auto& initial = design_.signals_[signal].initial_value;
    for (auto bit = offset; bit < offset + width && bit < initial.width();
        ++bit) {
        if (initial.get(bit) == runtime::Logic4::z) {
            initial.set(bit, runtime::Logic4::x);
        }
    }
}

void Lowerer::report(
    std::string code,
    std::string message,
    frontend::SourceSpan span,
    const std::source_location where)
{
    diagnostics_.push_back({ std::move(code), std::move(message),
        std::move(span), {}, DiagnosticSeverity::error, where });
}

void Lowerer::report_once(
    std::string code,
    std::string message,
    frontend::SourceSpan span,
    const std::source_location where)
{
    const auto reported = std::ranges::any_of(diagnostics_,
        [&](const Diagnostic& diagnostic) {
            return diagnostic.code == code
                && diagnostic.span.begin.offset == span.begin.offset
                && diagnostic.span.end.offset == span.end.offset
                && diagnostic.span.source_name.str() == span.source_name.str();
        });
    if (!reported) {
        report(std::move(code), std::move(message), std::move(span), where);
    }
}

bool Lowerer::signal_binding_can_emit_write(
    const HirRuntimeBinding& binding) const noexcept
{
    if (binding.kind == HirRuntimeBindingKind::local) {
        return binding.local.has_value();
    }
    if (!binding.signal || !hir_read_only_signal(*binding.signal)) {
        return binding.signal.has_value();
    }
    return binding.vhdl_port;
}

bool Lowerer::signal_binding_is_writable(
    const HirRuntimeBinding& binding) const noexcept
{
    if (!binding.signal
        || (binding.vhdl_port
            && binding.vhdl_direction
                == semantic::vhdl::Direction::input)) {
        return false;
    }
    if (!hir_read_only_signal(*binding.signal)) {
        return true;
    }
    return binding.vhdl_port
        && (binding.vhdl_direction == semantic::vhdl::Direction::output
            || binding.vhdl_direction == semantic::vhdl::Direction::inout
            || binding.vhdl_direction == semantic::vhdl::Direction::buffer);
}

void Lowerer::record_readonly_signal_write(const SignalId signal)
{
    if (!read_only_signals_.contains(signal)
        || process_.operations.empty()) {
        return;
    }
    // A read-only exception belongs to exactly this appended operation.
    readonly_signal_write_operations_.insert_or_assign(
        process_.operations.size() - 1U, signal);
}

void Lowerer::record_readonly_vhdl_output_write(
    const HirRuntimeBinding& binding)
{
    if (!binding.signal
        || !hir_read_only_signal(*binding.signal)
        || !signal_binding_is_writable(binding)) {
        return;
    }
    record_readonly_signal_write(*hir_identity_signal(binding.signal, "read-only write"));
}

namespace {

    // The signal a signal-writing operation updates.
    std::optional<SignalId> written_signal(const Operation& operation)
    {
        std::optional<SignalId> result;
        fsim::runtime::simir::visit_operation(
            [&](const auto& candidate) {
                using Operation = std::decay_t<decltype(candidate)>;
                if constexpr (
                    std::is_same_v<Operation, WriteBlocking>
                    || std::is_same_v<Operation, WriteUpdate>
                    || std::is_same_v<Operation, WriteAfter>
                    || std::is_same_v<Operation, WriteInertial>
                    || std::is_same_v<Operation, WriteDelayed>
                    || std::is_same_v<Operation, WriteProjected>
                    || std::is_same_v<Operation, WriteProjectedWaveform>
                    || std::is_same_v<Operation, WriteBlockingSlice>
                    || std::is_same_v<Operation, WriteUpdateSlice>
                    || std::is_same_v<Operation, WriteAfterSlice>
                    || std::is_same_v<Operation, WriteInertialSlice>
                    || std::is_same_v<Operation, WriteNetDelay>
                    || std::is_same_v<Operation, WriteProjectedSlice>
                    || std::is_same_v<
                        Operation, WriteProjectedWaveformSlice>
                    || std::is_same_v<Operation, WriteBlockingDynamicSlice>
                    || std::is_same_v<Operation, WriteUpdateDynamicSlice>
                    || std::is_same_v<Operation, WriteAfterDynamicSlice>
                    || std::is_same_v<Operation, WriteInertialDynamicSlice>
                    || std::is_same_v<Operation, WriteProjectedDynamicSlice>
                    || std::is_same_v<
                        Operation, WriteProjectedWaveformDynamicSlice>
                    || std::is_same_v<
                        Operation, WriteBlockingDynamicPartSlice>
                    || std::is_same_v<
                        Operation, WriteUpdateDynamicPartSlice>
                    || std::is_same_v<Operation, WriteAfterDynamicPartSlice>
                    || std::is_same_v<
                        Operation, WriteInertialDynamicPartSlice>
                    || std::is_same_v<Operation, ReleaseSignalSlice>
                    || std::is_same_v<Operation, ForceSignalSlice>) {
                    result = candidate.signal.id();
                }
            },
            operation);
        return result;
    }

} // namespace

void Lowerer::authorize_readonly_signal_writes(const std::size_t begin)
{
    for (auto index = begin; index < process_.operations.size(); ++index) {
        const auto signal = written_signal(process_.operations[index]);
        if (signal && read_only_signals_.contains(*signal)) {
            readonly_signal_write_operations_.insert_or_assign(
                index, *signal);
        }
    }
}

void Lowerer::validate_read_only_signal_writes(
    const frontend::SourceSpan& source)
{
    std::set<SignalId> reported;
    for (std::size_t operation_index { };
        operation_index < process_.operations.size(); ++operation_index) {
        const auto signal = written_signal(
            process_.operations[operation_index]);
        if (!signal || !read_only_signals_.contains(*signal)) {
            continue;
        }
        const auto authorized_write
            = readonly_signal_write_operations_.find(operation_index);
        const bool permitted_write
            = authorized_write != readonly_signal_write_operations_.end()
            && authorized_write->second == *signal;
        if (!permitted_write && reported.insert(*signal).second) {
            report(
                "FSIM-ELAB-SVIFACE-006",
                "an input signal is read-only within process '"
                    + process_.name + "'",
                source);
        }
    }
}

std::string Lowerer::debug_scope_name() const
{
    auto result = process_.name;
    for (const auto& scope : local_scope_) {
        if (!result.empty()) {
            result += '.';
        }
        result += scope;
    }
    // A VHDL subprogram's statements run in the subprogram, which the
    // STD.ENV call path names (IEEE 1076-2019 16.5.6).
    if (active_hir_callable_
        && *active_hir_callable_ < hir_callable_frames_.size()) {
        const auto& frame = hir_callable_frames_[*active_hir_callable_];
        const auto* unit = frame.callee_unit != nullptr
            ? frame.callee_unit : specialized_hir_unit_;
        const auto declaration = unit != nullptr
            ? unit->find_declaration(frame.declaration) : std::nullopt;
        if (declaration && declaration->vhdl != nullptr) {
            if (!result.empty()) {
                result += '.';
            }
            result += declaration->vhdl->name;
        }
    }
    return result;
}

std::vector<std::string> Lowerer::hir_named_scope_path() const
{
    std::vector<std::string> path;
    std::size_t start = 0U;
    while (start <= hierarchy_.size()) {
        const auto dot = hierarchy_.find('.', start);
        const auto stop = dot == std::string::npos ? hierarchy_.size() : dot;
        if (stop > start) {
            path.push_back(hierarchy_.substr(start, stop - start));
        }
        if (dot == std::string::npos) {
            break;
        }
        start = dot + 1U;
    }
    std::size_t first_local = 0U;
    if (!hir_callable_scopes_.empty()) {
        path.push_back(hir_callable_scopes_.back().name);
        first_local = std::min(hir_callable_scopes_.back().local_base, local_scope_.size());
    }
    for (const auto& scope : std::span { local_scope_ }.subspan(first_local)) {
        if (!scope.empty() && !unnamed_local_scopes_.contains(scope)) {
            path.push_back(scope);
        }
    }
    return path;
}

void Lowerer::emit_disable_scope_marker(
    const DebugPointKind kind,
    const std::string_view label,
    const frontend::SourceSpan& span,
    const bool task)
{
    if (!hir_disable_label(false, label)) {
        return;
    }
    std::string scope;
    if (task) {
        scope = hierarchy_ + "." + std::string { label };
    } else {
        for (const auto& segment : hir_named_scope_path()) {
            if (!scope.empty()) {
                scope += '.';
            }
            scope += segment;
        }
    }
    process_.operations.emplace_back(DebugPoint {
        kind,
        runtime_source_location(span),
        scope,
    });
}

InternedString Lowerer::debug_scope()
{
    // The scope depends on the process name, the local scope stack and the
    // active callable frame, all mutated from many sites, so the cache is
    // validated by content instead of being invalidated.
    auto name = debug_scope_name();
    if (debug_scope_cache_ != name) {
        debug_scope_cache_ = InternedString { std::move(name) };
    }
    return debug_scope_cache_;
}

void Lowerer::emit_debug_point(
    const DebugPointKind kind,
    const frontend::SourceSpan& span,
    const std::string_view callee,
    const semantic::DeclarationId callee_declaration,
    const InterfaceReceiver& callee_receiver,
    const std::uint32_t callee_lowering)
{
    DebugPoint point {
        kind,
        runtime_source_location(span),
        debug_scope(),
        callee.empty() ? InternedString { } : InternedString { callee },
    };
    point.callee_lowering = callee_lowering;
    if (callee_declaration.valid()) {
        point.callee_declaration = callee_declaration.value() + 1U;
    }
    if (!callee_receiver.empty()) {
        point.callee_receiver = InternedString { callee_receiver.text };
        point.callee_receiver_instance = callee_receiver.is_instance_path();
    }
    process_.operations.emplace_back(std::move(point));
}

namespace {

frontend::ProcessKind process_kind(
    const semantic::sv::ProcessKind kind)
{
    switch (kind) {
    case semantic::sv::ProcessKind::always:
        return frontend::ProcessKind::VerilogAlways;
    case semantic::sv::ProcessKind::always_ff:
        return frontend::ProcessKind::SystemVerilogAlwaysFF;
    case semantic::sv::ProcessKind::always_comb:
        return frontend::ProcessKind::SystemVerilogAlwaysComb;
    case semantic::sv::ProcessKind::always_latch:
        return frontend::ProcessKind::SystemVerilogAlwaysLatch;
    case semantic::sv::ProcessKind::initial:
        return frontend::ProcessKind::Initial;
    case semantic::sv::ProcessKind::final:
        return frontend::ProcessKind::Final;
    }
    return frontend::ProcessKind::VerilogAlways;
}

PackedLogic4 default_hir_value(
    const std::size_t width,
    const frontend::ValueDomain domain,
    const std::optional<frontend::IntegerRange>& integer_range)
{
    if (domain == frontend::ValueDomain::Logic9) {
        return PackedLogic4::from_logic9_msb_string(
            std::string(width, 'U'));
    }
    if (domain == frontend::ValueDomain::Integer) {
        const auto value = integer_range
            ? integer_range->left
            : width == 64U
            ? std::numeric_limits<std::int64_t>::min()
            : static_cast<std::int64_t>(
                  std::numeric_limits<std::int32_t>::min());
        return integer_value(value, width);
    }
    return PackedLogic4(
        width,
        domain == frontend::ValueDomain::Bit2
                || domain == frontend::ValueDomain::Boolean
            ? Logic4::zero
            : Logic4::x);
}

runtime::simir::EdgeKind edge_kind(const semantic::sv::EdgeKind edge)
{
    switch (edge) {
    case semantic::sv::EdgeKind::positive:
        return runtime::simir::EdgeKind::posedge;
    case semantic::sv::EdgeKind::negative:
        return runtime::simir::EdgeKind::negedge;
    case semantic::sv::EdgeKind::any:
        break;
    }
    return runtime::simir::EdgeKind::any;
}

runtime::simir::StrengthRank strength_rank(const std::uint8_t encoded)
{
    using Frontend = frontend::VerilogStrength;
    using Runtime = runtime::simir::StrengthRank;
    switch (static_cast<Frontend>(encoded)) {
    case Frontend::HighZ:
        return Runtime::highz;
    case Frontend::Small:
        return Runtime::small;
    case Frontend::Medium:
        return Runtime::medium;
    case Frontend::Weak:
        return Runtime::weak;
    case Frontend::Large:
        return Runtime::large;
    case Frontend::Pull:
        return Runtime::pull;
    case Frontend::Strong:
        return Runtime::strong;
    case Frontend::Supply:
        return Runtime::supply;
    }
    return Runtime::strong;
}

} // namespace

std::vector<SignalId> Lowerer::hir_signal_dependencies(
    const semantic::ExpressionId expression,
    const semantic::ScopeId process_scope) const
{
    // The detail of this call only (a nested call adds none).
    auto* const detail = std::exchange(hir_dependency_detail_, nullptr);
    std::vector<SignalId> dependencies;
    // Visit marks are stamped per call in a reused table; a nested call
    // (the table is busy) falls back to a set of its own.
    struct VisitMarks {
        std::vector<std::uint32_t> stamps;
        std::uint32_t stamp { };
        bool busy { };
    };
    static thread_local VisitMarks marks;
    struct MarksGuard {
        VisitMarks* marks;
        ~MarksGuard()
        {
            if (marks != nullptr) {
                marks->busy = false;
            }
        }
    };
    const bool use_marks = !marks.busy;
    const MarksGuard guard { use_marks ? &marks : nullptr };
    if (use_marks) {
        marks.busy = true;
        if (++marks.stamp == 0U) {
            std::ranges::fill(marks.stamps, 0U);
            marks.stamp = 1U;
        }
    }
    std::unordered_set<std::uint32_t> visited;
    const auto first_visit = [&](const std::uint32_t id) {
        if (!use_marks) {
            return visited.insert(id).second;
        }
        if (id >= marks.stamps.size()) {
            marks.stamps.resize(static_cast<std::size_t>(id) + 1U);
        }
        if (marks.stamps[id] == marks.stamp) {
            return false;
        }
        marks.stamps[id] = marks.stamp;
        return true;
    };
    const auto collect = [&](const auto& self,
                             const semantic::ExpressionId current) -> bool {
        if (!current.valid()) {
            return false;
        }
        if (!first_visit(current.value())) {
            return true;
        }
        // A static name of a part of a signal: the part is in the set (IEEE
        // 1076-2008 10.2, longest static prefix), not the whole signal.
        if (detail != nullptr) {
            if (auto part = hir_dependency_part(current, process_scope)) {
                detail->push_back(std::move(*part));
                return true;
            }
        }
        // S'DELAYED(T) is a signal attribute: the implicit signal it denotes
        // is in the set, and its prefix S is not (IEEE 1076-2008 10.2,
        // 11.3), once the lowering made that signal.
        if (const auto delayed = hir_vhdl_delayed_sensitivity(current, process_scope)) {
            if (const auto implicit = existing_vhdl_delayed_signal(
                    *hir_identity_signal(delayed->signal, "implicit signal"),
                    delayed->delayed_prefix ? *delayed->delayed_prefix
                                            : delayed->duration)) {
                dependencies.push_back(*implicit);
                return true;
            }
        }
        if (const auto signal = hir_direct_signal(current)) {
            dependencies.push_back(*signal);
        }
        // A signal denoted by an external name (IEEE 1076-2008 8.7).
        if (const auto signal = hir_vhdl_external_signal_lookup(current)) {
            dependencies.push_back(*signal);
        }
        // `ev.triggered` (IEEE 1800-2023 15.5.3): triggering the event
        // changes its triggered state, so the event is in the set.
        if (const auto record = specialized_hir_unit_ != nullptr
                ? specialized_hir_unit_->find_expression(current)
                : std::nullopt;
            record && record->systemverilog != nullptr
            && record->systemverilog->kind
                == semantic::sv::ExpressionKind::name
            && record->systemverilog->builtin_method
                == support::BuiltinMethod::triggered) {
            if (const auto event
                = hir_systemverilog_event_signal(current, process_scope)) {
                dependencies.push_back(*event);
            }
        }
        if (const auto declaration = hir_referenced_declaration(current)) {
            const auto binding = hir_runtime_binding(
                *declaration, process_scope, false);
            // A signal formal denotes its actual (IEEE 1076-2008 6.5.7.1):
            // the part of the root a selected actual is, and a contextual
            // program's slot the signal each call binds (REPLAN R3).
            if (binding && binding->signal && detail != nullptr
                && (binding->signal->is_slot() || binding->signal_selection)) {
                std::optional<runtime::simir::SignalSelection> part;
                if (const auto& selected = binding->signal_selection;
                    selected && selected->width != 0U
                    && selected->offset
                        <= std::numeric_limits<std::uint32_t>::max()
                            - selected->width) {
                    part = runtime::simir::SignalSelection {
                        static_cast<std::uint32_t>(selected->offset),
                        static_cast<std::uint32_t>(selected->width) };
                }
                detail->push_back({ *binding->signal, part });
            } else if (binding && binding->signal) {
                dependencies.push_back(*hir_identity_signal(binding->signal, "dependency"));
            }
        }
        if (const auto member = hir_virtual_interface_member(current)) {
            // A virtual interface member may change in any instance the
            // handle can name, and when the handle itself is reassigned.
            for (const auto& [identity, signal] : member->candidates) {
                (void)identity;
                dependencies.push_back(signal);
            }
            if (member->handle_signal) {
                dependencies.push_back(*member->handle_signal);
            } else if (const auto binding = member->handle_expression
                    ? std::nullopt
                    : hir_runtime_binding(
                          member->receiver, process_scope, false);
                binding && binding->signal) {
                dependencies.push_back(*hir_identity_signal(binding->signal, "dependency"));
            }
        }
        // A whole container, or a member of an unpacked structure variable
        // (`s.a`, 7.2) read through it: the container's signals (gate BE
        // H6).
        auto container = hir_container_object_binding(current);
        if (!container) {
            if (const auto member = hir_container_aggregate_selection(current);
                member && !member->element.local) {
                container = hir_container_object_binding_for_declaration(
                    member->element.declaration);
            }
        }
        if (container && !container->local) {
            bool element_alias = false;
            for (const auto position :
                design_.container_element_alias_positions(container->object)) {
                const auto& alias
                    = design_.container_element_signal_aliases_[position];
                if (alias.readable) {
                    dependencies.push_back(alias.signal);
                    element_alias = true;
                }
            }
            // Without element nets, the container's bridge signal carries
            // every element change.
            if (!element_alias) {
                const auto positions
                    = design_.container_alias_positions(container->object);
                const auto alias = std::ranges::find_if(
                    positions.rbegin(), positions.rend(),
                    [&](const std::uint32_t position) {
                        return design_.container_signal_aliases_[position]
                            .readable;
                    });
                if (alias != positions.rend()) {
                    dependencies.push_back(
                        design_.container_signal_aliases_[*alias].signal);
                }
            }
        }
        const auto record = specialized_hir_unit_ != nullptr
            ? specialized_hir_unit_->find_expression(current)
            : std::nullopt;
        if (!record) {
            return false;
        }
        // A member of an unpacked structure (`u.a`) is its own signal, which
        // the keyed routes above add (gate BE H6); its spelling only
        // verifies them.
        if (semantic::lookup_verify_enabled() && !hierarchical_verifying_
            && record->systemverilog != nullptr
            && record->systemverilog->kind
                == semantic::sv::ExpressionKind::name
            && record->systemverilog->text.find('.') != std::string::npos) {
            std::optional<SignalId> old;
            if (const auto found = signals_.find(record->systemverilog->text);
                found != signals_.end()) {
                old = found->second;
            } else if (const auto root = signals_.find(
                           record->systemverilog->text.substr(0U,
                               record->systemverilog->text.find_first_of(
                                   ".[")));
                root != signals_.end()) {
                old = root->second;
            }
            if (old && std::ranges::find(dependencies, *old)
                    == dependencies.end()) {
                std::fprintf(stderr,
                    "hir_signal_dependencies: '%s' in '%s': text %u not "
                    "keyed\n",
                    record->systemverilog->text.c_str(), hierarchy_.c_str(),
                    static_cast<unsigned>(*old));
                semantic::lookup_mismatch("hir_signal_dependencies");
            }
        }
        std::span<const semantic::ExpressionId> operands;
        if (record->systemverilog != nullptr) {
            operands = record->systemverilog->operands;
            for (const auto& association :
                record->systemverilog->associations) {
                for (const auto choice : association.choices) {
                    if (!self(self, choice)) {
                        return false;
                    }
                }
                if (!self(self, association.value)) {
                    return false;
                }
            }
            for (const auto& argument :
                record->systemverilog->call_arguments) {
                if (argument.actual && !self(self, *argument.actual)) {
                    return false;
                }
            }
        } else {
            operands = record->vhdl->operands;
            for (const auto& association : record->vhdl->associations) {
                for (const auto choice : association.choices) {
                    if (!self(self, choice)) {
                        return false;
                    }
                }
                if (!self(self, association.value)) {
                    return false;
                }
            }
        }
        return std::ranges::all_of(
            operands,
            [&](const semantic::ExpressionId operand) {
                return self(self, operand);
            });
    };
    if (!collect(collect, expression)) {
        return { };
    }
    std::ranges::sort(dependencies);
    auto duplicate = std::ranges::unique(dependencies);
    dependencies.erase(duplicate.begin(), duplicate.end());
    if (detail != nullptr) {
        for (const auto signal : dependencies) {
            detail->push_back({ runtime::simir::SignalRef::direct(signal),
                std::nullopt });
        }
    }
    return dependencies;
}

std::vector<Lowerer::HirSignalDependency>
Lowerer::hir_signal_dependency_detail(
    const semantic::ExpressionId expression,
    const semantic::ScopeId process_scope) const
{
    std::vector<HirSignalDependency> detail;
    hir_dependency_detail_ = &detail;
    (void)hir_signal_dependencies(expression, process_scope);
    const auto order = [](const HirSignalDependency& entry) {
        return std::tuple { entry.signal.word(), entry.part.has_value(),
            entry.part ? entry.part->offset : 0U,
            entry.part ? entry.part->width : 0U };
    };
    std::ranges::sort(detail, std::less<> { }, order);
    const auto duplicate = std::ranges::unique(detail,
        [&](const HirSignalDependency& left, const HirSignalDependency& right) {
            return order(left) == order(right);
        });
    detail.erase(duplicate.begin(), duplicate.end());
    return detail;
}

std::optional<Lowerer::HirSignalDependency> Lowerer::hir_dependency_part(
    const semantic::ExpressionId expression,
    const semantic::ScopeId process_scope) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto record = specialized_hir_unit_->find_expression(expression);
    if (!record || record->vhdl == nullptr) {
        return std::nullopt;
    }
    // Bits [offset, offset + width) of the binding's view: of its root
    // signal, past the part a selected formal's actual is.
    const auto part_of = [](const HirRuntimeBinding& binding,
                             std::size_t offset, const std::size_t width)
        -> std::optional<HirSignalDependency> {
        if (binding.kind != HirRuntimeBindingKind::signal || !binding.signal
            || width == 0U || width > binding.width
            || offset > binding.width - width) {
            return std::nullopt;
        }
        if (binding.signal_selection) {
            offset += binding.signal_selection->offset;
        }
        if (offset > std::numeric_limits<std::uint32_t>::max()
            || width > std::numeric_limits<std::uint32_t>::max() - offset) {
            return std::nullopt;
        }
        return HirSignalDependency { *binding.signal,
            runtime::simir::SignalSelection {
                static_cast<std::uint32_t>(offset),
                static_cast<std::uint32_t>(width) } };
    };
    const auto kind = record->vhdl->kind;
    if (kind != semantic::vhdl::ExpressionKind::index
        && kind != semantic::vhdl::ExpressionKind::slice) {
        // A record element of a signal (`r.f`, 8.3).
        const auto member = hir_vhdl_member_selection(expression);
        if (!member || member->root.valid() || member->index
            || member->access_object_root) {
            return std::nullopt;
        }
        const auto binding = hir_runtime_binding(
            member->declaration, process_scope, false);
        return binding ? part_of(*binding, member->offset, member->width)
                       : std::nullopt;
    }
    // An element or a slice with static indices of a signal name (8.4,
    // 8.5): the root name is reached through indices and slices only.
    const auto selection = hir_object_constant_selection(expression,
        process_scope);
    const auto width = hir_expression_width(expression, process_scope);
    if (!selection || !width || *width != selection->width) {
        return std::nullopt;
    }
    auto root = expression;
    auto root_record = record;
    while (root_record && root_record->vhdl != nullptr
        && (root_record->vhdl->kind == semantic::vhdl::ExpressionKind::index
            || root_record->vhdl->kind
                == semantic::vhdl::ExpressionKind::slice)) {
        if (root_record->vhdl->operands.empty()) {
            return std::nullopt;
        }
        root = root_record->vhdl->operands.front();
        root_record = specialized_hir_unit_->find_expression(root);
    }
    if (!root_record || root_record->vhdl == nullptr
        || root_record->vhdl->kind != semantic::vhdl::ExpressionKind::name) {
        return std::nullopt;
    }
    const auto declaration = hir_referenced_declaration(root);
    const auto binding = declaration
        ? hir_runtime_binding(*declaration, process_scope, false)
        : std::nullopt;
    return binding ? part_of(*binding, selection->offset, selection->width)
                   : std::nullopt;
}

std::vector<SignalId> Lowerer::hir_statement_signal_dependencies(
    const std::span<const semantic::StatementId> statements,
    const semantic::ScopeId process_scope) const
{
    if (specialized_hir_unit_ == nullptr) {
        return { };
    }
    std::vector<SignalId> dependencies;
    std::unordered_set<std::uint32_t> visited_statements;
    std::unordered_set<std::uint32_t> visited_callables;
    const auto append_expression = [&](
                                       const std::optional<semantic::ExpressionId>
                                           expression) {
        if (!expression) {
            return;
        }
        auto expression_dependencies = hir_signal_dependencies(
            *expression, process_scope);
        dependencies.insert(
            dependencies.end(),
            expression_dependencies.begin(),
            expression_dependencies.end());
    };
    const auto append_delay = [&](const auto& self,
                                  const semantic::sv::Delay& delay) -> void {
        append_expression(delay.primary.expression);
        if (delay.minimum) {
            append_expression(delay.minimum->expression);
        }
        if (delay.typical) {
            append_expression(delay.typical->expression);
        }
        if (delay.maximum) {
            append_expression(delay.maximum->expression);
        }
        for (const auto& additional : delay.additional) {
            self(self, additional);
        }
    };
    const auto collect = [&](const auto& self,
                             const semantic::StatementId statement_id)
        -> void {
        if (!statement_id.valid()
            || !visited_statements.insert(statement_id.value()).second) {
            return;
        }
        const auto statement = specialized_hir_unit_->find_statement(
            statement_id);
        if (!statement || statement->systemverilog == nullptr) {
            return;
        }
        const auto& source = *statement->systemverilog;
        append_expression(source.value);
        append_expression(source.condition);
        append_expression(source.loop_initial);
        append_expression(source.loop_limit);
        append_expression(source.loop_update_target);
        append_expression(source.verilog_switch_source);
        append_expression(source.verilog_switch_control);
        append_expression(source.file_handle);
        if (source.delay) {
            append_delay(append_delay, *source.delay);
        }
        for (const auto& sensitivity : source.sensitivities) {
            append_expression(sensitivity.expression);
            append_expression(sensitivity.guard);
        }
        for (const auto& argument : source.task_arguments) {
            append_expression(argument.actual);
        }
        for (const auto& output : source.output_values) {
            append_expression(output.value);
        }
        for (const auto& alternative : source.case_alternatives) {
            for (const auto choice : alternative.choices) {
                append_expression(choice);
            }
            for (const auto child : alternative.statements) {
                self(self, child);
            }
        }
        if (source.target) {
            const auto target = specialized_hir_unit_->find_expression(
                *source.target);
            if (target && target->systemverilog != nullptr
                && target->systemverilog->operands.size() > 1U
                && (target->systemverilog->kind
                        == semantic::sv::ExpressionKind::index
                    || target->systemverilog->kind
                        == semantic::sv::ExpressionKind::slice)) {
                for (const auto selector : std::span {
                         target->systemverilog->operands }
                                               .subspan(1U)) {
                    append_expression(selector);
                }
            }
        }
        if (source.kind == semantic::sv::StatementKind::task_call) {
            auto selected = source.task.selected;
            if (!selected && source.task.overloads.size() == 1U) {
                selected = source.task.overloads.front();
            }
            if (selected
                && visited_callables.insert(selected->value()).second) {
                const auto declaration
                    = specialized_hir_unit_->find_declaration(*selected);
                if (declaration
                    && declaration->systemverilog != nullptr
                    && declaration->systemverilog->callable) {
                    for (const auto child :
                        declaration->systemverilog->statements) {
                        self(self, child);
                    }
                }
            }
        }
        for (const auto child : source.loop_initializations) {
            self(self, child);
        }
        for (const auto child : source.loop_updates) {
            self(self, child);
        }
        for (const auto child : source.statements) {
            self(self, child);
        }
        for (const auto child : source.else_statements) {
            self(self, child);
        }
    };
    for (const auto statement : statements) {
        collect(collect, statement);
    }
    std::ranges::sort(dependencies);
    const auto duplicate = std::ranges::unique(dependencies);
    dependencies.erase(duplicate.begin(), duplicate.end());
    return dependencies;
}

std::size_t Lowerer::push_hir_callable_frame(HirCallableFrame frame)
{
    const auto index = hir_callable_frames_.size();
    const auto identity = frame.invocation_identity;
    hir_callable_frames_.push_back(std::move(frame));
    // The first frame of an identity is the one a lookup finds.
    hir_callable_frame_by_identity_.try_emplace(identity, index);
    return index;
}

std::optional<std::size_t> Lowerer::hir_enclosing_callable_frame(
    const HirCallableFrame& frame) const
{
    if (!frame.enclosing_callable_invocation_identity) {
        return std::nullopt;
    }
    const auto identity = *frame.enclosing_callable_invocation_identity;
    const auto found = hir_callable_frame_by_identity_.find(identity);
    if (found == hir_callable_frame_by_identity_.end()) {
        return std::nullopt;
    }
    if (found->second >= hir_callable_frames_.size()
        || hir_callable_frames_[found->second].invocation_identity != identity) {
        throw std::logic_error {
            "a lowered callable frame's identity changed after it was added"
        };
    }
    return found->second;
}

bool Lowerer::hir_retained_static_local(
    const semantic::CompiledDeclarationView& declaration,
    const bool first_initialization) const
{
    return active_hir_callable_
        && !hir_callable_frames_[*active_hir_callable_].type.automatic
        && !first_initialization && declaration.systemverilog != nullptr
        && declaration.systemverilog->lifetime
            != semantic::sv::Lifetime::automatic;
}

runtime::simir::DebugFrameLocal Lowerer::hir_callable_frame_local(
    const std::size_t callable, const std::string_view variable,
    const runtime::simir::DebugFrameRole role, const bool renamed) const
{
    const auto& frame = hir_callable_frames_[callable];
    return runtime::simir::DebugFrameLocal {
        frame.invocation_identity,
        frame.declaration.value() + 1U,
        std::string { variable },
        role,
        renamed,
    };
}

std::string Lowerer::hir_callable_debug_local_name(
    const std::size_t callable, const semantic::DeclarationId declaration,
    const std::string_view name, bool& renamed)
{
    const auto& frame = hir_callable_frames_[callable];
    // The callable's simple name: no design id, so a program lowered in
    // another link names its locals alike (REPLAN R8, the lowered-body
    // cache).
    std::string callee;
    if (const auto found = specialized_hir_unit_ != nullptr
                ? specialized_hir_unit_->find_declaration(frame.declaration)
                : std::nullopt) {
        if (found->vhdl != nullptr) {
            callee = found->vhdl->name;
        } else if (found->systemverilog != nullptr) {
            callee = found->systemverilog->name;
        }
    }
    const auto base = frame.debug_name.empty()
        // The suffix only makes the displayed name of a local unique; no
        // consumer reads it back.
        ? support::member_identity("@hir-callable-" + callee, name)
        : frame.debug_name + "." + std::string { name };
    auto result = base;
    std::size_t occurrence { };
    renamed = false;
    while (!debug_local_names_.emplace(result).second) {
        // The suffix only makes the displayed name unique; no consumer reads
        // it back (the frame of the local is in its DebugFrameLocal).
        renamed = true;
        result = base + "@hir-callable-"
            + std::to_string(frame.invocation_identity) + "-"
            + std::to_string(occurrence++);
    }
    if (hir_callable_debug_name_log_ != nullptr) {
        hir_callable_debug_name_log_->push_back(
            { declaration, std::string { name }, result });
    }
    return result;
}

std::string Lowerer::hir_callable_formal_debug_name(
    const std::size_t callable, const semantic::DeclarationId formal,
    const std::string_view name, bool& renamed)
{
    const auto& frame = hir_callable_frames_[callable];
    auto result = frame.debug_name + "." + std::string { name };
    renamed = false;
    if (!debug_local_names_.emplace(result).second) {
        // The suffix only makes the displayed name unique; no consumer reads
        // it back (the frame of the local is in its DebugFrameLocal).
        renamed = true;
        result += "@hir-callable-" + std::to_string(frame.invocation_identity);
        debug_local_names_.emplace(result);
    }
    if (hir_callable_debug_name_log_ != nullptr) {
        hir_callable_debug_name_log_->push_back(
            { formal, std::string { name }, result, true });
    }
    return result;
}

std::string Lowerer::hir_frame_local_name(
    const std::size_t callable, const std::string_view name)
{
    const auto& frame = hir_callable_frames_[callable];
    std::string callee = frame.debug_name;
    if (callee.empty()) {
        const auto declaration
            = specialized_hir_unit_->find_declaration(frame.declaration);
        if (!declaration || declaration->vhdl == nullptr) {
            return { };
        }
        callee = declaration->vhdl->name;
    }
    auto result = callee + "." + std::string { name };
    if (!frame_local_names_.emplace(result).second) {
        // The suffix only makes the displayed name unique; nothing reads it
        // back.
        result += "@hir-callable-" + std::to_string(frame.invocation_identity);
        frame_local_names_.emplace(result);
    }
    return result;
}

std::uint32_t Lowerer::hir_call_frame_number(const std::size_t callable)
{
    const auto identity = hir_callable_frames_[callable].invocation_identity;
    return hir_call_frame_numbers_
        .try_emplace(identity,
            static_cast<std::uint32_t>(hir_call_frame_numbers_.size() + 1U))
        .first->second;
}

void Lowerer::bind_hir_frame_local(const std::size_t callable,
    const semantic::DeclarationId declaration, const bool frame_table,
    const std::size_t index, const runtime::simir::FrameLocalStorage storage,
    const bool receiver)
{
    if (callable >= hir_callable_frames_.size()) {
        return;
    }
    const auto record = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_declaration(declaration)
        : std::nullopt;
    const bool event = !receiver && record && record->systemverilog != nullptr
        && record->systemverilog->type
        && hir_type_is_event(
            *record->systemverilog->type, record->systemverilog->scope);
    const runtime::simir::FrameLocalBinding binding {
        hir_call_frame_number(callable), declaration.value(), frame_table,
        static_cast<std::uint32_t>(index), storage, event, receiver
    };
    auto& locals = process_.call_frames.locals;
    if (std::ranges::find(locals, binding) == locals.end()) {
        locals.push_back(binding);
    }
}

void Lowerer::add_hir_process_loop_parameter(
    const semantic::DeclarationId declaration, const std::string_view name,
    std::string type_name, const RegisterId storage,
    const semantic::SourceSpanId source)
{
    const auto record = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_declaration(declaration)
        : std::nullopt;
    const auto builtin = record && record->systemverilog != nullptr
            && record->systemverilog->type
        ? record->systemverilog->type->builtin
        : support::SystemVerilogBuiltinType::none;
    auto result = "@loop." + std::string { name };
    if (!frame_local_names_.emplace(result).second) {
        result += "@" + std::to_string(process_.frame_locals.size());
        frame_local_names_.emplace(result);
    }
    process_.frame_locals.push_back(DebugLocal {
        std::move(result),
        std::move(type_name),
        storage,
        register_width(storage),
        runtime_source_location(hir_source_span(source)),
        std::nullopt,
        std::nullopt,
        value_kind(register_domains_[storage]),
        { },
        frontend::SystemVerilogScalarKind::None,
        runtime::simir::DebugLocalStorage::packed,
        builtin,
        runtime::simir::DebugLocalRole::frame_local,
        { },
        { },
        { },
    });
    frame_local_simple_names_.emplace_back(name);
    const runtime::simir::FrameLocalBinding binding {
        0U, declaration.value(), true,
        static_cast<std::uint32_t>(process_.frame_locals.size() - 1U)
    };
    process_.call_frames.locals.push_back(binding);
}

void Lowerer::record_hir_call_site(const bool expression,
    const std::uint32_t site, const std::size_t callable)
{
    if (callable >= hir_callable_frames_.size()) {
        return;
    }
    const runtime::simir::CallSiteFrame entry {
        expression, site,
        active_hir_callable_ ? hir_call_frame_number(*active_hir_callable_)
                             : 0U,
        hir_call_frame_number(callable)
    };
    auto& sites = process_.call_frames.sites;
    if (std::ranges::find(sites, entry) == sites.end()) {
        sites.push_back(entry);
    }
}

void Lowerer::add_hir_frame_local(const std::size_t callable,
    const semantic::DeclarationId declaration, const std::string_view name,
    std::string type_name, const RegisterId storage,
    const semantic::SourceSpanId source)
{
    if (specialized_hir_unit_ == nullptr
        || callable >= hir_callable_frames_.size()) {
        return;
    }
    auto result = hir_frame_local_name(callable, name);
    if (result.empty()) {
        return;
    }
    const auto record = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_declaration(declaration)
        : std::nullopt;
    const auto builtin = record && record->systemverilog != nullptr
            && record->systemverilog->type
        ? record->systemverilog->type->builtin
        : support::SystemVerilogBuiltinType::none;
    process_.frame_locals.push_back(DebugLocal {
        std::move(result),
        std::move(type_name),
        storage,
        register_width(storage),
        runtime_source_location(hir_source_span(source)),
        std::nullopt,
        std::nullopt,
        value_kind(register_domains_[storage]),
        { },
        frontend::SystemVerilogScalarKind::None,
        runtime::simir::DebugLocalStorage::packed,
        builtin,
        runtime::simir::DebugLocalRole::frame_local,
        { },
        { },
        { },
    });
    frame_local_simple_names_.emplace_back(name);
    bind_hir_frame_local(
        callable, declaration, true, process_.frame_locals.size() - 1U);
}

std::vector<std::string> Lowerer::hir_debug_scope_path(
    const semantic::DeclarationId declaration_id) const
{
    const auto declaration
        = specialized_hir_unit_->find_declaration(declaration_id);
    auto scope = !declaration ? semantic::ScopeId { }
        : declaration->systemverilog != nullptr
        ? declaration->systemverilog->scope
        : declaration->vhdl != nullptr ? declaration->vhdl->scope
                                       : semantic::ScopeId { };
    const auto& design = specialized_hir_unit_->design();
    const auto& scopes = design.semantics.scopes();
    if (!debug_unnamed_scope_ordinals_) {
        // An unnamed block, fork or loop is a scope when it declares
        // something (IEEE 1800-2023 9.3.5, 12.7.1); each gets a
        // debugger-only name, `$unnamed_<n>`, n counting from one in source
        // order the such scopes that share its nearest enclosing scope of
        // the path (a named scope or another such scope): a scope between
        // them that declares nothing adds no level, so the scopes it holds
        // are numbered together with their visible siblings. Two named
        // scopes of one name that would share an enclosing scope of the
        // path are copies the tool made of one source block (an assertion
        // action placed at each outcome of its evaluator): the scope that
        // holds each copy is numbered as well, so every copy keeps a path
        // of its own.
        std::unordered_set<std::uint32_t> declaring;
        for (const auto& record : design.systemverilog_hir.declarations()) {
            if (record.scope.valid()) {
                declaring.insert(record.scope.value());
            }
        }
        for (const auto& record : design.vhdl_hir.declarations()) {
            if (record.scope.valid()) {
                declaring.insert(record.scope.value());
            }
        }
        std::unordered_set<std::uint32_t> holders;
        // A VHDL generate alternative's region is no level of its own: its
        // generate statement's label names it (IEEE 1076-2019 14.5.3).
        const auto numbered = [&](const semantic::Scope& record) {
            return record.role != semantic::ScopeRole::named
                && record.role != semantic::ScopeRole::unnamed_process
                && record.role != semantic::ScopeRole::generate_alternative
                && record.parent
                && (declaring.contains(record.id.value())
                    || holders.contains(record.id.value()));
        };
        // The nearest enclosing scope of the path, and the scopes passed on
        // the way there, innermost first.
        const auto enclosing_of = [&](const semantic::Scope& record) {
            std::vector<std::uint32_t> passed;
            auto visible = *record.parent;
            while (visible.value() < scopes.size()) {
                const auto& enclosing = scopes[visible.value()];
                if (enclosing.role == semantic::ScopeRole::named
                    || numbered(enclosing) || !enclosing.parent) {
                    break;
                }
                passed.push_back(visible.value());
                visible = *enclosing.parent;
            }
            return std::pair { visible, std::move(passed) };
        };
        std::map<std::pair<std::uint32_t, std::string_view>,
            std::vector<std::vector<std::uint32_t>>>
            named_below;
        for (const auto& record : scopes) {
            if (record.role == semantic::ScopeRole::named && record.parent) {
                auto [visible, passed] = enclosing_of(record);
                named_below[{ visible.value(), record.name }].push_back(
                    std::move(passed));
            }
        }
        // Each copy's holder is the scope just below the one where its way
        // up meets another copy's (or the outermost scope it passes when
        // the ways meet only at the enclosing scope of the path).
        for (const auto& [key, ways] : named_below) {
            if (ways.size() < 2U) {
                continue;
            }
            for (std::size_t copy = 0U; copy < ways.size(); ++copy) {
                const auto& way = ways[copy];
                std::size_t meet = way.size();
                for (std::size_t step = 0U; step < way.size() && meet == way.size();
                     ++step) {
                    for (std::size_t other = 0U; other < ways.size(); ++other) {
                        if (other != copy
                            && std::ranges::find(ways[other], way[step])
                                != ways[other].end()) {
                            meet = step;
                            break;
                        }
                    }
                }
                if (meet > 0U) {
                    holders.insert(way[meet - 1U]);
                }
            }
        }
        std::unordered_map<std::uint32_t, std::uint32_t> counts;
        auto& ordinals = debug_unnamed_scope_ordinals_.emplace();
        for (const auto& record : scopes) {
            if (!numbered(record)) {
                continue;
            }
            ordinals.emplace(record.id.value(),
                ++counts[enclosing_of(record).first.value()]);
        }
    }
    std::vector<std::string> path;
    while (scope.valid() && scope != hir_debug_root_scope_
        && scope.value() < scopes.size()) {
        const auto& record = scopes[scope.value()];
        if (record.role == semantic::ScopeRole::named) {
            path.push_back(record.name);
        } else if (const auto ordinal
            = debug_unnamed_scope_ordinals_->find(scope.value());
            ordinal != debug_unnamed_scope_ordinals_->end()) {
            path.push_back("$unnamed_" + std::to_string(ordinal->second));
        }
        if (!record.parent) {
            break;
        }
        scope = *record.parent;
    }
    std::ranges::reverse(path);
    return path;
}

namespace {

// A package declared in a process or subprogram (IEEE 1076-2008 4.7, 4.8)
// is elaborated in its place in the declarative part, and its body in its
// own place (14.4.2.1); its (non-shared) variables are variables of the
// process or of the subprogram's activation (4.7, 14.6). `declarations`
// with each such package replaced, in place, by its variables and the
// expansion of its nested packages; constants, types and subprograms of
// the package keep their HIR name paths. An uninstantiated package (4.9)
// and its body create no objects: a body is elaborated when its package
// declaration, which analysis links to it (`completion`), is.
void expand_hir_vhdl_local_package_variables(
    const semantic::SpecializedHirUnit& unit,
    const std::span<const semantic::DeclarationId> declarations,
    std::unordered_set<std::uint32_t>& elaborated_bodies,
    std::vector<semantic::DeclarationId>& expanded)
{
    using Form = semantic::vhdl::DeclarationForm;
    // A package instance (4.9) holds the copies of its package declaration
    // and of its body as children: it creates the objects of both (14.4.2.1,
    // 14.6).
    const auto package_form = [](const Form form) {
        return form == Form::package_declaration || form == Form::package_body
            || form == Form::package_instance;
    };
    for (const auto declaration_id : declarations) {
        const auto record = unit.find_declaration(declaration_id);
        const auto* const package = record ? record->vhdl : nullptr;
        if (package == nullptr || !package_form(package->form)) {
            expanded.push_back(declaration_id);
            continue;
        }
        if (package->form == Form::package_declaration) {
            if (std::ranges::any_of(package->children,
                    [&](const semantic::DeclarationId child) {
                        const auto member = unit.find_declaration(child);
                        return member && member->vhdl != nullptr
                            && semantic::vhdl::is_generic_formal(
                                member->vhdl->form);
                    })) {
                continue;
            }
            if (package->completion) {
                elaborated_bodies.insert(package->completion->value());
            }
        } else if (package->form == Form::package_body
            && !elaborated_bodies.contains(declaration_id.value())) {
            continue;
        }
        std::vector<semantic::DeclarationId> members;
        for (const auto child : package->children) {
            const auto member = unit.find_declaration(child);
            // Its subtypes, types and procedures too: a range they give that
            // is known only when the package is elaborated is captured then,
            // in order (14.4.2; R58-P2).
            if (member && member->vhdl != nullptr
                && ((member->vhdl->form == Form::variable
                        && !member->vhdl->shared)
                    || member->vhdl->form == Form::subtype
                    || member->vhdl->form == Form::type
                    || member->vhdl->form == Form::procedure
                    || package_form(member->vhdl->form))) {
                members.push_back(child);
            }
        }
        expand_hir_vhdl_local_package_variables(
            unit, members, elaborated_bodies, expanded);
    }
}

} // namespace

// IEEE 1076-2008 6.6.2 c) 2), 14.4.2.6 (1076-1993 4.3.3.1, 12.3.1.5): the
// elaboration of an alias of a whole array object whose subtype indication
// defines an index range checks that the alias has a matching element for
// each element of the object: the range has the object's length. The object
// is a formal whose range this call gives (a derived parameter unit's, or a
// STRING held as a runtime string, whose length is read): the check is made
// each time the subprogram's declarations are elaborated. Static objects are
// checked at elaboration (validate_object_alias); an object with run-time
// bounds is converted with a length check (lower_hir_vhdl_shaped_alias).
bool Lowerer::lower_hir_vhdl_alias_element_check(
    const semantic::DeclarationId alias_id)
{
    const auto alias = specialized_hir_unit_->find_declaration(alias_id);
    if (!alias || alias->vhdl == nullptr
        || alias->vhdl->form != semantic::vhdl::DeclarationForm::alias
        || !alias->vhdl->subtype || alias->vhdl->alias_signature
        || alias->vhdl->initializer) {
        return true;
    }
    const auto object = hir_vhdl_alias_object(alias_id);
    if (!object) {
        return true;
    }
    const auto view = hir_effective_vhdl_subtype(*alias->vhdl->subtype)
                          .value_or(*alias->vhdl->subtype);
    const auto view_range = std::ranges::find(view.constraints,
        semantic::vhdl::RangeKind::array_index,
        &semantic::vhdl::RangeConstraint::kind);
    if (view_range == view.constraints.end() || view_range->direction_from_bounds
        || std::ranges::count(view.constraints, semantic::vhdl::RangeKind::array_index,
               &semantic::vhdl::RangeConstraint::kind)
            != 1) {
        return true;
    }
    const auto view_left = hir_range_left(*view_range);
    const auto view_right = hir_range_right(*view_range);
    // Whether `named` denotes the object itself: the object, or an alias of
    // the whole object without a view of its own, through aliases of such
    // aliases (6.6.2). An alias of a part, or one with its own index
    // range, has its own length (audit r44 F4: `alias a : string(1 to
    // v'length) is h` with `alias h : string(1 to 2) is v(2 to 3)` was
    // checked against V's length).
    const auto whole_object = [&](semantic::DeclarationId named) {
        for (int depth = 0; depth < 64; ++depth) {
            if (named == *object) {
                return true;
            }
            const auto declaration = specialized_hir_unit_->find_declaration(named);
            if (!declaration || declaration->vhdl == nullptr
                || declaration->vhdl->form != semantic::vhdl::DeclarationForm::alias
                || declaration->vhdl->initializer || !declaration->vhdl->alias_target
                || !declaration->vhdl->alias_target->selected
                || hir_vhdl_alias_view_constraint(named) != nullptr) {
                return false;
            }
            if (declaration->vhdl->subtype) {
                const auto own = hir_effective_vhdl_subtype(*declaration->vhdl->subtype)
                                     .value_or(*declaration->vhdl->subtype);
                if (std::ranges::any_of(own.constraints, [](const auto& constraint) {
                        return constraint.kind == semantic::vhdl::RangeKind::array_index
                            && !constraint.direction_from_bounds;
                    })) {
                    return false;
                }
            }
            named = *declaration->vhdl->alias_target->selected;
        }
        return false;
    };
    if (!alias->vhdl->alias_target || !alias->vhdl->alias_target->selected
        || !whole_object(*alias->vhdl->alias_target->selected)) {
        // Not decided here: no check (scheduled, KF-1218-41).
        return true;
    }
    // Whether the view's length is the object's 'LENGTH whatever it is
    // (`string(1 to v'length)`, `(v'length - 1 downto 0)`, `(0 to
    // v'length - 1)`): its high bound is the object's 'LENGTH plus k and
    // its low bound the literal k + 1, so high - low + 1 = v'LENGTH, null
    // ranges included (5.3.2.2).
    struct Affine {
        bool length { };
        std::int64_t offset { };
    };
    const auto affine = [&](const auto& self, const std::optional<std::int64_t> value,
                            const std::optional<semantic::ExpressionId> id,
                            const int depth) -> std::optional<Affine> {
        if (value) {
            return Affine { false, *value };
        }
        if (!id || depth > 8) {
            return std::nullopt;
        }
        const auto found = specialized_hir_unit_->find_expression(*id);
        if (!found || found->vhdl == nullptr) {
            return std::nullopt;
        }
        const auto& e = *found->vhdl;
        if (e.kind == semantic::vhdl::ExpressionKind::integer_literal) {
            const auto constant = hir_constant_integer(*id);
            return constant ? std::optional { Affine { false, *constant } } : std::nullopt;
        }
        if (e.kind == semantic::vhdl::ExpressionKind::call
            && e.predefined_attribute == semantic::vhdl::PredefinedAttribute::length
            && e.operands.size() == 1U) {
            const auto prefix = specialized_hir_unit_->find_expression(e.operands.front());
            if (!prefix || prefix->vhdl == nullptr
                || prefix->vhdl->kind != semantic::vhdl::ExpressionKind::name
                || !prefix->vhdl->referenced_name
                || !prefix->vhdl->referenced_name->selected
                || prefix->vhdl->referenced_name->selected_parts != 0U) {
                return std::nullopt;
            }
            return whole_object(*prefix->vhdl->referenced_name->selected)
                ? std::optional { Affine { true, 0 } }
                : std::nullopt;
        }
        if (e.kind == semantic::vhdl::ExpressionKind::binary && e.operands.size() == 2U
            && (e.operator_symbol == support::VhdlOperator::plus
                || e.operator_symbol == support::VhdlOperator::minus)) {
            const auto left = self(self, std::nullopt, e.operands[0], depth + 1);
            const auto right = self(self, std::nullopt, e.operands[1], depth + 1);
            if (!left || !right || right->length
                || (e.operator_symbol == support::VhdlOperator::minus
                    && right->offset == std::numeric_limits<std::int64_t>::min())) {
                return std::nullopt;
            }
            const auto term = e.operator_symbol == support::VhdlOperator::minus
                ? -right->offset
                : right->offset;
            std::int64_t sum { };
            if (__builtin_add_overflow(left->offset, term, &sum)) {
                return std::nullopt;
            }
            return Affine { left->length, sum };
        }
        return std::nullopt;
    };
    const auto view_has_object_length = [&]() {
        const auto left = affine(affine, view_left, view_range->left_expression, 0);
        const auto right = affine(affine, view_right, view_range->right_expression, 0);
        if (!left || !right) {
            return false;
        }
        const auto& high = view_range->descending ? *left : *right;
        const auto& low = view_range->descending ? *right : *left;
        return high.length && !low.length && low.offset != std::numeric_limits<std::int64_t>::min()
            && high.offset == low.offset - 1;
    };
    // The object's length: the range the call proved, or its runtime
    // string's length.
    std::optional<std::int64_t> object_length;
    std::optional<RegisterId> runtime_length;
    if (const auto proven = hir_vhdl_callable_formal_range(*object, 0U);
        proven && *proven) {
        const auto& range = **proven;
        object_length = (range.descending ? range.left >= range.right
                                          : range.left <= range.right)
            ? static_cast<std::int64_t>(
                  support::index_distance(range.left, range.right) + 1U)
            : 0;
    } else if (const auto binding = hir_string_binding(*object, hir_process_scope_, true);
               binding && binding->local) {
        // A STRING held as a run-time string (a formal of a shared program,
        // whose call proves no range, audit r43 P2), its length read. A view
        // whose length is the object's own 'LENGTH needs no check.
        if (view_has_object_length()) {
            return true;
        }
        runtime_length = allocate_register(32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(StringLength { *runtime_length, *binding->local });
    } else {
        return true;
    }
    const auto span = hir_source_span(alias->vhdl->source);
    const auto check = [&](const RegisterId valid) {
        process_.operations.emplace_back(Assert {
            valid,
            "VHDL alias '" + alias->vhdl->name
                + "' does not have a matching element for each element of the "
                  "object it names (IEEE 1076-2008 6.6.2, 14.4.2.6)",
            AssertionSeverity::failure,
            runtime_source_location(span),
            runtime::simir::RunTimeCheck::length,
        });
        return true;
    };
    if (view_left && view_right && object_length) {
        const auto view_length = (view_range->descending ? *view_left >= *view_right
                                                         : *view_left <= *view_right)
            ? static_cast<std::int64_t>(support::index_distance(*view_left, *view_right) + 1U)
            : 0;
        return view_length == *object_length
            || check(load_integer(0, 1U, frontend::ValueDomain::Logic4));
    }
    // A bound the call gives (`string(1 to v'length)`): the view's length
    // at run time, max(0, |right - left| + 1) in its direction.
    const auto bound = [&](const std::optional<std::int64_t> value,
                           const std::optional<semantic::ExpressionId> expression)
        -> std::optional<RegisterId> {
        if (value) {
            return load_integer(*value, 32U, frontend::ValueDomain::Integer);
        }
        if (!expression) {
            return std::nullopt;
        }
        // An enumeration bound counts by position.
        const auto lowered = lower_hir_expression(*expression, 32U);
        return lowered ? discrete_position_register(*lowered) : std::nullopt;
    };
    // Bounds the alias's elaboration captured are read, not evaluated
    // again (14.4.2.6: the subtype indication is elaborated once; audit r44
    // F2: an impure call in a bound ran twice).
    const auto* const view_constraint = hir_vhdl_alias_view_constraint(alias_id);
    const auto* const captured = view_constraint != nullptr
        ? hir_vhdl_captured_scalar_range(view_constraint->source)
        : nullptr;
    const auto left = captured != nullptr ? std::optional { captured->left }
                                          : bound(view_left, view_range->left_expression);
    const auto right = captured != nullptr ? std::optional { captured->right }
                                           : bound(view_right, view_range->right_expression);
    if (!left || !right) {
        return false;
    }
    const auto span_register = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(IntegerBinary { IntegerBinaryOperator::subtract,
        span_register, view_range->descending ? *left : *right,
        view_range->descending ? *right : *left });
    const auto one = load_integer(1, 32U, frontend::ValueDomain::Integer);
    const auto counted = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(
        IntegerBinary { IntegerBinaryOperator::add, counted, span_register, one });
    const auto zero = load_integer(0, 32U, frontend::ValueDomain::Integer);
    const auto null_range = allocate_register(1U, frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(
        Binary { BinaryOperator::less_signed, null_range, counted, zero });
    const auto length = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(ConditionalSelect { length, null_range, zero, counted });
    const auto expected = runtime_length
        ? *runtime_length
        : load_integer(*object_length, 32U, frontend::ValueDomain::Integer);
    const auto valid = allocate_register(1U, frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(Binary { BinaryOperator::equal, valid, length, expected });
    return check(valid);
}

void Lowerer::note_hir_vhdl_string_constant_bounds(
    const semantic::DeclarationId declaration_id, const std::uint64_t slices_before)
{
    // What another lowering of this declaration recorded (another call
    // site's activation) is not this one's.
    hir_vhdl_string_constant_bounds_.erase(declaration_id.value());
    if (specialized_hir_unit_ == nullptr) {
        return;
    }
    const auto declaration = specialized_hir_unit_->find_declaration(declaration_id);
    if (!declaration || declaration->vhdl == nullptr
        || declaration->vhdl->form != semantic::vhdl::DeclarationForm::constant
        || !declaration->vhdl->initializer) {
        return;
    }
    // A constant of the unconstrained STRING subtype has its initial
    // value's index range (6.4.2.2), recorded here when only run time gives
    // it: a copy of a shaped STRING object (a shaped formal holding a
    // function result, 4.2.2.2) its container's left bound and direction
    // (audit r25 O2); a slice (8.5) the range it writes or its range
    // attribute denotes (audit r27 S1); through a qualified expression or a
    // conversion to STRING (9.3.5, 9.3.6), its operand's (audit r26 F2).
    const auto unconstrained_string = declaration->vhdl->subtype && [&] {
        const auto subtype = hir_effective_vhdl_subtype(*declaration->vhdl->subtype);
        return subtype && subtype->unconstrained && hir_vhdl_predefined_string_type(*subtype)
            && std::ranges::none_of(subtype->constraints,
                [](const semantic::vhdl::RangeConstraint& constraint) {
                    return constraint.kind == semantic::vhdl::RangeKind::array_index;
                });
    }();
    if (unconstrained_string) {
        auto value = *declaration->vhdl->initializer;
        for (std::size_t depth { }; depth < 16U; ++depth) {
            const auto node = specialized_hir_unit_->find_expression(value);
            // A name sliced by its own range, `s(s'RANGE)` (8.5), is that
            // name's range.
            if (node && node->vhdl != nullptr
                && node->vhdl->kind == semantic::vhdl::ExpressionKind::index
                && node->vhdl->operands.size() == 2U) {
                const auto base_name = specialized_hir_unit_->find_expression(
                    node->vhdl->operands[0]);
                const auto selector = specialized_hir_unit_->find_expression(
                    node->vhdl->operands[1]);
                const auto base_declaration = hir_referenced_declaration(node->vhdl->operands[0]);
                if (base_name && base_name->vhdl != nullptr
                    && base_name->vhdl->kind == semantic::vhdl::ExpressionKind::name
                    && selector && selector->vhdl != nullptr
                    && selector->vhdl->kind == semantic::vhdl::ExpressionKind::call
                    && selector->vhdl->operands.size() == 1U
                    && selector->vhdl->predefined_attribute
                    && *selector->vhdl->predefined_attribute
                        == semantic::vhdl::PredefinedAttribute::range
                    && base_declaration
                    && hir_referenced_declaration(selector->vhdl->operands.front())
                        == base_declaration) {
                    value = node->vhdl->operands[0];
                    continue;
                }
            }
            if (!node || node->vhdl == nullptr
                || node->vhdl->kind != semantic::vhdl::ExpressionKind::call
                || node->vhdl->operands.size() != 1U
                || !(node->vhdl->marker == support::ExpressionMarker::vhdl_qualified
                    || hir_vhdl_string_identity_conversion(*node->vhdl, value))) {
                break;
            }
            // (A qualified expression's constrained type mark gives its
            // own range.)
            if (node->vhdl->marker == support::ExpressionMarker::vhdl_qualified) {
                const auto marked = hir_vhdl_expression_subtype(value);
                const auto effective = marked ? hir_effective_vhdl_subtype(*marked) : std::nullopt;
                if (!effective
                    || std::ranges::any_of(effective->constraints,
                        [](const semantic::vhdl::RangeConstraint& constraint) {
                            return constraint.kind == semantic::vhdl::RangeKind::array_index;
                        })) {
                    break;
                }
            }
            value = node->vhdl->operands.front();
        }
        const auto node = specialized_hir_unit_->find_expression(value);
        // (Copies made here: the constant keeps the range its declaration
        // gave, whatever later changes the registers it came from, audit
        // r28 F1.)
        const auto record = [&](const HirVhdlStringIndexBase& base) {
            HirVhdlStringFormalBounds kept;
            kept.left = allocate_register(32U, frontend::ValueDomain::Integer);
            kept.descending = allocate_register(1U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(CopyRegister { kept.left, base.left });
            process_.operations.emplace_back(CopyRegister { kept.descending,
                base.descending_register
                    ? *base.descending_register
                    : load_integer(base.descending ? 1 : 0, 1U, frontend::ValueDomain::Bit2) });
            hir_vhdl_string_constant_bounds_.insert_or_assign(declaration_id.value(),
                HirVhdlStringConstantBounds { active_hir_callable_, kept });
        };
        // The object a LINE designates (`l.all`) has the range its
        // allocation gave (9.3.7), held in the LINE's bounds registers when
        // it has them (KF-1217-69); copied now, as a later DEALLOCATE or
        // write of the LINE changes them.
        if (node && node->vhdl != nullptr
            && node->vhdl->kind == semantic::vhdl::ExpressionKind::call
            && node->vhdl->marker == support::ExpressionMarker::vhdl_dereference) {
            if (const auto* const line = hir_vhdl_line_bounds(value)) {
                HirVhdlStringIndexBase base;
                base.left = register_width(line->left) == 32U
                    ? line->left
                    : resize_register(line->left, 32U, true);
                base.descending_register = line->descending;
                record(base);
                return;
            }
        }
        if (node && node->vhdl != nullptr
            && node->vhdl->kind == semantic::vhdl::ExpressionKind::name) {
            if (const auto* const local = hir_vhdl_shaped_prefix(value)) {
                if (const auto base = lower_hir_vhdl_shaped_string_base(
                        *local, hir_source_span(node->vhdl->source))) {
                    record(*base);
                }
                return;
            }
        }
        const auto runtime_slice = node && node->vhdl != nullptr
            && ((node->vhdl->kind == semantic::vhdl::ExpressionKind::slice
                    && node->vhdl->operands.size() == 3U
                    && node->vhdl->range_direction
                        != semantic::vhdl::WrittenRangeDirection::none)
                || (node->vhdl->kind == semantic::vhdl::ExpressionKind::index
                    && node->vhdl->operands.size() == 2U
                    && [&] {
                           const auto selector = specialized_hir_unit_->find_expression(
                               node->vhdl->operands[1]);
                           return selector && selector->vhdl != nullptr
                               && selector->vhdl->kind == semantic::vhdl::ExpressionKind::call
                               && selector->vhdl->predefined_attribute
                               && (*selector->vhdl->predefined_attribute
                                       == semantic::vhdl::PredefinedAttribute::range
                                   || *selector->vhdl->predefined_attribute
                                       == semantic::vhdl::PredefinedAttribute::reverse_range);
                       }()))
            && !hir_expression_range(value, hir_process_scope_);
        // (A name reached through a qualified expression, a conversion or a
        // slice by its own range: the lookup of the constant's bounds sees
        // only the initializer.)
        const auto peeled_runtime_name = value != *declaration->vhdl->initializer
            && node && node->vhdl != nullptr
            && node->vhdl->kind == semantic::vhdl::ExpressionKind::name
            && !hir_expression_range(value, hir_process_scope_);
        // A slice's bounds as its value's evaluation left them (once, audit
        // r28 F1b); one lowered without that record (a shaped prefix's)
        // has them derived again here only when that has no side effect:
        // bounds of activation-invariant expressions (literals, constants,
        // constant formals, their attributes, predefined operators) or the
        // range of a name's range attribute.
        if (runtime_slice) {
            if (const auto found = hir_vhdl_string_slice_bounds_.find(value.value());
                found != hir_vhdl_string_slice_bounds_.end()
                && found->second.serial > slices_before) {
                // Already copies the slice made at this declaration.
                hir_vhdl_string_constant_bounds_.insert_or_assign(declaration_id.value(),
                    HirVhdlStringConstantBounds { active_hir_callable_,
                        found->second.bounds });
                return;
            }
            // (Right after the initial value's evaluation, with no function
            // call in the bounds, evaluating them again gives the same
            // values and changes nothing.)
            const auto call_free = [&](const auto& self, const semantic::ExpressionId id,
                                       const std::size_t depth) -> bool {
                const auto found = specialized_hir_unit_->find_expression(id);
                if (depth > 64U || !found || found->vhdl == nullptr) {
                    return false;
                }
                const auto& operand = *found->vhdl;
                const auto operands = [&] {
                    return std::ranges::all_of(operand.operands,
                        [&](const semantic::ExpressionId next) {
                            return self(self, next, depth + 1U);
                        });
                };
                switch (operand.kind) {
                case semantic::vhdl::ExpressionKind::integer_literal:
                case semantic::vhdl::ExpressionKind::real_literal:
                case semantic::vhdl::ExpressionKind::boolean_literal:
                case semantic::vhdl::ExpressionKind::logic_literal:
                    return true;
                case semantic::vhdl::ExpressionKind::name:
                    // An object, literal or type mark; a function called
                    // without parameters is a name too (audit r29 G1).
                    return operand.interpretation == semantic::vhdl::Interpretation::object
                        || operand.interpretation
                            == semantic::vhdl::Interpretation::enumeration_literal
                        || operand.interpretation == semantic::vhdl::Interpretation::type_mark;
                case semantic::vhdl::ExpressionKind::unary:
                case semantic::vhdl::ExpressionKind::binary:
                    return semantic::vhdl::applied_operator(operand).application
                            == semantic::vhdl::OperatorApplication::predefined
                        && operands();
                case semantic::vhdl::ExpressionKind::call:
                    return operand.predefined_attribute.has_value()
                        && operand.interpretation == semantic::vhdl::Interpretation::attribute
                        && operands();
                default:
                    return false;
                }
            };
            const bool side_effect_free = std::ranges::all_of(
                std::span { node->vhdl->operands }.subspan(1U),
                [&](const semantic::ExpressionId bound) {
                    return call_free(call_free, bound, 0U);
                });
            if (side_effect_free) {
                if (const auto base = lower_hir_vhdl_string_actual_base(value)) {
                    record(*base);
                }
            }
            return;
        }
        if (peeled_runtime_name) {
            if (const auto base = lower_hir_vhdl_string_actual_base(value)) {
                record(*base);
                return;
            }
        }
    }
    if (hir_vhdl_string_value_bounds_.empty()) {
        return;
    }
    const auto found = hir_vhdl_string_value_bounds_.find(
        declaration->vhdl->initializer->value());
    if (found == hir_vhdl_string_value_bounds_.end()) {
        return;
    }
    hir_vhdl_string_constant_bounds_.insert_or_assign(declaration_id.value(),
        HirVhdlStringConstantBounds { active_hir_callable_, found->second });
}

bool Lowerer::initialize_hir_declarations(
    const std::span<const semantic::DeclarationId> declarations)
{
    // Which check refused a declaration's initialization (FSIM-ELAB-HIR-001
    // names none): under FSIM_TRACE=hir-lower-failures, its line.
    const auto init_failed = [](const int line) {
        if (elaboration_detail::trace_lowering_failures()) {
            std::cerr << "[fsim-hir-lower] declaration-initialization-rejected line=" << line
                      << '\n';
        }
        return false;
    };
    if (specialized_hir_unit_ == nullptr) {
        return init_failed(__LINE__);
    }
    if (std::ranges::any_of(declarations,
            [&](const semantic::DeclarationId declaration_id) {
                const auto record
                    = specialized_hir_unit_->find_declaration(declaration_id);
                return record && record->vhdl != nullptr
                    && (record->vhdl->form
                            == semantic::vhdl::DeclarationForm::
                                package_instance
                        || record->vhdl->form
                            == semantic::vhdl::DeclarationForm::
                                package_declaration
                        || record->vhdl->form
                            == semantic::vhdl::DeclarationForm::package_body);
            })) {
        std::unordered_set<std::uint32_t> elaborated_bodies;
        std::vector<semantic::DeclarationId> expanded;
        expand_hir_vhdl_local_package_variables(*specialized_hir_unit_,
            declarations, elaborated_bodies, expanded);
        return initialize_hir_declarations(expanded);
    }
    // The displayed name of a local, and in `local_frame` the call frame it
    // belongs to (none outside a callable).
    const auto debug_name = [&](const semantic::DeclarationId declaration_id,
                                const std::string_view name,
                                runtime::simir::DebugFrameLocal& local_frame) {
        local_frame = { };
        if (!active_hir_callable_) {
            std::string result;
            for (const auto& scope_name :
                hir_debug_scope_path(declaration_id)) {
                result += scope_name;
                result += ".";
            }
            result += name;
            return result;
        }
        bool renamed { };
        auto result = hir_callable_debug_local_name(
            *active_hir_callable_, declaration_id, name, renamed);
        local_frame = hir_callable_frame_local(*active_hir_callable_, name,
            runtime::simir::DebugFrameRole::variable, renamed);
        return result;
    };
    // The named scopes enclosing a debug local, outermost first.
    const auto debug_scope_path
        = [&](const semantic::DeclarationId declaration_id) {
              return active_hir_callable_
                  ? callee_debug_scope_path(
                        hir_callable_frames_[*active_hir_callable_]
                            .debug_name)
                  : hir_debug_scope_path(declaration_id);
          };
    // The range constraint of a subtype declaration, or of the subtype
    // indication of a variable or constant declaration (`variable v :
    // integer range 0 to hi`, IEEE 1076-2008 6.3, 6.4.2.4): bounds known
    // only when the declaration is elaborated are evaluated then.
    // `element`: a subtype indication of an element of the record or array
    // type `declaration` declares (its range is elaborated with the type
    // declaration, IEEE 1076-2008 14.4.2; R57-P4); none for the
    // declaration's own subtype.
    const auto capture_scalar_subtype_range = [&](
        const semantic::CompiledDeclarationView& declaration,
        const semantic::vhdl::SubtypeIndication* const element = nullptr) {
        using Form = semantic::vhdl::DeclarationForm;
        // An out variable formal of a nested procedure: its subtype is
        // elaborated with the procedure's declaration (IEEE 1076-2008
        // 14.4.2), and its range gives the formal's implicit initial value
        // at each call (14.6 b) 5), R57-P1).
        const bool out_formal = declaration.vhdl != nullptr
            && declaration.vhdl->direction == semantic::vhdl::Direction::output
            && declaration.vhdl->object_class != semantic::vhdl::ObjectClass::signal;
        if (declaration.vhdl == nullptr
            || (element == nullptr
                && ((declaration.vhdl->form != Form::subtype
                        && declaration.vhdl->form != Form::variable
                        && declaration.vhdl->form != Form::constant && !out_formal)
                    || !declaration.vhdl->subtype))) {
            return true;
        }
        const auto& indicated = element != nullptr ? *element : *declaration.vhdl->subtype;
        // A loop parameter's range is the loop's (10.10), evaluated by
        // the loop.
        if (declaration.vhdl->form == Form::constant) {
            const auto scope = declaration.vhdl->scope;
            const auto& scopes
                = specialized_hir_unit_->design().semantics.scopes();
            if (scope.valid() && scope.value() < scopes.size()
                && scopes[scope.value()].role
                    == semantic::ScopeRole::loop_parameters) {
                return true;
            }
        }
        const auto scalar_range = std::ranges::find_if(
            indicated.constraints,
            [](const semantic::vhdl::RangeConstraint& range) {
                return range.kind == semantic::vhdl::RangeKind::integer
                    || range.kind == semantic::vhdl::RangeKind::discrete;
            });
        if (scalar_range
                == indicated.constraints.end()
            || (scalar_range->left && scalar_range->right)) {
            return true;
        }
        const auto typed_range_scope = declaration.vhdl->scope.valid()
            ? declaration.vhdl->scope
            : hir_process_scope_;
        const auto saved_process_scope = hir_process_scope_;
        hir_process_scope_ = typed_range_scope;
        const auto effective_subtype = hir_effective_vhdl_subtype(
            indicated);
        hir_process_scope_ = saved_process_scope;

        const bool real_subtype
            = hir_vhdl_subtype_is_real(indicated)
            || (effective_subtype
                && hir_vhdl_subtype_is_real(*effective_subtype));
        const bool integer_subtype = effective_subtype
            && effective_subtype->domain
                == semantic::vhdl::ValueDomain::integer
            && !real_subtype;
        const bool typed_noninteger_subtype = real_subtype
            || (effective_subtype
                && effective_subtype->domain
                    != semantic::vhdl::ValueDomain::unknown
                && !integer_subtype);
        if (typed_noninteger_subtype) {
            // This capture table is consumed by INTEGER defaults and the
            // callable INTEGER range checker. For other scalar domains,
            // retain the typed subtype range and prove that its bounds are
            // static with the corresponding VHDL evaluator instead of
            // coercing values into INTEGER registers. Unknown/dynamic bounds
            // remain fail-closed below.
            const semantic::vhdl::RangeConstraint* typed_range
                = &*scalar_range;
            if (effective_subtype && scalar_range->source.valid()) {
                const auto materialized = std::ranges::find(
                    effective_subtype->constraints,
                    scalar_range->source,
                    &semantic::vhdl::RangeConstraint::source);
                if (materialized != effective_subtype->constraints.end()) {
                    typed_range = &*materialized;
                }
            }
            const auto bound_is_static = [&](
                const std::optional<std::int64_t> folded,
                const std::optional<semantic::ExpressionId> expression) {
                if (folded) {
                    return true;
                }
                if (!expression) {
                    return init_failed(__LINE__);
                }
                auto expression_scope = typed_range_scope;
                const auto record
                    = specialized_hir_unit_->find_expression(*expression);
                if (record && record->vhdl != nullptr
                    && record->vhdl->scope.valid()) {
                    expression_scope = record->vhdl->scope;
                }
                if (real_subtype) {
                    if (hir_vhdl_constant_real(*expression)) {
                        return true;
                    }
                    const auto attribute = hir_vhdl_attribute_profile(
                        *expression, expression_scope);
                    return attribute && attribute->constant
                        && attribute->width == 64U
                        && attribute->domain
                            == frontend::ValueDomain::Bit2;
                }
                const auto saved_scope = hir_process_scope_;
                hir_process_scope_ = expression_scope;
                const bool constant
                    = hir_constant_integer(*expression).has_value();
                const bool character_literal = record
                    && record->vhdl != nullptr
                    && (record->vhdl->kind
                            == semantic::vhdl::ExpressionKind::logic_literal
                        || (record->vhdl->kind
                                == semantic::vhdl::ExpressionKind::name
                            && hir_vhdl_character_literal_code(
                                *expression, 8U)));
                const bool character_static = !constant
                    && effective_subtype
                    && hir_vhdl_predefined_character_subtype(
                        *effective_subtype, typed_range_scope)
                    && character_literal;
                hir_process_scope_ = saved_scope;
                return constant || character_static;
            };
            const bool bounds_are_static
                = bound_is_static(
                      typed_range->left,
                      typed_range->left_expression)
                && bound_is_static(
                      typed_range->right,
                      typed_range->right_expression);
            const auto descending = typed_range->direction_from_bounds
                ? hir_vhdl_range_direction(*typed_range, typed_range_scope)
                : std::optional<bool> { typed_range->descending };
            if (bounds_are_static && descending) {
                // No captured register is needed here: consumers continue to
                // read the original, nominally typed subtype constraints.
                // Direction was resolved from its recorded source, never
                // inferred from endpoint order.
                return true;
            }
            // A REAL range whose bounds are not static is evaluated when
            // the subtype declaration is elaborated (IEEE 1076-2008
            // 14.4.2.1, 5.2.1), like an integer one: its bounds are
            // captured as REAL values.
            if (real_subtype && descending && scalar_range->source.valid()) {
                if (hir_vhdl_captured_scalar_range(scalar_range->source)
                    != nullptr) {
                    return true;
                }
                const auto lower_real_bound = [&](
                    const std::optional<semantic::ExpressionId> expression)
                    -> std::optional<RegisterId> {
                    if (!expression) {
                        return std::nullopt;
                    }
                    if (const auto constant
                        = hir_vhdl_constant_real(*expression)) {
                        return load_constant(
                            unsigned_value(
                                std::bit_cast<std::uint64_t>(*constant), 64U),
                            frontend::ValueDomain::Bit2);
                    }
                    auto expression_scope = typed_range_scope;
                    if (const auto record
                        = specialized_hir_unit_->find_expression(*expression);
                        record && record->vhdl != nullptr
                        && record->vhdl->scope.valid()) {
                        expression_scope = record->vhdl->scope;
                    }
                    const auto saved_scope = hir_process_scope_;
                    hir_process_scope_ = expression_scope;
                    const auto result = hir_vhdl_expression_is_real(*expression)
                        ? lower_hir_expression(*expression, 64U)
                        : std::nullopt;
                    hir_process_scope_ = saved_scope;
                    if (!result || register_width(*result) != 64U
                        || !is_two_state_domain(register_domain(*result))) {
                        return std::nullopt;
                    }
                    // The bound is fixed when the declaration elaborates.
                    const auto snapshot = allocate_register(
                        64U, frontend::ValueDomain::Bit2);
                    process_.operations.emplace_back(CopyRegister {
                        snapshot, *result });
                    return snapshot;
                };
                const auto left = lower_real_bound(typed_range->left_expression);
                const auto right
                    = lower_real_bound(typed_range->right_expression);
                if (left && right) {
                    HirVhdlCapturedScalarRange captured {
                        scalar_range->source, *left, *right, *descending,
                        std::nullopt, std::nullopt, true };
                    hir_vhdl_captured_scalar_ranges_.push_back(captured);
                    if (active_hir_callable_
                        && *active_hir_callable_
                            < hir_callable_frames_.size()) {
                        hir_callable_frames_[*active_hir_callable_]
                            .body_vhdl_scalar_ranges.push_back(captured);
                    }
                    return true;
                }
            }
            // So is an enumeration range (5.2.2): its bounds are captured
            // as their positions.
            if (!real_subtype && descending && scalar_range->source.valid()
                && effective_subtype
                && (effective_subtype->domain == semantic::vhdl::ValueDomain::bit2
                    || effective_subtype->domain == semantic::vhdl::ValueDomain::boolean)) {
                if (hir_vhdl_captured_scalar_range(scalar_range->source) != nullptr) {
                    return true;
                }
                const auto width = vhdl_subtype_width(*effective_subtype);
                const auto lower_position = [&](
                    const std::optional<std::int64_t> folded,
                    const std::optional<semantic::ExpressionId> expression)
                    -> std::optional<RegisterId> {
                    if (folded) {
                        return load_integer(*folded, 32U, frontend::ValueDomain::Integer);
                    }
                    if (!expression || !width || *width == 0U || *width > 32U) {
                        return std::nullopt;
                    }
                    // A literal names its position in the type (5.2.2.1).
                    if (effective_subtype->type_mark.target.valid()) {
                        if (const auto ordinal
                            = hir_resolver().vhdl_enumeration_literal_ordinal(
                                effective_subtype->type_mark.target, *expression)) {
                            return load_integer(
                                *ordinal, 32U, frontend::ValueDomain::Integer);
                        }
                    }
                    auto expression_scope = typed_range_scope;
                    if (const auto record
                        = specialized_hir_unit_->find_expression(*expression);
                        record && record->vhdl != nullptr
                        && record->vhdl->scope.valid()) {
                        expression_scope = record->vhdl->scope;
                    }
                    const auto saved_scope = hir_process_scope_;
                    hir_process_scope_ = expression_scope;
                    const auto value = lower_hir_expression(*expression, *width);
                    hir_process_scope_ = saved_scope;
                    const auto position
                        = value ? discrete_position_register(*value) : std::nullopt;
                    if (!position) {
                        return std::nullopt;
                    }
                    // The bound is fixed when the declaration elaborates.
                    const auto snapshot
                        = allocate_register(32U, frontend::ValueDomain::Integer);
                    process_.operations.emplace_back(
                        CopyRegister { snapshot, *position });
                    return snapshot;
                };
                const auto left = lower_position(
                    typed_range->left, typed_range->left_expression);
                const auto right = lower_position(
                    typed_range->right, typed_range->right_expression);
                if (left && right) {
                    const HirVhdlCapturedScalarRange captured {
                        scalar_range->source, *left, *right, *descending,
                        std::nullopt, std::nullopt, false, true };
                    hir_vhdl_captured_scalar_ranges_.push_back(captured);
                    if (active_hir_callable_
                        && *active_hir_callable_ < hir_callable_frames_.size()) {
                        hir_callable_frames_[*active_hir_callable_]
                            .body_vhdl_scalar_ranges.push_back(captured);
                    }
                    return true;
                }
            }
            const auto span = hir_source_span(
                scalar_range->source.valid()
                    ? scalar_range->source
                    : declaration.vhdl->source);
            report("FSIM-ELAB-HIR-001",
                "cannot evaluate both dynamic scalar bounds when VHDL "
                "subtype '" + declaration.vhdl->name
                    + "' is elaborated",
                span);
            return init_failed(__LINE__);
        }
        if (!scalar_range->source.valid()) {
            const auto span = hir_source_span(declaration.vhdl->source);
            report("FSIM-ELAB-HIR-001",
                "cannot capture a dynamic scalar range for VHDL subtype '"
                    + declaration.vhdl->name
                    + "' because its source range has no identity",
                span);
            return init_failed(__LINE__);
        }
        const auto already_captured
            = hir_vhdl_captured_scalar_ranges_.innermost(
                  scalar_range->source)
            != nullptr;
        if (already_captured) {
            return true;
        }

        const auto range_span = hir_source_span(scalar_range->source);
        const auto range_scope = declaration.vhdl->scope;
        const auto descending = scalar_range->direction_from_bounds
            ? hir_vhdl_range_direction(*scalar_range, range_scope)
            : std::optional<bool> { scalar_range->descending };
        // `range a'range` (or 'REVERSE_RANGE) of an array whose bounds are
        // known only at run time has a's direction then (16.2.3): it is
        // read when the declaration is elaborated.
        std::optional<RegisterId> ascending;
        if (!descending) {
            const auto runtime = lower_hir_vhdl_shaped_range_ascending(
                *scalar_range, range_span);
            if (runtime && !*runtime) {
                return init_failed(__LINE__);
            }
            if (runtime) {
                ascending = **runtime;
            }
        }
        if (!descending && !ascending) {
            report("FSIM-ELAB-HIR-001",
                "cannot capture the direction of dynamic scalar range for "
                "VHDL subtype '" + declaration.vhdl->name + "'",
                range_span);
            return init_failed(__LINE__);
        }
        const auto lower_bound = [&](
            const std::optional<std::int64_t> folded,
            const std::optional<semantic::ExpressionId> expression)
            -> std::optional<RegisterId> {
            if (folded) {
                const auto result = load_integer(
                    *folded, 64U, frontend::ValueDomain::Integer);
                return result;
            }
            if (!expression) {
                return std::nullopt;
            }
            auto expression_scope = range_scope;
            if (const auto record
                = specialized_hir_unit_->find_expression(*expression);
                record && record->vhdl != nullptr
                && record->vhdl->scope.valid()) {
                expression_scope = record->vhdl->scope;
            }
            const auto width = hir_expression_width(
                *expression, expression_scope);
            if (!width || *width == 0U || *width > 64U) {
                return std::nullopt;
            }
            const auto saved_scope = hir_process_scope_;
            hir_process_scope_ = expression_scope;
            const auto result = lower_hir_expression(*expression, *width);
            hir_process_scope_ = saved_scope;
            if (!result
                || register_domain(*result)
                    != frontend::ValueDomain::Integer) {
                return std::nullopt;
            }
            // Named scalar bounds are fixed when their subtype declaration
            // elaborates; retain a value snapshot if the expression aliases
            // a mutable local register.
            const auto snapshot = allocate_register(
                register_width(*result), register_domain(*result));
            process_.operations.emplace_back(CopyRegister {
                snapshot, *result });
            return snapshot;
        };
        const auto left = lower_bound(
            scalar_range->left, scalar_range->left_expression);
        const auto right = lower_bound(
            scalar_range->right, scalar_range->right_expression);
        if (!left || !right) {
            report("FSIM-ELAB-HIR-001",
                "cannot evaluate both dynamic scalar bounds when VHDL "
                "subtype '" + declaration.vhdl->name
                    + "' is elaborated",
                range_span);
            return init_failed(__LINE__);
        }
        const HirVhdlCapturedScalarRange captured {
            scalar_range->source,
            *left,
            *right,
            descending.value_or(false),
            ascending,
            std::nullopt,
            false,
        };
        hir_vhdl_captured_scalar_ranges_.push_back(captured);
        if (active_hir_callable_
            && *active_hir_callable_ < hir_callable_frames_.size()) {
            hir_callable_frames_[*active_hir_callable_]
                .body_vhdl_scalar_ranges.push_back(captured);
        }
        return true;
    };
    // The left bound of the index constraint of a STRING constant or
    // variable that is no static value and may change during the activation
    // (a variable's value, hir_vhdl_activation_invariant) is evaluated when
    // the declaration is elaborated (IEEE 1076-2008 14.4.2.1, 5.3.2.2): its
    // value is captured then, and the readers of the object's index range
    // (hir_vhdl_runtime_string_bounds) read the capture, never the
    // expression again.
    const auto capture_string_left_bound = [&](
        const semantic::CompiledDeclarationView& declaration) {
        using Form = semantic::vhdl::DeclarationForm;
        if (declaration.vhdl == nullptr || !declaration.vhdl->subtype
            || (declaration.vhdl->form != Form::constant
                && declaration.vhdl->form != Form::variable)) {
            return;
        }
        const auto constraint = std::ranges::find(
            declaration.vhdl->subtype->constraints,
            semantic::vhdl::RangeKind::array_index,
            &semantic::vhdl::RangeConstraint::kind);
        if (constraint != declaration.vhdl->subtype->constraints.end()
            && constraint->direction_from_bounds && constraint->source.valid()
            && constraint->left_expression
            && hir_vhdl_captured_scalar_range(constraint->source) == nullptr
            && !hir_vhdl_range_direction(*constraint, hir_process_scope_)) {
            // `string(s'range)` (or 'REVERSE_RANGE) of a STRING `s` whose
            // direction only run time gives (an unconstrained formal's
            // actual's, 4.2.2.2): the direction is `s`'s, read when the
            // declaration is elaborated (5.3.2.2, 16.2.3), with the left
            // bound; readers take both from the capture
            // (hir_vhdl_runtime_string_bounds). (Audit r19 P2: it was taken
            // as ascending.)
            const auto effective
                = hir_effective_vhdl_subtype(*declaration.vhdl->subtype);
            if (!effective || !hir_vhdl_predefined_string_type(*effective)) {
                return;
            }
            const auto span = hir_source_span(constraint->source);
            const auto runtime = lower_hir_vhdl_shaped_range_ascending(*constraint, span);
            if (!runtime || !*runtime) {
                return;
            }
            const auto left = lower_hir_expression(*constraint->left_expression, 32U);
            if (!left || register_domain(*left) != frontend::ValueDomain::Integer) {
                return;
            }
            const auto snapshot = allocate_register(32U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(CopyRegister { snapshot,
                register_width(*left) == 32U ? *left : resize_register(*left, 32U, true) });
            const auto descending = allocate_register(1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(UnaryNot { descending, **runtime });
            const HirVhdlCapturedScalarRange captured { constraint->source,
                snapshot, snapshot, false, **runtime, descending, false };
            hir_vhdl_captured_scalar_ranges_.push_back(captured);
            if (active_hir_callable_
                && *active_hir_callable_ < hir_callable_frames_.size()) {
                hir_callable_frames_[*active_hir_callable_]
                    .body_vhdl_scalar_ranges.push_back(captured);
            }
            return;
        }
        if (constraint == declaration.vhdl->subtype->constraints.end()
            || constraint->direction_from_bounds
            || !constraint->source.valid() || !constraint->left_expression
            || hir_range_left(*constraint)
            || hir_vhdl_captured_scalar_range(constraint->source) != nullptr
            || hir_vhdl_activation_invariant(*constraint->left_expression)) {
            return;
        }
        const auto effective
            = hir_effective_vhdl_subtype(*declaration.vhdl->subtype);
        if (!effective || !hir_vhdl_predefined_string_type(*effective)) {
            return;
        }
        auto expression_scope = declaration.vhdl->scope.valid()
            ? declaration.vhdl->scope
            : hir_process_scope_;
        if (const auto record = specialized_hir_unit_->find_expression(
                *constraint->left_expression);
            record && record->vhdl != nullptr && record->vhdl->scope.valid()) {
            expression_scope = record->vhdl->scope;
        }
        const auto saved_scope = hir_process_scope_;
        hir_process_scope_ = expression_scope;
        const auto left = lower_hir_expression(*constraint->left_expression, 32U);
        hir_process_scope_ = saved_scope;
        if (!left || register_domain(*left) != frontend::ValueDomain::Integer) {
            return;
        }
        const auto snapshot
            = allocate_register(32U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(CopyRegister { snapshot,
            register_width(*left) == 32U ? *left
                                         : resize_register(*left, 32U, true) });
        const HirVhdlCapturedScalarRange captured { constraint->source,
            snapshot, snapshot, constraint->descending, std::nullopt, std::nullopt, false };
        hir_vhdl_captured_scalar_ranges_.push_back(captured);
        if (active_hir_callable_
            && *active_hir_callable_ < hir_callable_frames_.size()) {
            hir_callable_frames_[*active_hir_callable_]
                .body_vhdl_scalar_ranges.push_back(captured);
        }
    };
    // The bounds of the index range an object alias's subtype indication
    // gives its view (6.6.2 c) 2)) that are no static value and may change
    // during the activation (a variable's value, a signal's, an impure
    // call's: hir_vhdl_activation_invariant) are evaluated when the alias
    // is elaborated (14.4.2.1, 14.4.2.6) and captured: the alias's
    // attributes, which the indexes of its elements are remapped with,
    // read the capture (lower_hir_vhdl_alias_view_attribute), never the
    // expressions again (audit r43 P1). A bound that cannot be lowered
    // here is not captured; a read of it then fails.
    // A declared subtype's bounds are evaluated when the subtype is
    // elaborated (14.4.2.3), for the aliases and objects its name marks.
    const auto capture_index_bounds = [&](
        const semantic::vhdl::RangeConstraint* const constraint) {
        if (constraint == nullptr
            || hir_vhdl_captured_scalar_range(constraint->source) != nullptr) {
            return;
        }
        const auto folded_left = hir_range_left(*constraint);
        const auto folded_right = hir_range_right(*constraint);
        const auto invariant = [&](const std::optional<std::int64_t> folded,
                                   const std::optional<semantic::ExpressionId> expression) {
            return folded || (expression && hir_vhdl_activation_invariant(*expression));
        };
        if (invariant(folded_left, constraint->left_expression)
            && invariant(folded_right, constraint->right_expression)) {
            return;
        }
        const auto capture = [&](const std::optional<std::int64_t> folded,
                                 const std::optional<semantic::ExpressionId> expression)
            -> std::optional<RegisterId> {
            if (folded) {
                return load_integer(*folded, 32U, frontend::ValueDomain::Integer);
            }
            if (!expression) {
                return std::nullopt;
            }
            auto expression_scope = hir_process_scope_;
            if (const auto record = specialized_hir_unit_->find_expression(*expression);
                record && record->vhdl != nullptr && record->vhdl->scope.valid()) {
                expression_scope = record->vhdl->scope;
            }
            const auto saved_scope = hir_process_scope_;
            hir_process_scope_ = expression_scope;
            const auto value = lower_hir_expression(*expression, 32U);
            hir_process_scope_ = saved_scope;
            // An enumeration bound is captured as its position.
            const auto position = value ? discrete_position_register(*value) : std::nullopt;
            if (!position) {
                return std::nullopt;
            }
            const auto snapshot = allocate_register(32U, frontend::ValueDomain::Integer);
            process_.operations.emplace_back(CopyRegister { snapshot, *position });
            return snapshot;
        };
        const auto left = capture(folded_left, constraint->left_expression);
        const auto right = capture(folded_right, constraint->right_expression);
        if (!left || !right) {
            return;
        }
        const HirVhdlCapturedScalarRange captured { constraint->source, *left, *right,
            constraint->descending, std::nullopt, std::nullopt, false };
        hir_vhdl_captured_scalar_ranges_.push_back(captured);
        if (active_hir_callable_ && *active_hir_callable_ < hir_callable_frames_.size()) {
            hir_callable_frames_[*active_hir_callable_].body_vhdl_scalar_ranges.push_back(
                captured);
        }
    };
    // A variable homograph is one of the same declarative region (12.3): the
    // variables of the packages of a process's declarative part (4.7, 4.9)
    // are in their own regions.
    std::set<std::pair<std::uint32_t, std::string>> declared_here;
    for (const auto declaration_id : declarations) {
        // After this declaration's initialization (whichever way the body
        // below leaves it): a STRING constant keeps its call's result bounds
        // for this activation (KF-1217-3, R22-1).
        struct ConstantBoundsNote {
            Lowerer& lowerer;
            semantic::DeclarationId declaration;
            std::uint64_t slices_before;
            ~ConstantBoundsNote()
            {
                lowerer.note_hir_vhdl_string_constant_bounds(declaration, slices_before);
            }
        };
        // Only an object whose subtype leaves an index range to its initial
        // value reads a slice's bounds record (6.4.2.2, 6.4.2.4); a counter
        // the note undoes either way.
        const bool takes_initial_range = [&] {
            const auto object = specialized_hir_unit_->find_declaration(declaration_id);
            return object && object->vhdl != nullptr && object->vhdl->subtype
                && object->vhdl->initializer
                && (object->vhdl->form == semantic::vhdl::DeclarationForm::constant
                    || object->vhdl->form == semantic::vhdl::DeclarationForm::variable)
                && std::ranges::none_of(object->vhdl->subtype->constraints,
                    [](const semantic::vhdl::RangeConstraint& constraint) {
                        return constraint.kind == semantic::vhdl::RangeKind::array_index;
                    });
        }();
        if (takes_initial_range) {
            ++hir_vhdl_declarations_initializing_;
        }
        struct InitializingCount {
            std::uint32_t& count;
            bool counted;
            ~InitializingCount()
            {
                if (counted) {
                    --count;
                }
            }
        };
        // Destroyed in reverse: the count drops before the note runs.
        const ConstantBoundsNote constant_bounds_note { *this, declaration_id,
            hir_vhdl_string_slice_serial_ };
        const InitializingCount initializing_count {
            hir_vhdl_declarations_initializing_, takes_initial_range };
        const auto declaration = specialized_hir_unit_->find_declaration(
            declaration_id);
        if (!declaration) {
            return init_failed(__LINE__);
        }
        if (!capture_scalar_subtype_range(*declaration)) {
            return init_failed(__LINE__);
        }
        // A REAL or INTEGER subtype of an enclosing declarative region whose
        // bounds no fold gives (a call of a declared function): the object's
        // implicit initial value (6.4.2.3) and its range checks read the
        // bounds captured here.
        if (declaration->vhdl != nullptr
            && declaration->vhdl->form == semantic::vhdl::DeclarationForm::variable
            && declaration->vhdl->subtype) {
            std::set<std::uint32_t> seen;
            std::vector<const semantic::vhdl::SubtypeIndication*> pending {
                &*declaration->vhdl->subtype };
            while (!pending.empty()) {
                const auto* const indicated = pending.back();
                pending.pop_back();
                const auto type_id = indicated->type_mark.target;
                const auto unfolded_integer = [&] {
                    return std::ranges::any_of(indicated->constraints,
                        [&](const semantic::vhdl::RangeConstraint& range) {
                            const auto unfolded = [&](const auto& value, const auto& expression) {
                                return !value && expression
                                    && !hir_constant_integer(*expression);
                            };
                            return range.kind == semantic::vhdl::RangeKind::integer
                                && (unfolded(range.left, range.left_expression)
                                    || unfolded(range.right, range.right_expression));
                        });
                };
                if (indicated != &*declaration->vhdl->subtype
                    && (hir_vhdl_subtype_is_real(*indicated) || unfolded_integer())
                    && !capture_scalar_subtype_range(*declaration, indicated)) {
                    return init_failed(__LINE__);
                }
                const auto type = type_id.valid() && seen.insert(type_id.value()).second
                    ? specialized_hir_unit_->find_type(type_id)
                    : std::nullopt;
                if (!type || type->vhdl == nullptr) {
                    continue;
                }
                using TypeForm = semantic::vhdl::TypeForm;
                if (type->vhdl->form == TypeForm::subtype
                    || type->vhdl->form == TypeForm::alias) {
                    pending.push_back(&type->vhdl->base);
                } else if (type->vhdl->form == TypeForm::array
                    && type->vhdl->element_subtype) {
                    pending.push_back(&*type->vhdl->element_subtype);
                } else if (type->vhdl->form == TypeForm::record) {
                    for (const auto& field : type->vhdl->record_elements) {
                        pending.push_back(&field.subtype);
                    }
                }
            }
        }
        // Whether `indicated`, written in `owner`'s declaration, has a range
        // that a declaration-time capture serves: an INTEGER, REAL or
        // enumeration range (those an implicit default reads) with a bound known only at
        // run time that names none of `formals` (a range naming another
        // formal of the same procedure is the call's, IEEE 1076-2019 6.5.2;
        // R58-1, R58-2). Any other range is left as it was.
        const auto captures_at_declaration = [&](
            const semantic::vhdl::SubtypeIndication& indicated,
            const std::set<std::uint32_t>& formals) {
            const auto range = std::ranges::find_if(indicated.constraints,
                [](const semantic::vhdl::RangeConstraint& candidate) {
                    return candidate.kind == semantic::vhdl::RangeKind::integer
                        || candidate.kind == semantic::vhdl::RangeKind::discrete;
                });
            if (range == indicated.constraints.end() || (range->left && range->right)) {
                return false;
            }
            const auto effective = hir_effective_vhdl_subtype(indicated);
            if (!effective
                || (effective->domain != semantic::vhdl::ValueDomain::integer
                    && effective->domain != semantic::vhdl::ValueDomain::bit2
                    && effective->domain != semantic::vhdl::ValueDomain::boolean
                    && !hir_vhdl_subtype_is_real(*effective))) {
                return false;
            }
            std::vector<semantic::ExpressionId> pending;
            for (const auto bound : { range->left_expression, range->right_expression }) {
                if (bound) {
                    pending.push_back(*bound);
                }
            }
            std::set<std::uint32_t> seen;
            while (!pending.empty()) {
                const auto id = pending.back();
                pending.pop_back();
                if (!seen.insert(id.value()).second) {
                    continue;
                }
                const auto node = specialized_hir_unit_->find_expression(id);
                if (!node || node->vhdl == nullptr) {
                    return false;
                }
                const auto& expression = *node->vhdl;
                for (const auto named : { expression.referenced_name
                             && expression.referenced_name->selected
                         ? std::optional { *expression.referenced_name->selected }
                         : std::nullopt,
                         expression.resolved_declaration }) {
                    if (named && formals.contains(named->value())) {
                        return false;
                    }
                }
                pending.insert(pending.end(), expression.operands.begin(),
                    expression.operands.end());
            }
            return true;
        };
        // A record or array type declared here: its element subtypes'
        // ranges are elaborated with it (14.4.2, R57-P4).
        if (declaration->vhdl != nullptr
            && declaration->vhdl->form == semantic::vhdl::DeclarationForm::type
            && declaration->vhdl->declared_type) {
            if (const auto type = specialized_hir_unit_->find_type(
                    *declaration->vhdl->declared_type);
                type && type->vhdl != nullptr) {
                if (type->vhdl->element_subtype
                    && captures_at_declaration(*type->vhdl->element_subtype, { })
                    && !capture_scalar_subtype_range(*declaration,
                        &*type->vhdl->element_subtype)) {
                    return init_failed(__LINE__);
                }
                for (const auto& field : type->vhdl->record_elements) {
                    if (captures_at_declaration(field.subtype, { })
                        && !capture_scalar_subtype_range(*declaration, &field.subtype)) {
                        return init_failed(__LINE__);
                    }
                }
            }
        }
        if (declaration->vhdl != nullptr
            && declaration->vhdl->form == semantic::vhdl::DeclarationForm::procedure) {
            std::set<std::uint32_t> formals;
            for (const auto child : declaration->vhdl->children) {
                formals.insert(child.value());
            }
            for (const auto child : declaration->vhdl->children) {
                const auto formal = specialized_hir_unit_->find_declaration(child);
                if (formal && formal->vhdl != nullptr
                    && formal->vhdl->direction == semantic::vhdl::Direction::output
                    && formal->vhdl->object_class != semantic::vhdl::ObjectClass::signal
                    && formal->vhdl->subtype
                    && captures_at_declaration(*formal->vhdl->subtype, formals)
                    && !capture_scalar_subtype_range(*formal)) {
                    return init_failed(__LINE__);
                }
                // An enumeration range known only when the declaration is
                // elaborated gives the formal's implicit initial value
                // (6.4.2.3, 14.6 b) 5)); it is not captured yet, and the
                // base type's LEFT would be a wrong value (R59-3).
                if (formal && formal->vhdl != nullptr
                    && formal->vhdl->direction == semantic::vhdl::Direction::output
                    && formal->vhdl->object_class != semantic::vhdl::ObjectClass::signal
                    && formal->vhdl->subtype) {
                    const auto range = std::ranges::find_if(
                        formal->vhdl->subtype->constraints,
                        [](const semantic::vhdl::RangeConstraint& candidate) {
                            return candidate.kind == semantic::vhdl::RangeKind::integer
                                || candidate.kind == semantic::vhdl::RangeKind::discrete
                                || candidate.kind == semantic::vhdl::RangeKind::enumeration;
                        });
                    const auto effective = range != formal->vhdl->subtype->constraints.end()
                        ? hir_effective_vhdl_subtype(*formal->vhdl->subtype)
                        : std::nullopt;
                    // The left bound the implicit default folds (a literal,
                    // a generic, a constant: hir_vhdl_implicit_default's
                    // three ways); only a bound none of them folds is the
                    // activation's (R60-1).
                    const auto folded_left = [&]() -> bool {
                        if (!effective || effective->constraints.empty()) {
                            return true;
                        }
                        const auto& constraint = effective->constraints.front();
                        if (constraint.left || !constraint.left_expression) {
                            return true;
                        }
                        if (effective->type_mark.target.valid()
                            && hir_resolver().vhdl_enumeration_literal_ordinal(
                                effective->type_mark.target, *constraint.left_expression)) {
                            return true;
                        }
                        // A STD_ULOGIC or CHARACTER bound that is a
                        // generic or a constant folds as the default's
                        // (hir_vhdl_default_value; R61-1).
                        return specialized_hir_unit_->evaluate_integral_expression(
                                   *constraint.left_expression)
                                   .has_value()
                            || hir_constant_integer(*constraint.left_expression).has_value()
                            || hir_vhdl_logic9_position(*constraint.left_expression).has_value();
                    };
                    if (effective
                        && effective->domain != semantic::vhdl::ValueDomain::integer
                        && !hir_vhdl_subtype_is_real(*effective)
                        && hir_vhdl_captured_scalar_range(range->source) == nullptr
                        && !folded_left()
                        && [&] {
                               // A range naming a formal of the same
                               // procedure is the call's (2019, R58-2b),
                               // evaluated in its prologue.
                               std::vector<semantic::ExpressionId> pending;
                               for (const auto bound :
                                   { range->left_expression, range->right_expression }) {
                                   if (bound) {
                                       pending.push_back(*bound);
                                   }
                               }
                               std::set<std::uint32_t> seen;
                               while (!pending.empty()) {
                                   const auto id = pending.back();
                                   pending.pop_back();
                                   if (!seen.insert(id.value()).second) {
                                       continue;
                                   }
                                   const auto node = specialized_hir_unit_->find_expression(id);
                                   if (!node || node->vhdl == nullptr) {
                                       continue;
                                   }
                                   const auto& written = *node->vhdl;
                                   for (const auto named : { written.referenced_name
                                                && written.referenced_name->selected
                                            ? std::optional { *written.referenced_name->selected }
                                            : std::nullopt,
                                            written.resolved_declaration }) {
                                       if (named && formals.contains(named->value())) {
                                           return false;
                                       }
                                   }
                                   pending.insert(pending.end(), written.operands.begin(),
                                       written.operands.end());
                               }
                               return true;
                           }()) {
                        report("FSIM-ELAB-HIR-001",
                            "cannot evaluate the dynamic enumeration range of VHDL "
                            "out formal '" + formal->vhdl->name
                                + "' when its procedure is elaborated",
                            hir_source_span(range->source.valid()
                                    ? range->source
                                    : formal->vhdl->source));
                        return init_failed(__LINE__);
                    }
                }
            }
            // A nested subprogram owns no storage of the activation.
            continue;
        }
        capture_string_left_bound(*declaration);
        capture_index_bounds(hir_vhdl_alias_view_constraint(declaration_id));
        // Bounds static in the unit itself are checked with its types.
        if (declaration->vhdl != nullptr && declaration->vhdl->subtype
            && (declaration->vhdl->form == semantic::vhdl::DeclarationForm::variable
                || declaration->vhdl->form == semantic::vhdl::DeclarationForm::constant)
            && hir_vhdl_parameter_root_unit() != specialized_hir_unit_) {
            check_hir_vhdl_declared_index_range(*declaration->vhdl->subtype,
                declaration->vhdl->scope, hir_source_span(declaration->vhdl->source));
        }
        const auto vhdl_loop_parameter = [&] {
            if (declaration->vhdl == nullptr
                || declaration->vhdl->form
                    != semantic::vhdl::DeclarationForm::constant) {
                return init_failed(__LINE__);
            }
            const auto scope = declaration->vhdl->scope;
            const auto& scopes
                = specialized_hir_unit_->design().semantics.scopes();
            return scope.valid() && scope.value() < scopes.size()
                && scopes[scope.value()].role
                    == semantic::ScopeRole::loop_parameters;
        }();
        if (declaration->systemverilog != nullptr) {
            if (const auto storage = hir_static_storage(declaration_id)) {
                // A static variable of a block of the process: the debugger
                // shows it with the process's locals (IEEE 1800-2023 6.21).
                if (!active_hir_callable_
                    && std::ranges::none_of(process_.debug_static_locals,
                        [&](const runtime::simir::DebugStaticLocal& local) {
                            return local.signal == storage->signal
                                && local.string == storage->string
                                && local.container == storage->container;
                        })) {
                    runtime::simir::DebugFrameLocal static_frame;
                    process_.debug_static_locals.push_back(
                        runtime::simir::DebugStaticLocal {
                            debug_name(declaration_id,
                                declaration->systemverilog->name,
                                static_frame),
                            storage->signal,
                            storage->string,
                            storage->container,
                            runtime_source_location(hir_source_span(
                                declaration->systemverilog->source)),
                        });
                }
                continue;
            }
            using Form = semantic::sv::DeclarationForm;
            const auto form = declaration->systemverilog->form;
            if (form != Form::port && form != Form::net
                && form != Form::variable) {
                // Compile-time declarations and nested callables are retained
                // in HIR but do not allocate process-local runtime storage.
                continue;
            }
        } else if (!vhdl_loop_parameter) {
            using Form = semantic::vhdl::DeclarationForm;
            // A local constant of a multi-bit logic vector subtype is held
            // like a variable, so an indexed or sliced read can select from
            // it; scalar constants keep the folding paths.
            const auto vector_constant
                = hir_vhdl_local_vector_constant(*declaration->vhdl);
            // A constant whose bounds are known only at run time is a shaped
            // object (5.3.2.2).
            const bool elaborated_constant = !vector_constant
                && hir_vhdl_elaborated_constant(*declaration->vhdl);
            // A record object whose elements' index ranges are known only
            // at run time is a shaped record (5.3.3, 14.4.2.5).
            if (const auto shaped
                = lower_hir_vhdl_shaped_record_declaration(declaration_id)) {
                if (!*shaped) {
                    report("FSIM-ELAB-HIR-001",
                        "compiled VHDL HIR record object '"
                            + declaration->vhdl->name
                            + "' with run-time element bounds could not be "
                              "elaborated",
                        hir_source_span(declaration->vhdl->source));
                    return init_failed(__LINE__);
                }
                continue;
            }
            // An alias of an object whose bounds are known only at run time
            // is elaborated with it (6.6.2, 14.4.2.5).
            if (declaration->vhdl->form == Form::alias) {
                if (!lower_hir_vhdl_alias_element_check(declaration_id)) {
                    report("FSIM-ELAB-HIR-001",
                        "compiled VHDL HIR alias '" + declaration->vhdl->name
                            + "': the length of its subtype could not be "
                              "lowered for the matching-element check",
                        hir_source_span(declaration->vhdl->source));
                    return init_failed(__LINE__);
                }
                if (const auto shaped
                    = lower_hir_vhdl_shaped_alias(declaration_id)) {
                    if (!*shaped) {
                        report("FSIM-ELAB-HIR-001",
                            "compiled VHDL HIR alias '"
                                + declaration->vhdl->name
                                + "' of an object with run-time bounds "
                                  "could not be elaborated",
                            hir_source_span(declaration->vhdl->source));
                        return init_failed(__LINE__);
                    }
                    continue;
                }
            }
            if (declaration->vhdl->form != Form::variable
                && declaration->vhdl->form != Form::file && !vector_constant
                && !elaborated_constant) {
                // Constants, types, aliases, package instances, attributes,
                // and nested subprograms remain available through HIR name
                // resolution. Only variables and file objects own
                // process-local storage. A constant's elaboration still
                // checks its value's lengths (IEEE 1076-2008 14.4.2.5).
                if (declaration->vhdl->form == Form::constant
                    && declaration->vhdl->initializer
                    && declaration->vhdl->subtype) {
                    // The constant's value is lowered where it is read; a
                    // `return <identifier> of` call in it always takes the
                    // declared subtype (IEEE 1076-2019 4.2.1).
                    if (auto context = hir_vhdl_return_identifier_context(
                            *declaration->vhdl->initializer,
                            *declaration->vhdl->subtype)) {
                        hir_vhdl_call_contexts_.insert_or_assign(
                            declaration->vhdl->initializer->value(),
                            HirVhdlCallContext { std::move(*context) });
                    }
                    emit_hir_vhdl_initializer_length_checks(
                        *declaration->vhdl->initializer,
                        *declaration->vhdl->subtype,
                        hir_source_span(declaration->vhdl->source));
                }
                continue;
            }
        }
        const auto local_name = declaration->systemverilog != nullptr
            ? declaration->systemverilog->name
            : declaration->vhdl->name;
        const auto local_source = declaration->systemverilog != nullptr
            ? declaration->systemverilog->source
            : declaration->vhdl->source;
        const auto local_region = declaration->vhdl != nullptr
            ? declaration->vhdl->scope.value()
            : std::uint32_t { };
        // By identifier identity (IEEE 1076-2019 15.4: `u` and `\u\` are
        // different declarations; F-K-V162).
        if (!declared_here.emplace(local_region,
                declaration->vhdl != nullptr
                    ? support::vhdl_path_simple_name(
                          declaration->vhdl->name, declaration->vhdl->spelling)
                    : local_name).second) {
            report(
                "FSIM-ELAB-053",
                "duplicate local variable in the same scope '"
                    + local_name + "'",
                hir_source_span(local_source));
            continue;
        }
        // A protected object owns its private variables (IEEE 1076-2008
        // 5.6.2); it is created when its declaration is elaborated.
        if (declaration->vhdl != nullptr
            && declaration->vhdl->form
                == semantic::vhdl::DeclarationForm::variable) {
            if (const auto created = initialize_hir_vhdl_protected_object(
                    declaration_id, *declaration->vhdl)) {
                if (!*created) {
                    return init_failed(__LINE__);
                }
                continue;
            }
        }
        // An unpacked structure or union local is a singleton aggregate
        // container, as at module scope (IEEE 1800-2017 7.2).
        const auto aggregate_local = declaration->systemverilog != nullptr
                && declaration->systemverilog->type
                && !declaration->systemverilog->type->container_form
            ? hir_systemverilog_container_type(
                  *declaration->systemverilog->type)
            : std::nullopt;
        const bool aggregate_value_local = aggregate_local
            && aggregate_local->element_kind
                == ContainerElementKind::Aggregate
            && aggregate_local->aggregate_value;
        // A typedef of an unpacked array, queue or associative array
        // (`typedef logic [7:0] bytes_t []; bytes_t a;`).
        const bool typedef_container_local
            = aggregate_local && !aggregate_value_local && [&] {
                  const auto effective
                      = hir_resolver().effective_systemverilog_type(
                          *declaration->systemverilog->type,
                          declaration->systemverilog->scope);
                  return effective && effective->container_form.has_value();
              }();
        if (declaration->systemverilog != nullptr
            && declaration->systemverilog->type
            && (declaration->systemverilog->type->container_form
                || aggregate_value_local || typedef_container_local)) {
            const auto& input = *declaration->systemverilog;
            const auto type = aggregate_value_local
                ? aggregate_local
                : hir_systemverilog_container_type(*input.type);
            if (!type) {
                return init_failed(__LINE__);
            }
            const auto existing = hir_local_container_registers_.find(
                declaration_id.value());
            const bool first_initialization
                = existing == hir_local_container_registers_.end();
            const auto destination = first_initialization
                ? allocate_container_register(*type)
                : existing->second;
            const bool retained_static
                = hir_retained_static_local(*declaration, first_initialization);
            if (first_initialization) {
                hir_local_container_registers_.emplace(
                    declaration_id.value(), destination);
                hir_local_container_types_.insert_or_assign(
                    declaration_id.value(), *type);
            }
            const auto span = hir_source_span(input.source);
            runtime::simir::DebugFrameLocal local_frame;
            auto name = debug_name(declaration_id, input.name, local_frame);
            const bool first_debug_name = active_hir_callable_
                || debug_local_occurrences_
                       .emplace(declaration_id.value(), debug_scope_path(declaration_id))
                       .second;
            if (!active_hir_callable_) {
                debug_local_names_.emplace(name);
            }
            if (first_initialization && first_debug_name) {
                if (active_hir_callable_) {
                    bind_hir_frame_local(*active_hir_callable_, declaration_id,
                        false, process_.debug_container_locals.size(),
                        runtime::simir::FrameLocalStorage::container);
                }
                process_.debug_container_locals.push_back(
                    DebugContainerLocal {
                        std::move(name),
                        destination,
                        *type,
                        runtime_source_location(span),
                        std::move(local_frame),
                    });
            }
            if (input.initializer && !retained_static) {
                const auto initializer
                    = specialized_hir_unit_->find_expression(
                        *input.initializer);
                const auto pattern = initializer
                    && initializer->systemverilog != nullptr
                    && (initializer->systemverilog->kind
                            == semantic::sv::ExpressionKind::
                                assignment_pattern
                        || hir_tagged_union_aggregate_member(
                            *initializer->systemverilog, *type));
                // `int a[] = new[n];` sizes a dynamic array with a size
                // known only when the scope is entered (7.5.1).
                const auto* constructor = initializer
                    ? initializer->systemverilog : nullptr;
                std::optional<semantic::ExpressionId> constructed_size;
                if (constructor != nullptr && !type->fixed && !type->queue
                    && !type->associative) {
                    if (constructor->kind == semantic::sv::ExpressionKind::call
                        && constructor->marker
                            == support::ExpressionMarker::new_array
                        && constructor->operands.size() == 1U) {
                        constructed_size = constructor->operands.front();
                    } else if (constructor->kind
                            == semantic::sv::ExpressionKind::index
                        && constructor->operands.size() == 2U) {
                        const auto callee = specialized_hir_unit_
                            ->find_expression(constructor->operands.front());
                        if (callee && callee->systemverilog != nullptr
                            && callee->systemverilog->marker
                                == support::ExpressionMarker::sv_new_array) {
                            constructed_size = constructor->operands.back();
                        }
                    }
                }
                if (constructed_size) {
                    auto size = lower_hir_expression(*constructed_size, 32U);
                    if (!size) {
                        return init_failed(__LINE__);
                    }
                    if (register_width(*size) != 32U) {
                        size = resize_register(*size, 32U,
                            hir_expression_signed(*constructed_size));
                    }
                    process_.operations.emplace_back(ResizeContainer {
                        destination, convert_to_two_state(*size), std::nullopt, false });
                    continue;
                }
                // A locator method initializes the queue it declares
                // (`int found[$] = q.find_index(x) with (...)`, 7.12.1).
                const HirContainerObjectBinding declared {
                    declaration_id,
                    input.name,
                    { },
                    destination,
                    &*type,
                    false,
                };
                if (constructor != nullptr
                    && constructor->kind == semantic::sv::ExpressionKind::call
                    && constructor->member_call
                    && lower_hir_container_locator_assignment(
                        semantic::ExpressionId { }, *input.initializer,
                        &declared)) {
                    continue;
                }
                const auto initializer_expression
                    = specialized_hir_unit_->find_expression(
                        *input.initializer);
                const bool concatenation = initializer_expression
                    && initializer_expression->systemverilog != nullptr
                    && initializer_expression->systemverilog->kind
                        == semantic::sv::ExpressionKind::concatenation
                    && !type->fixed && !type->associative
                    && !type->aggregate_value;
                const auto initial = concatenation
                    ? lower_hir_container_concatenation(*type,
                          initializer_expression->systemverilog->operands)
                    : pattern
                    ? lower_hir_container_assignment_pattern(
                          *input.initializer,
                          HirContainerObjectBinding {
                              declaration_id,
                              input.name,
                              { },
                              destination,
                              &*type,
                              false,
                          })
                    : lower_hir_static_container_actual(
                          *input.initializer, *type, declaration_id);
                if (!initial) {
                    return init_failed(__LINE__);
                }
                process_.operations.emplace_back(CopyContainerRegister {
                    destination, *initial });
            } else if (input.lifetime == semantic::sv::Lifetime::automatic
                || (input.lifetime == semantic::sv::Lifetime::implicit
                    && active_hir_callable_
                    && hir_callable_frames_[*active_hir_callable_]
                           .type.automatic)) {
                // An automatic variable without an initializer starts at its
                // type's default on each entry to its block (IEEE 1800-2017
                // 6.21, 6.8).
                process_.operations.emplace_back(CopyContainerRegister {
                    destination, allocate_container_register(*type) });
            }
            continue;
        }
        const auto vhdl_environment_container_type = [&]()
            -> std::optional<ContainerType> {
            if (declaration->vhdl == nullptr) {
                return std::nullopt;
            }
            if (is_hir_vhdl_environment_directory(declaration_id)) {
                return hir_vhdl_environment_directory_container_type();
            }
            if (is_hir_vhdl_environment_call_path(declaration_id)) {
                return hir_vhdl_environment_call_path_container_type();
            }
            return std::nullopt;
        }();
        if (vhdl_environment_container_type) {
            const auto& type = *vhdl_environment_container_type;
            const auto existing = hir_local_container_registers_.find(
                declaration_id.value());
            const bool first_initialization
                = existing == hir_local_container_registers_.end();
            const auto destination = first_initialization
                ? allocate_container_register(type)
                : existing->second;
            if (first_initialization) {
                hir_local_container_registers_.emplace(
                    declaration_id.value(), destination);
                hir_local_container_types_.insert_or_assign(
                    declaration_id.value(), type);
            }
            const auto span = hir_source_span(
                declaration->vhdl->source);
            runtime::simir::DebugFrameLocal local_frame;
            auto name = debug_name(
                declaration_id, declaration->vhdl->name, local_frame);
            const bool first_debug_name = active_hir_callable_
                || debug_local_occurrences_
                       .emplace(declaration_id.value(), debug_scope_path(declaration_id))
                       .second;
            if (!active_hir_callable_) {
                debug_local_names_.emplace(name);
            }
            if (first_initialization && first_debug_name) {
                process_.debug_container_locals.push_back(
                    DebugContainerLocal {
                        std::move(name),
                        destination,
                        type,
                        runtime_source_location(span),
                        std::move(local_frame),
                    });
            }
            const bool retained_static
                = hir_retained_static_local(*declaration, first_initialization);
            if (is_hir_vhdl_environment_call_path(declaration_id)
                && declaration->vhdl->initializer
                && !retained_static) {
                const auto initial
                    = lower_hir_vhdl_environment_call_path_container_expression(
                        *declaration->vhdl->initializer);
                if (!initial) {
                    return init_failed(__LINE__);
                }
                process_.operations.emplace_back(CopyContainerRegister {
                    destination, *initial });
            }
            continue;
        }
        if (const auto string_binding = hir_string_binding(
                declaration_id, hir_process_scope_, false)) {
            if (string_binding->kind != HirStringBindingKind::local) {
                return init_failed(__LINE__);
            }
            const auto initializer = declaration->systemverilog != nullptr
                ? declaration->systemverilog->initializer
                : declaration->vhdl->initializer;
            const auto source = declaration->systemverilog != nullptr
                ? declaration->systemverilog->source
                : declaration->vhdl->source;
            const auto existing = hir_local_string_registers_.find(
                declaration_id.value());
            const bool first_initialization
                = existing == hir_local_string_registers_.end();
            const auto destination = first_initialization
                ? allocate_string_register()
                : existing->second;
            const bool retained_static
                = hir_retained_static_local(*declaration, first_initialization);
            if (first_initialization) {
                hir_local_string_registers_.emplace(
                    declaration_id.value(), destination);
            }
            string_locals_.insert_or_assign(
                string_binding->name, destination);
            if (!retained_static) {
                bool default_value_initialized { };
                if (declaration->vhdl != nullptr
                    && declaration->vhdl->subtype) {
                    const auto effective = hir_effective_vhdl_subtype(
                        *declaration->vhdl->subtype);
                    if (effective
                        && hir_vhdl_predefined_string_type(*effective)) {
                        std::optional<std::uint64_t> byte_count;
                        if (effective->constraints.size() == 1U) {
                            const auto& range
                                = effective->constraints.front();
                            if (range.kind
                                != semantic::vhdl::RangeKind::array_index) {
                                return init_failed(__LINE__);
                            }
                            // `X'range` takes X's direction (IEEE 1076-2008 5.3.2.2); a STRING
                            // register models an ascending index when it is unknown.
                            const auto static_direction = range.direction_from_bounds
                                ? [&] {
                                      // (Or X's own static STRING direction:
                                      // audit r20 R9, `k'reverse_range`.)
                                      const auto direction = hir_vhdl_range_direction(
                                          range, hir_process_scope_);
                                      return direction ? direction
                                                       : hir_vhdl_string_prefix_range_direction(range);
                                  }()
                                : std::optional<bool> { range.descending };
                            const bool descending = static_direction.value_or(false);
                            // `string(s'range)` of an `s` whose direction only
                            // run time gives: read it now (16.2.3; audit r19
                            // P2: a descending `s` gave an empty string).
                            std::optional<RegisterId> runtime_ascending;
                            if (!static_direction && range.direction_from_bounds) {
                                const auto runtime = lower_hir_vhdl_shaped_range_ascending(
                                    range, hir_source_span(range.source));
                                if (runtime && *runtime) {
                                    runtime_ascending = **runtime;
                                }
                            }
                            const auto left = hir_range_left(range);
                            const auto right = hir_range_right(range);
                            // (Static bounds with a direction only run time
                            // gives take the run-time extent below.)
                            const bool static_bounds = left && right
                                && (static_direction || !runtime_ascending);
                            const bool null_range = range.null
                                || (static_bounds
                                    && (descending
                                            ? *left < *right
                                            : *left > *right));
                            if (null_range) {
                                byte_count = 0U;
                            } else if (static_bounds) {
                                const auto distance
                                    = support::index_distance(*left, *right);
                                if (distance
                                    == std::numeric_limits<
                                        std::uint64_t>::max()) {
                                    return init_failed(__LINE__);
                                }
                                byte_count = distance + 1U;
                            } else {
                                const auto lower_bound = [&](
                                                             const std::optional<std::int64_t> value,
                                                             const std::optional<
                                                                 semantic::ExpressionId>
                                                                 expression)
                                    -> std::optional<RegisterId> {
                                    if (value) {
                                        const auto result
                                            = load_integer(*value, 64U,
                                                frontend::ValueDomain::Integer);
                                        return result;
                                    }
                                    if (!expression) {
                                        return std::nullopt;
                                    }
                                    auto result = lower_hir_expression(
                                        *expression, 64U);
                                    if (!result) {
                                        return std::nullopt;
                                    }
                                    if (register_width(*result) != 64U) {
                                        result = resize_register(*result, 64U,
                                            hir_expression_signed(
                                                *expression));
                                    }
                                    return result;
                                };
                                const auto left_register = lower_bound(
                                    left, range.left_expression);
                                const auto right_register = lower_bound(
                                    right, range.right_expression);
                                if (!left_register || !right_register) {
                                    return init_failed(__LINE__);
                                }
                                auto non_null = allocate_register(
                                    1U, frontend::ValueDomain::Bit2);
                                process_.operations.emplace_back(Binary {
                                    descending
                                        ? BinaryOperator::greater_equal_signed
                                        : BinaryOperator::less_equal_signed,
                                    non_null,
                                    *left_register,
                                    *right_register,
                                });
                                if (runtime_ascending) {
                                    const auto down = allocate_register(
                                        1U, frontend::ValueDomain::Bit2);
                                    process_.operations.emplace_back(Binary {
                                        BinaryOperator::greater_equal_signed,
                                        down, *left_register, *right_register });
                                    const auto either = allocate_register(
                                        1U, frontend::ValueDomain::Bit2);
                                    process_.operations.emplace_back(ConditionalSelect {
                                        either, *runtime_ascending, non_null, down });
                                    non_null = either;
                                }
                                process_.operations.emplace_back(
                                    LoadStringConstant { destination, { } });
                                const auto branch
                                    = static_cast<InstructionIndex>(
                                        process_.operations.size());
                                process_.operations.emplace_back(Branch {
                                    non_null,
                                    static_cast<InstructionIndex>(branch + 1U),
                                    0U,
                                    UnknownBranchPolicy::when_false,
                                });
                                auto difference = allocate_register(
                                    64U, frontend::ValueDomain::Integer);
                                process_.operations.emplace_back(
                                    IntegerBinary {
                                        IntegerBinaryOperator::subtract,
                                        difference,
                                        descending
                                            ? *left_register
                                            : *right_register,
                                        descending
                                            ? *right_register
                                            : *left_register,
                                    });
                                if (runtime_ascending) {
                                    const auto down = allocate_register(
                                        64U, frontend::ValueDomain::Integer);
                                    process_.operations.emplace_back(IntegerBinary {
                                        IntegerBinaryOperator::subtract, down,
                                        *left_register, *right_register });
                                    const auto either = allocate_register(
                                        64U, frontend::ValueDomain::Integer);
                                    process_.operations.emplace_back(ConditionalSelect {
                                        either, *runtime_ascending, difference, down });
                                    difference = either;
                                }
                                const auto one = load_integer(
                                    1, 64U, frontend::ValueDomain::Integer);
                                const auto raw_extent = allocate_register(
                                    64U, frontend::ValueDomain::Integer);
                                process_.operations.emplace_back(
                                    IntegerBinary {
                                        IntegerBinaryOperator::add,
                                        raw_extent,
                                        difference,
                                        one,
                                    });
                                process_.operations.emplace_back(
                                    IntegerCheck {
                                        raw_extent,
                                        0,
                                        static_cast<std::int64_t>(
                                            runtime::simir::
                                                maximum_string_bytes),
                                    });
                                // CHARACTER'LEFT (NUL) in each of the
                                // extent's elements (6.4.2.3), built at its
                                // length: no constant of the largest string.
                                const auto extent32 = resize_register(
                                    raw_extent, 32U, false);
                                StringMethod default_string;
                                default_string.operation
                                    = StringMethodOperator::vhdl_string_fill;
                                default_string.source = destination;
                                default_string.string_destination
                                    = destination;
                                default_string.first = extent32;
                                default_string.second = load_integer(
                                    0, 32U, frontend::ValueDomain::Bit2);
                                process_.operations.emplace_back(
                                    default_string);
                                const auto end
                                    = static_cast<InstructionIndex>(
                                        process_.operations.size());
                                process_.operations[branch] = Branch {
                                    non_null,
                                    static_cast<InstructionIndex>(branch + 1U),
                                    end,
                                    UnknownBranchPolicy::when_false,
                                };
                                default_value_initialized = true;
                            }
                        } else if (effective->constraints.empty()
                            && effective->executable_width
                            && *effective->executable_width % 8U == 0U) {
                            byte_count = *effective->executable_width / 8U;
                        } else if (!effective->constraints.empty()) {
                            return init_failed(__LINE__);
                        }
                        if (byte_count) {
                            if (*byte_count
                                > runtime::simir::maximum_string_bytes) {
                                return init_failed(__LINE__);
                            }
                            process_.operations.emplace_back(
                                LoadStringConstant {
                                    destination,
                                    std::string(
                                        static_cast<std::size_t>(*byte_count),
                                        '\0'),
                                });
                            default_value_initialized = true;
                        }
                    }
                }
                if (!default_value_initialized) {
                    process_.operations.emplace_back(LoadStringConstant {
                        destination, { } });
                }
            }
            if (initializer && !retained_static) {
                hir_vhdl_text_bounds_.erase(declaration_id.value());
                // In a function whose result has the bounds of the value it
                // returns (4.2.1), an object of an unconstrained STRING
                // subtype takes the index range of its initial value
                // (6.4.2.4): a call result whose bounds are known only when
                // it is evaluated is kept as a shaped value beside the text,
                // so that a shaped use of the object (its return) has them.
                const auto bounds_profile = [&]()
                    -> std::optional<HirVhdlShapedProfile> {
                    if (declaration->vhdl == nullptr
                        || !declaration->vhdl->subtype
                        || !active_hir_callable_
                        || *active_hir_callable_ >= hir_callable_frames_.size()
                        || !hir_callable_frames_[*active_hir_callable_]
                                .vhdl_shaped_result
                        || std::ranges::any_of(
                            declaration->vhdl->subtype->constraints,
                            [](const semantic::vhdl::RangeConstraint& range) {
                                return range.kind
                                    == semantic::vhdl::RangeKind::array_index;
                            })) {
                        return std::nullopt;
                    }
                    const auto effective = hir_effective_vhdl_subtype(
                        *declaration->vhdl->subtype);
                    if (!effective || !effective->unconstrained
                        || !hir_vhdl_predefined_string_type(*effective)) {
                        return std::nullopt;
                    }
                    return hir_vhdl_shaped_call_profile(*initializer);
                }();
                std::optional<StringRegisterId> initial;
                if (bounds_profile) {
                    const auto shaped = lower_hir_vhdl_shaped_call(
                        *initializer, *bounds_profile);
                    if (!shaped) {
                        return init_failed(__LINE__);
                    }
                    const auto text = allocate_string_register();
                    process_.operations.emplace_back(FormatContainerPattern {
                        text, *shaped });
                    hir_vhdl_text_bounds_.insert_or_assign(
                        declaration_id.value(), *shaped);
                    initial = text;
                } else {
                    initial = lower_hir_string_expression(
                        *initializer,
                        declaration->vhdl != nullptr
                                && declaration->vhdl->subtype
                            ? &*declaration->vhdl->subtype
                            : nullptr);
                }
                if (!initial) {
                    return init_failed(__LINE__);
                }
                if (declaration->vhdl != nullptr
                    && declaration->vhdl->subtype) {
                    const auto effective = hir_effective_vhdl_subtype(
                        *declaration->vhdl->subtype);
                    if (effective
                        && effective->domain
                            == semantic::vhdl::ValueDomain::string
                        && hir_vhdl_predefined_string_type(*effective)
                        && !effective->constraints.empty()) {
                        emit_hir_vhdl_string_length_check(
                            destination, *initial,
                            hir_source_span(declaration->vhdl->source));
                    }
                }
                process_.operations.emplace_back(CopyStringRegister {
                    destination, *initial });
            }
            // A LINE variable's designated object keeps its own index range
            // (IEEE 1076-2008 9.3.7): its bounds registers, from the initial
            // value (6.4.2.4), else those of null.
            if (declaration->vhdl != nullptr && declaration->vhdl->subtype
                && hir_vhdl_textio_line_subtype(
                    *declaration->vhdl->subtype, declaration->vhdl->scope)) {
                const auto bounds = allocate_hir_vhdl_line_bounds(
                    destination, active_hir_callable_);
                if (!retained_static) {
                    store_hir_vhdl_line_bounds(
                        bounds, initializer, destination);
                }
            }
            const auto span = hir_source_span(source);
            runtime::simir::DebugFrameLocal local_frame;
            auto name = debug_name(declaration_id, string_binding->name, local_frame);
            const bool first_debug_name = active_hir_callable_
                || debug_local_occurrences_
                       .emplace(declaration_id.value(), debug_scope_path(declaration_id))
                       .second;
            if (!active_hir_callable_) {
                debug_local_names_.emplace(name);
            }
            if (first_initialization && first_debug_name) {
                if (active_hir_callable_ && declaration->systemverilog != nullptr) {
                    bind_hir_frame_local(*active_hir_callable_, declaration_id,
                        false, process_.debug_string_locals.size(),
                        runtime::simir::FrameLocalStorage::string);
                }
                process_.debug_string_locals.push_back(DebugStringLocal {
                    std::move(name),
                    destination,
                    runtime_source_location(span),
                    std::move(local_frame),
                });
            }
            continue;
        }
        // A call of a `return <identifier> of` function as the initial
        // value takes the declared subtype (IEEE 1076-2019 4.2.1).
        std::optional<HirVhdlCallContextScope> result_context;
        if (declaration->vhdl != nullptr && declaration->vhdl->initializer
            && declaration->vhdl->subtype) {
            if (auto context = hir_vhdl_return_identifier_context(
                    *declaration->vhdl->initializer,
                    *declaration->vhdl->subtype)) {
                result_context.emplace(*this,
                    *declaration->vhdl->initializer, std::move(*context));
            }
        }
        auto binding = hir_runtime_binding(
            declaration_id, hir_process_scope_, false);
        if (active_hir_callable_
            && declaration->vhdl != nullptr
            && declaration->vhdl->subtype) {
            const auto& frame
                = hir_callable_frames_[*active_hir_callable_];
            const auto callable = specialized_hir_unit_->find_declaration(
                frame.declaration);
            const bool contextual_result
                = hir_vhdl_contextual_result_local(declaration_id);
            // `variable result : result_t` of a `return result_t of T`
            // function has the call's result subtype (IEEE 1076-2019
            // 4.2.1).
            if (contextual_result && !binding && frame.type.width != 0U) {
                HirRuntimeBinding local;
                local.declaration = declaration_id;
                local.kind = HirRuntimeBindingKind::local;
                local.name = declaration->vhdl->name;
                binding = std::move(local);
            }
            if (contextual_result && binding) {
                binding->width = frame.type.width;
                binding->domain = frame.type.domain;
                binding->signed_value = frame.type.signed_value;

                // A one-dimensional result has the call's length; its index
                // range starts at the left of the natural index range.
                const auto return_type = callable && callable->vhdl != nullptr
                        && callable->vhdl->callable
                    ? callable->vhdl->callable->return_type
                    : std::nullopt;
                const auto element_width = return_type
                    ? hir_vhdl_vector_element_width(*return_type)
                    : std::nullopt;
                if (element_width && frame.type.width != 0U
                    && frame.type.width % *element_width == 0U) {
                    hir_callable_frames_[*active_hir_callable_]
                        .vhdl_formal_ranges.try_emplace(
                            declaration_id.value(),
                            std::vector<std::optional<HirPackedRange>> {
                                HirPackedRange { 0,
                                    static_cast<std::int64_t>(
                                        frame.type.width / *element_width)
                                        - 1,
                                    false } });
                }
            }
        }
        if (declaration->vhdl != nullptr
            && declaration->vhdl->initializer
            && declaration->vhdl->subtype
            && std::ranges::any_of(
                declaration->vhdl->subtype->constraints,
                [](const semantic::vhdl::RangeConstraint& range) {
                    return range.left_expression
                        || range.right_expression;
                })
            && [&] {
                   // A statically sized declared subtype owns the layout;
                   // the initializer's width only sizes dynamic ranges.
                   const auto declared = hir_effective_vhdl_subtype(
                       *declaration->vhdl->subtype);
                   // A fully constrained array subtype whose bounds are
                   // evaluated when the declaration is elaborated (5.3.2.2,
                   // 14.4.2.5) has those bounds, not the initial value's: the
                   // object is shaped (lower_hir_vhdl_shaped_declaration),
                   // the value assigned to it with its length checked
                   // (6.4.2.4, 10.6.2.1), and its elements indexed by them.
                   if (declared && !declared->unconstrained
                       && !declared->executable_width
                       && declaration->vhdl->form
                           == semantic::vhdl::DeclarationForm::variable
                       && hir_vhdl_shaped_profile(*declaration->vhdl->subtype)) {
                       return init_failed(__LINE__);
                   }
                   return !binding || !declared || declared->unconstrained
                       || !declared->executable_width
                       || *declared->executable_width != binding->width;
               }()) {
            const auto contextual_width = hir_expression_width(
                *declaration->vhdl->initializer, hir_process_scope_);
            const auto contextual_domain = hir_expression_domain(
                *declaration->vhdl->initializer, hir_process_scope_);
            if (contextual_width && *contextual_width != 0U
                && contextual_domain
                && *contextual_domain
                    != frontend::ValueDomain::Unknown) {
                HirRuntimeBinding contextual;
                contextual.declaration = declaration_id;
                contextual.kind = HirRuntimeBindingKind::local;
                contextual.name = declaration->vhdl->name;
                contextual.width = *contextual_width;
                contextual.domain = *contextual_domain;
                contextual.signed_value = hir_expression_signed(
                    *declaration->vhdl->initializer);
                binding = std::move(contextual);
            }
        }
        // A constant whose subtype leaves index ranges open has the shape
        // of its initial value (IEEE 1076-2008 6.4.2.2), as has a variable
        // of a generic or 'SUBTYPE array type that the initial value
        // constrains (6.4.2.4, 16.2). A computed vector
        // of one-bit elements is held whole; literals, aggregates and other
        // composites keep their composite storage.
        const auto initial_value = declaration->vhdl != nullptr
                && declaration->vhdl->initializer
            ? specialized_hir_unit_->find_expression(
                  *declaration->vhdl->initializer)
            : std::nullopt;
        if ((!binding || binding->kind != HirRuntimeBindingKind::local)
            && declaration->vhdl != nullptr
            && (declaration->vhdl->form
                    == semantic::vhdl::DeclarationForm::constant
                || declaration->vhdl->form
                    == semantic::vhdl::DeclarationForm::variable)
            && declaration->vhdl->subtype
            // An object of O'SUBTYPE (16.2.2) has O's index ranges, with
            // or without an initial value (hir_vhdl_object_facts).
            && (declaration->vhdl->subtype->object_subtype_prefix
                || (initial_value && initial_value->vhdl != nullptr
                    && initial_value->vhdl->kind
                        != semantic::vhdl::ExpressionKind::aggregate
                    && initial_value->vhdl->kind
                        != semantic::vhdl::ExpressionKind::string_literal))) {
            const auto shape = hir_vhdl_object_shape(
                declaration_id, declaration->vhdl->scope);
            auto completed = hir_effective_vhdl_subtype(
                *declaration->vhdl->subtype);
            const auto* range = shape && shape->ranges.size() == 1U
                    && shape->ranges.front()
                ? &*shape->ranges.front()
                : nullptr;
            const auto length = range != nullptr
                    && (range->descending ? range->left >= range->right
                                          : range->left <= range->right)
                ? support::index_distance(range->left, range->right) + 1U
                : 0U;
            // Bounded index ranges over an element of open bounds are
            // completed from the value too (5.3.2.2).
            if (shape && length != 0U && shape->complete() && completed
                && (completed->unconstrained
                    || !vhdl_subtype_width(*completed))) {
                apply_hir_vhdl_shape(
                    *completed, *shape, declaration->vhdl->scope);
                // Each element occupies the same number of bits.
                auto width = vhdl_subtype_width(*completed);
                if (width && *width % length != 0U) {
                    width.reset();
                }
                const auto domain = initial_value
                    ? hir_expression_domain(
                          *declaration->vhdl->initializer, hir_process_scope_)
                    : std::optional { vhdl_value_domain(completed->domain) };
                if (width && *width != 0U && domain
                    && *domain != frontend::ValueDomain::Unknown) {
                    HirRuntimeBinding local;
                    local.declaration = declaration_id;
                    local.kind = HirRuntimeBindingKind::local;
                    local.name = declaration->vhdl->name;
                    local.width = *width;
                    local.domain = *domain;
                    local.signed_value = initial_value
                        ? hir_expression_signed(*declaration->vhdl->initializer)
                        : completed->signed_value;
                    binding = std::move(local);
                }
            }
        }
        // A scalar constant whose value does not fold keeps the value it had
        // when its declaration was elaborated (IEEE 1076-2008 6.4.2.2,
        // 14.4.2.5; hir_vhdl_elaborated_constant): a local of its declared
        // subtype, which its readers then read.
        if ((!binding || binding->kind != HirRuntimeBindingKind::local)
            && declaration->vhdl != nullptr
            && declaration->vhdl->form
                == semantic::vhdl::DeclarationForm::constant
            && declaration->vhdl->subtype
            && hir_vhdl_elaborated_constant(*declaration->vhdl)) {
            const auto declared = hir_effective_vhdl_subtype(
                *declaration->vhdl->subtype);
            // A scalar subtype: an unconstrained array type (`bit_vector`)
            // has no index constraint either, and takes its bounds from the
            // value (5.3.2.2).
            const auto width = declared && !declared->unconstrained
                    && !declared->has_unspecified_parts()
                    && std::ranges::none_of(declared->constraints,
                        [](const semantic::vhdl::RangeConstraint& range) {
                            return range.kind
                                == semantic::vhdl::RangeKind::array_index;
                        })
                ? vhdl_subtype_width(*declared)
                : std::nullopt;
            const auto domain = declared
                ? vhdl_value_domain(declared->domain)
                : frontend::ValueDomain::Unknown;
            if (width && *width != 0U && *width <= 64U
                && domain != frontend::ValueDomain::Unknown) {
                HirRuntimeBinding local;
                local.declaration = declaration_id;
                local.kind = HirRuntimeBindingKind::local;
                local.name = declaration->vhdl->name;
                local.width = *width;
                local.domain = domain;
                local.signed_value = declared->signed_value;
                binding = std::move(local);
            }
        }
        // A global constant computed at run time is elaborated as a local
        // of its first reader (materialize_hir_vhdl_global_constant).
        if (materializing_hir_vhdl_global_constant_
            && (!binding || binding->kind != HirRuntimeBindingKind::local)
            && declaration->vhdl != nullptr
            && declaration->vhdl->form
                == semantic::vhdl::DeclarationForm::file) {
            HirRuntimeBinding local;
            local.declaration = declaration_id;
            local.kind = HirRuntimeBindingKind::local;
            local.name = declaration->vhdl->name;
            local.width = 32U;
            local.domain = frontend::ValueDomain::Bit2;
            binding = std::move(local);
        }
        if (materializing_hir_vhdl_global_constant_
            && (!binding || binding->kind != HirRuntimeBindingKind::local)
            && declaration->vhdl != nullptr && declaration->vhdl->subtype) {
            const auto declared = hir_effective_vhdl_subtype(
                *declaration->vhdl->subtype);
            if (declared && declared->executable_width
                && *declared->executable_width != 0U) {
                HirRuntimeBinding local;
                local.declaration = declaration_id;
                local.kind = HirRuntimeBindingKind::local;
                local.name = declaration->vhdl->name;
                local.width = *declared->executable_width;
                local.domain = vhdl_value_domain(declared->domain);
                local.signed_value = declared->signed_value;
                binding = std::move(local);
            }
        }
        if ((!binding || binding->kind != HirRuntimeBindingKind::local)
            && declaration->vhdl != nullptr
            && lower_hir_vhdl_shaped_declaration(declaration_id)) {
            continue;
        }
        if (!binding || binding->kind != HirRuntimeBindingKind::local) {
            if (declaration->vhdl != nullptr) {
                report(
                    "FSIM-ELAB-HIR-001",
                    "compiled VHDL HIR local '"
                        + declaration->vhdl->name
                        + "' has no process-local runtime binding",
                    hir_source_span(declaration->vhdl->source));
            } else if (declaration->systemverilog != nullptr) {
                report(
                    "FSIM-ELAB-HIR-001",
                    "compiled SystemVerilog HIR local '"
                        + declaration->systemverilog->name
                        + "' has no process-local runtime binding",
                    hir_source_span(declaration->systemverilog->source));
            }
            return init_failed(__LINE__);
        }
        std::string type_name;
        support::SystemVerilogBuiltinType builtin_type {
            support::SystemVerilogBuiltinType::none };
        semantic::SourceSpanId source;
        std::optional<semantic::ExpressionId> initializer;
        std::optional<semantic::ExpressionId> file_open_kind;
        std::vector<std::string> enumeration_literals;
        std::optional<semantic::vhdl::SubtypeIndication>
            vhdl_effective_subtype;
        std::optional<semantic::vhdl::SubtypeIndication>
            vhdl_initializer_subtype;
        bool vhdl_file { };
        // (A SystemVerilog declaration's, or a VHDL one's without a subtype.)
        HirVhdlImplicitDefault implicit_default { std::nullopt,
            default_hir_value(binding->width, binding->domain, binding->integer_range) };
        if (declaration->systemverilog != nullptr) {
            const auto& input = *declaration->systemverilog;
            source = input.source;
            initializer = input.initializer;
            if (input.type) {
                type_name = input.type->target.spelling;
                builtin_type = input.type->builtin;
            }
        } else {
            const auto& input = *declaration->vhdl;
            source = input.source;
            initializer = input.initializer;
            file_open_kind = input.file_open_kind;
            vhdl_file = input.form
                    == semantic::vhdl::DeclarationForm::file
                || input.object_class == semantic::vhdl::ObjectClass::file;
            if (input.subtype) {
                type_name = input.subtype->type_mark.spelling;
                const auto effective = hir_effective_vhdl_subtype(
                    *input.subtype);
                vhdl_effective_subtype = effective;
                if (input.initializer) {
                    vhdl_initializer_subtype = effective;
                }
                implicit_default = hir_vhdl_implicit_default(
                    *declaration, *binding, &enumeration_literals);
            }
        }
        const auto existing = hir_local_registers_.find(
            declaration_id.value());
        const bool first_initialization
            = existing == hir_local_registers_.end();
        const auto destination = first_initialization
            ? allocate_register(binding->width, binding->domain)
            : existing->second;
        const bool retained_static
            = hir_retained_static_local(*declaration, first_initialization);
        locals_.insert_or_assign(binding->name, destination);
        if (first_initialization) {
            hir_local_registers_.emplace(
                declaration_id.value(), destination);
        }
        if (!retained_static && binding->width != 0U
            && implicit_default.captured) {
            auto initial = *implicit_default.captured;
            if (register_domain(initial) != binding->domain
                && !(is_two_state_domain(register_domain(initial))
                    && is_two_state_domain(binding->domain))) {
                return init_failed(__LINE__);
            }
            if (register_width(initial) != binding->width) {
                initial = resize_register(initial, binding->width, true);
            }
            process_.operations.emplace_back(CopyRegister {
                destination, initial });
        } else if (!retained_static && binding->width != 0U) {
            process_.operations.emplace_back(LoadConstant {
                destination, implicit_default.value });
        }
        // Each activation of an automatic event declaration creates its
        // own event (IEEE 1800-2017 15.5, 6.21).
        if (!retained_static && !initializer
            && declaration->systemverilog != nullptr
            && declaration->systemverilog->type
            && hir_type_is_event(*declaration->systemverilog->type,
                declaration->systemverilog->scope)
            && binding->width == 64U) {
            process_.operations.emplace_back(DynamicEvent {
                DynamicEventOperation::create, destination, 0U, false });
        }
        if (vhdl_file && initializer && !retained_static) {
            const auto path = lower_hir_string_expression(*initializer);
            const auto kind = file_open_kind
                ? specialized_hir_unit_->find_expression(*file_open_kind)
                : std::nullopt;
            // The open kind is a static value of FILE_OPEN_KIND (IEEE
            // 1076-2019 6.4.2.5): its position, whatever expression yields it.
            const auto kind_position = file_open_kind
                ? hir_constant_integer(*file_open_kind)
                : std::optional<std::int64_t> { 0 };
            const auto mode_text = !kind_position
                ? std::string_view { }
                : *kind_position == 0 ? std::string_view { "r" }
                : *kind_position == 1 ? std::string_view { "w" }
                : *kind_position == 2 ? std::string_view { "a" }
                                      : std::string_view { };
            if (!path || mode_text.empty()) {
                const auto diagnostic_source = kind && kind->vhdl != nullptr
                    ? kind->vhdl->source
                    : source;
                report("FSIM-ELAB-VHFILE-004",
                    "VHDL file open kind must be read_mode, write_mode, "
                    "or append_mode",
                    hir_source_span(diagnostic_source));
                return init_failed(__LINE__);
            }
            // A file opened for writing on STD_OUTPUT is the host standard
            // output (IEEE 1076-2008 16.4), which its file operations write
            // (hir_vhdl_standard_output_file): no host file of that name is
            // created, and the object holds no other file's handle.
            // A file opened for reading on STD_INPUT is the host standard
            // input (16.4): the object holds the runtime's standard input
            // descriptor, and no host file of that name is opened.
            // (The runtime's preopened STDIN descriptor, 32'h8000_0000,
            // IEEE 1800-2023 21.3.1.)
            if (mode_text == "r"
                && hir_vhdl_standard_input_logical_name(*initializer)) {
                process_.operations.emplace_back(LoadConstant { destination,
                    unsigned_value(UINT32_C(0x80000000), 32U) });
            } else if (mode_text == "r"
                || !hir_vhdl_standard_output_logical_name(*initializer)) {
                const auto mode = allocate_string_register();
                process_.operations.emplace_back(LoadStringConstant {
                    mode, std::string { mode_text } });
                process_.operations.emplace_back(FileOpen {
                    destination, *path, mode, std::nullopt, true });
            }
        } else if (initializer && !retained_static
            && binding->width != 0U) {
            const auto initializer_expression
                = specialized_hir_unit_->find_expression(*initializer);
            const auto vhdl_access_allocator
                = declaration->vhdl != nullptr
                && declaration->vhdl->subtype
                && initializer_expression
                && initializer_expression->vhdl != nullptr
                && initializer_expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::call
                && (initializer_expression->vhdl->marker
                        == support::ExpressionMarker::vhdl_new
                    || initializer_expression->vhdl->marker
                        == support::ExpressionMarker::vhdl_new_qualified);
            const auto vhdl_aggregate
                = declaration->vhdl != nullptr
                && declaration->vhdl->subtype
                && initializer_expression
                && initializer_expression->vhdl != nullptr
                && initializer_expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::aggregate;
            const auto synchronization
                = declaration->systemverilog != nullptr
                    && declaration->systemverilog->type
                    && initializer_expression
                    && initializer_expression->systemverilog != nullptr
                    && initializer_expression->systemverilog->kind
                        == semantic::sv::ExpressionKind::call
                    && initializer_expression->systemverilog->marker
                        == support::ExpressionMarker::sv_sync_new
                ? lower_hir_synchronization_expression(
                      *initializer,
                      binding->width,
                      &*declaration->systemverilog->type)
                : HirSynchronizationAttempt { };
            auto initial = synchronization.handled
                ? synchronization.value
                : vhdl_aggregate
                ? lower_hir_vhdl_aggregate(
                      *initializer,
                      binding->width,
                      vhdl_initializer_subtype
                          ? &*vhdl_initializer_subtype
                          : &*declaration->vhdl->subtype)
                : vhdl_access_allocator
                ? lower_hir_vhdl_access_expression(
                      *initializer, binding->width,
                      &*declaration->vhdl->subtype)
                : [&]() -> std::optional<RegisterId> {
                      // A real initializer of an integral local, or an
                      // integral one of a real local, converts as an
                      // assignment does (IEEE 1800-2023 6.12.2, 10.5).
                      if (declaration->systemverilog != nullptr
                          && declaration->systemverilog->type) {
                          const auto target_scalar
                              = hir_declared_type_scalar_kind(
                                  *declaration->systemverilog->type,
                                  declaration->systemverilog->scope);
                          if (frontend::is_real_scalar_kind(target_scalar)
                              != frontend::is_real_scalar_kind(
                                  hir_systemverilog_scalar_kind(
                                      *initializer))) {
                              return lower_hir_scalar_converted_value(
                                  *initializer, binding->width,
                                  target_scalar);
                          }
                      }
                      // `C#(7) h = new` allocates the declaration's class
                      // specialization (IEEE 1800-2017 8.25).
                      const auto saved_target = std::exchange(
                          hir_allocation_target_,
                          std::optional { declaration_id });
                      auto value = lower_hir_expression(*initializer,
                          binding->width,
                          frontend::SystemVerilogScalarKind::None,
                          !enumeration_literals.empty()
                                  && vhdl_initializer_subtype
                              ? &*vhdl_initializer_subtype
                              : nullptr);
                      hir_allocation_target_ = saved_target;
                      return value;
                  }();
            if (!initial) {
                if (declaration->vhdl != nullptr) {
                    report(
                        "FSIM-ELAB-HIR-001",
                        "compiled VHDL HIR initializer for local '"
                            + declaration->vhdl->name
                            + "' could not be lowered",
                        hir_source_span(declaration->vhdl->source));
                }
                return init_failed(__LINE__);
            }
            const bool call_length_checked = declaration->vhdl != nullptr
                && emit_hir_vhdl_call_length_check(*initializer,
                    binding->width, hir_source_span(declaration->vhdl->source));
            // The initial value of a VHDL array object has the object's
            // length (IEEE 1076-2008 14.4.2.5, 10.6.2.1), never the IEEE
            // 1800 11.8.2 resize: a static length is an elaboration error;
            // a formal's in a derived parameter unit (9.4.3) and a call
            // result's fail when the declaration is elaborated at run time.
            const auto vhdl_array_subtype
                = [&](const semantic::vhdl::SubtypeIndication& subtype) {
                using Builtin = semantic::vhdl::BuiltinTypeIdentity;
                using Provided = semantic::vhdl::ProvidedType;
                if (semantic::vhdl::is_standard_array_builtin(subtype.builtin_type)
                    || subtype.builtin_type
                        == Builtin::ieee_std_logic_1164_std_logic_vector
                    || subtype.builtin_type
                        == Builtin::ieee_std_logic_1164_std_ulogic_vector) {
                    return true;
                }
                switch (subtype.provided_type) {
                case Provided::string: case Provided::bit_vector:
                case Provided::boolean_vector: case Provided::integer_vector:
                case Provided::real_vector: case Provided::time_vector:
                case Provided::std_ulogic_vector: case Provided::std_logic_vector:
                case Provided::numeric_std_unsigned:
                case Provided::numeric_std_signed:
                case Provided::numeric_bit_unsigned:
                case Provided::numeric_bit_signed:
                case Provided::std_logic_arith_unsigned:
                case Provided::std_logic_arith_signed:
                case Provided::sfixed: case Provided::ufixed:
                case Provided::ieee_float:
                    return true;
                default:
                    break;
                }
                const auto* definition = semantic::vhdl_base_type_definition(
                    *specialized_hir_unit_, subtype.type_mark.target);
                return definition != nullptr
                    && definition->form == semantic::vhdl::TypeForm::array;
            };
            // A value whose length is static by itself: a string or
            // bit-string literal, or the name of an object (9.4); the
            // register width of another value is no length, its own length
            // (hir_expression_width) is.
            const auto static_length_value
                = [&](const semantic::ExpressionId id) {
                auto expression = specialized_hir_unit_->find_expression(id);
                while (expression && expression->vhdl != nullptr
                    && expression->vhdl->kind == semantic::vhdl::ExpressionKind::call
                    && expression->vhdl->marker
                        == support::ExpressionMarker::vhdl_qualified
                    && expression->vhdl->operands.size() == 1U) {
                    expression = specialized_hir_unit_->find_expression(
                        expression->vhdl->operands.front());
                }
                if (!expression || expression->vhdl == nullptr) {
                    return init_failed(__LINE__);
                }
                if (expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::string_literal) {
                    return true;
                }
                // A predefined operation, a type conversion or a slice has the
                // length of its operands or bounds (IEEE 1076-2008 9.2, 9.3.6, 8.5).
                if (expression->vhdl->interpretation
                        == semantic::vhdl::Interpretation::operation
                    || expression->vhdl->interpretation
                        == semantic::vhdl::Interpretation::conversion
                    || expression->vhdl->interpretation
                        == semantic::vhdl::Interpretation::slice
                    || expression->vhdl->builtin_operator
                        != semantic::vhdl::BuiltinOperatorIdentity::none
                    // An operation STD.STANDARD declares for a predefined type
                    // (16.3, 9.2.2), e.g. "and" of BIT_VECTOR.
                    || expression->vhdl->resolved_standard
                        != support::StandardDeclaration::none) {
                    return true;
                }
                if (expression->vhdl->kind != semantic::vhdl::ExpressionKind::name
                    || !expression->vhdl->referenced_name
                    || !expression->vhdl->referenced_name->selected) {
                    return init_failed(__LINE__);
                }
                const auto declaration = specialized_hir_unit_->find_declaration(
                    *expression->vhdl->referenced_name->selected);
                return declaration && declaration->vhdl != nullptr
                    && semantic::vhdl::is_value_object_form(declaration->vhdl->form);
            };
            // The value's own length decides, also where the value was
            // lowered at the object's width (a predefined operation).
            const bool array_object = declaration->vhdl != nullptr
                && declaration->vhdl->subtype
                && vhdl_array_subtype(vhdl_effective_subtype
                        ? *vhdl_effective_subtype
                        : *declaration->vhdl->subtype);
            const auto initializer_length = array_object
                ? hir_expression_width(*initializer, hir_process_scope_,
                      vhdl_effective_subtype ? &*vhdl_effective_subtype
                                             : &*declaration->vhdl->subtype)
                : std::nullopt;
            const bool initializer_static_value = array_object
                && static_length_value(*initializer);
            const bool register_differs
                = register_width(*initial) != binding->width;
            // As many scalar elements, but of other lengths (9.3.6).
            const bool misshaped = array_object
                && hir_vhdl_value_misshaped(*initializer,
                    *declaration->vhdl->subtype, declaration->vhdl->scope);
            if (array_object
                && (misshaped || (call_length_checked && register_differs)
                    || (initializer_length
                            ? *initializer_length != binding->width
                                && (initializer_static_value
                                    || register_differs)
                            : initializer_static_value
                                && register_differs))) {
                const bool static_lengths
                    = hir_vhdl_parameter_root_unit() == specialized_hir_unit_;
                if (elaboration_detail::trace_lowering_failures()) {
                    std::cerr << "[fsim-hir-lower] vhdl-initializer-length "
                                 "object="
                              << binding->width
                              << " value=" << register_width(*initial)
                              << " static=" << static_lengths
                              << " call-checked=" << call_length_checked
                              << '\n';
                }
                if (!call_length_checked && static_lengths) {
                    report("FSIM-ELAB-VHINIT-002",
                        "the initial value of VHDL object '"
                            + declaration->vhdl->name
                            + "' does not have the length of the object's "
                              "subtype",
                        hir_source_span(declaration->vhdl->source));
                    return init_failed(__LINE__);
                }
                if (!call_length_checked) {
                    process_.operations.emplace_back(Report {
                        "VHDL array length does not match its target's length",
                        runtime::simir::AssertionSeverity::failure,
                        runtime_source_location(
                            hir_source_span(declaration->vhdl->source)),
                        runtime::simir::RunTimeCheck::length,
                    });
                    process_.operations.emplace_back(Halt { false });
                }
                initial = load_constant(
                    PackedLogic4(binding->width, runtime::Logic4::zero),
                    binding->domain);
            }
            if (register_width(*initial) != binding->width) {
                initial = resize_register(
                    *initial, binding->width, binding->signed_value);
            }
            // An integer or two-state enumeration (positions) subtype.
            if ((binding->domain == frontend::ValueDomain::Integer
                    || binding->domain == frontend::ValueDomain::Bit2
                    || binding->domain == frontend::ValueDomain::Boolean)
                && binding->integer_range) {
                process_.operations.emplace_back(IntegerCheck {
                    *initial,
                    std::min(binding->integer_range->left,
                        binding->integer_range->right),
                    std::max(binding->integer_range->left,
                        binding->integer_range->right),
                });
            }
            if (binding->logic9_range && register_width(*initial) == 1U
                && register_domain(*initial) == frontend::ValueDomain::Logic9) {
                emit_hir_vhdl_logic9_check(*initial, *binding->logic9_range,
                    runtime_source_location(
                        hir_source_span(declaration->vhdl->source)));
            }
            // The initial value of an object of an access subtype belongs
            // to the subtype (IEEE 1076-2008 5.4.1, 6.4.2.3).
            if (vhdl_access_allocator || (declaration->vhdl != nullptr
                    && declaration->vhdl->subtype
                    && hir_vhdl_access_type_definition(
                           *declaration->vhdl->subtype) != nullptr)) {
                emit_hir_vhdl_access_subtype_check(
                    *declaration->vhdl->subtype, *initial,
                    hir_source_span(declaration->vhdl->source));
            }
            process_.operations.emplace_back(
                CopyRegister { destination, *initial });
        }
        const auto span = hir_source_span(source);
        const auto& scopes
            = specialized_hir_unit_->design().semantics.scopes();
        const auto declaration_scope
            = declaration->systemverilog != nullptr
            ? declaration->systemverilog->scope
            : declaration->vhdl->scope;
        const bool loop_control = declaration_scope.valid()
            && declaration_scope.value() < scopes.size()
            && scopes[declaration_scope.value()].role
                == semantic::ScopeRole::loop_parameters;
        runtime::simir::DebugFrameLocal local_frame;
        auto name = debug_name(declaration_id, binding->name, local_frame);
        // A declaration initialized again in the same named scopes (a fork's
        // block item in a loop) keeps one debug local; each call of a
        // callable has its own.
        const bool first_debug_name = active_hir_callable_
            || debug_local_occurrences_
                   .emplace(declaration_id.value(), debug_scope_path(declaration_id))
                   .second;
        if (!active_hir_callable_) {
            debug_local_names_.emplace(name);
        }
        // The parameter of a `for` loop and a local of a VHDL function are no
        // debug locals; a running call's frame reads them from the
        // frame-local table (IEEE 1076-2019 14.6 a, b).
        if (first_initialization && active_hir_callable_
            && declaration->vhdl != nullptr
            && (loop_control
                || hir_callable_frames_[*active_hir_callable_]
                       .debug_name.empty())) {
            add_hir_frame_local(*active_hir_callable_, declaration_id,
                binding->name, type_name, destination, source);
        }
        if (first_initialization && !active_hir_callable_ && loop_control
            && declaration->vhdl != nullptr) {
            add_hir_process_loop_parameter(declaration_id, binding->name,
                type_name, destination, source);
        }
        if (first_initialization && !loop_control && first_debug_name) {
            if (active_hir_callable_) {
                bind_hir_frame_local(*active_hir_callable_, declaration_id,
                    false, process_.debug_locals.size());
            }
            process_.debug_locals.push_back(DebugLocal {
                std::move(name),
                std::move(type_name),
                destination,
                binding->width,
                runtime_source_location(span),
                binding->integer_range
                    ? std::optional { std::min(
                          binding->integer_range->left,
                          binding->integer_range->right) }
                    : std::nullopt,
                binding->integer_range
                    ? std::optional { std::max(
                          binding->integer_range->left,
                          binding->integer_range->right) }
                    : std::nullopt,
                value_kind(binding->domain),
                std::move(enumeration_literals),
                frontend::SystemVerilogScalarKind::None,
                runtime::simir::DebugLocalStorage::packed,
                builtin_type,
                runtime::simir::DebugLocalRole::variable,
                std::move(local_frame),
                debug_scope_path(declaration_id),
                std::string { binding->name },
            });
        }
    }
    return true;
}

void Lowerer::load_hir_formal_default(const semantic::DeclarationId formal,
    const HirRuntimeBinding& binding, const RegisterId destination)
{
    const auto declaration = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_declaration(formal)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr
        || declaration->vhdl->direction != semantic::vhdl::Direction::output
        || !declaration->vhdl->subtype || binding.width == 0U) {
        process_.operations.emplace_back(LoadConstant {
            destination, callable_default_value(binding.width, binding.domain) });
        return;
    }
    // A scalar passes by copy (IEEE 1076-2008 4.2.2.1): the formal starts at
    // its subtype's leftmost value, copied back if the body assigns
    // nothing. (A composite may pass by reference; its copy starts at its
    // subelements' defaults too.)
    const auto initial = hir_vhdl_implicit_default(*declaration, binding);
    if (initial.captured
        && (register_domain(*initial.captured) == binding.domain
            || (is_two_state_domain(register_domain(*initial.captured))
                && is_two_state_domain(binding.domain)))) {
        auto value = *initial.captured;
        if (register_width(value) != binding.width) {
            value = resize_register(value, binding.width, true);
        }
        process_.operations.emplace_back(CopyRegister { destination, value });
        return;
    }
    process_.operations.emplace_back(LoadConstant { destination, initial.value });
}

RegisterId Lowerer::hir_vhdl_captured_enumeration_left(
    const HirVhdlCapturedScalarRange& captured, const std::size_t width,
    const frontend::ValueDomain domain)
{
    const auto value = allocate_register(width, domain);
    process_.operations.emplace_back(
        CopyRegister { value, resize_register(captured.left, width, false) });
    return value;
}

RegisterId Lowerer::load_hir_vhdl_shaped_element_default(
    const HirVhdlShapedProfile& profile)
{
    if (const auto captured = hir_vhdl_captured_composite_default(
            profile.element_subtype, profile.element_width,
            profile.element_domain, profile.element_default, 1U)) {
        return *captured;
    }
    return load_constant(profile.element_default, profile.element_domain);
}

void Lowerer::emit_hir_vhdl_captured_enumeration_check(
    const HirVhdlCapturedScalarRange& captured, const RegisterId value,
    const std::string_view object, const frontend::SourceSpan& span)
{
    const auto position = discrete_position_register(value);
    if (!position) {
        return;
    }
    const auto above = allocate_register(1U, frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(Binary { BinaryOperator::greater_equal_signed,
        above, *position, captured.descending ? captured.right : captured.left });
    const auto below = allocate_register(1U, frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(Binary { BinaryOperator::less_equal_signed,
        below, *position, captured.descending ? captured.left : captured.right });
    const auto inside = allocate_register(1U, frontend::ValueDomain::Logic4);
    process_.operations.emplace_back(
        Binary { BinaryOperator::bit_and, inside, above, below });
    const auto branch = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(
        Branch { inside, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto failure = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Report {
        "value outside of the enumeration subtype range of " + std::string { object },
        runtime::simir::AssertionSeverity::failure, runtime_source_location(span),
        runtime::simir::RunTimeCheck::value_range });
    process_.operations.emplace_back(Halt { false });
    process_.operations[branch] = Branch { inside,
        static_cast<InstructionIndex>(process_.operations.size()), failure,
        UnknownBranchPolicy::when_false };
}

std::optional<RegisterId> Lowerer::hir_vhdl_captured_composite_default(
    const semantic::vhdl::SubtypeIndication& declared, const std::size_t width,
    const frontend::ValueDomain domain,
    const std::optional<PackedLogic4>& static_default, const std::size_t depth)
{
    if (width == 0U || depth > 64U || hir_vhdl_captured_scalar_ranges_.size() == 0U
        || specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto effective = hir_effective_vhdl_subtype(declared);
    const auto& subtype = effective ? *effective : declared;
    const auto* definition = semantic::vhdl_base_type_definition(
        *specialized_hir_unit_, subtype.type_mark.target);
    const bool record = definition != nullptr
        && definition->form == semantic::vhdl::TypeForm::record;
    const bool array = definition != nullptr
        && definition->form == semantic::vhdl::TypeForm::array
        && definition->element_subtype;
    if (!record && !array) {
        // A scalar subelement: its captured left bound, if its range was
        // captured (an INTEGER or REAL range, as for a scalar object).
        if (depth == 0U) {
            return std::nullopt;
        }
        const bool real = width == 64U && hir_vhdl_subtype_is_real(subtype);
        const bool enumeration = !real
            && (subtype.domain == semantic::vhdl::ValueDomain::bit2
                || subtype.domain == semantic::vhdl::ValueDomain::boolean);
        if (!real && !enumeration
            && subtype.domain != semantic::vhdl::ValueDomain::integer) {
            return std::nullopt;
        }
        for (const auto& constraint : subtype.constraints) {
            if ((constraint.kind != semantic::vhdl::RangeKind::integer
                    && constraint.kind != semantic::vhdl::RangeKind::discrete)
                || !constraint.source.valid()) {
                continue;
            }
            const auto* captured = hir_vhdl_captured_scalar_range(constraint.source);
            if (captured == nullptr || captured->real != real
                || captured->enumeration != enumeration) {
                continue;
            }
            if (enumeration) {
                return hir_vhdl_captured_enumeration_left(*captured, width,
                    vhdl_value_domain(subtype.domain));
            }
            auto left = captured->left;
            if (register_width(left) != width) {
                left = resize_register(left, width, true);
            }
            return left;
        }
        return std::nullopt;
    }
    // The parts with a captured left bound, at their offsets (leftmost
    // element in the high bits, as hir_vhdl_default_value lays them out).
    std::vector<std::pair<std::size_t, RegisterId>> parts;
    // A subelement whose own default does not fold starts at zero here
    // unless its range was captured.
    PackedLogic4 base = static_default ? *static_default : PackedLogic4 { width, Logic4::zero };
    if (record) {
        auto offset = width;
        for (const auto& element : definition->record_elements) {
            auto element_subtype = semantic::vhdl::constrained_element_subtype(
                subtype, element);
            const auto declared_element = element_subtype;
            if (auto resolved = hir_effective_vhdl_subtype(element_subtype)) {
                element_subtype = std::move(*resolved);
            }
            const auto element_width = vhdl_subtype_width(element_subtype);
            if (!element_width || *element_width > offset) {
                return std::nullopt;
            }
            offset -= *element_width;
            if (*element_width == 0U) {
                continue;
            }
            if (!static_default) {
                if (const auto own = support::with_stack([&] {
                        return hir_vhdl_default_value(
                            declared_element, *element_width, depth + 1U, true); });
                    own && own->width() >= *element_width) {
                    base.insert_bits(own->width() == *element_width
                            ? *own
                            : own->extract_bits(0U, *element_width),
                        offset);
                }
            }
            const std::optional<PackedLogic4> part_default
                = base.extract_bits(offset, *element_width);
            if (const auto part = support::with_stack([&] {
                    return hir_vhdl_captured_composite_default(declared_element,
                        *element_width, domain, part_default, depth + 1U); })) {
                parts.emplace_back(offset, *part);
            }
        }
    } else {
        auto element_subtype = semantic::vhdl::constrained_element_subtype(
            subtype, "", *definition->element_subtype);
        if (auto resolved = hir_effective_vhdl_subtype(element_subtype)) {
            element_subtype = std::move(*resolved);
        }
        const auto element_width = vhdl_subtype_width(element_subtype);
        if (!element_width || *element_width == 0U || width % *element_width != 0U) {
            return std::nullopt;
        }
        const std::optional<PackedLogic4> element_default = static_default
            ? std::optional { static_default->extract_bits(0U, *element_width) }
            : hir_vhdl_default_value(element_subtype, *element_width, depth + 1U, true);
        const auto element = support::with_stack([&] {
            return hir_vhdl_captured_composite_default(element_subtype, *element_width,
                domain, element_default, depth + 1U); });
        if (!element) {
            return std::nullopt;
        }
        // Every element starts at the same value: doubling runs.
        auto run = *element;
        auto run_width = *element_width;
        std::optional<RegisterId> whole;
        std::size_t whole_width { };
        for (auto remaining = width / *element_width;;) {
            if ((remaining & 1U) != 0U) {
                if (!whole) {
                    whole = run;
                    whole_width = run_width;
                } else {
                    const auto joined = allocate_register(whole_width + run_width,
                        register_domain(*whole));
                    process_.operations.emplace_back(Concatenate { joined,
                        { *whole, run }, static_cast<std::uint32_t>(whole_width + run_width) });
                    whole = joined;
                    whole_width += run_width;
                }
            }
            remaining >>= 1U;
            if (remaining == 0U) {
                break;
            }
            const auto doubled = allocate_register(run_width * 2U, register_domain(run));
            process_.operations.emplace_back(Concatenate { doubled, { run, run },
                static_cast<std::uint32_t>(run_width * 2U) });
            run = doubled;
            run_width *= 2U;
        }
        parts.emplace_back(0U, *whole);
    }
    if (parts.empty()) {
        return std::nullopt;
    }
    const auto result = allocate_register(width, domain);
    process_.operations.emplace_back(LoadConstant { result, base });
    for (const auto& [offset, part] : parts) {
        process_.operations.emplace_back(Insert { result, result, part,
            static_cast<std::uint32_t>(offset) });
    }
    return result;
}

Lowerer::HirVhdlImplicitDefault Lowerer::hir_vhdl_implicit_default(
    const semantic::CompiledDeclarationView& declaration,
    const HirRuntimeBinding& binding,
    std::vector<std::string>* const literals)
{
    HirVhdlImplicitDefault result;
    std::vector<std::string> enumeration_literals;
    std::optional<std::int64_t> vhdl_enumeration_default;
    std::optional<semantic::vhdl::SubtypeIndication> vhdl_effective_subtype;
    const auto& input = *declaration.vhdl;
    const auto initializer = input.initializer;
    const bool vhdl_file = input.form == semantic::vhdl::DeclarationForm::file
        || input.object_class == semantic::vhdl::ObjectClass::file;
    if (input.subtype) {
        const auto effective = hir_effective_vhdl_subtype(*input.subtype);
        vhdl_effective_subtype = effective;
        auto type_id = effective
                && effective->type_mark.target.valid()
            ? effective->type_mark.target
            : input.subtype->type_mark.target;
        std::unordered_set<std::uint32_t> visited;
        while (type_id.valid()
            && visited.insert(type_id.value()).second) {
            const auto type
                = specialized_hir_unit_->find_type(type_id);
            if (!type || type->vhdl == nullptr) {
                break;
            }
            // STD_ULOGIC values are Logic9, not enumeration
            // ordinals: their default ('U', or a subtype's left
            // bound) is the Logic9 default (IEEE 1076-2019 16.7).
            if (semantic::vhdl_native_logic9(
                    *specialized_hir_unit_, type_id)) {
                break;
            }
            if (!type->vhdl->enumeration_literals.empty()) {
                enumeration_literals.reserve(
                    type->vhdl->enumeration_literals.size());
                for (const auto& literal :
                    type->vhdl->enumeration_literals) {
                    enumeration_literals.push_back(
                        literal.spelling);
                }
                vhdl_enumeration_default = 0;
                if (effective && !effective->constraints.empty()) {
                    const auto& constraint
                        = effective->constraints.front();
                    // A character or identifier literal bound
                    // (`range '0' to '1'`) names its position in
                    // the enumeration type (IEEE 1076-2008 5.2.2).
                    std::optional<std::int64_t> left;
                    if (constraint.left_expression) {
                        left = hir_resolver()
                                   .vhdl_enumeration_literal_ordinal(
                                       type_id,
                                       *constraint.left_expression);
                    }
                    if (!left) {
                        left = constraint.left;
                    }
                    if (!left && constraint.left_expression) {
                        left = specialized_hir_unit_
                                   ->evaluate_integral_expression(
                                       *constraint.left_expression);
                    }
                    if (left) {
                        vhdl_enumeration_default = *left;
                    }
                }
                break;
            }
            const auto type_declaration
                = specialized_hir_unit_->find_declaration(
                    type->vhdl->declaration);
            if (!type_declaration
                || type_declaration->vhdl == nullptr
                || !type_declaration->vhdl->subtype) {
                break;
            }
            // CHARACTER is an enumeration type whose literals are
            // the character literals, in code order (IEEE 1076-2008
            // 16.3): a subtype starts at its range's left bound.
            if (!type_declaration->vhdl->subtype->type_mark.target
                     .valid()
                && type_declaration->vhdl->subtype->provided_type
                    == semantic::vhdl::ProvidedType::character
                && effective && !effective->constraints.empty()) {
                const auto& constraint
                    = effective->constraints.front();
                const auto literal = constraint.left_expression
                    ? specialized_hir_unit_->find_expression(
                          *constraint.left_expression)
                    : std::nullopt;
                if (constraint.left) {
                    vhdl_enumeration_default = constraint.left;
                } else if (literal && literal->vhdl != nullptr
                    && literal->vhdl->kind
                        == semantic::vhdl::ExpressionKind::
                            logic_literal
                    && literal->vhdl->text.size() == 3U
                    && literal->vhdl->text.front() == '\'') {
                    vhdl_enumeration_default
                        = static_cast<unsigned char>(
                            literal->vhdl->text[1]);
                }
                break;
            }
            if (!type_declaration->vhdl->subtype->type_mark.target
                     .valid()) {
                break;
            }
            type_id = type_declaration->vhdl->subtype
                          ->type_mark.target;
        }
    }
    const auto vhdl_captured_scalar_default = [&]()
        -> std::optional<RegisterId> {
        // A variable, or an out variable formal (its implicit initial
        // value, IEEE 1076-2008 14.6 b) 5)): the formal's subtype range is
        // the one its declaration's elaboration captured in the caller's
        // activation (R57-P1).
        const bool out_formal = declaration.vhdl != nullptr
            && declaration.vhdl->direction == semantic::vhdl::Direction::output
            && declaration.vhdl->object_class != semantic::vhdl::ObjectClass::signal;
        if (declaration.vhdl == nullptr
            || (declaration.vhdl->form
                    != semantic::vhdl::DeclarationForm::variable
                && !out_formal)
            || !declaration.vhdl->subtype || initializer
            || !vhdl_effective_subtype) {
            return std::nullopt;
        }
        // An INTEGER subtype, or a REAL one (a 64-bit REAL value), whose
        // range its declaration's elaboration captured starts at its
        // left bound (6.4.2.3).
        const bool integer_local
            = binding.domain == frontend::ValueDomain::Integer
            && vhdl_effective_subtype->domain
                == semantic::vhdl::ValueDomain::integer;
        const bool real_local = binding.width == 64U
            && is_two_state_domain(binding.domain)
            && hir_vhdl_subtype_is_real(*vhdl_effective_subtype);
        const bool enumeration_local = !real_local
            && (vhdl_effective_subtype->domain == semantic::vhdl::ValueDomain::bit2
                || vhdl_effective_subtype->domain
                    == semantic::vhdl::ValueDomain::boolean);
        if (!integer_local && !real_local && !enumeration_local) {
            return std::nullopt;
        }
        for (const auto& constraint :
            vhdl_effective_subtype->constraints) {
            if ((constraint.kind
                    != semantic::vhdl::RangeKind::integer
                && constraint.kind
                    != semantic::vhdl::RangeKind::discrete)
                || !constraint.source.valid()) {
                continue;
            }
            const auto* captured
                = hir_vhdl_captured_scalar_range(constraint.source);
            if (captured != nullptr && captured->enumeration && enumeration_local) {
                return hir_vhdl_captured_enumeration_left(
                    *captured, binding.width, binding.domain);
            }
            if (captured != nullptr && !enumeration_local
                && captured->real == real_local) {
                return captured->left;
            }
        }
        return std::nullopt;
    }();
    // A STD_ULOGIC or CHARACTER subtype with a range starts at its left
    // bound, found along the subtype chain (X01 at 'X', IEEE 1076-2008
    // 6.4.2.3).
    const bool vhdl_bounded_scalar = binding.domain
            == frontend::ValueDomain::Logic9
        || (vhdl_effective_subtype
            && (vhdl_effective_subtype->provided_type
                    == semantic::vhdl::ProvidedType::character
                || (vhdl_effective_subtype->type_mark.target.valid()
                    && hir_vhdl_predefined_character_subtype(
                        *vhdl_effective_subtype,
                        declaration.vhdl != nullptr
                            ? declaration.vhdl->scope
                            : hir_process_scope_))));
    const auto vhdl_composite_default = declaration.vhdl != nullptr
            && declaration.vhdl->subtype && !initializer && !vhdl_file
        ? hir_vhdl_default_value(*declaration.vhdl->subtype,
              binding.width, 0U, vhdl_bounded_scalar)
        : std::nullopt;
    result.captured = vhdl_captured_scalar_default;
    if (vhdl_composite_default) {
        result.value = *vhdl_composite_default;
    } else if (vhdl_enumeration_default) {
        result.value = integer_value(*vhdl_enumeration_default, binding.width);
    } else {
        result.value = default_hir_value(binding.width, binding.domain, binding.integer_range);
    }
    // A composite with a subelement whose range was captured at run time
    // (an element of `subtype r is integer range lo to hi`, R57-P4).
    if (!result.captured && declaration.vhdl != nullptr && declaration.vhdl->subtype
        && !initializer && !vhdl_file && binding.width != 0U) {
        result.captured = hir_vhdl_captured_composite_default(
            *declaration.vhdl->subtype, binding.width, binding.domain,
            vhdl_composite_default);
    }
    if (literals != nullptr) {
        *literals = std::move(enumeration_literals);
    }
    return result;
}

std::optional<Process> Lowerer::lower_hir_process(
    const semantic::ProcessId process_id,
    const frontend::Language language,
    const std::string_view hierarchy)
{
    [[maybe_unused]] const ScopedLoweringEntryProfile entry_profile {
        ScopedLoweringEntryProfile::Kind::process, *this
    };
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    const auto source = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_process(process_id)
        : std::nullopt;
    if (!source) {
        return std::nullopt;
    }
    // Sensitivity notifiers are named for this instance.
    hierarchy_ = std::string { hierarchy };

    HirProcessDescription description;
    // An unlabeled process has the name the lowering makes (IEEE 1800-2023
    // 9.2; IEEE 1076-2019 11.3).
    const auto& process_scopes
        = specialized_hir_unit_->design().semantics.scopes();
    const auto process_scope = source->systemverilog != nullptr
        ? source->systemverilog->scope
        : source->vhdl->scope;
    const bool unnamed_process = process_scope.valid()
        && process_scope.value() < process_scopes.size()
        && process_scopes[process_scope.value()].role
            == semantic::ScopeRole::unnamed_process;
    if (source->systemverilog != nullptr) {
        const auto& input = *source->systemverilog;
        description.source = input.source;
        description.scope = input.scope;
        description.name = unnamed_process
            ? std::string { }
            : input.name;
        description.declarations = input.declarations;
        description.statements = input.statements;
        description.kind = process_kind(input.kind);
        description.initial
            = input.kind == semantic::sv::ProcessKind::initial;
        description.final
            = input.kind == semantic::sv::ProcessKind::final;
        description.body_timed_always
            = input.kind == semantic::sv::ProcessKind::always
            && input.sensitivities.empty();
        description.always_comb_or_latch = input.kind
                == semantic::sv::ProcessKind::always_comb
            || input.kind == semantic::sv::ProcessKind::always_latch;
        description.implicit_sensitivity_list
            = description.always_comb_or_latch;
        // A component reached through a virtual interface is used only in
        // procedural statements, never in a sensitivity list (IEEE
        // 1800-2023 25.9): the event control of an always or always_ff
        // procedure is one (9.2.2.1, 9.2.2.4), a wait inside the body is not.
        if (input.kind == semantic::sv::ProcessKind::always
            || input.kind == semantic::sv::ProcessKind::always_ff
            || input.kind == semantic::sv::ProcessKind::always_latch) {
            std::vector<semantic::ExpressionId> operands;
            for (const auto& sensitivity : input.sensitivities) {
                if (sensitivity.expression) {
                    operands.push_back(*sensitivity.expression);
                }
                if (sensitivity.signal_name) {
                    operands.push_back(*sensitivity.signal_name);
                }
            }
            if (const auto span = hir_virtual_interface_component_in(
                    std::move(operands))) {
                report("FSIM-ELAB-SVIFACE-014",
                    "a component reached through a virtual interface cannot "
                    "be used in the sensitivity list of an always procedure; "
                    "wait for it inside the procedure's body (IEEE 1800-2023 "
                    "25.9)",
                    *span);
                return std::nullopt;
            }
        }
        description.start_after_procedures
            = description.always_comb_or_latch;
        description.excludes_written_dependencies
            = description.always_comb_or_latch;
        description.concurrent_assertion = input.concurrent_assertion;
        description.declaration_initializer = input.declaration_initializer;
        // An upward or downward hierarchical name (`t.clk`, IEEE 1800-2017
        // 23.6, 23.8), resolved against each enclosing instance in turn.
        const auto hierarchical_sensitivity
            = [&](const std::string& name,
                  const std::optional<semantic::ExpressionId> reference
                  = std::nullopt) -> std::optional<SignalId> {
            if (name.find('.') == std::string::npos) {
                return std::nullopt;
            }
            hierarchical_last_found_ = false;
            auto signal = hir_hierarchical_signal(name, reference);
            // The name below each enclosing instance by its path text, to
            // verify the record's answer (gate BE H6).
            const auto lexical_walk = [&] {
                std::optional<SignalId> found;
                for (auto lexical = hierarchy;
                     !found && !lexical.empty();) {
                    found = hir_named_signal(
                        std::string { lexical } + "." + name, input.scope);
                    const auto dot = lexical.rfind('.');
                    lexical = dot == std::string_view::npos
                        ? std::string_view { }
                        : lexical.substr(0U, dot);
                }
                return found;
            };
            // The record decides; the walk only verifies (gate BE H6
            // close-out: it never decided over ctest, UVM and the corpora).
            if (!signal && semantic::lookup_verify_enabled()) {
                const auto saved_used = hierarchical_reference_used_;
                const auto saved_signal_used = hierarchical_signal_reference_used_;
                const auto saved_missed = hierarchical_reference_missed_;
                const auto saved_verifying = hierarchical_verifying_;
                const auto oracle_state_4152 = save_hierarchical_oracle_state();
                hierarchical_verifying_ = true;
                const auto old = lexical_walk();
                hierarchical_verifying_ = saved_verifying;
                restore_hierarchical_oracle_state(oracle_state_4152);
                hierarchical_reference_used_ = saved_used;
                hierarchical_signal_reference_used_ = saved_signal_used;
                hierarchical_reference_missed_ = saved_missed;
                hierarchical_last_found_ = false;
                if (old) {
                    std::fprintf(stderr,
                        "hierarchical_sensitivity: '%s' from '%s': keyed none,"
                        " lexical text %u\n",
                        name.c_str(), hierarchy_.c_str(),
                        static_cast<unsigned>(*old));
                    semantic::lookup_mismatch("hierarchical_sensitivity");
                }
            }
            if (signal) {
                mark_hierarchical_signal(reference);
                if (hierarchical_last_found_
                    && hierarchical_last_signal_ == *signal
                    && std::ranges::find(
                           description.hierarchical_sensitivities,
                           std::pair<SignalId, std::string> {
                               *signal, hierarchical_last_path_ })
                        == description.hierarchical_sensitivities.end()) {
                    description.hierarchical_sensitivities.emplace_back(
                        *signal, hierarchical_last_path_);
                }
            }
            return signal;
        };
        // `always @(cb)` waits for the clocking event of the clocking block
        // (IEEE 1800-2023 14.13), as a statement's `@(cb)` does, not for a
        // change of a signal of that name.
        const auto named_clocking_event
            = hir_named_clocking_event(input.sensitivities, input.scope);
        const HirClockingFlagScope clocking_flag {
            *this, named_clocking_event };
        const std::vector<semantic::sv::Sensitivity>& sensitivities
            = named_clocking_event ? named_clocking_event->events
                                   : input.sensitivities;
        // An event with its own `iff` guard (IEEE 1800-2023 9.4.2.3) is
        // waited for by the process body's leading event control, which
        // tests the guard of the event that fired.
        const bool guarded_events = std::ranges::any_of(sensitivities,
            [](const semantic::sv::Sensitivity& sensitivity) {
                return sensitivity.guard.has_value();
            });
        // The signal under the selects of an event control operand whose
        // base is a hierarchical name (`u1.v[1]`, `posedge u1.bus[2]`,
        // `u1.v[3:2]`): the operand is re-evaluated on a change of the whole
        // signal, and the name's mark makes a load port's delayed copy wake
        // the process (IEEE 1364-2005 16.2.4).
        const auto hierarchical_select_base
            = [&](semantic::ExpressionId current) -> std::optional<SignalId> {
            for (;;) {
                const auto record
                    = specialized_hir_unit_->find_expression(current);
                if (!record || record->systemverilog == nullptr) {
                    return std::nullopt;
                }
                const auto& node = *record->systemverilog;
                if (node.kind == semantic::sv::ExpressionKind::name) {
                    return hierarchical_sensitivity(node.text, current);
                }
                if ((node.kind != semantic::sv::ExpressionKind::index
                        && node.kind != semantic::sv::ExpressionKind::slice)
                    || node.operands.empty()) {
                    return std::nullopt;
                }
                current = node.operands.front();
            }
        };
        bool dynamic_terms { };
        for (const auto& sensitivity : sensitivities) {
            if (sensitivity.signal == "*") {
                description.wildcard_sensitivity = true;
                continue;
            }
            std::optional<SignalId> signal;
            // A member of a class object is no signal: the general leading
            // event control waits for it (9.4.2).
            if (sensitivity.expression && sensitivity.expression->valid()
                && hir_reads_class_state(*sensitivity.expression)) {
                dynamic_terms = true;
                break;
            }
            if (sensitivity.expression
                && sensitivity.expression->valid()) {
                if (sensitivity.edge == semantic::sv::EdgeKind::any) {
                    // An indexed event-array sensitivity denotes the selected
                    // event object, not a packed value dependency.
                    if (const auto event_array
                        = hir_systemverilog_event_array_selection(
                            *sensitivity.expression, input.scope)) {
                        const auto index
                            = specialized_hir_unit_->evaluate_integral_expression(
                                event_array->index_expression);
                        if (index) {
                            const auto selected = std::ranges::find_if(
                                event_array->elements,
                                [&](const auto& element) {
                                    return element.first == *index;
                                });
                            if (selected == event_array->elements.end()) {
                                report(
                                    "FSIM-ELAB-SVEVENT-012",
                                    "constant event-array index is outside its "
                                    "declared range",
                                    hir_source_span(sensitivity.source));
                                return std::nullopt;
                            }
                            description.sensitivities.push_back({
                                selected->second,
                                runtime::simir::EdgeKind::any,
                            });
                            continue;
                        }
                    }
                    // A string expression's value is compared.
                    if (hir_expression_is_string(
                            *sensitivity.expression, input.scope)) {
                        dynamic_terms = true;
                        break;
                    }
                    // A class event is waited on through its event object
                    // (IEEE 1800-2017 15.5.2), by the leading event control.
                    if (sensitivities.size() == 1U
                        && hir_class_event_expression(
                            *sensitivity.expression)) {
                        dynamic_terms = true;
                        break;
                    }
                    // A select of a load port's hierarchical name waits on
                    // the port's delayed copy (IEEE 1364-2005 16.2.4), so it
                    // is not subscribed to the exact leaf: the operand is
                    // re-evaluated on a change of the whole signal, which the
                    // name's mark moves to the copy.
                    const auto marks_before
                        = description.hierarchical_sensitivities.size();
                    const bool hierarchical_select
                        = hierarchical_select_base(*sensitivity.expression)
                            .has_value()
                        && description.hierarchical_sensitivities.size()
                            != marks_before;
                    if (const auto selected = hierarchical_select
                            ? std::nullopt
                            : hir_static_signal_sensitivity(
                                *sensitivity.expression, input.scope)) {
                        // A constant selected element/bit subscribes to its
                        // exact leaf SignalId and normalized bit range.
                        description.sensitivities.push_back(*selected);
                        continue;
                    }
                    const auto sensitivity_expression
                        = specialized_hir_unit_->find_expression(
                            *sensitivity.expression);
                    const bool direct_name
                        = sensitivity_expression
                        && sensitivity_expression->systemverilog != nullptr
                        && sensitivity_expression->systemverilog->kind
                            == semantic::sv::ExpressionKind::name;
                    if (direct_name) {
                        if (const auto container
                            = hir_container_object_binding(
                                *sensitivity.expression)) {
                            bool has_element_alias = false;
                            for (const auto position
                                : design_.container_element_alias_positions(
                                    container->object)) {
                                const auto& alias
                                    = design_.container_element_signal_aliases_
                                        [position];
                                if (alias.readable) {
                                    description.sensitivities.push_back({
                                        alias.signal,
                                        runtime::simir::EdgeKind::any });
                                    has_element_alias = true;
                                }
                            }
                            if (has_element_alias) {
                                continue;
                            }
                        }
                    }
                    if (const auto element = hir_container_element_binding(
                            *sensitivity.expression)) {
                        bool has_element_alias = false;
                        for (const auto position
                            : design_.container_element_alias_positions(
                                element->object)) {
                            const auto& alias
                                = design_.container_element_signal_aliases_
                                    [position];
                            if (alias.readable) {
                                description.sensitivities.push_back({
                                    alias.signal,
                                    runtime::simir::EdgeKind::any });
                                has_element_alias = true;
                            }
                        }
                        if (has_element_alias) {
                            // Dynamic indices depend on the full element set
                            // plus any scalar signals used to compute the
                            // index. Constant element selects were handled by
                            // hir_static_signal_sensitivity above.
                            for (const auto index : element->indices) {
                                for (const auto dependency
                                    : hir_signal_dependencies(
                                        index, input.scope)) {
                                    description.sensitivities.push_back({
                                        dependency,
                                        runtime::simir::EdgeKind::any });
                                }
                            }
                            continue;
                        }
                    }
                }

                const auto declaration = hir_referenced_declaration(
                    *sensitivity.expression);
                const auto binding = declaration
                    ? hir_runtime_binding(
                          *declaration, input.scope, false)
                    : std::nullopt;
                // A member of a packed structure (`s.clk`) names part of
                // the declaration's signal, not all of it (IEEE 1800-2017
                // 7.2.1, 9.4.2).
                if (binding
                    && hir_expression_width(
                           *sensitivity.expression, input.scope)
                        .value_or(binding->width) == binding->width) {
                    signal = hir_identity_signal(binding->signal, "sensitivity");
                    // The name of a load port (`@(u1.a)`) denotes its
                    // delayed copy (IEEE 1364-2005 16.2.4): mark it.
                    (void)hierarchical_select_base(*sensitivity.expression);
                }
                if (const auto named = specialized_hir_unit_->find_expression(
                        *sensitivity.expression);
                    !signal && named && named->systemverilog != nullptr
                    && named->systemverilog->kind
                        == semantic::sv::ExpressionKind::name) {
                    signal = hierarchical_sensitivity(
                        named->systemverilog->text, *sensitivity.expression);
                }
                if (!signal && declaration
                    && sensitivity.edge == semantic::sv::EdgeKind::any
                    && hir_local_event_waited(*declaration)
                    && (hir_string_binding(*declaration, input.scope, true)
                        || hir_container_object_binding_for_declaration(
                            *declaration))) {
                    signal = hir_local_event_notifier(*declaration);
                }
                if (!signal && sensitivity.edge == semantic::sv::EdgeKind::any
                    && (description.event_expression
                        || sensitivities.size() != 1U)) {
                    // A constant never changes; another expression is
                    // watched through every signal it reads (9.4.2).
                    for (const auto dependency : hir_signal_dependencies(
                             *sensitivity.expression, input.scope)) {
                        description.sensitivities.push_back({
                            dependency, runtime::simir::EdgeKind::any });
                    }
                    if (const auto base = hierarchical_select_base(
                            *sensitivity.expression)) {
                        description.sensitivities.push_back({
                            *base, runtime::simir::EdgeKind::any });
                    }
                    continue;
                }
                if (!signal) {
                    if (description.event_expression
                        || sensitivities.size() != 1U) {
                        dynamic_terms = true;
                        break;
                    }
                    const auto width = hir_expression_width(
                        *sensitivity.expression, input.scope);
                    // An edge of a vector expression is detected on its
                    // least significant bit (IEEE 1800-2017 9.4.2).
                    // An operand the event-expression path cannot watch
                    // (a member of a container element, say) waits through
                    // the general leading event control instead.
                    if (!width || *width == 0U
                        || *width > std::numeric_limits<std::uint32_t>::max()) {
                        dynamic_terms = true;
                        break;
                    }
                    auto dependencies = hir_signal_dependencies(
                        *sensitivity.expression, input.scope);
                    if (const auto base = hierarchical_select_base(
                            *sensitivity.expression)) {
                        dependencies.push_back(*base);
                    }
                    if (dependencies.empty()) {
                        dynamic_terms = true;
                        break;
                    }
                    description.event_expression
                        = *sensitivity.expression;
                    description.event_edge = edge_kind(sensitivity.edge);
                    description.event_expression_scalar_edge
                        = sensitivity.edge
                            != semantic::sv::EdgeKind::any;
                    for (const auto dependency : dependencies) {
                        description.sensitivities.push_back({
                            dependency,
                            runtime::simir::EdgeKind::any,
                        });
                    }
                    continue;
                }
            }
            if (!signal) {
                signal = hir_sensitivity_signal(sensitivity, input.scope);
                // Marks a load port's hierarchical name (see above); a
                // clocking block's flag is no name read.
                if (signal && &sensitivity != clocking_flag_event_) {
                    (void)hierarchical_sensitivity(
                        sensitivity.signal, sensitivity.signal_name);
                }
            }
            if (!signal) {
                signal = hierarchical_sensitivity(
                    sensitivity.signal, sensitivity.signal_name);
            }
            // A string or container changes through its notification
            // signal (IEEE 1800-2017 9.4.2).
            if (!signal && sensitivity.edge == semantic::sv::EdgeKind::any) {
                signal = hir_change_notifier(sensitivity, input.scope);
            }
            // A constant (a parameter or enumeration literal) never
            // changes, so it adds no event.
            if (!signal && sensitivity.edge == semantic::sv::EdgeKind::any
                && sensitivities.size() > 1U
                && hir_resolver()
                       .resolve_systemverilog_constant(
                           hir_sensitivity_path(sensitivity), input.scope,
                           sensitivity.source_order)
                       .unique()) {
                continue;
            }
            if (!signal) {
                dynamic_terms = true;
                break;
            }
            description.sensitivities.push_back(
                { *signal, edge_kind(sensitivity.edge) });
        }
        // Guarded events keep the static sensitivity when every event is a
        // plain scalar signal (one term per event, in order); the wake then
        // tests the guard of the event that fired.
        if (guarded_events && !dynamic_terms) {
            const bool plain
                = description.sensitivities.size()
                    == sensitivities.size()
                && !description.wildcard_sensitivity
                && std::ranges::none_of(sensitivities,
                    [](const semantic::sv::Sensitivity& sensitivity) {
                        return sensitivity.expression.has_value();
                    })
                && std::ranges::all_of(description.sensitivities,
                    [&](const runtime::simir::Sensitivity& term) {
                        return term.edge == runtime::simir::EdgeKind::any
                            || design_.signal_info_[term.signal].width == 1U;
                    });
            if (plain) {
                description.wake_guards.assign(
                    sensitivities.begin(), sensitivities.end());
            } else {
                dynamic_terms = true;
            }
        }
        if (dynamic_terms) {
            description.sensitivities.clear();
            description.event_expression.reset();
            description.body_timed_always = true;
            description.leading_wait.assign(
                input.sensitivities.begin(), input.sensitivities.end());
        }
    } else {
        const auto& input = *source->vhdl;
        description.source = input.source;
        description.scope = input.scope;
        description.name = unnamed_process
            ? std::string { }
            : input.name;
        description.declarations = input.declarations;
        description.statements = input.statements;
        description.postponed = input.postponed;
        description.kind = frontend::ProcessKind::VhdlProcess;
        std::optional<semantic::DeclarationId> edge_signal;
        auto edge = runtime::simir::EdgeKind::any;
        if (input.statements.size() == 1U
            && input.sensitivities.size() == 1U) {
            const auto statement = specialized_hir_unit_->find_statement(
                input.statements.front());
            const auto condition = statement && statement->vhdl != nullptr
                    && statement->vhdl->kind
                        == semantic::vhdl::StatementKind::conditional
                    && statement->vhdl->else_statements.empty()
                    && statement->vhdl->condition
                ? specialized_hir_unit_->find_expression(
                      *statement->vhdl->condition)
                : std::nullopt;
            if (condition && condition->vhdl != nullptr
                && condition->vhdl->kind
                    == semantic::vhdl::ExpressionKind::call
                && condition->vhdl->operands.size() == 1U) {
                // RISING_EDGE and FALLING_EDGE of IEEE.STD_LOGIC_1164 are
                // native declarations (IEEE 1076-2019 16.7); the VHDL-2008
                // STD.STANDARD overloads for BIT and BOOLEAN are predefined
                // (no declaration).
                // hir_vhdl_edge_function: the native declaration, or the
                // predefined BIT/BOOLEAN overload without one.
                const auto edge_function = hir_vhdl_edge_function(
                    *statement->vhdl->condition);
                const bool edge_call = edge_function
                    && (*edge_function == semantic::VhdlNativeName::rising_edge
                        || *edge_function
                            == semantic::VhdlNativeName::falling_edge);
                const auto edge_name = edge_function.value_or(
                    semantic::VhdlNativeName::rising_edge);
                if (edge_call) {
                    edge_signal = hir_referenced_declaration(
                        condition->vhdl->operands.front());
                    // The process then wakes only where the predicate holds:
                    // '0' or 'L' to '1' or 'H' (IEEE 1076-2008 16.7), not a
                    // Verilog edge, which also counts 0 to X and X to 1.
                    if (edge_signal) {
                        edge = edge_name
                                == semantic::VhdlNativeName::rising_edge
                            ? runtime::simir::EdgeKind::rising
                            : runtime::simir::EdgeKind::falling;
                    }
                }
            }
        }
        for (const auto& sensitivity : input.sensitivities) {
            if (sensitivity.signal == "*") {
                description.wildcard_sensitivity = true;
                // Every process runs once at initialization, including a
                // process(all) that reads no signal (IEEE 1076-2008
                // 14.7.5.2).
                description.require_wildcard_dependency = false;
                continue;
            }
            std::optional<SignalId> signal;
            // A simple name keeps no expression; an alias of an element or
            // slice of a signal denotes that part of it (IEEE 1076-2008
            // 6.6.2).
            auto sensitivity_expression = sensitivity.expression;
            // The entry's simple name as name analysis resolved it (10.2,
            // 11.3); a selected name keeps its expression.
            const auto named = (!sensitivity_expression
                                   || !sensitivity_expression->valid())
                    && sensitivity.name && sensitivity.name->analyzed
                ? sensitivity.name->selected
                : std::nullopt;
            if (named) {
                const auto declaration
                    = specialized_hir_unit_->find_declaration(*named);
                if (declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->form
                        == semantic::vhdl::DeclarationForm::alias
                    && declaration->vhdl->initializer) {
                    sensitivity_expression = declaration->vhdl->initializer;
                }
            }
            if (sensitivity_expression && sensitivity_expression->valid()
                && hir_vhdl_implicit_state_attribute(
                    *sensitivity_expression, input.scope)) {
                description.implicit_state_sensitivities.emplace_back(
                    *sensitivity_expression,
                    hir_source_span(sensitivity.source));
                continue;
            }
            // S'TRANSACTION in a sensitivity list is the same wait as in a
            // wait on (IEEE 1076-2019 11.3): the process resumes in the
            // cycle S is updated, whether or not the value changes
            // (14.7.3.1); the signal S(i)'TRANSACTION of an element is
            // its own implicit signal (16.2.4).
            if (sensitivity_expression && sensitivity_expression->valid()) {
                if (const auto attribute = hir_vhdl_signal_attribute_profile(
                        *sensitivity_expression, input.scope);
                    attribute
                    && attribute->kind
                        == HirVhdlSignalAttributeKind::transaction) {
                    if (!attribute->selection
                        || attribute->selection->width
                            >= design_.signal_info_[*hir_identity_signal(attribute->signal, "transaction")]
                                   .width) {
                        description.sensitivities.push_back({
                            *hir_identity_signal(attribute->signal, "transaction"),
                            runtime::simir::EdgeKind::transaction });
                        continue;
                    }
                    const auto derived = vhdl_implicit_signal_attribute(
                        *hir_identity_signal(attribute->signal, "transaction"), "transaction", 0U,
                        hir_source_span(sensitivity.source),
                        attribute->selection);
                    if (!derived) {
                        return std::nullopt;
                    }
                    description.sensitivities.push_back({
                        *derived, runtime::simir::EdgeKind::any });
                    continue;
                }
            }
            if (sensitivity_expression
                && sensitivity_expression->valid()) {
                // An alias of an element or slice of a signal denotes that
                // part of it (IEEE 1076-2008 6.6.2).
                auto expression_id = *sensitivity_expression;
                if (const auto target = hir_vhdl_alias_target_expression(
                        expression_id)) {
                    expression_id = *target;
                } else if (const auto referenced
                    = hir_referenced_declaration(expression_id)) {
                    const auto alias
                        = specialized_hir_unit_->find_declaration(*referenced);
                    if (alias && alias->vhdl != nullptr
                        && alias->vhdl->form
                            == semantic::vhdl::DeclarationForm::alias
                        && alias->vhdl->initializer) {
                        expression_id = *alias->vhdl->initializer;
                    }
                }
                const auto target_expression
                    = specialized_hir_unit_->find_expression(expression_id);
                const bool part = target_expression
                    && target_expression->vhdl != nullptr
                    && target_expression->vhdl->kind
                        != semantic::vhdl::ExpressionKind::name;
                const auto declaration = part
                    ? std::nullopt
                    : hir_referenced_declaration(expression_id);
                const auto binding = declaration
                    ? hir_runtime_binding(
                          *declaration, input.scope, false)
                    : std::nullopt;
                // A record element of the signal (`r.f`, 8.3) is the part
                // the process is sensitive to (10.2, 11.3): an event on
                // another element does not resume it.
                if (binding && binding->signal && declaration) {
                    if (const auto member
                        = hir_vhdl_member_selection(expression_id);
                        member && member->declaration == *declaration
                        && !member->root.valid() && !member->index
                        && !member->access_object_root
                        && member->width != 0U
                        && member->width < binding->width
                        && member->offset <= binding->width - member->width
                        && binding->width
                            <= std::numeric_limits<std::uint32_t>::max()) {
                        description.sensitivities.push_back({
                            *hir_identity_signal(binding->signal, "sensitivity"),
                            runtime::simir::EdgeKind::any,
                            static_cast<std::uint32_t>(member->offset),
                            static_cast<std::uint32_t>(member->width),
                        });
                        continue;
                    }
                }
                if (binding) {
                    signal = hir_identity_signal(binding->signal, "sensitivity");
                }
                if (!signal) {
                    const auto dependencies = hir_signal_dependencies(
                        expression_id, input.scope);
                    if (dependencies.empty()) {
                        return std::nullopt;
                    }
                    // A statically selected element or slice of a signal
                    // subscribes to its bits only (IEEE 1076-2008 11.3).
                    if (const auto selection = dependencies.size() == 1U
                            ? hir_object_constant_selection(
                                  expression_id, input.scope)
                            : std::nullopt;
                        selection && selection->width != 0U
                        && dependencies.front()
                            < design_.signal_info_.size()
                        && selection->offset + selection->width
                            <= design_.signal_info_[dependencies.front()]
                                   .width) {
                        description.sensitivities.push_back({
                            dependencies.front(),
                            runtime::simir::EdgeKind::any,
                            static_cast<std::uint32_t>(selection->offset),
                            static_cast<std::uint32_t>(selection->width),
                        });
                        continue;
                    }
                    for (const auto dependency : dependencies) {
                        description.sensitivities.push_back({
                            dependency,
                            runtime::simir::EdgeKind::any,
                        });
                    }
                    continue;
                }
            }
            // The signal bound to the declaration the simple name denotes
            // (never looked up by its spelling).
            if (!signal && named) {
                if (const auto binding = hir_runtime_binding(
                        *named, input.scope, false)) {
                    signal = hir_identity_signal(binding->signal, "sensitivity");
                }
            }
            if (!signal) {
                return std::nullopt;
            }
            description.sensitivities.push_back(
                { *signal, runtime::simir::EdgeKind::any });
        }
        const auto edge_binding = edge_signal
            ? hir_runtime_binding(*edge_signal, input.scope, false)
            : std::nullopt;
        if (edge_binding && edge_binding->signal
            && description.sensitivities.size() == 1U
            && std::optional { description.sensitivities.front().signal }
                == hir_identity_signal(edge_binding->signal, "sensitivity")) {
            description.sensitivities.front().edge = edge;
            const auto statement = specialized_hir_unit_->find_statement(
                input.statements.front());
            description.statements = statement->vhdl->statements;
            description.wait_before_first_execution = true;
        }
    }

    return lower_hir_process_body(description, language, hierarchy);
}

std::optional<SignalId> Lowerer::hir_concurrent_port_signal(
    const semantic::DeclarationId declaration) const
{
    const auto binding = hir_runtime_binding(
        declaration, semantic::ScopeId { }, false);
    return binding && binding->kind == HirRuntimeBindingKind::signal
        ? hir_identity_signal(binding->signal, "declaration signal") : std::nullopt;
}

std::optional<std::vector<SystemVerilogTemplateElementSignalBinding>>
resolve_systemverilog_template_element_signals(
    const semantic::DeclarationId declaration,
    const semantic::SpecializedHirOverlay& overlay,
    const ContainerDeclarationBindings& bindings,
    const std::deque<ContainerObjectInfo>& object_info,
    const std::span<const ContainerObject> objects,
    const std::span<const ContainerElementSignalAlias> element_aliases,
    const std::span<const ContainerAggregateSignalAlias> aggregate_aliases,
    const SignalInfoView signal_info,
    const std::span<const Signal> signals)
{
    const auto declaration_binding = bindings.find(declaration.value());
    if (declaration_binding == bindings.end()) {
        return std::nullopt;
    }
    if (declaration_binding->second.overlay != &overlay) {
        return std::nullopt;
    }
    const auto object_id = declaration_binding->second.object;
    if (object_id >= objects.size()) {
        return std::nullopt;
    }
    const auto info = std::ranges::find_if(
        object_info,
        [&](const ContainerObjectInfo& candidate) {
            return candidate.id == object_id;
        });
    if (info == object_info.end()) {
        return std::nullopt;
    }
    const auto& object = objects[object_id];
    const auto& type = info->type;
    if (info->is_port || info->slice_alias || object.slice_alias
        || object.name != info->name
        || object.initial_value.type != type
        || !type.fixed || type.two_state || type.queue
        || type.associative || type.string_indices
        || type.dimensions.empty()
        || type.element_kind != ContainerElementKind::Packed
        || type.element_width == 0U || !type.element_types.empty()
        || object.initial_value.elements.empty()
        || std::ranges::none_of(
            element_aliases,
            [&](const ContainerElementSignalAlias& alias) {
                return alias.object == object_id;
            })
        || std::ranges::none_of(
            aggregate_aliases,
            [&](const ContainerAggregateSignalAlias& alias) {
                return alias.object == object_id && alias.readable;
            })) {
        return std::nullopt;
    }

    const auto& dimension = type.dimensions.front();
    if (type.index_left != dimension.first
        || type.index_right != dimension.second) {
        return std::nullopt;
    }
    const auto bridge_width = runtime::simir::container_signal_bridge_width(type);
    if (!bridge_width || *bridge_width % type.element_width != 0U
        || *bridge_width / type.element_width != object.initial_value.elements.size()
        || object.initial_value.elements.size()
            > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }

    std::vector<std::optional<SystemVerilogTemplateElementSignalBinding>>
        by_ordinal(object.initial_value.elements.size());
    std::vector<bool> seen_signals(signal_info.size(), false);
    for (const auto& alias : element_aliases) {
        if (alias.object != object_id) {
            continue;
        }
        if (alias.ordinal >= by_ordinal.size()
            || by_ordinal[alias.ordinal]
            || alias.signal >= signals.size()
            || alias.signal >= signal_info.size()
            || (!alias.readable && !alias.writable)
            || seen_signals[alias.signal]) {
            return std::nullopt;
        }
        auto remaining = static_cast<std::uint64_t>(alias.ordinal);
        std::string suffix;
        for (auto dimension_it = type.dimensions.rbegin();
            dimension_it != type.dimensions.rend(); ++dimension_it) {
            const auto [left, right] = *dimension_it;
            const auto extent = static_cast<std::uint64_t>(left >= right
                ? static_cast<std::int64_t>(left) - right
                : static_cast<std::int64_t>(right) - left) + 1U;
            const auto position = remaining % extent;
            remaining /= extent;
            const auto source_index = static_cast<std::int64_t>(left)
                + (left >= right ? -static_cast<std::int64_t>(position)
                                 : static_cast<std::int64_t>(position));
            suffix = "[" + std::to_string(source_index) + "]" + suffix;
        }
        if (remaining != 0U) {
            return std::nullopt;
        }
        const auto expected_name = info->name + suffix;
        const auto& element_info = signal_info[alias.signal];
        const auto& signal = signals[alias.signal];
        if (element_info.id != alias.signal
            || element_info.name != expected_name
            || signal.name != expected_name
            || element_info.width != type.element_width
            || element_info.source_domain != frontend::ValueDomain::Logic4
            || element_info.is_signed != type.signed_elements
            || element_info.systemverilog_scalar
                != frontend::SystemVerilogScalarKind::None
            || element_info.vhdl_array || element_info.vhdl_access
            || element_info.vhdl_physical
            || !element_info.vhdl_mode_view_bindings.empty()
            || signal.value_kind != ValueKind::logic4
            || signal.initial_value.width() != type.element_width
            || signal.initial_value.is_logic9()) {
            return std::nullopt;
        }
        by_ordinal[alias.ordinal]
            = SystemVerilogTemplateElementSignalBinding {
                  type,
                  alias.ordinal,
                  alias.signal,
                  alias.readable,
                  alias.writable,
                  declaration_binding->second.read_only,
              };
        seen_signals[alias.signal] = true;
    }

    std::vector<SystemVerilogTemplateElementSignalBinding> result;
    result.reserve(by_ordinal.size());
    for (const auto& element : by_ordinal) {
        if (!element) {
            return std::nullopt;
        }
        result.push_back(*element);
    }
    return result;
}

std::vector<Lowerer::HirConcurrentContainerElementSignal>
Lowerer::hir_concurrent_container_element_signals(
    const semantic::DeclarationId declaration) const
{
    if (container_declaration_bindings_ == nullptr
        || specialized_hir_unit_ == nullptr) {
        return { };
    }
    const auto resolved = resolve_systemverilog_template_element_signals(
        declaration,
        specialized_hir_unit_->specialization(),
        *container_declaration_bindings_,
        design_.container_object_info_,
        design_.container_objects_,
        design_.container_element_signal_aliases_,
        design_.container_aggregate_signal_aliases_,
        design_.signal_info_,
        design_.signals_);
    return resolved.value_or(
        std::vector<HirConcurrentContainerElementSignal> { });
}

bool Lowerer::has_generated_processes() const noexcept
{
    return !generated_processes_.empty();
}

void Lowerer::discard_generated_processes_from(const std::size_t count)
{
    if (count < generated_processes_.size()) {
        generated_processes_.resize(count);
    }
}

void Lowerer::set_hir_class_lowering(
    const semantic::SpecializedHirUnit* const unit,
    const semantic::SpecializedHirUnit* const instance)
{
    // Same unit, so the same editions; only the unit caches restart (a
    // value cached with a generic folded never serves the class lowering,
    // nor one cached with it deferred the instance's).
    clear_hir_unit_caches();
    specialized_hir_unit_ = unit;
    hir_context_value_unit_ = instance;
    hir_context_generic_loads_.clear();
    hir_context_generic_registers_.clear();
}

std::array<std::size_t, 6> Lowerer::profile_allocation_counts()
    const noexcept
{
    return { design_.signals_.size(), design_.container_objects_.size(),
        design_.string_objects_.size(), generated_processes_.size(),
        package_object_requests_, design_writes_noted() };
}

std::uint32_t Lowerer::next_hir_callable_invocation_identity() const noexcept
{
    return next_callable_invocation_identity_;
}

bool Lowerer::advance_hir_callable_invocation_identity(
    const std::uint32_t expected_before,
    const std::uint32_t after) noexcept
{
    if (next_callable_invocation_identity_ != expected_before
        || after < expected_before) {
        return false;
    }
    next_callable_invocation_identity_ = after;
    return true;
}

bool Lowerer::hir_concurrent_signal_read_only(
    const SignalId signal) const noexcept
{
    return read_only_signals_.contains(signal);
}

bool Lowerer::diagnose_hir_vhdl_block_guard(
    const semantic::ExpressionId expression)
{
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    const auto source = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression)
        : std::nullopt;
    if (!source || source->vhdl == nullptr) {
        return false;
    }
    const auto domain = hir_expression_domain(
        expression, semantic::ScopeId { });
    if (!domain || *domain == frontend::ValueDomain::Boolean) {
        return true;
    }
    report(
        "FSIM-ELAB-GEN-013",
        "VHDL block guard expression must have Boolean type",
        hir_source_span(source->vhdl->source));
    return false;
}

std::optional<Process> Lowerer::lower_hir_concurrent_statement(
    const semantic::StatementId statement,
    const frontend::Language language,
    const std::string_view hierarchy,
    const std::size_t order,
    const std::optional<semantic::ExpressionId> enclosing_vhdl_guard)
{
    [[maybe_unused]] const ScopedLoweringEntryProfile entry_profile {
        ScopedLoweringEntryProfile::Kind::process, *this
    };
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    const auto source = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_statement(statement)
        : std::nullopt;
    if (!source) {
        return std::nullopt;
    }
    if (source->vhdl != nullptr) {
        // A null waveform element is an error in a concurrent signal
        // assignment, guarded or not (IEEE 1076-2019 11.6): only the
        // equivalent process of a guarded one disconnects its drivers.
        const auto null_element = [&](const auto& self,
                                      const semantic::StatementId id)
            -> std::optional<decltype(semantic::vhdl::WaveformElement::source)> {
            const auto view = specialized_hir_unit_->find_statement(id);
            if (!view || view->vhdl == nullptr) {
                return std::nullopt;
            }
            const auto& vhdl = *view->vhdl;
            if (vhdl.kind != semantic::vhdl::StatementKind::signal_assignment
                && vhdl.kind != semantic::vhdl::StatementKind::conditional
                && vhdl.kind != semantic::vhdl::StatementKind::selection) {
                return std::nullopt;
            }
            for (const auto& element : vhdl.waveform) {
                if (element.disconnect) {
                    return element.source;
                }
            }
            for (const auto* list : { &vhdl.statements, &vhdl.else_statements }) {
                for (const auto child : *list) {
                    if (const auto found = self(self, child)) {
                        return found;
                    }
                }
            }
            for (const auto& alternative : vhdl.alternatives) {
                for (const auto child : alternative.statements) {
                    if (const auto found = self(self, child)) {
                        return found;
                    }
                }
            }
            return std::nullopt;
        };
        if (const auto element = null_element(null_element, statement)) {
            report("FSIM-ELAB-VHDLGUARD-004",
                "a null waveform element appears in a concurrent signal "
                "assignment (IEEE 1076-2019 11.6)",
                hir_source_span(*element));
            return std::nullopt;
        }
    }
    const auto source_span = source->systemverilog != nullptr
        ? source->systemverilog->source
        : source->vhdl->source;
    const std::array statements { statement };
    HirProcessDescription description;
    description.source = source_span;
    // The statement's enclosing unit scope is a name-resolution scope,
    // not process-local storage.
    description.scope = semantic::ScopeId { };
    if (source->systemverilog != nullptr
        && !source->systemverilog->label.empty()) {
        description.name = source->systemverilog->label;
    } else if (source->vhdl != nullptr
        && !source->vhdl->label.empty()) {
        description.name = source->vhdl->label;
    } else {
        description.name = "concurrent_" + std::to_string(order);
    }
    description.statements = statements;
    // A postponed concurrent assertion or procedure call is a postponed
    // process (IEEE 1076-2008 11.4, 11.5).
    description.postponed = source->vhdl != nullptr && source->vhdl->postponed;
    description.kind = language == frontend::Language::Vhdl2008
        ? frontend::ProcessKind::VhdlProcess
        : frontend::ProcessKind::SystemVerilogAlwaysComb;
    description.wildcard_sensitivity = true;
    description.require_wildcard_dependency = false;
    description.always_comb_or_latch = true;
    description.excludes_body_dependencies = source->vhdl != nullptr;
    // A concurrent assertion is sensitive to the longest static prefix of
    // each signal name in it (IEEE 1076-2008 10.2, 11.5): a statically
    // selected element subscribes to its bits only.
    if (source->vhdl != nullptr
        && source->vhdl->kind == semantic::vhdl::StatementKind::assertion
        && source->vhdl->condition) {
        std::vector<runtime::simir::Sensitivity> sensitivities;
        bool complete = true;
        const auto collect = [&](const auto& self,
                                 const semantic::ExpressionId id) -> void {
            const auto node = specialized_hir_unit_->find_expression(id);
            if (!complete || !node || node->vhdl == nullptr) {
                complete = false;
                return;
            }
            const auto& expression = *node->vhdl;
            if (expression.kind == semantic::vhdl::ExpressionKind::index
                || expression.kind == semantic::vhdl::ExpressionKind::slice
                || expression.kind == semantic::vhdl::ExpressionKind::call) {
                const auto dependencies = hir_signal_dependencies(
                    id, semantic::ScopeId { });
                if (const auto selection = dependencies.size() == 1U
                        ? hir_object_constant_selection(id, semantic::ScopeId { })
                        : std::nullopt;
                    selection && selection->width != 0U
                    && dependencies.front() < design_.signal_info_.size()
                    && selection->offset + selection->width
                        <= design_.signal_info_[dependencies.front()].width) {
                    sensitivities.push_back({ dependencies.front(),
                        runtime::simir::EdgeKind::any,
                        static_cast<std::uint32_t>(selection->offset),
                        static_cast<std::uint32_t>(selection->width) });
                    return;
                }
            }
            if (expression.kind == semantic::vhdl::ExpressionKind::name) {
                for (const auto dependency : hir_signal_dependencies(
                         id, semantic::ScopeId { })) {
                    sensitivities.push_back(
                        { dependency, runtime::simir::EdgeKind::any });
                }
                return;
            }
            for (const auto operand : expression.operands) {
                self(self, operand);
            }
        };
        collect(collect, *source->vhdl->condition);
        if (complete && !sensitivities.empty()) {
            description.wildcard_sensitivity = false;
            description.sensitivities = std::move(sensitivities);
        }
    }
    if (source->vhdl != nullptr) {
        description.vhdl_guarded_assignment
            = source->vhdl->guarded_assignment;
        // The guard of a guarded assignment (11.6): the enclosing guarded
        // block's condition, which its implicit GUARD signal carries
        // (11.2), else the statement's implied name GUARD as analysis
        // resolved it; an implied GUARD analysis found no signal for is
        // none (FSIM-ELAB-VHDLGUARD-001 below).
        description.vhdl_guard = enclosing_vhdl_guard;
        if (!description.vhdl_guard && source->vhdl->guard) {
            const auto guard
                = specialized_hir_unit_->find_expression(*source->vhdl->guard);
            const bool unresolved_implied = source->vhdl->guarded_assignment
                && guard && guard->vhdl != nullptr
                && guard->vhdl->referenced_name
                && !guard->vhdl->referenced_name->analyzed;
            if (!unresolved_implied) {
                description.vhdl_guard = source->vhdl->guard;
            }
        }
        description.vhdl_disconnection_delay
            = source->vhdl->disconnection_delay;
    }
    auto result = lower_hir_process_body(
        description, language, hierarchy);
    if (result && source->systemverilog != nullptr
        && (source->systemverilog->drive_zero.has_value()
            != source->systemverilog->drive_one.has_value())) {
        return std::nullopt;
    }
    if (result && source->systemverilog != nullptr
        && source->systemverilog->gate_driver_slot
            != support::GateDriverSlot::none) {
        result->gate_driver_slot = source->systemverilog->gate_driver_slot;
        result->gate_driver_output = source->systemverilog->gate_driver_output;
        result->gate_driver_instance = std::string { hierarchy } + "."
            + source->systemverilog->gate_driver_instance;
        result->origin = support::GeneratedObjectOrigin::primitive_assign;
    }
    if (result && source->systemverilog != nullptr
        && source->systemverilog->drive_zero
        && source->systemverilog->drive_one) {
        result->drive_strength = {
            strength_rank(*source->systemverilog->drive_zero),
            strength_rank(*source->systemverilog->drive_one),
        };
    }
    const auto* switch_statement = source->systemverilog != nullptr
            && source->systemverilog->verilog_switch_driver
        ? source->systemverilog
        : nullptr;
    if (!result || switch_statement == nullptr) {
        return result;
    }
    const auto endpoint = [&](const semantic::ExpressionId expression)
        -> std::optional<SignalId> {
        const auto declaration = hir_target_declaration(expression);
        const auto binding = declaration
            ? hir_runtime_binding(
                  *declaration, semantic::ScopeId { }, false)
            : std::nullopt;
        return binding ? hir_identity_signal(binding->signal, "switch") : std::nullopt;
    };
    if (!switch_statement->verilog_switch_source) {
        return std::nullopt;
    }
    result->switch_source = endpoint(
        *switch_statement->verilog_switch_source);
    if (switch_statement->verilog_switch_control) {
        result->switch_control = endpoint(
            *switch_statement->verilog_switch_control);
        if (!result->switch_control) {
            const auto control = specialized_hir_unit_
                ->evaluate_integral_expression(
                    *switch_statement->verilog_switch_control);
            if (!control || (*control != 0 && *control != 1)
                || ((*control != 0)
                    != switch_statement->verilog_switch_active_high)) {
                result->switch_source.reset();
                return result;
            }
        }
        result->switch_active_high
            = switch_statement->verilog_switch_active_high;
    }
    // A MOS source may be any expression, including a literal. Its lowered
    // continuous assignment and static drive strength are complete without
    // topology metadata. Transmission primitives, by contrast, have lvalue
    // terminals and require a concrete source signal for their bidirectional
    // connectivity.
    if (!result->switch_source) {
        return switch_statement->verilog_switch_bidirectional
            ? std::nullopt
            : result;
    }
    result->switch_bidirectional
        = switch_statement->verilog_switch_bidirectional;
    result->switch_resistive
        = switch_statement->verilog_switch_resistive;
    if (result->driver_regions.size() != 1U) {
        return result;
    }
    const auto& target = result->driver_regions.front();
    result->switch_target = target.signal;
    const auto source_width = design_.signals_.at(
        *result->switch_source).initial_value.width();
    const auto source_selection = hir_constant_selection(
        *switch_statement->verilog_switch_source,
        semantic::ScopeId { });
    const auto selected_source_width = source_selection
        ? source_selection->width
        : source_width;
    const auto target_width = target.whole
        ? design_.signals_.at(target.signal).initial_value.width()
        : static_cast<std::size_t>(target.width);
    if ((source_selection || !target.whole)
        && selected_source_width == target_width) {
        result->switch_source_offset = source_selection
            ? source_selection->offset
            : 0U;
        result->switch_target_offset = target.whole
            ? 0U
            : target.offset;
        result->switch_width = selected_source_width;
    }
    if (result->switch_bidirectional && result->switch_target) {
        // The runtime's switch network resolves a bidirectional switch from
        // the drivers on both sides. Its directional assignments would
        // become drivers that feed each terminal's value back to itself.
        // The connection is a descriptor, as an alias or inout adapter is:
        // the network tracks its terminals and control
        // (switch_endpoint_adjacency, switch_control_adjacency), so nothing
        // wakes it.
        result->operations.clear();
        result->operations.emplace_back(Halt { });
        result->initialize = false;
        result->static_sensitivity.clear();
        result->static_trigger_regions.clear();
    }
    return result;
}

std::optional<std::vector<Lowerer::HirInoutActual>>
Lowerer::hir_inout_actual(const semantic::ExpressionId expression) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto source = specialized_hir_unit_->find_expression(expression);
    if (!source || source->systemverilog == nullptr) {
        return std::nullopt;
    }
    const auto kind = source->systemverilog->kind;
    if (kind == semantic::sv::ExpressionKind::concatenation) {
        // The first operand holds the most significant bits.
        std::vector<HirInoutActual> pieces;
        for (const auto operand : source->systemverilog->operands) {
            const auto operand_source
                = specialized_hir_unit_->find_expression(operand);
            std::optional<std::vector<HirInoutActual>> nested;
            if (operand_source && operand_source->systemverilog != nullptr
                && operand_source->systemverilog->kind
                    == semantic::sv::ExpressionKind::name) {
                const auto declaration = hir_target_declaration(operand);
                const auto binding = declaration
                    ? hir_runtime_binding(
                          *declaration, semantic::ScopeId { }, false)
                    : std::nullopt;
                if (!binding || !binding->signal || binding->width == 0U) {
                    return std::nullopt;
                }
                nested = std::vector<HirInoutActual> { HirInoutActual {
                    *hir_identity_signal(binding->signal, "inout actual"), 0U, binding->width, 0U } };
            } else {
                nested = hir_inout_actual(operand);
            }
            if (!nested) {
                return std::nullopt;
            }
            pieces.insert(pieces.begin(), nested->begin(), nested->end());
        }
        std::size_t formal_offset { };
        for (auto& piece : pieces) {
            piece.formal_offset += formal_offset;
            formal_offset += piece.width;
        }
        return pieces.empty() ? std::nullopt : std::optional { pieces };
    }
    if (kind != semantic::sv::ExpressionKind::index
        && kind != semantic::sv::ExpressionKind::slice) {
        return std::nullopt;
    }
    const auto declaration = hir_target_declaration(expression);
    const auto binding = declaration
        ? hir_runtime_binding(*declaration, semantic::ScopeId { }, false)
        : std::nullopt;
    const auto selection = hir_constant_selection(
        expression, semantic::ScopeId { });
    if (!binding || !binding->signal || !selection
        || selection->width == 0U) {
        return std::nullopt;
    }
    return std::vector<HirInoutActual> { HirInoutActual {
        *hir_identity_signal(binding->signal, "inout actual"), selection->offset, selection->width, 0U } };
}

std::optional<Process> Lowerer::lower_hir_input_actual(
    const semantic::ExpressionId expression,
    const SignalId destination,
    const frontend::Language language,
    const std::string_view hierarchy,
    const std::size_t order,
    std::optional<semantic::vhdl::SubtypeIndication> vhdl_context,
    const std::optional<std::pair<std::uint32_t, std::uint32_t>> actual_slice)
{
    [[maybe_unused]] const ScopedLoweringEntryProfile entry_profile {
        ScopedLoweringEntryProfile::Kind::actual, *this
    };
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    if (specialized_hir_unit_ == nullptr
        || destination >= design_.signal_info_.size()) {
        return std::nullopt;
    }
    const auto source = specialized_hir_unit_->find_expression(expression);
    if (!source) {
        return std::nullopt;
    }
    const auto scope = semantic::ScopeId { };
    // Port and primitive actuals are already retained-HIR expressions. Let
    // the direct expression lowerer own their complete surface and precise
    // diagnostics instead of rejecting newer compound forms in the
    // conservative process-capability preflight.
    HirProcessDescription description;
    description.source = source->systemverilog != nullptr
        ? source->systemverilog->source
        : source->vhdl->source;
    description.scope = scope;
    description.name = "port_actual_" + std::to_string(order);
    description.excludes_body_dependencies = source->vhdl != nullptr;
    description.input_actual = expression;
    description.input_actual_destination = destination;
    description.input_actual_vhdl_context = std::move(vhdl_context);
    description.actual_slice = actual_slice;
    description.kind = language == frontend::Language::Vhdl2008
        ? frontend::ProcessKind::VhdlProcess
        : frontend::ProcessKind::SystemVerilogAlwaysComb;
    description.wildcard_sensitivity = true;
    description.require_wildcard_dependency = false;
    description.always_comb_or_latch = true;
    auto process = lower_hir_process_body(description, language, hierarchy);
    if (process) {
        process->origin = support::GeneratedObjectOrigin::port_input_adapter;
    }
    return process;
}

std::optional<Process> Lowerer::lower_hir_vhdl_result_object(
    const semantic::ExpressionId expression,
    const ContainerObjectId object,
    const std::string_view hierarchy)
{
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    if (specialized_hir_unit_ == nullptr
        || object >= design_.container_objects_.size()) {
        return std::nullopt;
    }
    const auto source = specialized_hir_unit_->find_expression(expression);
    if (!source || source->vhdl == nullptr) {
        return std::nullopt;
    }
    HirProcessDescription description;
    description.source = source->vhdl->source;
    description.name = "$elaboration_result";
    description.input_actual = expression;
    description.input_actual_container_object = object;
    description.kind = frontend::ProcessKind::VhdlProcess;
    description.initial = true;
    description.require_wildcard_dependency = false;
    return lower_hir_process_body(
        description, frontend::Language::Vhdl2008, hierarchy);
}

std::optional<Process> Lowerer::lower_hir_elaboration_string(
    const semantic::ExpressionId expression,
    const StringObjectId object,
    const std::string_view hierarchy)
{
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    if (specialized_hir_unit_ == nullptr
        || object >= design_.string_objects_.size()) {
        return std::nullopt;
    }
    const auto source = specialized_hir_unit_->find_expression(expression);
    if (!source || source->vhdl == nullptr) {
        return std::nullopt;
    }
    HirProcessDescription description;
    description.source = source->vhdl->source;
    description.name = "$elaboration_string";
    description.input_actual = expression;
    description.input_actual_string_object = object;
    description.kind = frontend::ProcessKind::VhdlProcess;
    description.initial = true;
    description.require_wildcard_dependency = false;
    return lower_hir_process_body(
        description, frontend::Language::Vhdl2008, hierarchy);
}

std::optional<Process> Lowerer::lower_hir_package_initializer(
    const semantic::DeclarationId declaration_id,
    const SignalId destination,
    const frontend::Language language,
    const std::string_view hierarchy)
{
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    if (specialized_hir_unit_ == nullptr
        || language != frontend::Language::SystemVerilog2017
        || destination >= design_.signal_info_.size()) {
        return std::nullopt;
    }
    const auto declaration
        = specialized_hir_unit_->find_declaration(declaration_id);
    if (!declaration || declaration->systemverilog == nullptr
        || declaration->systemverilog->form
            != semantic::sv::DeclarationForm::variable
        || !declaration->systemverilog->initializer
        || !declaration->systemverilog->type
        || !declaration->systemverilog->scope.valid()) {
        return std::nullopt;
    }
    const auto initializer = *declaration->systemverilog->initializer;
    const auto expression
        = specialized_hir_unit_->find_expression(initializer);
    const auto binding = hir_runtime_binding(
        declaration_id, declaration->systemverilog->scope, true);
    if (!expression || expression->systemverilog == nullptr
        || !binding || binding->kind != HirRuntimeBindingKind::signal
        || hir_identity_signal(binding->signal, "destination")
            != std::optional { destination }) {
        return std::nullopt;
    }

    HirProcessDescription description;
    description.source = expression->systemverilog->source;
    description.scope = declaration->systemverilog->scope;
    description.name = "$package_static_initializer_"
        + std::to_string(declaration_id.value());
    description.input_actual = initializer;
    description.input_actual_destination = destination;
    description.input_actual_assignment_context = true;
    auto assignment_type = declaration->systemverilog->type;
    if (assignment_type && !assignment_type->target.target.valid()) {
        const auto resolved = hir_resolver().effective_systemverilog_type(
            *assignment_type, declaration->systemverilog->scope);
        if (resolved && resolved->target.target.valid()) {
            assignment_type = *resolved;
        }
    }
    description.input_actual_assignment_type = std::move(assignment_type);
    description.kind = frontend::ProcessKind::Initial;
    description.initial = true;
    description.require_wildcard_dependency = false;
    // `C#(7) h = new` allocates the declaration's class specialization
    // (IEEE 1800-2017 8.25).
    const auto saved_target = std::exchange(
        hir_allocation_target_, std::optional { declaration_id });
    auto process = lower_hir_process_body(description, language, hierarchy);
    hir_allocation_target_ = saved_target;
    return process;
}

std::optional<Process> Lowerer::lower_hir_declaration_initializer(
    const semantic::DeclarationId declaration_id,
    const frontend::Language language,
    const std::string_view hierarchy)
{
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    if (specialized_hir_unit_ == nullptr
        || language != frontend::Language::SystemVerilog2017) {
        return std::nullopt;
    }
    const auto declaration
        = specialized_hir_unit_->find_declaration(declaration_id);
    if (!declaration || declaration->systemverilog == nullptr
        || declaration->systemverilog->form
            != semantic::sv::DeclarationForm::variable
        || !declaration->systemverilog->initializer
        || !declaration->systemverilog->type
        || !declaration->systemverilog->scope.valid()) {
        return std::nullopt;
    }
    const auto initializer = *declaration->systemverilog->initializer;
    const auto expression
        = specialized_hir_unit_->find_expression(initializer);
    const auto storage = hir_static_storage(declaration_id);
    if (!expression || expression->systemverilog == nullptr || !storage) {
        return std::nullopt;
    }
    HirProcessDescription description;
    description.source = expression->systemverilog->source;
    description.scope = declaration->systemverilog->scope;
    description.name = "$declaration_initializer_"
        + std::to_string(declaration_id.value());
    description.input_actual = initializer;
    if (storage->signal) {
        description.input_actual_destination = *storage->signal;
        description.input_actual_declaration = declaration_id;
        description.input_actual_assignment_context = true;
        auto assignment_type = declaration->systemverilog->type;
        if (assignment_type && !assignment_type->target.target.valid()) {
            const auto resolved = hir_resolver().effective_systemverilog_type(
                *assignment_type, declaration->systemverilog->scope);
            if (resolved && resolved->target.target.valid()) {
                assignment_type = *resolved;
            }
        }
        description.input_actual_assignment_type = std::move(assignment_type);
    } else {
        description.input_actual_string_object = storage->string;
        description.input_actual_container_object = storage->container;
        description.input_actual_declaration = declaration_id;
    }
    description.kind = frontend::ProcessKind::Initial;
    description.initial = true;
    description.require_wildcard_dependency = false;
    description.declaration_initializer = true;
    // `C h = new` allocates the declaration's class specialization (8.25).
    const auto saved_target = std::exchange(
        hir_allocation_target_, std::optional { declaration_id });
    auto process = lower_hir_process_body(description, language, hierarchy);
    hir_allocation_target_ = saved_target;
    return process;
}

std::optional<Process> Lowerer::lower_hir_package_object_initializer(
    const semantic::DeclarationId declaration_id,
    const std::optional<StringObjectId> string_object,
    const std::optional<ContainerObjectId> container_object,
    const std::string_view hierarchy)
{
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    if (specialized_hir_unit_ == nullptr
        || string_object.has_value() == container_object.has_value()
        || (string_object && *string_object >= design_.string_objects_.size())
        || (container_object
            && *container_object >= design_.container_objects_.size())) {
        return std::nullopt;
    }
    const auto declaration
        = specialized_hir_unit_->find_declaration(declaration_id);
    if (!declaration || declaration->systemverilog == nullptr
        || declaration->systemverilog->form
            != semantic::sv::DeclarationForm::variable
        || !declaration->systemverilog->initializer
        || !declaration->systemverilog->type
        || !declaration->systemverilog->scope.valid()) {
        return std::nullopt;
    }
    const auto initializer = *declaration->systemverilog->initializer;
    const auto expression
        = specialized_hir_unit_->find_expression(initializer);
    if (!expression || expression->systemverilog == nullptr) {
        return std::nullopt;
    }
    HirProcessDescription description;
    description.source = expression->systemverilog->source;
    description.scope = declaration->systemverilog->scope;
    description.name = "$package_static_initializer_"
        + std::to_string(declaration_id.value());
    description.input_actual = initializer;
    description.input_actual_string_object = string_object;
    description.input_actual_container_object = container_object;
    description.input_actual_declaration = declaration_id;
    description.kind = frontend::ProcessKind::Initial;
    description.initial = true;
    description.require_wildcard_dependency = false;
    return lower_hir_process_body(
        description, frontend::Language::SystemVerilog2017, hierarchy);
}

std::optional<Process> Lowerer::lower_hir_class_static_initializer(
    const std::string_view specialization_identity,
    const semantic::DeclarationId property_declaration,
    const std::string_view hierarchy)
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    auto& index = class_specializations();
    const auto specialization = index.find(specialization_identity);
    if (!specialization) {
        return std::nullopt;
    }
    // The index may grow while the initializer is lowered, which moves its
    // entries; the description keeps its own copy of the property.
    const auto& owner = index.at(*specialization);
    const auto found = std::ranges::find_if(owner.properties,
        [&](const semantic::sv::SpecializedClassProperty& candidate) {
            return candidate.declaration == property_declaration
                && candidate.owner_identity == owner.declaration_identity;
        });
    if (found == owner.properties.end() || !found->static_storage
        || !found->initializer) {
        return std::nullopt;
    }
    const auto property = *found;
    HirProcessDescription description;
    description.source = property.source;
    description.scope = owner.declaration_scope;
    description.name = "$class_static_initializer_"
        + support::member_identity(specialization_identity, property.name);
    description.class_static_initializer
        = HirProcessDescription::ClassStaticInitializer {
              *specialization, &property };
    description.kind = frontend::ProcessKind::Initial;
    description.initial = true;
    description.require_wildcard_dependency = false;
    return lower_hir_process_body(
        description, frontend::Language::SystemVerilog2017, hierarchy);
}

std::optional<Lowerer::HirVhdlResolverProgram>
Lowerer::lower_hir_vhdl_resolver_process(const SignalId signal,
    const semantic::DeclarationId function, const std::size_t driver_count,
    const std::string_view hierarchy,
    std::vector<VhdlResolverSegment> segments,
    std::vector<VhdlDriverRegions> driver_regions, const bool dynamic_count)
{
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    const auto declaration = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_declaration(function)
        : std::nullopt;
    if (!declaration || declaration->vhdl == nullptr
        || signal >= design_.signal_info_.size()) {
        return std::nullopt;
    }
    HirProcessDescription description;
    description.source = declaration->vhdl->source;
    description.scope = declaration->vhdl->scope;
    const auto& name = design_.signal_info_[signal].name;
    description.name = "resolver_"
        + name.substr(name.find_last_of('.') + 1U);
    description.kind = frontend::ProcessKind::VhdlProcess;
    description.vhdl_resolver = HirProcessDescription::VhdlResolver {
        signal, function, driver_count, std::move(segments),
        std::move(driver_regions), dynamic_count };
    hir_vhdl_resolver_registers_.reset();
    auto process = lower_hir_process_body(
        description, frontend::Language::Vhdl2008, hierarchy);
    if (!process || !hir_vhdl_resolver_registers_) {
        return std::nullopt;
    }
    // The runtime runs the program once per resolution; it is never
    // scheduled itself.
    process->initialize = false;
    return HirVhdlResolverProgram { std::move(*process),
        hir_vhdl_resolver_registers_->first,
        hir_vhdl_resolver_registers_->second };
}

std::optional<Lowerer::HirVhdlConversionProgram>
Lowerer::lower_hir_vhdl_conversion_program(
    const semantic::ExpressionId expression,
    const SignalId destination,
    const std::string_view hierarchy,
    std::optional<semantic::vhdl::SubtypeIndication> vhdl_context,
    std::optional<HirInputActualMember> member,
    const std::optional<SignalId> converted)
{
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    if (specialized_hir_unit_ == nullptr
        || destination >= design_.signal_info_.size()) {
        return std::nullopt;
    }
    const auto source = specialized_hir_unit_->find_expression(expression);
    if (!source || source->vhdl == nullptr) {
        return std::nullopt;
    }
    HirProcessDescription description;
    description.source = source->vhdl->source;
    description.scope = semantic::ScopeId { };
    const auto& name = design_.signal_info_[destination].name;
    description.name = "conversion_"
        + name.substr(name.find_last_of('.') + 1U);
    description.input_actual = expression;
    description.input_actual_destination = destination;
    description.input_actual_vhdl_context = std::move(vhdl_context);
    description.input_actual_program = true;
    description.input_actual_member = std::move(member);
    description.kind = frontend::ProcessKind::VhdlProcess;
    hir_vhdl_resolver_registers_.reset();
    // Inertial parts of an aggregate actual follow their signals a delta
    // later than its other parts (IEEE 1076-2008 6.5.7.1, 14.7.3.3).
    struct InertialPartDelay {
        bool& flag;
        ~InertialPartDelay() { flag = false; }
    } inertial_part_delay { hir_delay_inertial_actual_parts_ };
    hir_delay_inertial_actual_parts_ = true;
    auto process = lower_hir_process_body(
        description, frontend::Language::Vhdl2008, hierarchy);
    hir_delay_inertial_actual_parts_ = false;
    if (!process || !hir_vhdl_resolver_registers_) {
        return std::nullopt;
    }
    // The object the conversion is applied to is a source whether or not
    // the function's result reads it (`f(s)` returning a constant): the
    // conversion is of that object's value (IEEE 1076-2008 6.5.7.1,
    // 14.7.3.3).
    std::vector<SignalId> sources;
    if (converted) {
        sources.push_back(*converted);
    }
    for (const auto& dependency : implicit_signal_dependencies_) {
        if (std::ranges::find(sources, dependency.signal) == sources.end()) {
            sources.push_back(dependency.signal);
        }
    }
    if (sources.empty()) {
        return std::nullopt;
    }
    // The runtime runs the program whenever a source changes; it is never
    // scheduled itself.
    process->initialize = false;
    process->static_sensitivity.clear();
    return HirVhdlConversionProgram {
        HirVhdlResolverProgram { std::move(*process),
            hir_vhdl_resolver_registers_->first,
            hir_vhdl_resolver_registers_->second },
        std::move(sources),
    };
}

std::optional<Lowerer::HirVhdlFormalConversion>
Lowerer::lower_hir_vhdl_formal_conversion(
    const semantic::ExpressionId target_id,
    const semantic::ExpressionId value_id,
    const bool effective,
    const std::string_view hierarchy)
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(value_id);
    // The driving side reads the formal through the call `f(s)`; the
    // effective side of an inout formal reads its actual, through the
    // actual part's function when there is one (IEEE 1076-2008 6.5.7.1).
    if (!expression || expression->vhdl == nullptr
        || (!effective
            && (expression->vhdl->kind
                    != semantic::vhdl::ExpressionKind::call
                || expression->vhdl->operands.size() != 1U))) {
        return std::nullopt;
    }
    const auto operand = effective
        ? expression
        : specialized_hir_unit_->find_expression(
              expression->vhdl->operands.front());
    const auto target = specialized_hir_unit_->find_expression(target_id);
    // The actual is a name, or a static element or slice of one, which the
    // member selection below resolves (IEEE 1076-2008 6.5.7.1).
    const auto target_kind = target && target->vhdl != nullptr
        ? target->vhdl->kind
        : semantic::vhdl::ExpressionKind::invalid;
    if (!operand || operand->vhdl == nullptr
        || (!effective
            && operand->vhdl->kind != semantic::vhdl::ExpressionKind::name)
        || (target_kind != semantic::vhdl::ExpressionKind::name
            && (effective
                || (target_kind != semantic::vhdl::ExpressionKind::index
                    && target_kind != semantic::vhdl::ExpressionKind::slice
                    && target_kind
                        != semantic::vhdl::ExpressionKind::call)))) {
        return std::nullopt;
    }
    const auto* const value = &value_id;
    const auto declaration = hir_target_declaration(target_id);
    const auto binding = declaration
        ? hir_runtime_binding(*declaration, semantic::ScopeId { }, true)
        : std::nullopt;
    if (!binding || !binding->signal) {
        return std::nullopt;
    }
    // A static subelement target (`r.inner`, `v(3 downto 2)`) takes the
    // program's value as the driver of that subelement.
    std::optional<std::pair<std::uint32_t, std::uint32_t>> slice;
    std::optional<HirInputActualMember> member;
    std::optional<semantic::vhdl::SubtypeIndication> context;
    if (const auto record = specialized_hir_unit_->find_declaration(
            *declaration);
        !record || record->vhdl == nullptr) {
        return std::nullopt;
    } else if (target_kind != semantic::vhdl::ExpressionKind::name
        || (target->vhdl->referenced_name
            && target->vhdl->referenced_name->part_count
                > target->vhdl->referenced_name->object_parts)) {
        // A subelement of the actual (`r.inner`, `v(3 downto 2)`, `v(1)`):
        // a name whose suffixes after the object select elements (8.3),
        // never told by its text.
        auto selection = effective
            ? std::nullopt
            : hir_vhdl_member_selection(target_id);
        // A static slice of the actual signal itself (`v(3 downto 2)`) has
        // the signal's element type (IEEE 1076-2008 8.5).
        if (!selection && !effective
            && target_kind == semantic::vhdl::ExpressionKind::slice
            && !target->vhdl->operands.empty()) {
            const auto prefix = specialized_hir_unit_->find_expression(
                target->vhdl->operands.front());
            const auto range
                = hir_constant_selection(target_id, semantic::ScopeId { });
            const auto subtype = hir_vhdl_expression_subtype(target_id);
            if (prefix && prefix->vhdl != nullptr
                && prefix->vhdl->kind == semantic::vhdl::ExpressionKind::name
                && hir_target_declaration(target->vhdl->operands.front())
                    == declaration
                && range && subtype) {
                const auto& actual = design_.signal_info_[hir_signal_info_id(*binding->signal)];
                selection = HirVhdlMemberSelection { *declaration,
                    semantic::ExpressionId { }, *subtype, range->offset,
                    range->width, actual.source_domain, actual.is_signed,
                    std::nullopt, 0U };
            }
        }
        if (!selection || selection->declaration != *declaration
            || selection->index || selection->access_object_root
            || binding->signal_selection || selection->width == 0U
            || selection->offset + selection->width
                > design_.signal_info_[hir_signal_info_id(*binding->signal)].width
            || design_.signal_info_[hir_signal_info_id(*binding->signal)].width
                > std::numeric_limits<std::uint32_t>::max()) {
            return std::nullopt;
        }
        slice = std::pair { static_cast<std::uint32_t>(selection->offset),
            static_cast<std::uint32_t>(selection->width) };
        member = HirInputActualMember { selection->width, selection->domain,
            selection->signed_value,
            vhdl_integer_range(
                hir_effective_vhdl_subtype(selection->subtype)
                    .value_or(selection->subtype)) };
        context = selection->subtype;
    }
    // The object converted: the formal `s` of `f(s)`, or for the effective
    // value of an inout formal the actual designator `d` of `g(d)` or `d`
    // (6.5.7.1).
    const auto designator = !effective
        ? expression->vhdl->operands.front()
        : expression->vhdl->kind == semantic::vhdl::ExpressionKind::call
            && expression->vhdl->operands.size() == 1U
        ? expression->vhdl->operands.front()
        : value_id;
    const auto converted_declaration = hir_target_declaration(designator);
    const auto converted_binding = converted_declaration
        ? hir_runtime_binding(*converted_declaration, semantic::ScopeId { }, true)
        : std::nullopt;
    auto conversion = lower_hir_vhdl_conversion_program(*value,
        *hir_identity_signal(binding->signal, "conversion"), hierarchy, std::move(context), std::move(member),
        converted_binding ? hir_identity_signal(converted_binding->signal, "conversion") : std::nullopt);
    if (!conversion) {
        return std::nullopt;
    }
    return HirVhdlFormalConversion {
        *hir_identity_signal(binding->signal, "conversion"), std::move(*conversion), effective, slice };
}

std::optional<Lowerer::HirVhdlBlockGuard>
Lowerer::lower_hir_vhdl_block_guard(
    const semantic::StatementId statement_id,
    const semantic::DeclarationId guard,
    const std::string_view hierarchy)
{
    const auto statement = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_statement(statement_id)
        : std::nullopt;
    if (!statement || statement->vhdl == nullptr
        || statement->vhdl->kind
            != semantic::vhdl::StatementKind::signal_assignment
        || !statement->vhdl->target || !statement->vhdl->value
        || hir_target_declaration(*statement->vhdl->target) != guard) {
        return std::nullopt;
    }
    const auto binding = hir_runtime_binding(guard, semantic::ScopeId { }, true);
    if (!binding || !binding->signal || binding->signal_selection) {
        return std::nullopt;
    }
    if (hir_signal_dependencies(*statement->vhdl->value, semantic::ScopeId { })
            .empty()) {
        const auto value = hir_constant_integer(*statement->vhdl->value);
        if (!value || (*value != 0 && *value != 1)) {
            return std::nullopt;
        }
        return HirVhdlBlockGuard { *hir_identity_signal(binding->signal, "block guard"), std::nullopt, *value != 0 };
    }
    auto conversion = lower_hir_vhdl_conversion_program(
        *statement->vhdl->value, *hir_identity_signal(binding->signal, "conversion"), hierarchy, std::nullopt,
        std::nullopt);
    if (!conversion) {
        return std::nullopt;
    }
    return HirVhdlBlockGuard {
        *hir_identity_signal(binding->signal, "block guard"), std::move(*conversion), std::nullopt };
}

std::optional<Process> Lowerer::lower_hir_output_actual(
    const SignalId source,
    const semantic::ExpressionId expression,
    const frontend::Language language,
    const std::string_view hierarchy,
    const std::size_t order,
    const std::optional<std::pair<std::uint32_t, std::uint32_t>> actual_slice,
    const semantic::vhdl::ModeViewInterfaceProfile* const view)
{
    [[maybe_unused]] const ScopedLoweringEntryProfile entry_profile {
        ScopedLoweringEntryProfile::Kind::actual, *this
    };
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    if (specialized_hir_unit_ == nullptr
        || source >= design_.signal_info_.size()
        || !specialized_hir_unit_->find_expression(expression)) {
        return std::nullopt;
    }
    HirProcessDescription description;
    const auto target = specialized_hir_unit_->find_expression(expression);
    description.source = target->systemverilog != nullptr
        ? target->systemverilog->source
        : target->vhdl->source;
    description.scope = semantic::ScopeId { };
    description.name = "port_result_" + std::to_string(order);
    description.output_actual_source = source;
    description.output_actual = expression;
    description.output_actual_view = view != nullptr
            && view->composition
                == semantic::vhdl::ModeViewCompositionState::complete
        ? view
        : nullptr;
    description.actual_slice = actual_slice;
    description.kind = language == frontend::Language::Vhdl2008
        ? frontend::ProcessKind::VhdlProcess
        : frontend::ProcessKind::SystemVerilogAlwaysComb;
    description.wildcard_sensitivity = true;
    description.require_wildcard_dependency = false;
    description.always_comb_or_latch = true;
    auto process = lower_hir_process_body(description, language, hierarchy);
    if (process) {
        process->origin = support::GeneratedObjectOrigin::port_output_adapter;
    }
    return process;
}

bool Lowerer::lower_hir_output_actual_write(
    const semantic::ExpressionId target,
    RegisterId source)
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(target)
        : std::nullopt;
    if (expression && hir_container_element_binding(target)) {
        return lower_hir_packed_copy_out(target, source);
    }
    // The value copied to an element of the actual belongs to the element's
    // subtype (IEEE 1076-2008 4.2.2.2).
    if (const auto subtype = hir_vhdl_element_name_subtype(target)) {
        emit_hir_vhdl_element_subtype_check(source, *subtype, std::nullopt,
            runtime_source_location(hir_source_span(expression->vhdl->source)));
    }
    // A stream of unpacked operands takes the output's bits in order; a
    // value wider than the operands supplies its leftmost bits (IEEE
    // 1800-2017 11.4.14.3, 23.3.3).
    if (expression && expression->systemverilog != nullptr
        && hir_sv_container_stream(target)) {
        ContainerType bit_queue;
        bit_queue.element_kind = ContainerElementKind::Packed;
        bit_queue.element_width = 1U;
        bit_queue.queue = true;
        const auto bits = allocate_container_register(bit_queue);
        ContainerBitstream clear;
        clear.operation = ContainerBitstreamOperation::clear;
        clear.bits = bits;
        process_.operations.emplace_back(clear);
        ContainerBitstream append;
        append.operation = ContainerBitstreamOperation::append_value;
        append.bits = bits;
        append.value = source;
        process_.operations.emplace_back(append);
        return lower_hir_sv_stream_target_bits(target, bits);
    }
    // An output connected to a streaming concatenation unpacks into its
    // operands (IEEE 1800-2017 11.4.14.3, 23.3.3): the leftmost bits fill
    // the stream, a `<<` stream reverses its slices, and each operand then
    // takes its bits like a concatenation.
    if (expression && expression->systemverilog != nullptr
        && expression->systemverilog->kind
            == semantic::sv::ExpressionKind::call
        && (expression->systemverilog->marker
                == support::ExpressionMarker::stream_left
            || expression->systemverilog->marker
                == support::ExpressionMarker::stream_right)
        && expression->systemverilog->operands.size() >= 2U
        && !hir_sv_container_stream(target)) {
        const auto& stream = *expression->systemverilog;
        const auto slice_size = hir_constant_integer(stream.operands.front());
        if (!slice_size || *slice_size <= 0) {
            return false;
        }
        std::vector<std::size_t> widths;
        std::size_t total { };
        for (std::size_t index = 1U; index < stream.operands.size(); ++index) {
            const auto width = hir_expression_width(
                stream.operands[index], hir_process_scope_);
            if (!width || *width == 0U
                || *width > std::numeric_limits<std::uint32_t>::max()
                    - total) {
                return false;
            }
            widths.push_back(*width);
            total += *width;
        }
        const auto slice = static_cast<std::size_t>(*slice_size);
        const bool reversed = stream.marker == support::ExpressionMarker::stream_left
            && slice < total;
        if (reversed && total % slice != 0U) {
            return false;
        }
        const auto source_width = register_width(source);
        auto value = source;
        if (source_width > total) {
            value = allocate_register(total, register_domain(source));
            process_.operations.emplace_back(Extract {
                value, source,
                static_cast<std::uint32_t>(source_width - total),
                static_cast<std::uint32_t>(total) });
        } else if (source_width < total) {
            const auto fill = load_constant(
                unsigned_value(0U, total - source_width),
                register_domain(source));
            value = allocate_register(total, register_domain(source));
            process_.operations.emplace_back(Concatenate {
                value, { source, fill }, static_cast<std::uint32_t>(total) });
        }
        if (reversed) {
            std::vector<RegisterId> slices;
            for (std::size_t offset { }; offset < total; offset += slice) {
                const auto part = allocate_register(
                    slice, register_domain(value));
                process_.operations.emplace_back(Extract {
                    part, value, static_cast<std::uint32_t>(offset),
                    static_cast<std::uint32_t>(slice) });
                slices.push_back(part);
            }
            const auto reordered = allocate_register(
                total, register_domain(value));
            process_.operations.emplace_back(Concatenate {
                reordered, std::move(slices),
                static_cast<std::uint32_t>(total) });
            value = reordered;
        }
        auto offset = total;
        for (std::size_t index { }; index < widths.size(); ++index) {
            offset -= widths[index];
            const auto part = allocate_register(
                widths[index], register_domain(value));
            process_.operations.emplace_back(Extract {
                part, value, static_cast<std::uint32_t>(offset),
                static_cast<std::uint32_t>(widths[index]) });
            if (!lower_hir_output_actual_write(
                    stream.operands[index + 1U], part)) {
                return false;
            }
        }
        return true;
    }
    // An output connected to a concatenation of variables or nets writes
    // each operand its bits, most significant first (23.3.3).
    if (expression && expression->systemverilog != nullptr
        && expression->systemverilog->kind
            == semantic::sv::ExpressionKind::concatenation
        && !expression->systemverilog->operands.empty()) {
        const auto& operands = expression->systemverilog->operands;
        std::vector<std::size_t> widths;
        std::size_t total { };
        for (const auto operand : operands) {
            const auto width = hir_expression_width(
                operand, hir_process_scope_);
            if (!width || *width == 0U
                || *width > std::numeric_limits<std::uint32_t>::max()
                    - total) {
                return false;
            }
            widths.push_back(*width);
            total += *width;
        }
        if (register_width(source) != total) {
            source = resize_register(source, total, false);
        }
        auto offset = total;
        for (std::size_t index { }; index < operands.size(); ++index) {
            offset -= widths[index];
            const auto part = allocate_register(
                widths[index], register_domain(source));
            process_.operations.emplace_back(Extract {
                part,
                source,
                static_cast<std::uint32_t>(offset),
                static_cast<std::uint32_t>(widths[index]),
            });
            if (!lower_hir_output_actual_write(operands[index], part)) {
                return false;
            }
        }
        return true;
    }
    const auto declaration = expression
        ? hir_target_declaration(target)
        : std::nullopt;
    const auto binding = declaration
        ? hir_runtime_binding(*declaration, hir_process_scope_, true)
        : std::nullopt;
    // An output port connected to a packed place inside an unpacked
    // structure or array (`.o(vst.f)`) writes through its value path
    // (IEEE 1800-2023 23.3.3, 7.2).
    const auto write_value_path = [&] {
        const auto path = hir_sv_value_path(target);
        if (!path || !path->leaf || path->string_leaf) {
            return false;
        }
        const auto width = path->packed_tail
            ? path->packed_tail->width
            : path->type.element_width;
        if (register_width(source) != width) {
            source = resize_register(source, width, false);
        }
        return lower_hir_sv_value_path_write(*path, source, std::nullopt);
    };
    // An output port connected to a member of an interface instance
    // (`.dout(dif.dout)`, IEEE 1800-2017 23.3.3).
    if (expression && !binding && expression->systemverilog != nullptr
        && expression->systemverilog->kind == semantic::sv::ExpressionKind::name
        && elaboration_detail::systemverilog_selected_name(*expression->systemverilog)) {
        // By the name's analysis record (gate BE H6).
        const auto signal = hir_hierarchical_signal(
            expression->systemverilog->text, target);
        if (!signal || *signal >= design_.signals_.size()) {
            return write_value_path();
        }
        const auto width = design_.signals_[*signal].initial_value.width();
        if (register_width(source) != width) {
            source = resize_register(source, width, false);
        }
        process_.operations.emplace_back(WriteUpdate {
            SignalRef::direct(*signal),
            source,
            process_.scheduling_domain == ProcessSchedulingDomain::systemverilog
                ? SignalUpdateDomain::systemverilog_active
                : SignalUpdateDomain::generic,
        });
        return true;
    }
    if (!expression || !binding
        || !signal_binding_is_writable(*binding)) {
        return false;
    }
    // A static element of a multidimensional VHDL array (`s(v, i)`) is one
    // flattened selection of its signal (IEEE 1076-2008 8.4, 6.5.7.1).
    if (expression->vhdl != nullptr
        && expression->vhdl->kind == semantic::vhdl::ExpressionKind::call) {
        if (const auto array = hir_vhdl_array_selection(target);
            array && array->dynamic_indices.empty()
            && array->declaration == *declaration && array->width != 0U
            && array->offset <= binding->width
            && array->width <= binding->width - array->offset) {
            if (register_width(source) != array->width) {
                source = resize_register(
                    source, array->width, array->signed_value);
            }
            process_.operations.emplace_back(WriteUpdateSlice {
                *binding->signal,
                source,
                static_cast<std::uint32_t>(array->offset),
                SignalUpdateDomain::generic,
            });
            record_readonly_vhdl_output_write(*binding);
            return true;
        }
    }
    // A record element of a VHDL signal (`s.x.a`) is one static part of
    // it, with a driver of its own (IEEE 1076-2008 6.5.7.1, 14.7.2).
    if (expression->vhdl != nullptr
        && expression->vhdl->kind != semantic::vhdl::ExpressionKind::index
        && expression->vhdl->kind != semantic::vhdl::ExpressionKind::slice) {
        if (const auto member = hir_vhdl_member_selection(target);
            member && member->declaration == *declaration
            && !member->root.valid() && !member->index
            && !member->access_object_root && member->width != 0U
            && member->offset <= binding->width
            && member->width <= binding->width - member->offset
            && member->offset <= std::numeric_limits<std::uint32_t>::max()) {
            if (register_width(source) != member->width) {
                source = resize_register(
                    source, member->width, member->signed_value);
            }
            process_.operations.emplace_back(WriteUpdateSlice {
                *binding->signal,
                source,
                static_cast<std::uint32_t>(member->offset),
                SignalUpdateDomain::generic,
            });
            record_readonly_vhdl_output_write(*binding);
            return true;
        }
    }

    std::span<const semantic::ExpressionId> operands;
    std::string_view selection_operation;
    bool index = false;
    bool slice = false;
    if (expression->systemverilog != nullptr) {
        const auto& selected = *expression->systemverilog;
        operands = selected.operands;
        selection_operation = selected.text;
        index = selected.kind == semantic::sv::ExpressionKind::index;
        slice = selected.kind == semantic::sv::ExpressionKind::slice;
    } else {
        const auto& selected = *expression->vhdl;
        operands = selected.operands;
        selection_operation = selected.text;
        index = selected.kind == semantic::vhdl::ExpressionKind::index;
        slice = selected.kind == semantic::vhdl::ExpressionKind::slice;
    }
    const auto selected = index || slice;
    // A select of an element of a multidimensional packed array
    // (`.out(q[0][g])`) names the array through its enclosing selects.
    auto selected_root = selected && !operands.empty()
        ? operands.front()
        : target;
    bool nested_select { };
    while (selected && expression->systemverilog != nullptr) {
        const auto prefix = specialized_hir_unit_->find_expression(
            selected_root);
        if (!prefix || prefix->systemverilog == nullptr
            || prefix->systemverilog->kind
                != semantic::sv::ExpressionKind::index
            || prefix->systemverilog->operands.size() != 2U
            || prefix->systemverilog->text != "index") {
            break;
        }
        selected_root = prefix->systemverilog->operands.front();
        nested_select = true;
    }
    if (selected
        && (operands.size() != (index ? 2U : 3U)
            || hir_referenced_declaration(selected_root)
                != declaration)) {
        return false;
    }
    if (nested_select
        && !hir_constant_selection(target, hir_process_scope_)) {
        return false;
    }
    const auto member_selection = hir_systemverilog_member_selection(
        selected ? operands.front() : target);
    auto constant_selection = selected
        ? hir_constant_selection(target, hir_process_scope_)
        : std::nullopt;
    if (member_selection) {
        if (member_selection->offset
                > std::numeric_limits<std::uint32_t>::max()
            || member_selection->width
                > std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        if (constant_selection) {
            if (member_selection->offset
                > std::numeric_limits<std::size_t>::max()
                    - constant_selection->offset) {
                return false;
            }
            constant_selection->offset += member_selection->offset;
        } else if (!selected) {
            constant_selection = HirConstantSelection {
                member_selection->offset,
                member_selection->width,
            };
        }
    }
    // A constant select partly or wholly outside the declared range writes
    // only its bits inside the range (IEEE 1800-2017 11.5.1).
    if (selected && expression->systemverilog != nullptr && !nested_select
        && !member_selection && !constant_selection) {
        const auto range = hir_expression_range(
            operands.front(), hir_process_scope_);
        const auto first = hir_constant_integer(operands[1]);
        const auto second = slice
            ? hir_constant_integer(operands[2]) : first;
        if (range && first && second) {
            auto low = *first;
            auto high = *first;
            if (slice && selection_operation == "+:") {
                high = *first + *second - 1;
            } else if (slice && selection_operation == "-:") {
                low = *first - *second + 1;
            } else if (slice) {
                low = std::min(*first, *second);
                high = std::max(*first, *second);
            }
            const auto range_low = std::min(range->left, range->right);
            const auto range_high = std::max(range->left, range->right);
            if (high >= low && high - low < 4096
                && (low < range_low || high > range_high)) {
                if (high < range_low || low > range_high) {
                    return true;
                }
                const auto width = static_cast<std::size_t>(high - low + 1);
                if (register_width(source) != width) {
                    source = resize_register(
                        source, width, binding->signed_value);
                }
                const auto clipped_low = std::max(low, range_low);
                const auto clipped_high = std::min(high, range_high);
                const bool descending = range->left >= range->right;
                const auto value_offset = descending
                    ? clipped_low - low : high - clipped_high;
                const auto signal_offset = descending
                    ? clipped_low - range_low : range_high - clipped_high;
                const auto clipped_width = static_cast<std::uint32_t>(
                    clipped_high - clipped_low + 1);
                const auto clipped = allocate_register(
                    clipped_width, register_domain(source));
                process_.operations.emplace_back(Extract { clipped, source,
                    static_cast<std::uint32_t>(value_offset), clipped_width });
                process_.operations.emplace_back(WriteUpdateSlice {
                    *binding->signal,
                    clipped,
                    static_cast<std::uint32_t>(signal_offset),
                    process_.scheduling_domain
                            == ProcessSchedulingDomain::systemverilog
                        ? SignalUpdateDomain::systemverilog_active
                        : SignalUpdateDomain::generic,
                });
                return true;
            }
        }
    }
    const auto dynamic_part_width = slice && !constant_selection
        ? hir_dynamic_part_width(target, hir_process_scope_)
        : std::nullopt;
    const auto write_width = constant_selection
        ? std::optional { constant_selection->width }
        : index ? hir_index_target_width(target)
        : dynamic_part_width ? dynamic_part_width
        : !selected && member_selection
        ? std::optional { member_selection->width }
        : !selected ? std::optional { binding->width }
        : std::nullopt;
    if (!write_width || *write_width == 0U
        || *write_width > std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    if (register_width(source) != *write_width) {
        source = resize_register(
            source, *write_width,
            member_selection
                ? member_selection->signed_value
                : binding->signed_value);
    }
    // A part of a VHDL formal of a record of mixed kinds (an INTEGER
    // element of a record held as STD_ULOGIC values) is written to its
    // actual as a value of the actual's type (IEEE 1076-2019 6.5.7.1,
    // 14.7.3).
    if (!selected && !member_selection && expression->vhdl != nullptr
        && binding->domain != frontend::ValueDomain::Unknown
        && register_domain(source) != frontend::ValueDomain::Unknown
        && register_domain(source) != binding->domain) {
        const auto converted
            = allocate_register(register_width(source), binding->domain);
        process_.operations.emplace_back(CopyRegister { converted, source });
        source = converted;
    }
    if (!selected && !member_selection
        && (binding->domain == frontend::ValueDomain::Integer
            || binding->domain == frontend::ValueDomain::Bit2
            || binding->domain == frontend::ValueDomain::Boolean)
        && binding->integer_range) {
        process_.operations.emplace_back(IntegerCheck {
            source,
            std::min(binding->integer_range->left,
                binding->integer_range->right),
            std::max(binding->integer_range->left,
                binding->integer_range->right),
        });
    }
    if (!selected && !member_selection && binding->logic9_range
        && register_width(source) == 1U
        && register_domain(source) == frontend::ValueDomain::Logic9) {
        emit_hir_vhdl_logic9_check(source, *binding->logic9_range,
            expression && expression->vhdl != nullptr
                ? runtime_source_location(hir_source_span(expression->vhdl->source))
                : SourceLocation { });
    }
    if (constant_selection) {
        process_.operations.emplace_back(WriteUpdateSlice {
            *binding->signal,
            source,
            static_cast<std::uint32_t>(constant_selection->offset),
            process_.scheduling_domain
                    == ProcessSchedulingDomain::systemverilog
                ? SignalUpdateDomain::systemverilog_active
                : SignalUpdateDomain::generic,
        });
        record_readonly_vhdl_output_write(*binding);
        return true;
    }
    if (!selected) {
        process_.operations.emplace_back(
            WriteUpdate {
                *binding->signal,
                source,
                process_.scheduling_domain
                        == ProcessSchedulingDomain::systemverilog
                    ? SignalUpdateDomain::systemverilog_active
                    : SignalUpdateDomain::generic,
            });
        record_readonly_vhdl_output_write(*binding);
        return true;
    }
    const auto source_width = member_selection
        ? member_selection->width
        : binding->width;
    const auto dynamic = lower_hir_dynamic_index(
        operands[0], operands[1], source_width,
        member_selection
            ? static_cast<std::uint32_t>(member_selection->offset)
            : 0U);
    if (!dynamic) {
        return false;
    }
    if (index && register_width(source) > 1U) {
        // A multidimensional packed array element: the dynamic index holds
        // the element's bit offset.
        process_.operations.emplace_back(WriteUpdateDynamicPartSlice {
            *binding->signal,
            source,
            DynamicPartIndex {
                dynamic->index,
                dynamic->left,
                dynamic->right,
                dynamic->base_offset,
                static_cast<std::uint32_t>(register_width(source)),
                true,
                true,
            },
            process_.scheduling_domain
                    == ProcessSchedulingDomain::systemverilog
                ? SignalUpdateDomain::systemverilog_active
                : SignalUpdateDomain::generic,
        });
        record_readonly_vhdl_output_write(*binding);
        return true;
    }
    if (index) {
        process_.operations.emplace_back(WriteUpdateDynamicSlice {
            *binding->signal,
            source,
            *dynamic,
            process_.scheduling_domain
                    == ProcessSchedulingDomain::systemverilog
                ? SignalUpdateDomain::systemverilog_active
                : SignalUpdateDomain::generic,
        });
        record_readonly_vhdl_output_write(*binding);
        return true;
    }
    if (!dynamic_part_width) {
        return false;
    }
    process_.operations.emplace_back(WriteUpdateDynamicPartSlice {
        *binding->signal,
        source,
        DynamicPartIndex {
            dynamic->index,
            dynamic->left,
            dynamic->right,
            dynamic->base_offset,
            static_cast<std::uint32_t>(*dynamic_part_width),
            selection_operation == "+:",
            dynamic->left >= dynamic->right,
        },
        process_.scheduling_domain
                == ProcessSchedulingDomain::systemverilog
            ? SignalUpdateDomain::systemverilog_active
            : SignalUpdateDomain::generic,
    });
    record_readonly_vhdl_output_write(*binding);
    return true;
}

std::optional<Process> Lowerer::lower_hir_process_body(
    const HirProcessDescription& description,
    const frontend::Language language,
    const std::string_view hierarchy)
{
    implicit_virtual_interface_reported_ = false;
    auto lowered = lower_hir_process_body_attempts(
        description, language, hierarchy);
    implicit_sensitivity_process_.reset();
    // The reads of the final attempt through hierarchical names belong to
    // the process that is published with its identifier.
    if (lowered) {
        if (!hierarchical_marks_.empty() || !hir_assertion_controls_.sites.empty()
            || !hir_assertion_controls_.lists.empty()) {
            guard_design_write();
        }
        for (auto& mark : hierarchical_marks_) {
            mark.process = lowered->id;
            design_.hierarchical_reads_.push_back(std::move(mark));
        }
        // So do its assertion controls (gate BE R5).
        if (!hir_assertion_controls_.sites.empty()
            || !hir_assertion_controls_.lists.empty()) {
            design_.process_assertion_controls_.insert_or_assign(
                lowered->id, std::move(hir_assertion_controls_));
        }
    }
    hierarchical_marks_.clear();
    hir_assertion_controls_ = { };
    return lowered;
}

std::optional<Process> Lowerer::lower_hir_process_body_attempts(
    const HirProcessDescription& description,
    const frontend::Language language,
    const std::string_view hierarchy)
{
    // A process whose lowered class function bodies cannot all be lowered
    // is lowered again with calls to the failing functions left to the
    // runtime interpreter, and as a last resort with every class function
    // call left there.
    const auto diagnostics_before = diagnostics_.size();
    const auto processes_before = design_.process_count();
    const struct InterpretedClassFunctions {
        Lowerer& lowerer;
        ~InterpretedClassFunctions()
        {
            lowerer.hir_interpreted_class_functions_.clear();
            lowerer.hir_failed_class_functions_.clear();
        }
    } interpreted_scope { *this };
    std::optional<Process> lowered;
    for (;;) {
        class_functions_lowered_ = false;
        hir_failed_class_functions_.clear();
        lowered = lower_hir_process_body_once(
            description, language, hierarchy);
        // A virtual call that must test the classes of instances not yet
        // elaborated defers the whole process to the second pass.
        if (hierarchical_reference_retry_ && hir_class_dispatch_deferred_) {
            return std::nullopt;
        }
        // A pass that reported errors failed too, even if it produced a
        // process.
        if ((lowered && diagnostics_.size() == diagnostics_before)
            || !class_functions_lowered_ || !lower_class_functions_
            || design_.process_count() != processes_before) {
            return lowered;
        }
        // A hierarchical name not yet elaborated (a virtual interface
        // member read in a lowered class function) defers the whole
        // process to the second pass; the interpreter cannot resolve it
        // either.
        if (hierarchical_reference_retry_ && hierarchical_reference_missed_) {
            return std::nullopt;
        }
        // A function of a class that is not part of the UVM library, a
        // class deriving from the library included, is lowered or reported:
        // leaving its calls to the host class executor would run the body
        // outside the generated code. The failing statement's
        // FSIM-ELAB-HIR-001 diagnostic stays and fails the elaboration.
        const auto uvm_function = [&](const std::uint32_t declaration) {
            for (const auto& candidate :
                specialized_hir_unit_->design().systemverilog_hir.classes()) {
                for (const auto& method : candidate.methods) {
                    if (method.declaration.value() == declaration) {
                        return hir_uvm_library_identity(
                            candidate.canonical_identity);
                    }
                }
            }
            return false;
        };
        if (!std::ranges::all_of(hir_failed_class_functions_, uvm_function)) {
            return lowered;
        }
        bool narrowed { };
        for (const auto declaration : hir_failed_class_functions_) {
            narrowed = hir_interpreted_class_functions_.insert(declaration)
                           .second
                || narrowed;
        }
        if (!narrowed) {
            break;
        }
        if (elaboration_detail::trace_lowering_failures()) {
            for (auto index = diagnostics_before;
                 index < diagnostics_.size(); ++index) {
                std::cerr << "[fsim-hir-lower] class-function body left to "
                             "the runtime after "
                          << diagnostics_[index].code << ": "
                          << diagnostics_[index].message << '\n';
            }
        }
        diagnostics_.resize(diagnostics_before);
    }
    // Nothing left to narrow: the failing bodies' FSIM-ELAB-HIR-001
    // diagnostics stand. The process is not lowered again with every class
    // function call left to the host class executor.
    hir_interpreted_class_functions_.clear();
    return lowered;
}

// Clears the register, local and control state of one lowered process.
void Lowerer::reset_hir_process_state()
{
    hir_lowering_rejection_.reset();
    hir_virtual_interface_writes_.clear();
    hir_invoked_driver_regions_.clear();
    hir_invoked_programs_.clear();
    hir_vhdl_package_support_objects_.clear();
    hir_vhdl_shaped_locals_.clear();
    ++hir_vhdl_shaped_generation_;
    hir_vhdl_text_bounds_.clear();
    hir_vhdl_line_bounds_.clear();
    hir_vhdl_line_value_bounds_.clear();
    hir_vhdl_string_value_bounds_.clear();
    hir_vhdl_string_constant_bounds_.clear();
    hir_vhdl_line_view_owners_.clear();
    hir_vhdl_line_heap_.reset();
    hir_vhdl_line_native_actuals_.clear();
    hir_vhdl_shaped_heap_views_.clear();
    hir_vhdl_shaped_row_views_.clear();
    hir_vhdl_shaped_member_views_.clear();
    hir_vhdl_shaped_heap_profiles_.clear();
    hir_vhdl_access_heaps_.clear();
    hir_vhdl_protected_heaps_.clear();
    hir_vhdl_shaped_active_unit_ = nullptr;
    next_register_ = 0U;
    next_string_register_ = 0U;
    next_container_register_ = 0U;
    register_widths_.clear();
    register_domains_.clear();
    locals_.clear();
    hir_local_registers_.clear();
    hir_vhdl_psl_prev_slots_.clear();
    hir_local_string_registers_.clear();
    hir_local_container_registers_.clear();
    hir_local_container_types_.clear();
    hir_callable_frames_.clear();
    hir_callable_frame_by_identity_.clear();
    // Memoized queries are keyed by the active frame's index.
    clear_hir_vhdl_query_caches();
    hir_vhdl_captured_scalar_ranges_.clear();
    hir_callable_indices_.clear();
    hir_interface_callable_indices_.clear();
    pending_hir_callables_.clear();
    active_hir_callable_.reset();
    string_locals_.clear();
    debug_local_names_.clear();
    debug_local_occurrences_.clear();
    frame_local_names_.clear();
    hir_call_frame_numbers_.clear();
    frame_local_simple_names_.clear();
    local_scope_.clear();
    loop_controls_.clear();
    block_controls_.clear();
    named_block_controls_.clear();
    named_fork_controls_.clear();
}

std::optional<Process> Lowerer::lower_hir_process_body_once(
    const HirProcessDescription& description,
    const frontend::Language language,
    const std::string_view hierarchy)
{
    [[maybe_unused]] const HirEffectiveVhdlSubtypeCacheScope cache_scope {
        *this
    };
    process_ = Process { };
    generated_processes_.clear();
    implicit_signal_dependencies_.clear();
    hir_body_dependencies_.clear();
    hir_call_waits_.clear();
    hierarchical_marks_.clear();
    implicit_sensitivity_process_ = description.implicit_sensitivity_list
        ? std::optional { hir_source_span(description.source) }
        : std::nullopt;
    // The event controls through hierarchical names: the process waits on a
    // load port's delayed copy there too (IEEE 1364-2005 16.2.4).
    for (const auto& [signal, path] : description.hierarchical_sensitivities) {
        hierarchical_marks_.push_back({ 0U, 0U, signal, true, path, true });
    }
    deferred_assertion_action_phase_.reset();
    deferred_assertion_action_handoff_.reset();
    deferred_assertion_action_effects_.clear();
    deferred_assertion_control_.reset();
    hir_qualified_if_link_.reset();
    assertion_control_site_numbers_.clear();
    sva_local_widths_.clear();
    sva_local_kinds_.clear();
    sva_string_tables_.clear();
    sva_string_locals_.clear();
    language_ = language;
    // A process that holds a deferred assertion (directly or in a callable
    // it calls) clears its report queue at each flush point (16.4.2); no
    // other process gets the operation.
    hir_process_flushes_deferred_ = false;
    if (language != frontend::Language::Vhdl2008) {
        std::set<std::uint32_t> visited_callables;
        hir_process_flushes_deferred_ = hir_contains_deferred_assertion(
            description.statements, visited_callables);
    }
    sample_concurrent_assertion_reads_
        = description.concurrent_assertion;
    hierarchy_ = std::string { hierarchy };
    reset_hir_process_state();
    procedural_continuous_assignments_.clear();
    pending_monitor_drivers_.clear();
    procedural_continuous_assignment_by_statement_.clear();
    procedural_continuous_assignments_by_target_.clear();
    readonly_signal_write_operations_.clear();
    process_.id = static_cast<ProcessId>(design_.process_count());
    // A process lowered again (a retried or deferred attempt) records its
    // state machines afresh.
    if (coverage_fsm_drafts_ != nullptr) {
        coverage_fsm_drafts_->erase(process_.id);
    }
    hir_process_scope_ = description.scope;
    hir_debug_root_scope_ = description.scope;
    hir_process_static_scope_.clear();
    for (const auto declaration_id : description.declarations) {
        if (hir_static_storage(declaration_id)) {
            hir_process_static_scope_
                = "$block_" + std::to_string(description.scope.value());
            break;
        }
    }
    process_.scheduling_domain
        = (language == frontend::Language::SystemVerilog2017
            || language == frontend::Language::Verilog2005)
        ? ProcessSchedulingDomain::systemverilog
        : ProcessSchedulingDomain::generic;
    process_kind_ = description.kind;
    process_.program_owner = systemverilog_program_owner_;
    process_.name = std::string { hierarchy } + "."
        + (description.name.empty()
                ? "process_" + std::to_string(process_.id)
                : description.name);
    // Each attempt records its assertion controls afresh; an unnamed
    // process gives a concurrent assertion no name (20.11).
    hir_assertion_controls_ = { };
    hir_assertion_controls_.process_name = description.name;
    process_.final = description.final;
    process_.postponed = description.postponed;
    process_.observed = description.concurrent_assertion;
    if (description.final) {
        process_.initialize = false;
    }

    const auto diagnostics_before = diagnostics_.size();
    if (!initialize_hir_declarations(description.declarations)) {
        // A declaration whose initialization reported its own error (a
        // length mismatch, FSIM-ELAB-VHINIT-002) needs no second one.
        const bool reported = std::any_of(
            diagnostics_.begin()
                + static_cast<std::ptrdiff_t>(diagnostics_before),
            diagnostics_.end(), [](const Diagnostic& diagnostic) {
                return diagnostic.severity == DiagnosticSeverity::error;
            });
        if (!reported) {
            report(
                "FSIM-ELAB-HIR-001",
                "compiled HIR process '" + process_.name
                    + "' failed during local declaration initialization",
                hir_source_span(description.source));
        }
        process_ = { };
        hir_local_registers_.clear();
        hir_local_string_registers_.clear();
        hir_local_container_registers_.clear();
        hir_local_container_types_.clear();
        return std::nullopt;
    }
    process_.static_sensitivity = description.sensitivities;
    for (const auto& [expression, span] :
        description.implicit_state_sensitivities) {
        const auto attribute = hir_vhdl_implicit_state_attribute(
            expression, description.scope);
        const auto derived = attribute
            ? vhdl_implicit_state_signal(*attribute, span)
            : std::nullopt;
        if (!derived) {
            process_ = { };
            hir_local_registers_.clear();
            hir_local_string_registers_.clear();
            hir_local_container_registers_.clear();
            hir_local_container_types_.clear();
            return std::nullopt;
        }
        process_.static_sensitivity.push_back(
            { *derived, runtime::simir::EdgeKind::any });
    }
    // Procedural continuous assignments are also Verilog statements (IEEE
    // 1364-2005 9.3).
    if (language != frontend::Language::Vhdl2008
        && !description.statements.empty()) {
        prepare_hir_procedural_continuous_assignments(
            description.statements);
    }

    std::optional<RegisterId> event_baseline;
    if (description.event_expression) {
        const auto expression_width = hir_expression_width(
            *description.event_expression, hir_process_scope_);
        const auto width = expression_width;
        if (!width || *width == 0U
            || *width > std::numeric_limits<std::uint32_t>::max()) {
            process_ = { };
            return std::nullopt;
        }
        event_baseline = lower_hir_expression(
            *description.event_expression, *width);
        if (!event_baseline) {
            process_ = { };
            return std::nullopt;
        }
    }
    // The least significant bit of an edge-qualified event expression.
    const auto event_bit = [&](const RegisterId value) {
        if (!description.event_expression_scalar_edge
            || register_width(value) == 1U) {
            return value;
        }
        const auto bit = allocate_register(1U, register_domain(value));
        process_.operations.emplace_back(Extract { bit, value, 0U, 1U });
        return bit;
    };
    if (event_baseline) {
        event_baseline = event_bit(*event_baseline);
    }
    if (description.start_after_procedures) {
        process_.startup_phase
            = runtime::simir::ProcessStartupPhase::after_procedures;
    }
    if (description.declaration_initializer) {
        process_.startup_phase
            = runtime::simir::ProcessStartupPhase::declaration_initializer;
    }
    const auto resume_entry = static_cast<InstructionIndex>(
        process_.operations.size());
    std::optional<InstructionIndex> event_filter_branch;
    if (description.event_expression) {
        process_.operations.emplace_back(WaitSensitivity { });
        const auto expression_width = hir_expression_width(
            *description.event_expression, hir_process_scope_);
        auto current = lower_hir_expression(
            *description.event_expression, expression_width.value_or(1U));
        if (!current) {
            process_ = { };
            return std::nullopt;
        }
        current = event_bit(*current);
        const auto zero = allocate_register(
            1U, frontend::ValueDomain::Bit2);
        const auto one = allocate_register(
            1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(
            LoadConstant { zero, unsigned_value(0U, 1U) });
        process_.operations.emplace_back(
            LoadConstant { one, unsigned_value(1U, 1U) });
        const auto equal = allocate_register(
            1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal,
            equal,
            *event_baseline,
            *current,
        });
        const auto changed = allocate_register(
            1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(LogicalNot { changed, equal });
        auto matched = changed;
        if (description.event_edge != runtime::simir::EdgeKind::any) {
            // A posedge leaves 0 or arrives at 1, and a negedge leaves 1 or
            // arrives at 0 (IEEE 1800-2017 table 9-2); z-to-x is neither.
            const bool rising = description.event_edge
                == runtime::simir::EdgeKind::posedge;
            const auto left_start = allocate_register(
                1U, frontend::ValueDomain::Bit2);
            const auto reached_end = allocate_register(
                1U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(Binary {
                BinaryOperator::case_equal,
                left_start,
                *event_baseline,
                rising ? zero : one,
            });
            process_.operations.emplace_back(Binary {
                BinaryOperator::case_equal,
                reached_end,
                *current,
                rising ? one : zero,
            });
            const auto edge = allocate_register(
                1U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(LogicalBinary {
                LogicalBinaryOperator::logical_or,
                edge,
                left_start,
                reached_end,
            });
            const auto edge_matched = allocate_register(
                1U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(LogicalBinary {
                LogicalBinaryOperator::logical_and,
                edge_matched,
                matched,
                edge,
            });
            matched = edge_matched;
        }
        process_.operations.emplace_back(CopyRegister {
            *event_baseline, *current });
        event_filter_branch = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(Branch {
            matched,
            0U,
            resume_entry,
            UnknownBranchPolicy::when_false,
        });
    }
    emit_debug_point(
        DebugPointKind::process_entry,
        hir_source_span(description.source));
    if (event_filter_branch) {
        auto& branch = operation_get<Branch>(
            process_.operations[*event_filter_branch]);
        branch.when_true = static_cast<InstructionIndex>(
            process_.operations.size());
    }
    if (description.event_expression) {
        // The process resumes once its event control matched; a wake the
        // edge filter rejects is no resumption (IEEE 1800-2023 16.4.2).
        emit_deferred_flush_point();
    }
    if (language == frontend::Language::Vhdl2008) {
        load_hir_vhdl_shared_access_heaps();
    }
    const auto input_adapter = description.input_actual.has_value()
        || description.input_actual_destination.has_value()
        || description.input_actual_string_object.has_value()
        || description.input_actual_container_object.has_value();
    const auto output_adapter = description.output_actual_source.has_value()
        || description.output_actual.has_value();
    const auto procedural_driver
        = description.procedural_assignment_active.has_value()
        || description.procedural_assignment_target.has_value()
        || description.procedural_assignment_value.has_value();
    if (description.input_actual.has_value()
            != (description.input_actual_destination.has_value()
                || description.input_actual_string_object.has_value()
                || description.input_actual_container_object.has_value())
        || (description.input_actual_destination
            && description.input_actual_string_object)
        || (description.input_actual_container_object
            && (description.input_actual_destination
                || description.input_actual_string_object))
        || (description.input_actual_assignment_context
            && (!description.input_actual
                || !description.input_actual_assignment_type
                || description.actual_slice
                || description.input_actual_vhdl_context
                || language != frontend::Language::SystemVerilog2017))
        || description.output_actual_source.has_value()
            != description.output_actual.has_value()
        || (input_adapter && output_adapter)
        || (procedural_driver
            && (!description.procedural_assignment_active
                || !description.procedural_assignment_target
                || !description.procedural_assignment_value))
        || (procedural_driver && (input_adapter || output_adapter))) {
        process_ = { };
        return std::nullopt;
    }
    if (procedural_driver) {
        // The driver forces its value while its assignment owns the target.
        const auto owner = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(ReadSignal {
            owner, SignalRef::direct(*description.procedural_assignment_active) });
        record_implicit_signal_dependency(
            *description.procedural_assignment_active);
        const auto selected = load_constant(
            unsigned_value(description.procedural_assignment_owner, 32U),
            frontend::ValueDomain::Bit2);
        const auto active = allocate_register(
            1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal, active, owner, selected });
        if (description.procedural_assignment_force_owner) {
            const auto forced = allocate_register(
                32U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(ReadSignal {
                forced, SignalRef::direct(*description.procedural_assignment_force_owner) });
            record_implicit_signal_dependency(
                *description.procedural_assignment_force_owner);
            const auto zero = load_constant(
                unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
            const auto unforced = allocate_register(
                1U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(Binary {
                BinaryOperator::case_equal, unforced, forced, zero });
            process_.operations.emplace_back(Binary {
                BinaryOperator::bit_and, active, active, unforced });
        }
        const auto branch = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(Branch {
            active,
            0U,
            0U,
            UnknownBranchPolicy::when_false,
        });
        const auto drive = static_cast<InstructionIndex>(
            process_.operations.size());
        if (!lower_hir_force_release(
                *description.procedural_assignment_target,
                description.procedural_assignment_value,
                std::nullopt,
                true,
                description.source)) {
            process_ = { };
            return std::nullopt;
        }
        const auto complete = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations[branch] = Branch {
            active,
            drive,
            complete,
            UnknownBranchPolicy::when_false,
        };
    } else if (description.class_static_initializer) {
        const auto& initializer = *description.class_static_initializer;
        if (input_adapter || output_adapter
            || initializer.property == nullptr
            || !lower_hir_class_static_property_initializer(
                initializer.specialization, *initializer.property)) {
            process_ = { };
            return std::nullopt;
        }
    } else if (description.systemverilog_resolver) {
        if (input_adapter || output_adapter
            || !lower_hir_systemverilog_resolver(
                *description.systemverilog_resolver)) {
            process_ = { };
            return std::nullopt;
        }
    } else if (description.vhdl_resolver
        && description.vhdl_resolver->dynamic_count) {
        if (!lower_hir_vhdl_dynamic_resolver(*description.vhdl_resolver)) {
            process_ = { };
            return std::nullopt;
        }
    } else if (description.vhdl_resolver) {
        const auto& resolver = *description.vhdl_resolver;
        const auto& signal = design_.signal_info_[resolver.signal];
        if (signal.width == 0U
            || (resolver.driver_count != 0U
                && signal.width > std::numeric_limits<std::size_t>::max()
                    / resolver.driver_count)) {
            process_ = { };
            return std::nullopt;
        }
        // Without connected drivers (a guarded bus) the function receives a
        // null array; the input register keeps one unused element.
        const auto input = allocate_register(
            signal.width * std::max<std::size_t>(resolver.driver_count, 1U),
            signal.source_domain);
        const auto output = allocate_register(
            signal.width, signal.source_domain);
        // The parts resolved on their own (IEEE 1076-2008 14.7.3.2).
        auto parts = hir_vhdl_resolver_pieces(resolver);
        if (!parts) {
            process_ = { };
            return std::nullopt;
        }
        const auto& pieces = *parts;
        if (!pieces.empty()) {
            const auto drivers
                = std::max<std::size_t>(resolver.driver_count, 1U);
            // An unresolved record element has the value of the driver
            // that drives it; the resolved elements are written over.
            // A driver of the whole signal gives the base value.
            std::size_t base { };
            while (base < resolver.driver_regions.size()
                && base < resolver.driver_count
                && !resolver.driver_regions[base].empty()) {
                ++base;
            }
            if (base >= resolver.driver_count
                || base >= resolver.driver_regions.size()) {
                base = 0U;
            }
            const auto first = allocate_register(
                signal.width, signal.source_domain);
            // The first driver is the most significant element of the
            // driving values.
            const auto driver_offset = [&](const std::size_t driver) {
                return static_cast<std::uint32_t>(
                    (drivers - 1U - driver) * signal.width);
            };
            process_.operations.emplace_back(Extract {
                first, input, driver_offset(base),
                static_cast<std::uint32_t>(signal.width) });
            process_.operations.emplace_back(CopyRegister { output, first });
            for (std::size_t driver { };
                driver < resolver.driver_count
                && driver < resolver.driver_regions.size()
                && !resolver.segments.empty();
                ++driver) {
                if (driver == base) {
                    continue;
                }
                for (const auto& [offset, width] :
                    resolver.driver_regions[driver]) {
                    if (width == 0U || offset + width > signal.width) {
                        continue;
                    }
                    const auto part = allocate_register(
                        width, signal.source_domain);
                    process_.operations.emplace_back(Extract {
                        part, input,
                        driver_offset(driver)
                            + static_cast<std::uint32_t>(offset),
                        static_cast<std::uint32_t>(width) });
                    const auto updated = allocate_register(
                        signal.width, signal.source_domain);
                    process_.operations.emplace_back(Insert {
                        updated, output, part,
                        static_cast<std::uint32_t>(offset) });
                    process_.operations.emplace_back(
                        CopyRegister { output, updated });
                }
            }
            for (const auto& piece : pieces) {
                const auto offset = piece.offset;
                const auto piece_width = piece.width;
                auto driving = load_constant(
                    unsigned_value(0U, piece_width * drivers),
                    signal.source_domain);
                for (std::size_t driver { }; driver < drivers; ++driver) {
                    const auto part = allocate_register(
                        piece_width, signal.source_domain);
                    process_.operations.emplace_back(Extract {
                        part, input,
                        static_cast<std::uint32_t>(
                            driver * signal.width + offset),
                        static_cast<std::uint32_t>(piece_width) });
                    const auto updated = allocate_register(
                        piece_width * drivers, signal.source_domain);
                    process_.operations.emplace_back(Insert {
                        updated, driving, part,
                        static_cast<std::uint32_t>(driver * piece_width) });
                    driving = updated;
                }
                const auto resolved = lower_hir_vhdl_resolution_call(
                    piece.function, driving, resolver.driver_count,
                    piece_width);
                if (!resolved || register_width(*resolved) != piece_width) {
                    process_ = { };
                    return std::nullopt;
                }
                const auto updated = allocate_register(
                    signal.width, signal.source_domain);
                process_.operations.emplace_back(Insert {
                    updated, output, *resolved,
                    static_cast<std::uint32_t>(offset) });
                process_.operations.emplace_back(
                    CopyRegister { output, updated });
            }
            hir_vhdl_resolver_registers_ = std::pair { input, output };
        } else {
            auto resolved = lower_hir_vhdl_resolution_call(
                resolver.function, input, resolver.driver_count,
                signal.width);
            if (!resolved || register_width(*resolved) != signal.width) {
                process_ = { };
                return std::nullopt;
            }
            process_.operations.emplace_back(
                CopyRegister { output, *resolved });
            hir_vhdl_resolver_registers_ = std::pair { input, output };
        }
    } else if (description.input_actual_string_object) {
        const auto text = lower_hir_string_expression(
            *description.input_actual);
        if (!text) {
            process_ = { };
            return std::nullopt;
        }
        process_.operations.emplace_back(WriteStringObject {
            *description.input_actual_string_object, *text });
    } else if (description.input_actual_container_object
        && language == frontend::Language::Vhdl2008) {
        // The whole result of a call whose bounds are those of the value the
        // body returns (IEEE 1076-2008 4.2.1), or of an operator with such
        // an operand (9.2): one value holds both.
        const auto object = *description.input_actual_container_object;
        const auto actual = *description.input_actual;
        auto profile = hir_vhdl_shaped_call_profile(actual);
        std::optional<ContainerRegisterId> container;
        if (profile) {
            container = lower_hir_vhdl_shaped_call(actual, *profile);
        } else if (hir_expression_is_string(actual, hir_process_scope_)) {
            // A concatenation stores no subtype of its own: it is a STRING.
            auto text_subtype = hir_vhdl_expression_subtype(actual);
            if (!text_subtype) {
                text_subtype = semantic::vhdl::standard_subtype(
                    support::StandardDeclaration::string);
                text_subtype->builtin_type
                    = semantic::vhdl::BuiltinTypeIdentity::std_standard_string;
                text_subtype->domain = semantic::vhdl::ValueDomain::string;
                text_subtype->unconstrained = true;
            }
            profile = hir_vhdl_shaped_open_profile(*text_subtype, true);
            const auto text = profile
                ? lower_hir_vhdl_shaped_string_value(*profile, actual,
                      hir_source_span(description.source), true)
                : std::nullopt;
            container = text ? *text : std::nullopt;
        } else if (auto value = lower_hir_vhdl_shaped_container(
                       actual, hir_source_span(description.source))) {
            container = value->first;
            profile = std::move(value->second);
        }
        if (!container) {
            process_ = { };
            return std::nullopt;
        }
        design_.container_objects_[object].initial_value.type = profile->type;
        design_.container_object_info_[object].type = profile->type;
        process_.operations.emplace_back(WriteContainerObject {
            ContainerRef::direct(object), *container, std::nullopt });
    } else if (description.input_actual_container_object
        && [&] {
               // A locator method initializes the queue the declaration
               // declares (`int found[$] = q.find_index(x) with (...)`,
               // IEEE 1800-2023 7.12.1).
               const auto object = *description.input_actual_container_object;
               const HirContainerObjectBinding declared {
                   description.input_actual_declaration.value_or(
                       semantic::DeclarationId { }),
                   design_.container_objects_[object].name,
                   object,
                   std::nullopt,
                   &design_.container_objects_[object].initial_value.type,
                   false,
               };
               return lower_hir_container_locator_assignment(
                   semantic::ExpressionId { }, *description.input_actual,
                   &declared);
           }()) {
        // The locator wrote the object (lower_hir_container_locator_assignment).
    } else if (description.input_actual_container_object) {
        // A container-valued initializer: the object takes the value the
        // expression forms, typed by the object (IEEE 1800-2023 6.8, 7.9.11,
        // 10.9, 10.10).
        const auto object = *description.input_actual_container_object;
        const auto value = lower_hir_static_container_actual(
            *description.input_actual,
            design_.container_objects_[object].initial_value.type,
            description.input_actual_declaration.value_or(
                semantic::DeclarationId { }));
        if (!value) {
            process_ = { };
            return std::nullopt;
        }
        const auto positions
            = design_.container_element_alias_positions(object);
        const ContainerSignalAlias* whole_alias { };
        for (const auto position : design_.container_alias_positions(object)) {
            const auto& candidate = design_.container_signal_aliases_[position];
            if (candidate.writable) {
                whole_alias = &candidate;
            }
        }
        if (positions.empty() && whole_alias != nullptr) {
            // A fixed array whose elements are the bits of one packed
            // signal, element 0 most significant: the elements are
            // concatenated and written to that signal into the startup
            // baseline (IEEE 1800-2023 6.8, 6.21, 10.5).
            const auto& type = design_.container_objects_[object]
                                   .initial_value.type;
            const auto domain = type.two_state && !type.aggregate_value
                ? frontend::ValueDomain::Bit2
                : frontend::ValueDomain::Logic4;
            std::vector<RegisterId> parts;
            std::size_t total { };
            bool flattened = true;
            const auto element_count = [](const ContainerType& element) {
                if (!element.fixed) {
                    return std::size_t { 1U };
                }
                std::size_t count { 1U };
                if (element.dimensions.empty()) {
                    return static_cast<std::size_t>(
                        std::abs(static_cast<std::int64_t>(element.index_left)
                            - element.index_right) + 1);
                }
                for (const auto& dimension : element.dimensions) {
                    count *= static_cast<std::size_t>(
                        std::abs(static_cast<std::int64_t>(dimension.first)
                            - dimension.second) + 1);
                }
                return count;
            };
            const auto scalar_leaf = [&](const ContainerType& element) {
                return (element.element_kind == ContainerElementKind::Packed
                        || element.element_kind
                            == ContainerElementKind::Scalar)
                    && !element.aggregate_value && !element.queue
                    && !element.associative && element_count(element) == 1U
                    && element.element_width != 0U;
            };
            // The bits of a value in the packed bridge: the elements of an
            // array in order (element 0 most significant), the members of a
            // structure in order, recursively.
            const auto flatten = [&](const auto& self,
                const ContainerRegisterId holder,
                const ContainerType& held) -> void {
                if (held.aggregate_value) {
                    for (std::size_t member { };
                        member < held.element_types.size(); ++member) {
                        const auto& member_type = held.element_types[member];
                        if (scalar_leaf(member_type)) {
                            const auto element = allocate_register(
                                member_type.element_width, domain);
                            ContainerAggregateRead read;
                            read.destination = element;
                            read.source = holder;
                            read.index = load_constant(unsigned_value(0U, 32U),
                                frontend::ValueDomain::Bit2);
                            read.members = {
                                static_cast<std::uint32_t>(member) };
                            process_.operations.emplace_back(std::move(read));
                            parts.push_back(element);
                            total += member_type.element_width;
                        } else if (member_type.queue || member_type.associative
                            || member_type.element_kind
                                == ContainerElementKind::String) {
                            flattened = false;
                            return;
                        } else {
                            const auto child
                                = allocate_container_register(member_type);
                            ContainerElementRead read;
                            read.destination = child;
                            read.source = holder;
                            read.index = load_constant(unsigned_value(0U, 32U),
                                frontend::ValueDomain::Bit2);
                            read.members = {
                                static_cast<std::uint32_t>(member) };
                            process_.operations.emplace_back(std::move(read));
                            self(self, child, member_type);
                            if (!flattened) {
                                return;
                            }
                        }
                    }
                    return;
                }
                if (!held.fixed || held.queue || held.associative) {
                    flattened = false;
                    return;
                }
                const auto count = element_count(held);
                const auto element_type = nested_element_container_type(held);
                for (std::size_t ordinal { }; ordinal < count; ++ordinal) {
                    const auto index = load_constant(
                        unsigned_value(ordinal, 32U),
                        frontend::ValueDomain::Bit2);
                    if (held.element_kind == ContainerElementKind::Packed
                        || held.element_kind == ContainerElementKind::Scalar) {
                        const auto element = allocate_register(
                            held.element_width, domain);
                        ContainerRead read;
                        read.destination = element;
                        read.source = holder;
                        read.index = index;
                        read.linear_index = true;
                        process_.operations.emplace_back(std::move(read));
                        parts.push_back(element);
                        total += held.element_width;
                    } else if (element_type) {
                        const auto child
                            = allocate_container_register(*element_type);
                        ContainerElementRead read;
                        read.destination = child;
                        read.source = holder;
                        read.index = index;
                        read.linear_index = true;
                        process_.operations.emplace_back(std::move(read));
                        self(self, child, *element_type);
                        if (!flattened) {
                            return;
                        }
                    } else {
                        flattened = false;
                        return;
                    }
                }
            };
            flatten(flatten, *value, type);
            if (!flattened) {
                process_ = { };
                return std::nullopt;
            }
            if (parts.empty() || whole_alias->signal >= design_.signal_info_.size()
                || design_.signal_info_[whole_alias->signal].width != total) {
                process_ = { };
                return std::nullopt;
            }
            const auto packed = allocate_register(total, domain);
            process_.operations.emplace_back(Concatenate { packed,
                std::move(parts), static_cast<std::uint32_t>(total) });
            process_.operations.emplace_back(WriteBlocking {
                SignalRef::direct(whole_alias->signal), packed });
        } else if (positions.empty()) {
            process_.operations.emplace_back(WriteContainerObject {
                ContainerRef::direct(object), *value, std::nullopt });
        } else {
            // A fixed array of element signals: each element is written
            // through its alias signal into the startup baseline, in
            // ordinal order (IEEE 1800-2023 6.8, 6.21, 10.5).
            const auto& type = design_.container_objects_[object]
                                   .initial_value.type;
            for (const auto position : positions) {
                const auto alias
                    = design_.container_element_signal_aliases_[position];
                if (!alias.writable || type.element_width == 0U
                    || type.element_kind == ContainerElementKind::Container
                    || type.element_kind == ContainerElementKind::Aggregate
                    || type.element_kind == ContainerElementKind::String) {
                    process_ = { };
                    return std::nullopt;
                }
                const auto element = allocate_register(type.element_width,
                    type.two_state ? frontend::ValueDomain::Bit2
                                   : frontend::ValueDomain::Logic4);
                ContainerRead read;
                read.destination = element;
                read.source = *value;
                read.index = load_constant(unsigned_value(alias.ordinal, 32U),
                    frontend::ValueDomain::Bit2);
                read.linear_index = true;
                process_.operations.emplace_back(std::move(read));
                process_.operations.emplace_back(WriteBlocking {
                    SignalRef::direct(alias.signal), element });
            }
        }
    } else if (description.input_actual) {
        const auto destination = *description.input_actual_destination;
        // A conversion program keeps its own copy of the destination's
        // description, narrowed to the member it converts.
        std::optional<SignalInfo> destination_copy;
        if (description.input_actual_program) {
            destination_copy = design_.signal_info_[destination];
        }
        if (const auto& member = description.input_actual_member;
            member && destination_copy) {
            auto& part = *destination_copy;
            part.width = member->width;
            part.source_domain = member->domain;
            part.is_signed = member->signed_value;
            part.integer_range = member->integer_range;
            part.packed_range.reset();
            part.vhdl_array.reset();
            part.vhdl_access.reset();
            part.vhdl_physical.reset();
            part.packed_members.clear();
            part.enumeration_literals.clear();
            part.enumeration_range.reset();
        }
        const auto& signal = destination_copy
            ? *destination_copy
            : design_.signal_info_[destination];
        auto actual = *description.input_actual;
        auto actual_expression
            = specialized_hir_unit_->find_expression(actual);
        if (description.input_actual_vhdl_context
            && actual_expression
            && actual_expression->vhdl != nullptr
            && actual_expression->vhdl->kind
                == semantic::vhdl::ExpressionKind::call
            && actual_expression->vhdl->marker
                == support::ExpressionMarker::vhdl_qualified
            && actual_expression->vhdl->operands.size() == 1U) {
            actual = actual_expression->vhdl->operands.front();
            actual_expression
                = specialized_hir_unit_->find_expression(actual);
        }
        // A call of a `return <identifier> of` function takes the
        // signal's subtype (IEEE 1076-2019 4.2.1 b, d).
        std::optional<HirVhdlCallContextScope> result_context;
        if (description.input_actual_vhdl_context) {
            if (auto context = hir_vhdl_return_identifier_context(
                    actual, *description.input_actual_vhdl_context)) {
                result_context.emplace(*this, actual, std::move(*context));
            }
        }
        if (actual_expression && actual_expression->vhdl != nullptr
            && !description.actual_slice) {
            (void)emit_hir_vhdl_call_length_check(actual, signal.width,
                hir_source_span(actual_expression->vhdl->source));
        }
        auto value = description.input_actual_vhdl_context
                && actual_expression
                && actual_expression->vhdl != nullptr
                && actual_expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::aggregate
            ? lower_hir_vhdl_aggregate(
                  actual,
                  signal.width,
                  &*description.input_actual_vhdl_context)
            : std::optional<RegisterId> { };
        // A STRING value held as text (a function result, a STRING
        // variable or constant) fills packed STRING storage as a signal
        // assignment's does (IEEE 1076-2008 10.5.2.2, 14.4.2.5); literals
        // and aggregates keep their contextual lowering.
        if (!value && !description.actual_slice
            && description.input_actual_vhdl_context
            && description.input_actual_vhdl_context->domain
                == semantic::vhdl::ValueDomain::string
            && hir_vhdl_predefined_string_type(
                *description.input_actual_vhdl_context)
            && signal.width != 0U && signal.width % 8U == 0U
            && actual_expression && actual_expression->vhdl != nullptr
            && actual_expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::string_literal
            && actual_expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::aggregate
            && hir_expression_is_string(actual, hir_process_scope_)) {
            value = lower_hir_string_to_packed(actual, signal.width,
                &*description.input_actual_vhdl_context);
        }
        // One instance of an instance array reads its slice of the actual.
        if (!value && description.actual_slice) {
            const auto natural = hir_expression_width(
                actual, hir_process_scope_);
            const auto [offset, width] = *description.actual_slice;
            const auto whole = natural
                ? lower_hir_expression(actual, *natural) : std::nullopt;
            if (!whole || width != signal.width
                || offset + width > register_width(*whole)) {
                process_ = { };
                return std::nullopt;
            }
            value = allocate_register(width, register_domain(*whole));
            process_.operations.emplace_back(Extract {
                *value, *whole, offset, width });
        }
        bool extend_signed = description.input_actual_assignment_context
            ? hir_expression_signed(actual)
            : signal.is_signed;
        if (description.input_actual_assignment_context && !value) {
            const auto packed_pattern
                = hir_systemverilog_packed_pattern_operand(
                    actual, *description.input_actual_assignment_type);
            if (packed_pattern && *packed_pattern != actual
                && systemverilog_standard_
                    != frontend::StandardRevision::SystemVerilog2023) {
                report(
                    "FSIM-ELAB-SVCAST-005",
                    "assignment-pattern static-cast contextual typing "
                    "requires the exact SystemVerilog-2023 profile",
                    hir_source_span(actual_expression->systemverilog->source));
                process_ = { };
                return std::nullopt;
            }
            if (packed_pattern) {
                value = lower_hir_systemverilog_packed_pattern(
                    *packed_pattern,
                    *description.input_actual_assignment_type,
                    signal.width);
            }
        }
        // Port scalar connections convert real actuals as assignments do
        // (IEEE 1800-2017 23.3.3.7 and 6.12.2).
        if (!description.input_actual_assignment_context && !value
            && actual_expression
            && actual_expression->systemverilog != nullptr
            && frontend::is_real_scalar_kind(signal.systemverilog_scalar)
                != frontend::is_real_scalar_kind(
                    hir_systemverilog_scalar_kind(actual))) {
            value = lower_hir_scalar_converted_value(
                actual, signal.width, signal.systemverilog_scalar);
            extend_signed = true;
        }
        // An unsized fill literal (`'1`) fills the port's width (IEEE
        // 1800-2017 5.7.1).

        // A port connection extends a narrower actual by the actual's own
        // signedness, as a continuous assignment does (IEEE 1800-2017
        // 23.3.3.7 and 10.7).
        if (!description.input_actual_assignment_context && !value
            && actual_expression
            && actual_expression->systemverilog != nullptr
            && actual_expression->systemverilog->unbased_unsized
                == support::UnbasedUnsizedLiteral::none) {
            const auto natural = hir_expression_width(
                actual, hir_process_scope_);
            if (natural && *natural != 0U && *natural < signal.width) {
                value = lower_hir_expression(actual, *natural);
                extend_signed = hir_expression_signed(actual);
            }
        }
        // A static variable's mailbox or semaphore initializer constructs
        // an object of the declared type (IEEE 1800-2023 15.3.1, 15.4.1),
        // as at the entry of the variable's block.
        if (!value && description.input_actual_declaration
            && specialized_hir_unit_ != nullptr) {
            const auto declaration = specialized_hir_unit_->find_declaration(
                *description.input_actual_declaration);
            if (declaration && declaration->systemverilog != nullptr
                && declaration->systemverilog->type) {
                const auto synchronization
                    = lower_hir_synchronization_expression(actual,
                        signal.width, &*declaration->systemverilog->type);
                if (synchronization.handled) {
                    if (!synchronization.value) {
                        process_ = { };
                        return std::nullopt;
                    }
                    value = synchronization.value;
                }
            }
        }
        if (!value) {
            value = description.input_actual_assignment_context
                ? lower_hir_scalar_converted_value(
                      actual, signal.width, signal.systemverilog_scalar)
                : lower_hir_expression(actual, signal.width);
        }
        if (!value) {
            process_ = { };
            return std::nullopt;
        }
        // A conversion function's array result must match the formal's
        // length (IEEE 1076-2008 14.7.3.3, 5.3.2.2).
        if (description.input_actual_program && signal.vhdl_array) {
            if (const auto shape = hir_vhdl_function_result_shape(
                    actual, hir_process_scope_);
                shape && !shape->null_range && shape->width != 0U
                && shape->width != signal.width) {
                const auto mismatch = load_constant(
                    unsigned_value(0U, 1U), frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(Assert {
                    mismatch,
                    "VHDL port conversion result length does not match "
                    "its formal",
                    AssertionSeverity::failure,
                    runtime_source_location(
                        hir_source_span(description.source)),
                    runtime::simir::RunTimeCheck::length,
                });
            }
        }
        if (register_width(*value) != signal.width) {
            value = resize_register(
                *value, signal.width, extend_signed);
        }
        value = convert_register_domain(*value, signal.source_domain);
        if (signal.integer_range
            && (signal.source_domain == frontend::ValueDomain::Integer
                || ((signal.source_domain == frontend::ValueDomain::Bit2
                        || signal.source_domain
                            == frontend::ValueDomain::Boolean)
                    && signal.enumeration_range))) {
            process_.operations.emplace_back(IntegerCheck {
                *value,
                std::min(signal.integer_range->left,
                    signal.integer_range->right),
                std::max(signal.integer_range->left,
                    signal.integer_range->right),
            });
        }
        // A nine-value formal of a narrower subtype (X01, ...): its positions.
        if (signal.source_domain == frontend::ValueDomain::Logic9
            && signal.enumeration_range && signal.width == 1U
            && register_domain(*value) == frontend::ValueDomain::Logic9) {
            emit_hir_vhdl_logic9_check(*value,
                frontend::IntegerRange { signal.enumeration_range->left,
                    signal.enumeration_range->right,
                    signal.enumeration_range->descending },
                runtime_source_location(hir_source_span(description.source)));
        }
        if (description.input_actual_program) {
            const auto output = allocate_register(
                signal.width, signal.source_domain);
            process_.operations.emplace_back(CopyRegister {
                output, *value });
            hir_vhdl_resolver_registers_ = std::pair {
                allocate_register(1U, frontend::ValueDomain::Bit2), output };
        } else if (description.input_actual_assignment_context) {
            // Package declaration initializers are ordered startup actions:
            // publish the completed assignment into the startup baseline.
            process_.operations.emplace_back(WriteBlocking {
                SignalRef::direct(destination), *value });
        } else {
            process_.operations.emplace_back(WriteUpdate {
                SignalRef::direct(destination),
                *value,
                process_.scheduling_domain
                    == ProcessSchedulingDomain::systemverilog
                    ? SignalUpdateDomain::systemverilog_active
                    : SignalUpdateDomain::generic,
            });
        }
        if (!description.input_actual_program) {
            record_readonly_signal_write(destination);
        }
    } else if (description.output_actual) {
        const auto source = *description.output_actual_source;
        const auto& signal = design_.signal_info_[source];
        auto value = allocate_register(
            signal.width, signal.source_domain);
        process_.operations.emplace_back(ReadSignal { value, SignalRef::direct(source) });
        record_implicit_signal_dependency(source);
        const auto output_width = hir_expression_width(
            *description.output_actual, hir_process_scope_);
        // A real output port converts to an integral actual, and an
        // integral one to a real actual (23.3.3.7, 6.12.2).
        if (const auto actual_kind
            = hir_systemverilog_scalar_kind(*description.output_actual);
            !description.actual_slice
            && specialized_hir_unit_->find_expression(
                   *description.output_actual)
                   ->systemverilog
                != nullptr
            && frontend::is_real_scalar_kind(signal.systemverilog_scalar)
                != frontend::is_real_scalar_kind(actual_kind)) {
            value = frontend::is_real_scalar_kind(actual_kind)
                ? convert_hir_integral_to_real(
                      value, signal.is_signed, actual_kind)
                : convert_hir_real_to_integral(value,
                      signal.systemverilog_scalar, output_width.value_or(64U));
        }
        // A signed output port connected to a wider actual extends by its
        // own signedness, as a continuous assignment does (23.3.3.7).
        if (!description.actual_slice && signal.is_signed && output_width
            && *output_width > register_width(value)
            && !frontend::is_real_scalar_kind(signal.systemverilog_scalar)) {
            value = resize_register(value, *output_width, true);
        }
        const auto update_domain = process_.scheduling_domain
                == ProcessSchedulingDomain::systemverilog
            ? SignalUpdateDomain::systemverilog_active
            : SignalUpdateDomain::generic;
        // A concatenation of nets and constant selects takes the
        // instance's slice piece by piece, as the equivalent continuous
        // assignment does (IEEE 1800-2017 23.3.3.5, 11.4.12).
        const auto concatenated_slice = [&]() -> std::optional<bool> {
            const auto actual = specialized_hir_unit_->find_expression(
                *description.output_actual);
            if (!description.actual_slice || !actual
                || actual->systemverilog == nullptr
                || actual->systemverilog->kind
                    != semantic::sv::ExpressionKind::concatenation
                || actual->systemverilog->operands.empty()) {
                return std::nullopt;
            }
            struct Piece {
                SignalId signal;
                std::size_t offset { };
                std::size_t width { };
            };
            std::vector<Piece> pieces;
            std::size_t total { };
            for (const auto operand : actual->systemverilog->operands) {
                auto root = hir_direct_signal(operand);
                std::size_t offset { };
                std::size_t width = root
                    ? design_.signal_info_[*root].width : 0U;
                const auto selected
                    = specialized_hir_unit_->find_expression(operand);
                if (!root && selected && selected->systemverilog != nullptr
                    && (selected->systemverilog->kind
                            == semantic::sv::ExpressionKind::index
                        || selected->systemverilog->kind
                            == semantic::sv::ExpressionKind::slice)
                    && !selected->systemverilog->operands.empty()) {
                    root = hir_direct_signal(
                        selected->systemverilog->operands.front());
                    const auto selection = hir_constant_selection(
                        operand, hir_process_scope_);
                    if (!selection) {
                        return false;
                    }
                    offset = selection->offset;
                    width = selection->width;
                }
                if (!root || width == 0U
                    || offset + width > design_.signal_info_[*root].width) {
                    return false;
                }
                pieces.push_back({ *root, offset, width });
                total += width;
            }
            const auto [offset, width] = *description.actual_slice;
            if (width != signal.width || offset + width > total
                || register_width(value) != width) {
                return false;
            }
            std::size_t low { };
            for (auto piece = pieces.rbegin(); piece != pieces.rend();
                ++piece) {
                const auto first = std::max<std::size_t>(low, offset);
                const auto last = std::min<std::size_t>(
                    low + piece->width, offset + width);
                if (first < last) {
                    const auto part = allocate_register(
                        last - first, register_domain(value));
                    process_.operations.emplace_back(Extract {
                        part, value,
                        static_cast<std::uint32_t>(first - offset),
                        static_cast<std::uint32_t>(last - first) });
                    process_.operations.emplace_back(WriteUpdateSlice {
                        SignalRef::direct(piece->signal),
                        part,
                        static_cast<std::uint32_t>(
                            piece->offset + (first - low)),
                        update_domain,
                    });
                }
                low += piece->width;
            }
            return true;
        }();
        if (concatenated_slice) {
            if (!*concatenated_slice) {
                process_ = { };
                return std::nullopt;
            }
        } else if (description.actual_slice) {
            // One instance of an instance array drives its slice of the
            // actual net.
            auto target = hir_direct_signal(*description.output_actual);
            std::size_t actual_offset { };
            std::size_t actual_width = target
                ? design_.signal_info_[*target].width
                : 0U;
            // A constant bit- or part-select actual (`.o(bus[17:10])`)
            // places the slice within its signal.
            if (const auto selected = specialized_hir_unit_->find_expression(
                    *description.output_actual);
                !target && selected && selected->systemverilog != nullptr
                && (selected->systemverilog->kind
                        == semantic::sv::ExpressionKind::index
                    || selected->systemverilog->kind
                        == semantic::sv::ExpressionKind::slice)
                && !selected->systemverilog->operands.empty()) {
                const auto root = hir_direct_signal(
                    selected->systemverilog->operands.front());
                const auto selection = hir_constant_selection(
                    *description.output_actual, hir_process_scope_);
                if (root && selection) {
                    target = root;
                    actual_offset = selection->offset;
                    actual_width = selection->width;
                }
            }
            const auto [offset, width] = *description.actual_slice;
            bool path_written { };
            // A packed place inside an unpacked structure or array
            // (`.o(vst.f)`) takes the slice through its value path
            // (IEEE 1800-2023 23.3.3.5, 7.2).
            if (const auto path = target
                    ? std::optional<HirSvValuePath> { }
                    : hir_sv_value_path(*description.output_actual);
                path && path->leaf && !path->string_leaf
                && width == signal.width
                && register_width(value) == width) {
                const auto current = lower_hir_sv_value_path_value(*path);
                if (current && offset + width <= register_width(*current)) {
                    const auto updated = allocate_register(
                        register_width(*current), register_domain(*current));
                    process_.operations.emplace_back(Insert {
                        updated, *current, value,
                        static_cast<std::uint32_t>(offset) });
                    path_written = lower_hir_sv_value_path_write(
                        *path, updated, std::nullopt);
                }
                if (!path_written) {
                    process_ = { };
                    return std::nullopt;
                }
            }
            if (!path_written) {
                if (!target || width != signal.width
                    || offset + width > actual_width
                    || actual_offset + actual_width
                        > design_.signal_info_[*target].width) {
                    process_ = { };
                    return std::nullopt;
                }
                process_.operations.emplace_back(WriteUpdateSlice {
                    SignalRef::direct(*target),
                    value,
                    static_cast<std::uint32_t>(actual_offset + offset),
                    process_.scheduling_domain
                            == ProcessSchedulingDomain::systemverilog
                        ? SignalUpdateDomain::systemverilog_active
                        : SignalUpdateDomain::generic,
                });
            }
        } else if (const auto subelements = specialized_hir_unit_->find_expression(
                       *description.output_actual);
            subelements && subelements->vhdl != nullptr
            && subelements->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
            && subelements->vhdl->marker
                == support::ExpressionMarker::vhdl_formal_subelements) {
            // An output formal associated part by part (IEEE 1076-2008
            // 6.5.7.1): each actual receives its part of the formal, an
            // element or slice of an array or an element of a record.
            if (signal.width != register_width(value)) {
                process_ = { };
                return std::nullopt;
            }
            struct PartPlace {
                std::uint32_t offset { };
                std::uint32_t width { };
            };
            // `members`: the members of the record the group's choices
            // select from (the formal's, or a nested group's element's),
            // `limit` its width; `nested` a nested group (`bo.n.x => a`),
            // whose choices name record elements only.
            const auto part_place = [&](
                const semantic::vhdl::AggregateAssociation& association,
                const std::vector<PackedMemberMetadata>& members,
                const std::uint64_t limit, const bool nested)
                -> std::optional<PartPlace> {
                if ((!association.choice_spelling.empty()
                    || association.choice_marker != support::ExpressionMarker::none)
                    && association.choice_marker
                        != support::ExpressionMarker::vhdl_array_choice) {
                    // The element analysis stored for the association
                    // (AggregateAssociation::record_element, 6.5.7.1); a
                    // record's members are in the order of its elements
                    // (compiled_vhdl_signal_type), so its position is its
                    // member's. Never the choice's spelling.
                    if (!association.record_element
                        || *association.record_element >= members.size()) {
                        return std::nullopt;
                    }
                    const auto* const member
                        = &members[*association.record_element];
                    const auto width = member->width();
                    if (!width || member->lsb_offset > limit
                        || *width > limit - member->lsb_offset) {
                        return std::nullopt;
                    }
                    return PartPlace {
                        static_cast<std::uint32_t>(member->lsb_offset),
                        static_cast<std::uint32_t>(*width) };
                }
                if (nested || association.choices.size() != 1U) {
                    return std::nullopt;
                }
                // The rightmost element is the least significant; each
                // element of an array of composites spans its stride.
                std::int64_t left { };
                std::int64_t right { };
                std::uint64_t stride { 1U };
                if (signal.vhdl_array
                    && signal.vhdl_array->dimensions.size() == 1U
                    && signal.vhdl_array->dimensions.front().range
                    && signal.vhdl_array->dimensions.front().stride != 0U) {
                    const auto& dimension
                        = signal.vhdl_array->dimensions.front();
                    left = dimension.range->left;
                    right = dimension.range->right;
                    stride = dimension.stride;
                } else if (signal.packed_range) {
                    left = signal.packed_range->left;
                    right = signal.packed_range->right;
                } else {
                    return std::nullopt;
                }
                const bool descending = left >= right;
                const auto low = std::min(left, right);
                const auto high = std::max(left, right);
                const auto position = [&](const std::int64_t index)
                    -> std::optional<std::uint64_t> {
                    if (index < low || index > high) {
                        return std::nullopt;
                    }
                    return static_cast<std::uint64_t>(
                        descending ? index - right : right - index);
                };
                const auto choice = specialized_hir_unit_->find_expression(
                    association.choices.front());
                std::optional<std::int64_t> first;
                std::optional<std::int64_t> last;
                if (choice && choice->vhdl != nullptr
                    && choice->vhdl->kind
                        == semantic::vhdl::ExpressionKind::binary
                    && choice->vhdl->range_direction
                        != semantic::vhdl::WrittenRangeDirection::none
                    && choice->vhdl->operands.size() == 2U) {
                    first = hir_constant_integer(choice->vhdl->operands[0]);
                    last = hir_constant_integer(choice->vhdl->operands[1]);
                } else {
                    first = hir_constant_integer(association.choices.front());
                    last = first;
                }
                const auto first_position
                    = first ? position(*first) : std::nullopt;
                const auto last_position
                    = last ? position(*last) : std::nullopt;
                if (!first_position || !last_position) {
                    return std::nullopt;
                }
                const auto offset
                    = std::min(*first_position, *last_position) * stride;
                const auto width = (std::max(*first_position, *last_position)
                    - std::min(*first_position, *last_position) + 1U)
                    * stride;
                if (offset + width > signal.width) {
                    return std::nullopt;
                }
                return PartPlace { static_cast<std::uint32_t>(offset),
                    static_cast<std::uint32_t>(width) };
            };
            using ViewElements = std::vector<semantic::vhdl::ModeViewElement>;
            // The view element of each record element (by its position,
            // ModeViewElement::record_element), of one record view.
            const auto view_by_element = [](const ViewElements& elements,
                                             const std::size_t count) {
                std::vector<const semantic::vhdl::ModeViewElement*> by_element(
                    count);
                for (const auto& element : elements) {
                    if (element.record_element && *element.record_element < count) {
                        by_element[*element.record_element] = &element;
                    }
                }
                return by_element;
            };
            // The places (offset, width within the record `members`) of the
            // scalar parts a formal drives through the record view
            // `elements`: those of its out, inout and buffer elements (IEEE
            // 1076-2019 6.5.2); nullopt when an element is no record element
            // or an array view of mixed modes.
            struct DrivenPart {
                std::uint64_t offset { };
                std::uint64_t width { };
            };
            const auto driven_parts = [&](const auto& self,
                                          const ViewElements& elements,
                                          const std::vector<PackedMemberMetadata>&
                                              members,
                                          const std::uint64_t base,
                                          std::vector<DrivenPart>& driven,
                                          bool& any_input,
                                          const std::size_t depth) -> bool {
                if (depth > 64U) {
                    return false;
                }
                for (const auto& element : elements) {
                    if (!element.record_element
                        || *element.record_element >= members.size()) {
                        return false;
                    }
                    const auto& member = members[*element.record_element];
                    const auto width = member.width();
                    if (!width) {
                        return false;
                    }
                    const auto offset = base + member.lsb_offset;
                    if (element.form
                            == semantic::vhdl::ModeViewElementForm::record_view
                        && !element.elements.empty()) {
                        if (member.nested_types.size() != 1U
                            || !self(self, element.elements,
                                member.nested_types.front().packed_members,
                                offset, driven, any_input, depth + 1U)) {
                            return false;
                        }
                        continue;
                    }
                    if (element.form
                        == semantic::vhdl::ModeViewElementForm::array_view) {
                        // Each element of the array has the element view's
                        // modes: one mode for all of them is one part.
                        bool reads { };
                        bool writes { };
                        const auto visit = [&](const auto& again,
                                               const ViewElements& nested) -> void {
                            for (const auto& leaf : nested) {
                                if (!leaf.elements.empty()) {
                                    again(again, leaf.elements);
                                } else if (leaf.direction
                                    == semantic::vhdl::Direction::input) {
                                    reads = true;
                                } else {
                                    writes = true;
                                }
                            }
                        };
                        visit(visit, element.elements);
                        if (reads && writes) {
                            return false;
                        }
                        any_input = any_input || reads;
                        if (writes) {
                            driven.push_back({ offset, *width });
                        }
                        continue;
                    }
                    if (element.direction == semantic::vhdl::Direction::input) {
                        any_input = true;
                        continue;
                    }
                    driven.push_back({ offset, *width });
                }
                return true;
            };
            // Writes the part `part` (a record of `members`) to the actual
            // `value` through the record view `elements`: only the parts of
            // its out, inout and buffer elements (IEEE 1076-2019 6.5.2,
            // 6.5.7.1); none when all are inputs. A record of mixed modes
            // writes each driven part into the place of the actual the
            // whole part's write names.
            const auto write_view_part = [&](
                const semantic::ExpressionId value, const RegisterId part,
                const std::vector<PackedMemberMetadata>& members,
                const ViewElements& elements) -> bool {
                std::vector<DrivenPart> driven;
                bool any_input { };
                if (!driven_parts(driven_parts, elements, members, 0U, driven,
                        any_input, 0U)) {
                    return false;
                }
                if (driven.empty()) {
                    return true;
                }
                const auto before = process_.operations.size();
                if (!lower_hir_output_actual_write(value, part)) {
                    return false;
                }
                if (!any_input) {
                    return true;
                }
                // The whole part's write: one write of `part` to one place
                // of one signal.
                if (process_.operations.size() != before + 1U) {
                    return false;
                }
                std::optional<std::pair<SignalId, std::uint64_t>> place;
                auto domain = SignalUpdateDomain::generic;
                if (const auto* write = operation_get_if<WriteUpdateSlice>(
                        &process_.operations.back());
                    write != nullptr && write->source == part) {
                    place = std::pair { write->signal.id(),
                        static_cast<std::uint64_t>(write->offset) };
                    domain = write->domain;
                } else if (const auto* whole = operation_get_if<WriteUpdate>(
                               &process_.operations.back());
                    whole != nullptr && whole->source == part) {
                    place = std::pair { whole->signal.id(), std::uint64_t { } };
                    domain = whole->domain;
                }
                if (!place) {
                    return false;
                }
                process_.operations.resize(before);
                for (const auto& driven_part : driven) {
                    if (place->second + driven_part.offset
                        > std::numeric_limits<std::uint32_t>::max()) {
                        return false;
                    }
                    const auto field = allocate_register(
                        static_cast<std::uint32_t>(driven_part.width),
                        register_domain(part));
                    process_.operations.emplace_back(Extract { field, part,
                        static_cast<std::uint32_t>(driven_part.offset),
                        static_cast<std::uint32_t>(driven_part.width) });
                    process_.operations.emplace_back(WriteUpdateSlice {
                        SignalRef::direct(place->first), field,
                        static_cast<std::uint32_t>(
                            place->second + driven_part.offset),
                        domain });
                }
                return true;
            };
            // Each part of the group, in `source` (the formal's value or a
            // nested group's element of it); a nested group (`bo.n.x =>
            // a`, 6.5.7.1) delivers the parts of its element in turn.
            // `view`: the record view of the group's record (the formal's
            // or a nested group's element's), or, for the parts of an array
            // formal, its elements' view; null without a mode view.
            const auto deliver = [&](const auto& self,
                                     const semantic::vhdl::Expression& group,
                                     const RegisterId source,
                                     const std::vector<PackedMemberMetadata>&
                                         members,
                                     const std::uint64_t limit,
                                     const bool nested,
                                     const std::size_t depth,
                                     const ViewElements* const view) -> bool {
                const auto view_elements = view != nullptr
                    ? view_by_element(*view, members.size())
                    : std::vector<const semantic::vhdl::ModeViewElement*> { };
                for (const auto& association : group.associations) {
                    // An OPEN part is left unassociated (6.5.7.1).
                    const auto actual = specialized_hir_unit_->find_expression(
                        association.value);
                    if (actual && actual->vhdl != nullptr
                        && semantic::vhdl::open_actual(*actual->vhdl)) {
                        continue;
                    }
                    const auto place
                        = part_place(association, members, limit, nested);
                    if (!place) {
                        return false;
                    }
                    // The view element of a record element part (6.5.2).
                    const auto* const view_element = view != nullptr
                            && association.record_element
                            && *association.record_element
                                < view_elements.size()
                        ? view_elements[*association.record_element]
                        : nullptr;
                    if (view != nullptr && association.record_element
                        && view_element == nullptr) {
                        return false;
                    }
                    // An input element's part takes its value from its
                    // actual and drives nothing (6.5.2, 6.5.7.1).
                    if (view_element != nullptr
                        && view_element->form
                            == semantic::vhdl::ModeViewElementForm::direction
                        && view_element->direction
                            == semantic::vhdl::Direction::input) {
                        continue;
                    }
                    // A null array element has no scalar subelements to
                    // deliver (5.3.2.2).
                    if (place->width == 0U) {
                        continue;
                    }
                    const auto part = allocate_register(
                        place->width, register_domain(source));
                    process_.operations.emplace_back(Extract {
                        part, source, place->offset, place->width });
                    if (actual && actual->vhdl != nullptr
                        && actual->vhdl->kind
                            == semantic::vhdl::ExpressionKind::aggregate
                        && actual->vhdl->marker
                            == support::ExpressionMarker::
                                vhdl_formal_subelements) {
                        // The element the nested group divides: its record
                        // members (the record layout of its type).
                        if (!association.record_element
                            || *association.record_element >= members.size()
                            || members[*association.record_element]
                                    .nested_types.size()
                                != 1U
                            || depth > 64U) {
                            return false;
                        }
                        const auto& element_type
                            = members[*association.record_element]
                                  .nested_types.front();
                        const auto* const nested_view = view_element != nullptr
                                && view_element->form
                                    == semantic::vhdl::ModeViewElementForm::
                                        record_view
                            ? &view_element->elements
                            : nullptr;
                        if (view_element != nullptr && nested_view == nullptr) {
                            return false;
                        }
                        if (element_type.packed_members.empty()
                            || !support::with_stack([&] {
                                   return self(self, *actual->vhdl, part,
                                       element_type.packed_members,
                                       place->width, true, depth + 1U,
                                       nested_view);
                               })) {
                            return false;
                        }
                        continue;
                    }
                    // A whole record part of a mode view: its element's
                    // record view, or, for an element of an array formal,
                    // the array's element view (6.5.2).
                    if (view_element != nullptr
                        && view_element->form
                            != semantic::vhdl::ModeViewElementForm::direction) {
                        if (!association.record_element
                            || members[*association.record_element]
                                    .nested_types.size()
                                != 1U
                            || view_element->form
                                != semantic::vhdl::ModeViewElementForm::
                                    record_view
                            || !write_view_part(association.value, part,
                                members[*association.record_element]
                                    .nested_types.front()
                                    .packed_members,
                                view_element->elements)) {
                            return false;
                        }
                        continue;
                    }
                    if (view != nullptr && !association.record_element) {
                        if (!signal.vhdl_array
                            || signal.vhdl_array->element_types.size() != 1U
                            || !write_view_part(association.value, part,
                                signal.vhdl_array->element_types.front()
                                    .packed_members,
                                *view)) {
                            return false;
                        }
                        continue;
                    }
                    if (!lower_hir_output_actual_write(association.value, part)) {
                        return false;
                    }
                }
                return true;
            };
            const auto* const view = description.output_actual_view;
            if (!deliver(deliver, *subelements->vhdl, value,
                    signal.packed_members, signal.width, false, 0U,
                    view != nullptr ? &view->elements : nullptr)) {
                process_ = { };
                return std::nullopt;
            }
        } else if (!lower_hir_output_actual_write(
                *description.output_actual, value)) {
            process_ = { };
            return std::nullopt;
        }
    } else if (description.vhdl_guarded_assignment) {
        // A guarded assignment is controlled by the signal GUARD (IEEE
        // 1076-2019 11.6): the enclosing guarded block's guard, or the
        // statement's implied name GUARD as analysis resolved it (an
        // explicitly declared signal GUARD); none is looked up by its
        // spelling (gate BD2 K3).
        std::optional<SignalId> guard_signal;
        if (!description.vhdl_guard && !guard_signal) {
            report(
                "FSIM-ELAB-VHDLGUARD-001",
                "a guarded concurrent assignment requires an enclosing "
                "Boolean-guarded block",
                hir_source_span(description.source));
        } else {
            std::optional<RegisterId> guard;
            if (guard_signal) {
                guard = allocate_register(1U, frontend::ValueDomain::Logic4);
                process_.operations.emplace_back(ReadSignal {
                    *guard, SignalRef::direct(*guard_signal) });
            } else {
                const auto guard_width = hir_expression_width(
                    *description.vhdl_guard, hir_process_scope_)
                                             .value_or(1U);
                guard = lower_hir_expression(
                    *description.vhdl_guard, guard_width);
            }
            if (guard && register_width(*guard) != 1U) {
                const auto zero = allocate_register(
                    1U, frontend::ValueDomain::Logic4);
                process_.operations.emplace_back(LogicalNot {
                    zero, *guard });
                const auto truth = allocate_register(
                    1U, frontend::ValueDomain::Logic4);
                process_.operations.emplace_back(LogicalNot {
                    truth, zero });
                guard = truth;
            }
            if (!guard) {
                process_ = { };
                return std::nullopt;
            }
            const auto branch = static_cast<InstructionIndex>(
                process_.operations.size());
            process_.operations.emplace_back(Branch {
                *guard, 0U, 0U, UnknownBranchPolicy::error });
            const auto active = static_cast<InstructionIndex>(
                process_.operations.size());
            if (!lower_hir_statements(description.statements)) {
                process_ = { };
                return std::nullopt;
            }
            const auto finish = static_cast<InstructionIndex>(
                process_.operations.size());
            process_.operations.emplace_back(Jump { 0U });
            const auto inactive = static_cast<InstructionIndex>(
                process_.operations.size());
            const auto assignment_leaf = [&](const auto& self,
                                             const semantic::StatementId id)
                -> std::optional<semantic::ExpressionId> {
                const auto statement
                    = specialized_hir_unit_->find_statement(id);
                if (!statement || statement->vhdl == nullptr) {
                    return std::nullopt;
                }
                if (statement->vhdl->kind
                        == semantic::vhdl::StatementKind::signal_assignment
                    && statement->vhdl->target) {
                    return statement->vhdl->target;
                }
                for (const auto child : statement->vhdl->statements) {
                    if (const auto found = self(self, child)) {
                        return found;
                    }
                }
                for (const auto child : statement->vhdl->else_statements) {
                    if (const auto found = self(self, child)) {
                        return found;
                    }
                }
                for (const auto& alternative :
                    statement->vhdl->alternatives) {
                    for (const auto child : alternative.statements) {
                        if (const auto found = self(self, child)) {
                            return found;
                        }
                    }
                }
                return std::nullopt;
            };
            std::optional<semantic::ExpressionId> target;
            for (const auto statement : description.statements) {
                target = assignment_leaf(assignment_leaf, statement);
                if (target) {
                    break;
                }
            }
            const auto declaration = target
                ? hir_target_declaration(*target)
                : std::nullopt;
            const auto binding = declaration
                ? hir_runtime_binding(
                      *declaration, hir_process_scope_, true)
                : std::nullopt;
            if (!binding || !binding->signal) {
                process_ = { };
                return std::nullopt;
            }
            const auto target_record
                = specialized_hir_unit_->find_declaration(*declaration);
            const auto guarded_kind = target_record
                    && target_record->vhdl != nullptr
                ? target_record->vhdl->guarded_kind
                : std::uint8_t { };
            if (guarded_kind == 0U) {
                // The target is not a guarded signal: a false guard leaves
                // its driver unchanged (IEEE 1076-2019 11.6: the equivalent
                // process has no else branch), whatever the target's type.
            } else {
                const auto delay = [&]()
                    -> std::optional<runtime::SimulationTick> {
                    if (!description.vhdl_disconnection_delay) {
                        return runtime::SimulationTick { };
                    }
                    const auto& source
                        = description.vhdl_disconnection_delay->primary;
                    auto magnitude = source.magnitude;
                    if (!source.expression) {
                        return magnitude;
                    }
                    const auto evaluated = specialized_hir_unit_
                        ->evaluate_integral_expression(*source.expression);
                    if (!evaluated || *evaluated < 0) {
                        return std::nullopt;
                    }
                    const auto multiplier
                        = static_cast<std::uint64_t>(*evaluated);
                    if (multiplier != 0U
                        && magnitude
                            > std::numeric_limits<std::uint64_t>::max()
                                / multiplier) {
                        return std::nullopt;
                    }
                    return magnitude * multiplier;
                }();
                if (!delay) {
                    process_ = { };
                    return std::nullopt;
                }
                // The disconnection statement of each scalar subelement of
                // the target: a null transaction after the disconnection
                // delay (11.6, 10.5.2.2), whose kind the signal's (bus or
                // register) records for the resolution of a driverless
                // element (14.7.3.2).
                const auto selection
                    = hir_constant_selection(*target, hir_process_scope_);
                const auto width = selection ? selection->width
                                             : binding->width;
                // A whole signal of another type (its resolution function
                // the design's own) takes a null transaction of its type's
                // width; its value only gives the width.
                const bool nine
                    = binding->domain == frontend::ValueDomain::Logic9;
                const auto disconnected = allocate_register(width,
                    nine ? frontend::ValueDomain::Logic9 : binding->domain);
                auto value = PackedLogic4(width, nine ? Logic4::z : Logic4::zero);
                if (nine) {
                    value.fill(runtime::Logic9::z);
                }
                process_.operations.emplace_back(LoadConstant {
                    disconnected, std::move(value) });
                std::vector<ProjectedWaveformElement> waveform;
                waveform.push_back(ProjectedWaveformElement {
                    disconnected, *delay, std::nullopt, 0U, guarded_kind });
                if (selection) {
                    process_.operations.emplace_back(
                        WriteProjectedWaveformSlice {
                            *binding->signal,
                            std::move(waveform),
                            static_cast<std::uint32_t>(selection->offset),
                            *delay,
                            ProjectedDelayMode::inertial,
                        });
                } else {
                    process_.operations.emplace_back(WriteProjectedWaveform {
                        *binding->signal,
                        std::move(waveform),
                        *delay,
                        ProjectedDelayMode::inertial,
                    });
                }
                record_readonly_vhdl_output_write(*binding);
            }
            const auto end = static_cast<InstructionIndex>(
                process_.operations.size());
            process_.operations[branch] = Branch {
                *guard, active, inactive, UnknownBranchPolicy::error };
            process_.operations[finish] = Jump { end };
        }
    } else {
        std::optional<std::pair<InstructionIndex, RegisterId>> wake_branch;
        bool lowered = description.leading_wait.empty()
            || lower_hir_sensitivity_wait(description.leading_wait,
                std::nullopt, { }, hir_source_span(description.source));
        if (lowered && !description.wake_guards.empty()) {
            wake_branch = lower_hir_wake_guard(
                description.wake_guards, description.sensitivities);
            lowered = wake_branch.has_value();
        }
        lowered = lowered && lower_hir_statements(description.statements);
        if (lowered && description.uvm_api_dispatch) {
            lowered = lower_uvm_api_dispatch();
        }
        if (!lowered) {
            process_ = { };
            hir_local_registers_.clear();
            hir_local_string_registers_.clear();
            hir_local_container_registers_.clear();
            hir_local_container_types_.clear();
            return std::nullopt;
        }
        if (wake_branch) {
            // No guarded event fired: the body is skipped and the process
            // waits again. The landing operation is a no-op constant.
            const auto end = static_cast<InstructionIndex>(
                process_.operations.size());
            const auto landing = allocate_register(
                1U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(
                LoadConstant { landing, unsigned_value(0U, 1U) });
            process_.operations[wake_branch->first] = Branch {
                wake_branch->second, wake_branch->first + 1U, end,
                UnknownBranchPolicy::when_false };
        }
    }
    store_hir_vhdl_shared_access_heaps();
    auto callable_body_begin = process_.operations.size();
    if (!lower_pending_hir_callables()) {
        report(
            "FSIM-ELAB-HIR-001",
            "compiled HIR process '" + process_.name
                + "' failed while lowering a deferred callable body",
            hir_source_span(description.source));
        process_ = { };
        hir_local_registers_.clear();
        hir_callable_frames_.clear();
        hir_callable_frame_by_identity_.clear();
        clear_hir_vhdl_query_caches();
        hir_callable_indices_.clear();
        hir_interface_callable_indices_.clear();
        pending_hir_callables_.clear();
        active_hir_callable_.reset();
        return std::nullopt;
    }
    const auto callable_suspends = std::ranges::any_of(
        std::span { process_.operations }.subspan(callable_body_begin),
        [](const Operation& operation) {
            return operation_holds<WaitFor>(operation)
                || operation_holds<WaitOn>(operation)
                || operation_holds<WaitOrder>(operation)
                || operation_holds<WaitForever>(operation)
                || operation_holds<WaitFork>(operation)
                || operation_holds<ProcessAwait>(operation);
        });
    if (language == frontend::Language::Vhdl2008) {
        std::vector<bool> suspends(hir_callable_frames_.size());
        std::vector<std::vector<std::size_t>> dependencies(
            hir_callable_frames_.size());
        for (std::size_t frame_index { };
            frame_index < hir_callable_frames_.size(); ++frame_index) {
            const auto target = hir_callable_frames_[frame_index].target;
            if (target && *target < process_.operations.size()) {
                for (auto operation_index = *target;
                    operation_index < process_.operations.size();
                    ++operation_index) {
                    const auto& operation
                        = process_.operations[operation_index];
                    if (operation_holds<WaitFor>(operation)
                        || operation_holds<WaitOn>(operation)
                        || operation_holds<WaitForever>(operation)) {
                        suspends[frame_index] = true;
                    }
                    if (const auto* call
                        = operation_get_if<Call>(&operation)) {
                        const auto nested = std::ranges::find_if(
                            hir_callable_frames_,
                            [&](const HirCallableFrame& candidate) {
                                return candidate.target
                                    && *candidate.target == call->target;
                            });
                        if (nested != hir_callable_frames_.end()) {
                            dependencies[frame_index].push_back(
                                static_cast<std::size_t>(std::distance(
                                    hir_callable_frames_.begin(), nested)));
                        }
                    }
                    if (operation_holds<Return>(operation)) {
                        break;
                    }
                }
            }
        }
        const auto directly_suspends = suspends;
        bool changed { true };
        while (changed) {
            changed = false;
            for (std::size_t frame_index { };
                frame_index < dependencies.size(); ++frame_index) {
                if (!suspends[frame_index]
                    && std::ranges::any_of(
                        dependencies[frame_index],
                        [&](const std::size_t dependency) {
                            return suspends[dependency];
                        })) {
                    suspends[frame_index] = true;
                    changed = true;
                }
            }
        }
        std::unordered_set<std::uint32_t> reported_functions;
        for (std::size_t frame_index { };
            frame_index < hir_callable_frames_.size(); ++frame_index) {
            const auto& frame = hir_callable_frames_[frame_index];
            if (!frame.function || !suspends[frame_index]
                || !reported_functions.insert(
                    frame.declaration.value()).second) {
                continue;
            }
            const auto declaration
                = specialized_hir_unit_->find_declaration(
                    frame.declaration);
            if (!declaration || declaration->vhdl == nullptr) {
                continue;
            }
            report(
                "FSIM-ELAB-VHLEGAL-009",
                "VHDL function '" + declaration->vhdl->name
                    + (directly_suspends[frame_index]
                            ? "' contains a wait statement"
                            : "' calls a suspending procedure"),
                hir_source_span(declaration->vhdl->source));
        }
    }
    if (language != frontend::Language::Vhdl2008
        && (description.final || description.always_comb_or_latch)
        && callable_suspends) {
        report(
            "FSIM-ELAB-SVTASK-010",
            "a task called from final, always_comb, or always_latch may not "
            "suspend",
            hir_source_span(description.source));
    }
    bool wildcard_never_runs { };
    if (description.wildcard_sensitivity) {
        record_string_object_dependencies(
            description.excludes_written_dependencies);
        // Bits the block writes at static positions, by signal (zero width:
        // the whole signal). A dependency they cover is left out.
        std::unordered_map<SignalId,
            std::vector<std::pair<std::uint32_t, std::uint32_t>>> written;
        if (description.excludes_written_dependencies) {
            for (const auto& operation : process_.operations) {
                runtime::simir::visit_operation([&](const auto& op) {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, runtime::simir::WriteBlocking>
                        || std::is_same_v<T, runtime::simir::WriteUpdate>) {
                        written[op.signal.id()].emplace_back(0U, 0U);
                    } else if constexpr (std::is_same_v<T,
                                             runtime::simir::WriteBlockingSlice>
                        || std::is_same_v<T, runtime::simir::WriteUpdateSlice>) {
                        written[op.signal.id()].emplace_back(op.offset,
                            static_cast<std::uint32_t>(register_width(op.source)));
                    }
                }, operation);
            }
        }
        const auto covered = [&](const runtime::simir::Sensitivity& dependency) {
            const auto found = written.find(dependency.signal);
            if (dependency.edge != runtime::simir::EdgeKind::any
                || found == written.end()) {
                return false;
            }
            auto ranges = found->second;
            if (std::ranges::any_of(ranges, [](const auto& range) {
                    return range.second == 0U;
                })) {
                return true;
            }
            if (dependency.width == 0U) {
                return false;
            }
            std::ranges::sort(ranges);
            auto next = dependency.offset;
            const auto end = dependency.offset + dependency.width;
            for (const auto& [offset, width] : ranges) {
                if (offset > next) {
                    break;
                }
                next = std::max(next, offset + width);
                if (next >= end) {
                    return true;
                }
            }
            return false;
        };
        auto body = hir_body_dependencies_.cbegin();
        for (std::size_t index { }; index < implicit_signal_dependencies_.size(); ++index) {
            const bool read_in_body = body != hir_body_dependencies_.cend() && *body == index;
            if (read_in_body) {
                ++body;
            }
            const auto& dependency = implicit_signal_dependencies_[index];
            if (!(read_in_body && description.excludes_body_dependencies)
                && !covered(dependency)) {
                process_.static_sensitivity.push_back(dependency);
            }
        }
        // The process waits on what it reads, so a read through a
        // hierarchical name also waits on that name's signal.
        for (auto& mark : hierarchical_marks_) {
            mark.implicit = true;
        }
        if (description.require_wildcard_dependency
            && !description.always_comb_or_latch
            && process_.static_sensitivity.empty()) {
            // `@*` with no readable signals waits for an event that never
            // occurs (IEEE 1800-2017 9.4.2.2), so the process never runs.
            wildcard_never_runs = true;
        }
    }
    runtime::simir::normalize_sensitivities(process_.static_sensitivity);
    std::ranges::sort(
        process_.static_sensitivity,
        {},
        [&](const runtime::simir::Sensitivity& sensitivity) {
            const auto name = sensitivity.signal
                    < design_.signal_info_.size()
                ? std::string_view {
                      design_.signal_info_[sensitivity.signal].name }
                : std::string_view { };
            return std::tuple {
                name,
                static_cast<std::uint8_t>(sensitivity.edge),
                sensitivity.offset,
                sensitivity.width,
            };
        });
    auto duplicate = std::ranges::unique(process_.static_sensitivity);
    process_.static_sensitivity.erase(duplicate.begin(), duplicate.end());
    const auto shift_readonly_output_writes
        = [&](const std::size_t position, const std::size_t count) {
              if (count == 0U) {
                  return;
              }
              std::map<std::size_t, SignalId> shifted;
              for (const auto& [index, signal] :
                   readonly_signal_write_operations_) {
                  shifted.emplace(
                      index >= position ? index + count : index, signal);
              }
              readonly_signal_write_operations_.swap(shifted);
          };
    const auto waits_before_first_execution
        = description.wait_before_first_execution
        || (language != frontend::Language::Vhdl2008
            && !description.initial && !description.always_comb_or_latch
            && !process_.static_sensitivity.empty());
    if ((waits_before_first_execution || wildcard_never_runs)
        && !description.event_expression) {
        for (auto& operation : process_.operations) {
            relocate_instruction_targets(operation, resume_entry);
        }
        shift_readonly_output_writes(resume_entry, 1U);
        if (wildcard_never_runs) {
            process_.operations.insert(
                process_.operations.cbegin() + resume_entry,
                WaitForever { });
        } else {
            process_.operations.insert(
                process_.operations.cbegin() + resume_entry,
                WaitSensitivity { });
            if (hir_process_flushes_deferred_) {
                // The flush point right after the process's wait (16.4.2).
                const auto flush_at
                    = static_cast<InstructionIndex>(resume_entry + 1U);
                for (auto& operation : process_.operations) {
                    relocate_instruction_targets(operation, flush_at);
                }
                shift_readonly_output_writes(flush_at, 1U);
                process_.operations.insert(
                    process_.operations.cbegin() + flush_at,
                    DisableFork { std::nullopt, true });
                ++callable_body_begin;
            }
        }
        ++callable_body_begin;
    }

    const auto executes_once = description.always_comb_or_latch
        && process_.static_sensitivity.empty();
    std::optional<InstructionIndex> vhdl_trailing_wait;
    std::vector<Operation> process_termination;
    if (description.initial || description.final || executes_once
        || description.vhdl_resolver || description.systemverilog_resolver
        || description.input_actual_program) {
        process_termination.emplace_back(Halt { });
    } else if (waits_before_first_execution
        || description.body_timed_always) {
        process_termination.emplace_back(Jump { resume_entry });
    } else if (language == frontend::Language::Vhdl2008
        && process_.static_sensitivity.empty()) {
        // Keep the implicit trailing suspension as a placeholder until the
        // called HIR bodies have been lowered. A direct or transitively called
        // VHDL wait makes the process self-suspending and replaces this point
        // with its process-repeat jump below.
        vhdl_trailing_wait = static_cast<InstructionIndex>(
            callable_body_begin);
        process_termination.emplace_back(WaitSensitivity { });
        process_termination.emplace_back(Jump { resume_entry });
    } else {
        process_termination.emplace_back(WaitSensitivity { });
        if (hir_process_flushes_deferred_) {
            process_termination.emplace_back(
                DisableFork { std::nullopt, true });
        }
        process_termination.emplace_back(Jump { resume_entry });
    }
    for (std::size_t inserted { };
        inserted < process_termination.size(); ++inserted) {
        for (std::size_t index { };
            index < process_.operations.size(); ++index) {
            auto& operation = process_.operations[index];
            if (index < callable_body_begin) {
                auto* call = operation_get_if<Call>(&operation);
                if (call != nullptr
                    && call->target >= callable_body_begin) {
                    ++call->target;
                }
                continue;
            }
            relocate_instruction_targets(
                operation,
                static_cast<InstructionIndex>(callable_body_begin));
        }
    }
    const auto termination_count = process_termination.size();
    shift_readonly_output_writes(callable_body_begin, termination_count);
    process_.operations.insert(
        process_.operations.cbegin()
            + static_cast<std::ptrdiff_t>(callable_body_begin),
        std::make_move_iterator(process_termination.begin()),
        std::make_move_iterator(process_termination.end()));
    const auto vhdl_explicit_wait
        = language == frontend::Language::Vhdl2008
        && std::ranges::any_of(
            process_.operations,
            [](const Operation& operation) {
                return operation_holds<WaitFor>(operation)
                    || operation_holds<WaitOn>(operation)
                    || operation_holds<WaitForever>(operation);
            });
    if (vhdl_trailing_wait && vhdl_explicit_wait) {
        process_.operations[*vhdl_trailing_wait] = Jump { resume_entry };
    } else if (vhdl_trailing_wait) {
        // Nothing can resume a process without sensitivity or wait once
        // its statements end (`process begin ...; finish; end process`,
        // IEEE 1076-2008 11.3).
        process_.operations[*vhdl_trailing_wait] = WaitForever { };
    }
    // A concurrent procedure call is a process that calls the procedure and
    // then waits on its signal actuals (IEEE 1076-2008 11.4); the
    // procedure may itself wait.
    const auto concurrent_procedure_call = [&] {
        if (description.statements.size() != 1U
            || specialized_hir_unit_ == nullptr) {
            return false;
        }
        const auto call = specialized_hir_unit_->find_statement(
            description.statements.front());
        return call && call->vhdl != nullptr
            && call->vhdl->kind
                == semantic::vhdl::StatementKind::procedure_call
            && call->vhdl->source == description.source;
    }();
    if (!process_.static_sensitivity.empty() && vhdl_explicit_wait
        && !concurrent_procedure_call) {
        report(
            "FSIM-VHDL-SEM-012",
            "a process sensitivity list cannot be combined with a direct or "
            "transitively called wait statement",
            hir_source_span(description.source));
    }
    validate_read_only_signal_writes(hir_source_span(description.source));
    verify_two_state_writes();
    process_.register_count = next_register_;
    process_.string_register_count = next_string_register_;
    process_.container_register_count = next_container_register_;
    process_.register_value_kinds.reserve(register_domains_.size());
    for (const auto domain : register_domains_) {
        process_.register_value_kinds.push_back(program_register_kind(domain));
    }
    process_.driver_regions = collect_driver_regions(
        process_, register_widths_, design_.signals_);
    // What the programs it invokes write, it writes (gate BF P1).
    if (support::trace_enabled(support::TraceChannel::hir_frames)) {
        support::trace(support::TraceChannel::hir_frames,
            "process drivers name=" + process_.name + " own="
                + std::to_string(process_.driver_regions.size()) + " invoked="
                + std::to_string(hir_invoked_driver_regions_.size()));
    }
    process_.driver_regions.insert(process_.driver_regions.end(),
        hir_invoked_driver_regions_.begin(), hir_invoked_driver_regions_.end());
    unique_driver_regions(process_.driver_regions);
    if (!hir_virtual_interface_writes_.empty()) {
        guard_design_write();
        design_.virtual_interface_write_counts_.insert_or_assign(
            process_.name, std::move(hir_virtual_interface_writes_));
    }
    materialize_hir_procedural_continuous_assignments();
    materialize_hir_monitor_drivers();

    reset_hir_process_state();
    return std::move(process_);
}

// ---- PSL sampling processes (gate BD2 F-K-V123) ---------------------

std::optional<support::ExpressionMarker> Lowerer::hir_vhdl_psl_builtin_marker(
    const semantic::ExpressionId expression) const
{
    if (specialized_hir_unit_ == nullptr) {
        return std::nullopt;
    }
    const auto found = specialized_hir_unit_->find_expression(expression);
    if (!found || found->vhdl == nullptr
        || !support::vhdl_psl_builtin(found->vhdl->marker)
        || found->vhdl->operands.size() != 1U) {
        return std::nullopt;
    }
    return found->vhdl->marker;
}

std::optional<std::optional<frontend::ValueDomain>>
Lowerer::hir_vhdl_psl_builtin_domain(const semantic::ExpressionId expression,
    const semantic::ScopeId process_scope) const
{
    // prev(e) has the type of e (IEEE 1850-2010 5.2.3.1); countones() is a
    // Number (5.2.3.8), the others Booleans (5.2.3.7, 5.2.3.11).
    const auto marker = hir_vhdl_psl_builtin_marker(expression);
    if (!marker) {
        return std::nullopt;
    }
    if (*marker == support::ExpressionMarker::vhdl_psl_prev) {
        return hir_expression_domain(
            specialized_hir_unit_->find_expression(expression)->vhdl->operands.front(),
            process_scope);
    }
    return std::optional { *marker == support::ExpressionMarker::vhdl_psl_countones
            ? frontend::ValueDomain::Integer
            : frontend::ValueDomain::Boolean };
}

std::optional<std::optional<std::size_t>> Lowerer::hir_vhdl_psl_builtin_width(
    const semantic::ExpressionId expression,
    const semantic::ScopeId process_scope) const
{
    const auto marker = hir_vhdl_psl_builtin_marker(expression);
    if (!marker) {
        return std::nullopt;
    }
    if (*marker == support::ExpressionMarker::vhdl_psl_prev) {
        return hir_expression_width(
            specialized_hir_unit_->find_expression(expression)->vhdl->operands.front(),
            process_scope);
    }
    return std::optional<std::size_t> {
        *marker == support::ExpressionMarker::vhdl_psl_countones
            ? frontend::vhdl_predefined_integer_storage_width(vhdl_integer_standard())
            : 1U };
}

std::optional<bool> Lowerer::hir_vhdl_psl_builtin_signed(
    const semantic::ExpressionId expression) const
{
    const auto marker = hir_vhdl_psl_builtin_marker(expression);
    if (!marker) {
        return std::nullopt;
    }
    if (*marker == support::ExpressionMarker::vhdl_psl_prev) {
        return hir_expression_signed(
            specialized_hir_unit_->find_expression(expression)->vhdl->operands.front());
    }
    return *marker == support::ExpressionMarker::vhdl_psl_countones;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_psl_builtin(
    const semantic::ExpressionId expression, const std::size_t expected_width)
{
    const auto marker = *hir_vhdl_psl_builtin_marker(expression);
    const auto& node = *specialized_hir_unit_->find_expression(expression)->vhdl;
    const auto operand = node.operands.front();
    const auto span = hir_source_span(node.source);
    const auto fit = [&](const RegisterId value, const bool sign) {
        return expected_width != 0U && register_width(value) != expected_width
            ? resize_register(value, expected_width, sign)
            : value;
    };
    if (marker == support::ExpressionMarker::vhdl_psl_prev) {
        // The value of the operand at the previous tick (IEEE 1850-2010
        // 5.2.3.1): the slot lower_hir_vhdl_psl_sample keeps for this node.
        const auto found = hir_vhdl_psl_prev_slots_.find(expression.value());
        if (found == hir_vhdl_psl_prev_slots_.end() || found->second.empty()) {
            report("FSIM-VHDL-PSL-006",
                "the PSL built-in function prev() is only legal in a PSL "
                "Boolean of a directive (IEEE 1850-2010 5.2.3.1)",
                span);
            return std::nullopt;
        }
        const auto slot = found->second.back();
        const auto value = allocate_register(
            register_width(slot), register_domain(slot));
        process_.operations.emplace_back(CopyRegister { value, slot });
        return fit(value, hir_expression_signed(operand));
    }
    // countones(), onehot(), onehot0() and isunknown() of a BitVector, a
    // one-dimensional array of BIT or std_ulogic (1850 5.1.3): the elements
    // that are exactly '1', and the unknown elements, those neither '0' nor
    // '1' (5.2.3.7, 5.2.3.8, 5.2.3.11).
    const auto domain = hir_expression_domain(operand, hir_process_scope_);
    const auto width = hir_expression_width(operand, hir_process_scope_);
    if (!domain || !width || *width == 0U
        || (*domain != frontend::ValueDomain::Bit2
            && *domain != frontend::ValueDomain::Logic4
            && *domain != frontend::ValueDomain::Logic9)) {
        report("FSIM-VHDL-PSL-006",
            "the argument of a PSL built-in function on bit vectors must be "
            "a one-dimensional array of BIT or std_ulogic elements (IEEE "
            "1850-2010 5.1.3, 5.2.3)",
            span);
        return std::nullopt;
    }
    const auto value = lower_hir_expression(operand, *width);
    if (!value) {
        return std::nullopt;
    }
    std::optional<RegisterId> ones;
    std::optional<RegisterId> known;
    if (*domain == frontend::ValueDomain::Bit2) {
        ones = *value;
    } else {
        const auto constant = [&](const std::uint64_t bit) {
            const auto result = allocate_register(1U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(LoadConstant { result, unsigned_value(bit, 1U) });
            return result;
        };
        const auto one = constant(1U);
        const auto zero = constant(0U);
        std::vector<RegisterId> one_bits;
        std::vector<RegisterId> known_bits;
        one_bits.reserve(*width);
        for (std::size_t index { }; index < *width; ++index) {
            const auto element = allocate_register(1U, register_domain(*value));
            process_.operations.emplace_back(Extract {
                element, *value, static_cast<std::uint32_t>(index), 1U });
            // Exact equality: 'H' is not '1' (case_equal compares the nine
            // values when either operand holds them).
            const auto is_one = allocate_register(1U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(Binary {
                BinaryOperator::case_equal, is_one, element, one });
            one_bits.push_back(is_one);
            if (marker == support::ExpressionMarker::vhdl_psl_isunknown) {
                const auto is_zero = allocate_register(1U, frontend::ValueDomain::Bit2);
                process_.operations.emplace_back(Binary {
                    BinaryOperator::case_equal, is_zero, element, zero });
                const auto either = allocate_register(1U, frontend::ValueDomain::Bit2);
                process_.operations.emplace_back(Binary {
                    BinaryOperator::bit_or, either, is_zero, is_one });
                known_bits.push_back(either);
            }
        }
        const auto gather = [&](std::vector<RegisterId> bits) {
            const auto result = allocate_register(*width, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(Concatenate {
                result, std::move(bits), static_cast<std::uint32_t>(*width) });
            return result;
        };
        ones = gather(std::move(one_bits));
        if (marker == support::ExpressionMarker::vhdl_psl_isunknown) {
            known = gather(std::move(known_bits));
        }
    }
    switch (marker) {
    case support::ExpressionMarker::vhdl_psl_countones: {
        const auto count = allocate_register(32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(CountOnes { count, *ones });
        const auto integer_width = frontend::vhdl_predefined_integer_storage_width(
            vhdl_integer_standard());
        return fit(register_width(count) != integer_width
                ? resize_register(count, integer_width, false)
                : count,
            true);
    }
    case support::ExpressionMarker::vhdl_psl_onehot:
    case support::ExpressionMarker::vhdl_psl_onehot0: {
        const auto result = allocate_register(1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Reduction {
            marker == support::ExpressionMarker::vhdl_psl_onehot
                ? ReductionOperator::one_hot
                : ReductionOperator::one_hot_or_zero,
            result, *ones });
        return fit(result, false);
    }
    case support::ExpressionMarker::vhdl_psl_isunknown: {
        const auto result = allocate_register(1U, frontend::ValueDomain::Bit2);
        if (!known) {
            // A BIT has no unknown value.
            process_.operations.emplace_back(LoadConstant { result, unsigned_value(0U, 1U) });
            return fit(result, false);
        }
        const auto all_known = allocate_register(1U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(Reduction {
            ReductionOperator::bit_and, all_known, *known });
        process_.operations.emplace_back(UnaryNot { result, all_known });
        return fit(result, false);
    }
    default:
        return std::nullopt;
    }
}

bool Lowerer::lower_hir_vhdl_psl_sample(const semantic::StatementId statement_id,
    const std::function<std::optional<RegisterId>(semantic::ExpressionId)>&
        lower_condition)
{
    // A synthesized PSL sampling process's one statement (IEEE 1850-2010
    // 5.3, 6.1.1.1): forever, its wait statement, then the leaves as
    // conditions (IEEE 1076-2019 9.2.9) and the report Strings (1850 5.1.5)
    // handed to the PSL monitors (VhdlPslSample), then the prev() slots
    // shifted (5.2.3.1). Each slot starts at the operand's value at the
    // start of the process, before any tick.
    const auto statement = specialized_hir_unit_->find_statement(statement_id);
    if (!statement || statement->vhdl == nullptr
        || !statement->vhdl->psl_sample
        || statement->vhdl->statements.size() != 1U) {
        return false;
    }
    const auto& input = *statement->vhdl;
    const auto control = *input.psl_sample;
    if (control.leaf_count > input.procedure_arguments.size()) {
        return false;
    }
    struct Prev {
        semantic::ExpressionId node;
        semantic::ExpressionId operand;
        std::size_t width { };
    };
    std::vector<Prev> prevs;
    std::unordered_set<std::uint32_t> visited;
    const auto collect = [&](const auto& self, const semantic::ExpressionId id) -> void {
        if (!visited.insert(id.value()).second) {
            return;
        }
        const auto found = specialized_hir_unit_->find_expression(id);
        if (!found || found->vhdl == nullptr) {
            return;
        }
        for (const auto operand : found->vhdl->operands) {
            self(self, operand);
        }
        if (found->vhdl->marker == support::ExpressionMarker::vhdl_psl_prev
            && found->vhdl->operands.size() == 1U) {
            prevs.push_back(Prev { id, found->vhdl->operands.front(), 0U });
        }
    };
    for (std::size_t index { }; index < control.leaf_count; ++index) {
        collect(collect, input.procedure_arguments[index].actual);
    }
    hir_vhdl_psl_prev_slots_.clear();
    for (auto& prev : prevs) {
        const auto& node = *specialized_hir_unit_->find_expression(prev.node)->vhdl;
        std::size_t depth { };
        for (const auto character : node.marker_argument) {
            if (character < '0' || character > '9') {
                depth = 0U;
                break;
            }
            depth = depth * 10U + static_cast<std::size_t>(character - '0');
        }
        const auto width = hir_expression_width(prev.operand, hir_process_scope_);
        if (depth == 0U || !width || *width == 0U) {
            report("FSIM-VHDL-PSL-020",
                "the operand of this PSL built-in function prev() is not "
                "supported: it is not a scalar or a one-dimensional array of "
                "scalars (IEEE 1850-2010 5.2.3.1)",
                hir_source_span(node.source));
            return true;
        }
        prev.width = *width;
        const auto value = lower_hir_expression(prev.operand, *width);
        if (!value) {
            return false;
        }
        auto& slots = hir_vhdl_psl_prev_slots_[prev.node.value()];
        slots.reserve(depth);
        for (std::size_t index { }; index < depth; ++index) {
            const auto slot = allocate_register(register_width(*value), register_domain(*value));
            process_.operations.emplace_back(CopyRegister { slot, *value });
            slots.push_back(slot);
        }
    }
    const auto loop = static_cast<InstructionIndex>(process_.operations.size());
    if (!lower_hir_statement(input.statements.front())) {
        return false;
    }
    VhdlPslSample sample;
    sample.group = control.group;
    sample.leaf_base = control.leaf_base;
    sample.asynchronous = control.asynchronous;
    for (std::size_t index { }; index < input.procedure_arguments.size(); ++index) {
        const auto actual = input.procedure_arguments[index].actual;
        if (index < control.leaf_count) {
            const auto truth = lower_condition(actual);
            if (!truth) {
                return false;
            }
            sample.leaves.push_back(*truth);
        } else {
            const auto text = lower_hir_string_expression(actual);
            if (!text) {
                return false;
            }
            sample.reports.push_back(*text);
        }
    }
    process_.operations.emplace_back(std::move(sample));
    for (const auto& prev : prevs) {
        auto& slots = hir_vhdl_psl_prev_slots_[prev.node.value()];
        for (auto index = slots.size() - 1U; index != 0U; --index) {
            process_.operations.emplace_back(CopyRegister { slots[index], slots[index - 1U] });
        }
        const auto value = lower_hir_expression(prev.operand, prev.width);
        if (!value) {
            return false;
        }
        process_.operations.emplace_back(CopyRegister { slots.front(), *value });
    }
    process_.operations.emplace_back(Jump { loop });
    return true;
}

} // namespace fsim::elaboration

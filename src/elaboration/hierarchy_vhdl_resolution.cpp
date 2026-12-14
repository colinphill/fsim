// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_builder_internal.hpp"
#include "fsim/support/stack_growth.hpp"
#include "lowerer_internal.hpp"

#include "fsim/support/vhdl_identifier.hpp"
#include <cstdio>
#include <array>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <map>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace fsim::elaboration {
std::optional<CompiledVhdlResolutionDiagnostic>
HierarchyBuilder::register_compiled_vhdl_resolution(
    const SignalId signal,
    const semantic::vhdl::SubtypeIndication& subtype,
    const semantic::SourceSpanId declaration_source,
    const CompiledVhdlResolutionBinding& binding,
    const semantic::SpecializedHirUnit& specialization)
{
    if (binding.native) {
        // IEEE.STD_LOGIC_1164 RESOLVED (IEEE 1076-2019 16.7): the native
        // table, by no designator.
        resolver_by_signal_.insert_or_assign(
            signal, SignalResolver { binding.native, { }, false });
        return std::nullopt;
    }
    resolver_by_signal_.insert_or_assign(
        signal, SignalResolver { std::nullopt, binding.designator, false });
    const auto source = binding.source.valid()
        ? binding.source
        : declaration_source;

    if (binding.body.valid() && signal < design_.signal_info_.size()) {
        design_.signal_info_[signal].vhdl_resolution_functions
            = { binding.body };
    }
    if (binding.kind == ResolutionKind::user_function) {
        vhdl_function_resolvers_.insert_or_assign(signal,
            PendingVhdlResolver { binding.body, source,
                std::make_shared<const semantic::SpecializedHirUnit>(
                    specialization),
                { } });
    }
    if (binding.kind) {
        const auto [existing, inserted]
            = vhdl_resolution_kinds_.emplace(
                binding.designator, *binding.kind);
        if (!inserted && existing->second != *binding.kind) {
            return CompiledVhdlResolutionDiagnostic {
                "FSIM-ELAB-VHRESOLVE-003",
                "VHDL resolution function designator '"
                    + binding.designator
                    + "' denotes conflicting visible bodies",
                source,
            };
        }
        return std::nullopt;
    }

    switch (binding.issue) {
    case CompiledVhdlResolutionIssue::missing_body:
        return CompiledVhdlResolutionDiagnostic {
            "FSIM-ELAB-VHRESOLVE-001",
            "VHDL resolution function '" + binding.designator
                + "' is not visible with an executable body",
            source,
        };
    case CompiledVhdlResolutionIssue::invalid_profile:
        return CompiledVhdlResolutionDiagnostic {
            "FSIM-ELAB-VHRESOLVE-002",
            "VHDL resolution function '" + binding.designator
                + "' must be pure with one array-of-base-type "
                  "input and a base-type result",
            source,
        };
    case CompiledVhdlResolutionIssue::ambiguous_profile:
        return CompiledVhdlResolutionDiagnostic {
            "FSIM-ELAB-VHRESOLVE-003",
            "VHDL resolution function '" + binding.designator
                + "' is ambiguous for subtype '"
                + subtype.type_mark.spelling + "'",
            source,
        };
    case CompiledVhdlResolutionIssue::unsupported_body:
        return CompiledVhdlResolutionDiagnostic {
            "FSIM-ELAB-VHRESOLVE-004",
            "bounded VHDL resolution function '"
                + binding.designator
                + "' must return one scalar OR or AND expression",
            source,
        };
    case CompiledVhdlResolutionIssue::none:
        return std::nullopt;
    }

    return std::nullopt;
}

void HierarchyBuilder::register_compiled_vhdl_record_resolution(
    const SignalId signal,
    std::vector<VhdlResolverSegment> segments,
    const semantic::SourceSpanId source,
    const semantic::SpecializedHirUnit& specialization)
{
    // A record's element resolutions run as one user resolution function.
    resolver_by_signal_.insert_or_assign(
        signal, SignalResolver { std::nullopt, { }, true });
    const auto body = segments.front().function;
    if (signal < design_.signal_info_.size()) {
        auto& functions = design_.signal_info_[signal].vhdl_resolution_functions;
        functions.clear();
        for (const auto& segment : segments) {
            functions.push_back(segment.function);
        }
    }
    vhdl_function_resolvers_.insert_or_assign(signal,
        PendingVhdlResolver { body, source,
            std::make_shared<const semantic::SpecializedHirUnit>(
                specialization),
            std::move(segments) });
}

void HierarchyBuilder::lower_compiled_vhdl_resolvers(
    const std::unordered_map<SignalId, std::vector<ProcessId>>& drivers)
{
    // A std::map: binding a function's package objects (below) may
    // materialize a package signal that registers its own resolver here,
    // which leaves this iteration valid.
    for (const auto& [signal, pending] : vhdl_function_resolvers_) {
        if (signal >= design_.signals_.size()
            || design_.signals_[signal].resolution
                != ResolutionKind::user_function) {
            continue;
        }
        // An inout formal that takes its effective value from its actual
        // (driving_mirror) keeps that program; the function gives its
        // driving value from its own drivers (IEEE 1076-2019 14.7.3.2), and
        // with none the driving value is its default.
        const bool split_formal = design_.signals_[signal].vhdl_resolver
            && design_.signals_[signal].vhdl_resolver->driving_mirror;
        const auto found = drivers.find(signal);
        if (found == drivers.end() || found->second.empty()) {
            // Without drivers the resolution function is never called.
            if (!split_formal) {
                set_resolution(signal, ResolutionKind::none);
            }
            continue;
        }
        // The function and the subprograms it calls may read package
        // objects (UVVM's resolved: check_value's default message ID panel,
        // a package shared variable): bound as a unit's processes bind them
        // (IEEE 1076-2008 14.2).
        SignalMap signals;
        const ReadOnlySignalBindings read_only_signals;
        const StringObjectBindings string_objects;
        const ReadOnlyStringBindings read_only_strings;
        ContainerMap container_objects;
        const ReadOnlyContainerBindings read_only_containers;
        if (!bind_compiled_vhdl_package_objects(
                *pending.specialization, signals, container_objects)) {
            report("FSIM-ELAB-VHRESOLVE-004",
                "the VHDL resolution function of '"
                    + design_.signal_info_.at(signal).name
                    + "' could not be lowered as a resolver program: the "
                      "package objects it reads could not be bound",
                compiled_source_span(*compiled_, pending.source));
            continue;
        }
        Lowerer lowerer {
            design_,
            signals,
            read_only_signals,
            string_objects,
            read_only_strings,
            container_objects,
            read_only_containers,
            diagnostics_,
        };
        lowerer.set_specialized_hir_unit(pending.specialization.get());
        lowerer.set_vhdl_lowering_index(
            &vhdl_lowering_index_);
        lowerer.set_package_constant_signal(
            [&](const semantic::DeclarationId constant) {
                return compiled_vhdl_package_constant_signal(
                    *pending.specialization, constant);
            });
        lowerer.set_package_protected_object(
            [&](const semantic::DeclarationId object) {
                return compiled_vhdl_package_protected_object(
                    *pending.specialization, object);
            });
        const auto& name = design_.signal_info_.at(signal).name;
        const auto separator = name.find_last_of('.');
        const auto hierarchy = separator == std::string::npos
            ? std::string { }
            : name.substr(0U, separator);
        // Each driver of a record of resolved elements drives its own
        // parts of the unresolved ones.
        std::vector<VhdlDriverRegions> driver_regions;
        if (!pending.segments.empty()) {
            for (const auto process : found->second) {
                auto& regions = driver_regions.emplace_back();
                for (const auto& region :
                    design_.process_view(process).driver_regions()) {
                    if (region.signal == signal && !region.whole) {
                        regions.emplace_back(region.offset, region.width);
                    }
                }
            }
        }
        auto program = lowerer.lower_hir_vhdl_resolver_process(
            signal, pending.body, found->second.size(), hierarchy,
            pending.segments, driver_regions);
        if (!program) {
            report("FSIM-ELAB-VHRESOLVE-004",
                "the VHDL resolution function of '" + name
                    + "' could not be lowered as a resolver program",
                compiled_source_span(*compiled_, pending.source));
            continue;
        }
        const auto process = program->process.id;
        // Named in its signal's scope: the signal's owner (gate BE H5).
        const auto resolver_owner = ElaboratedDesign::owner_of(design_.signal_owners_, signal);
        design_.append_process_record(
            std::move(program->process), resolver_owner);
        // A split formal keeps its effective-value program; its drivers'
        // function (and, guarded, the variants for fewer connected drivers)
        // give its driving value.
        VhdlSignalResolver resolver = split_formal
            ? *design_.signals_[signal].vhdl_resolver
            : VhdlSignalResolver {
                  process, program->input, program->output, found->second };
        if (split_formal) {
            resolver.driving_resolver = VhdlResolverVariant {
                process, program->input, program->output };
            resolver.driving_drivers = found->second;
        }
        // A guarded signal resolves its connected drivers only; a bus with
        // none calls the function with a null array (14.7.3.2).
        if (const auto guarded = vhdl_guarded_signal_kinds_.find(signal);
            guarded != vhdl_guarded_signal_kinds_.end()) {
            resolver.guarded_kind = guarded->second;
            for (std::size_t count { }; count < found->second.size();
                ++count) {
                if (count == 0U && guarded->second == 2U) {
                    resolver.variants.push_back(resolver.variants.empty()
                            ? VhdlResolverVariant { process, program->input,
                                  program->output }
                            : resolver.variants.back());
                    continue;
                }
                const auto diagnostics_before = diagnostics_.size();
                auto variant = lowerer.lower_hir_vhdl_resolver_process(
                    signal, pending.body, count, hierarchy,
                    pending.segments, driver_regions);
                if (count == 0U && diagnostics_.size() != diagnostics_before) {
                    variant.reset();
                }
                if (!variant && count == 0U) {
                    diagnostics_.resize(diagnostics_before);
                    // A null array argument is not yet lowered; the bus
                    // then keeps its value (marked by an invalid process).
                    resolver.variants.push_back(VhdlResolverVariant {
                        std::numeric_limits<ProcessId>::max(), 0U, 0U });
                    continue;
                }
                if (count == 0U) {
                    // The function is pure: its result for a null array is
                    // a constant, evaluated here once (null_value), and
                    // no program is left for it.
                    if (auto value = evaluate_vhdl_resolver_null_value(
                            signal, variant->process, variant->output)) {
                        resolver.null_value = std::move(*value);
                        resolver.variants.push_back(VhdlResolverVariant {
                            std::numeric_limits<ProcessId>::max(), 0U, 0U });
                        continue;
                    }
                }
                if (!variant) {
                    break;
                }
                const auto variant_process = variant->process.id;
                design_.append_process_record(
                    std::move(variant->process), resolver_owner);
                resolver.variants.push_back(VhdlResolverVariant {
                    variant_process, variant->input, variant->output });
            }
        }
        // A foreign architecture instance may create further drivers of the
        // signal while the simulation runs (IEEE 1076-2019 23.6): its
        // resolution function then receives the values of all its sources,
        // the created ones after the declared ones in creation order
        // (14.7.3.2). The programs are fixed once the design is elaborated:
        // variants[count] resolves `count` connected drivers for the first
        // vhdl_resolver_static_created_drivers created ones (an invalid
        // process marks a count the base program serves or one that is not
        // built), and a last program, whose driver count is a run-time
        // value, serves every larger number. Only signals a foreign
        // architecture drives get these programs.
        const auto declared = found->second.size();
        const bool foreign = std::ranges::any_of(found->second,
            [&](const ProcessId driver) {
                return design_.process_view(driver).name().ends_with(
                    vhdl_foreign_architecture_process_suffix);
            });
        const bool guarded_complete = resolver.guarded_kind == 0U
            || resolver.variants.size() == declared;
        if (foreign && guarded_complete && !split_formal) {
            const VhdlResolverVariant none {
                std::numeric_limits<ProcessId>::max(), 0U, 0U };
            resolver.variants.resize(declared, none);
            resolver.variants.push_back(none);
            for (std::size_t extra { 1U };
                extra <= runtime::simir::vhdl_resolver_static_created_drivers;
                ++extra) {
                const auto diagnostics_before = diagnostics_.size();
                auto variant = lowerer.lower_hir_vhdl_resolver_process(
                    signal, pending.body, declared + extra, hierarchy,
                    pending.segments, driver_regions);
                if (!variant) {
                    diagnostics_.resize(diagnostics_before);
                    resolver.variants.push_back(none);
                    continue;
                }
                const auto variant_process = variant->process.id;
                design_.append_process_record(
                    std::move(variant->process), resolver_owner);
                resolver.variants.push_back(VhdlResolverVariant {
                    variant_process, variant->input, variant->output });
            }
            const auto diagnostics_before = diagnostics_.size();
            auto dynamic = lowerer.lower_hir_vhdl_resolver_process(
                signal, pending.body, 0U, hierarchy, pending.segments,
                driver_regions, true);
            if (dynamic) {
                const auto dynamic_process = dynamic->process.id;
                design_.append_process_record(
                    std::move(dynamic->process), resolver_owner);
                resolver.variants.push_back(VhdlResolverVariant {
                    dynamic_process, dynamic->input, dynamic->output });
            } else {
                diagnostics_.resize(diagnostics_before);
                resolver.variants.push_back(none);
            }
        }
        design_.signals_[signal].vhdl_resolver = std::move(resolver);
    }
    // A split inout formal of a std_logic subtype has no function program of
    // its own: its driving value is std_logic_1164's resolution of its
    // drivers, and that of an unresolved subtype is its one driver's
    // (IEEE 1076-2019 14.7.3.2). The kernel needs those drivers, in order,
    // to hold their values as sources of the formal; a split formal with
    // drivers and no driving program is such a formal.
    for (const auto& [signal, mirror] : vhdl_formal_driving_mirrors_) {
        static_cast<void>(mirror);
        auto& resolver = design_.signals_[signal].vhdl_resolver;
        const auto found = drivers.find(signal);
        if (!resolver || !resolver->driving_mirror
            || resolver->driving_resolver
            || !resolver->driving_drivers.empty()
            || vhdl_function_resolvers_.contains(signal)
            || found == drivers.end() || found->second.empty()) {
            continue;
        }
        const auto native = explicit_resolution(signal)
                                .value_or(native_resolution(
                                    design_.signal_info_[signal]));
        if (native != ResolutionKind::std_logic
            && native != ResolutionKind::none) {
            continue;
        }
        resolver->driving_drivers = found->second;
    }
}

namespace {

// A static name of a subelement or slice of a signal (IEEE 1076-2008 8.1):
// the formal is associated with that part of the actual signal itself, so it
// has the part's effective value in the same simulation cycle (6.5.6.3,
// 14.7.3.3). An element or slice names a whole signal or record subelement
// with static indices or bounds.
bool vhdl_static_signal_name(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId actual, const std::size_t depth = 0U)
{
    const auto expression = specialization.find_expression(actual);
    if (!expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto& source = *expression->vhdl;
    using Kind = semantic::vhdl::ExpressionKind;
    if (source.kind == Kind::name) {
        // A selected name of an element (`r.f`); an expanded name of a
        // whole signal (`pkg.s`) is the signal itself (8.3).
        return depth != 0U || elaboration_detail::vhdl_selects_subelement(source);
    }
    if ((source.kind != Kind::index && source.kind != Kind::slice)
        || source.operands.size() < 2U) {
        return false;
    }
    for (std::size_t index = 1U; index < source.operands.size(); ++index) {
        const auto bound = specialization.find_expression(
            source.operands[index]);
        if (bound && bound->vhdl != nullptr
            && bound->vhdl->kind == Kind::binary
            && bound->vhdl->range_direction != semantic::vhdl::WrittenRangeDirection::none
            && bound->vhdl->operands.size() == 2U) {
            if (!specialization.evaluate_integral_expression(
                    bound->vhdl->operands[0])
                || !specialization.evaluate_integral_expression(
                    bound->vhdl->operands[1])) {
                return false;
            }
            continue;
        }
        if (!specialization.evaluate_integral_expression(
                source.operands[index])) {
            return false;
        }
    }
    return support::with_stack([&] { return vhdl_static_signal_name(
        specialization, source.operands.front(), depth + 1U); });
}

bool vhdl_conversion_actual(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId actual)
{
    if (vhdl_static_signal_name(specialization, actual)) {
        return true;
    }
    const auto expression = specialization.find_expression(actual);
    // Subelement associations or an aggregate of signal names and literals
    // (`p(0) => '1', p(1) => x`) give the formal the actuals' value in the
    // same cycle and at initialization (IEEE 1076-2008 6.5.7.1, 14.7.5.2).
    // Nested formal parts (`p.b.x => s`) nest their subelement aggregates.
    const auto conversion_aggregate = [&](const auto& self,
                                          const semantic::vhdl::Expression& aggregate,
                                          const std::size_t depth) -> bool {
        return aggregate.kind == semantic::vhdl::ExpressionKind::aggregate
            && !aggregate.associations.empty()
            && std::ranges::all_of(aggregate.associations,
            [&](const semantic::vhdl::AggregateAssociation& association) {
                const auto value = specialization.find_expression(
                    association.value);
                if (!value || value->vhdl == nullptr) {
                    return false;
                }
                const auto kind = value->vhdl->kind;
                if (kind == semantic::vhdl::ExpressionKind::aggregate
                    && value->vhdl->marker
                        == support::ExpressionMarker::vhdl_formal_subelements) {
                    return support::with_stack([&] { return self(self, *value->vhdl, depth + 1U); });
                }
                // An inertial part (`r.y => inertial t`) is an implicit
                // signal updated a delta after its signal (IEEE 1076-2008
                // 6.5.7.1, 14.7.3.3); the program reads that implicit signal
                // while the other parts follow their actuals in the same
                // cycle.
                if (kind == semantic::vhdl::ExpressionKind::call
                    && value->vhdl->marker
                        == support::ExpressionMarker::vhdl_inertial
                    && value->vhdl->operands.size() == 1U) {
                    const auto operand = specialization.find_expression(
                        value->vhdl->operands.front());
                    // Only a whole signal is delayed: a part of one keeps
                    // its adapter.
                    return operand && operand->vhdl != nullptr
                        && operand->vhdl->kind
                            == semantic::vhdl::ExpressionKind::name
                        && !elaboration_detail::vhdl_selects_subelement(*operand->vhdl);
                }
                // A type conversion or conversion function of a signal name
                // (`p(3 downto 2) => std_ulogic_vector(s)`).
                if (kind == semantic::vhdl::ExpressionKind::call
                    && value->vhdl->operands.size() == 1U
                    && value->vhdl->marker == support::ExpressionMarker::none) {
                    const auto operand = specialization.find_expression(
                        value->vhdl->operands.front());
                    return operand && operand->vhdl != nullptr
                        && operand->vhdl->kind
                            == semantic::vhdl::ExpressionKind::name;
                }
                return kind == semantic::vhdl::ExpressionKind::logic_literal
                    || kind == semantic::vhdl::ExpressionKind::integer_literal
                    || kind == semantic::vhdl::ExpressionKind::string_literal
                    || kind == semantic::vhdl::ExpressionKind::boolean_literal
                    || vhdl_static_signal_name(
                        specialization, association.value)
                    || (kind == semantic::vhdl::ExpressionKind::name
                        && !elaboration_detail::vhdl_selects_subelement(*value->vhdl));
            });
    };
    if (expression && expression->vhdl != nullptr
        && conversion_aggregate(conversion_aggregate, *expression->vhdl, 0U)) {
        return true;
    }
    // A conversion function may be an operator symbol written as a call
    // (`"not"(s)`); the operator form `not s` is an expression actual.
    if (!expression || expression->vhdl == nullptr
        || (expression->vhdl->kind != semantic::vhdl::ExpressionKind::call
            && !(expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::unary
                && expression->vhdl->operator_symbol_call))
        || expression->vhdl->operands.size() != 1U
        || expression->vhdl->marker != support::ExpressionMarker::none) {
        return false;
    }
    const auto operand = specialization.find_expression(
        expression->vhdl->operands.front());
    return operand && operand->vhdl != nullptr
        && operand->vhdl->kind == semantic::vhdl::ExpressionKind::name;
}

} // namespace

void HierarchyBuilder::compose_vhdl_output_routes()
{
    // A part of a formal placed in a part of an actual.
    struct Route {
        SignalId formal { };
        std::uint32_t formal_offset { };
        std::uint32_t offset { };
        std::uint32_t width { };
    };
    struct Piece {
        SignalId signal { };
        std::uint32_t offset { };
        std::uint32_t width { };
    };
    const auto signal_width = [&](const SignalId signal) {
        return static_cast<std::uint64_t>(
            design_.signal_info_[signal].width);
    };
    const auto vhdl_standard = [](const std::string_view standard) {
        return standard == "1987" || standard == "1993"
            || standard == "2000" || standard == "2002"
            || standard == "2008" || standard == "2019";
    };
    // An output adapter (of a port association) that only copies parts of its
    // formals into parts of its actuals; any other operation keeps it.
    std::map<std::size_t, std::vector<std::pair<SignalId, Route>>> adapters;
    std::unordered_map<SignalId, std::vector<std::size_t>> writers;
    std::unordered_set<SignalId> input_targets;
    for (std::size_t index { }; index < design_.process_count(); ++index) {
        const auto process = design_.process_view(index);
        for (const auto& region : process.driver_regions()) {
            auto& list = writers[region.signal];
            if (list.empty() || list.back() != index) {
                list.push_back(index);
            }
        }
        if (process.origin()
            == support::GeneratedObjectOrigin::port_input_adapter) {
            for (const auto& region : process.driver_regions()) {
                input_targets.insert(region.signal);
            }
        }
        if (process.origin()
                != support::GeneratedObjectOrigin::port_output_adapter
            || !vhdl_standard(process.language_standard())
            || process.scheduling_domain()
                != ProcessSchedulingDomain::generic) {
            continue;
        }
        std::unordered_map<RegisterId, Piece> pieces;
        std::vector<std::pair<SignalId, Route>> routes;
        bool eligible = true;
        const auto place = [&](const SignalId signal, const RegisterId source,
                               const std::uint64_t offset) {
            const auto piece = pieces.find(source);
            if (piece == pieces.end() || signal >= design_.signal_info_.size()
                || offset + piece->second.width > signal_width(signal)) {
                return false;
            }
            routes.emplace_back(signal, Route { piece->second.signal,
                piece->second.offset, static_cast<std::uint32_t>(offset),
                piece->second.width });
            return true;
        };
        for (const auto& operation : process.operations()) {
            if (const auto* read = operation_get_if<ReadSignal>(&operation)) {
                if (read->kind != SignalReadKind::current || read->clock
                    || read->gate || read->signal.id() >= design_.signal_info_.size()
                    || signal_width(read->signal.id())
                        > std::numeric_limits<std::uint32_t>::max()) {
                    eligible = false;
                    break;
                }
                pieces.insert_or_assign(read->destination, Piece { read->signal.id(),
                    0U, static_cast<std::uint32_t>(
                        signal_width(read->signal.id())) });
            } else if (const auto* extract
                = operation_get_if<Extract>(&operation)) {
                const auto piece = pieces.find(extract->source);
                if (piece == pieces.end()
                    || static_cast<std::uint64_t>(extract->offset)
                            + extract->width
                        > piece->second.width) {
                    eligible = false;
                    break;
                }
                pieces.insert_or_assign(extract->destination,
                    Piece { piece->second.signal,
                        piece->second.offset + extract->offset,
                        extract->width });
            } else if (const auto* copy
                = operation_get_if<CopyRegister>(&operation)) {
                const auto piece = pieces.find(copy->source);
                if (piece == pieces.end()) {
                    eligible = false;
                    break;
                }
                const auto value = piece->second;
                pieces.insert_or_assign(copy->destination, value);
            } else if (const auto* write
                = operation_get_if<WriteUpdate>(&operation)) {
                const auto piece = pieces.find(write->source);
                if (piece == pieces.end()
                    || write->signal.id() >= design_.signal_info_.size()
                    || piece->second.width != signal_width(write->signal.id())
                    || !place(write->signal.id(), write->source, 0U)) {
                    eligible = false;
                    break;
                }
            } else if (const auto* slice
                = operation_get_if<WriteUpdateSlice>(&operation)) {
                if (!place(slice->signal.id(), slice->source, slice->offset)) {
                    eligible = false;
                    break;
                }
            } else if (!operation_holds<WaitSensitivity>(operation)
                && !operation_holds<Jump>(operation)
                && !operation_holds<Halt>(operation)
                && !operation_holds<DebugPoint>(operation)) {
                eligible = false;
                break;
            }
        }
        if (eligible && !routes.empty()) {
            adapters.emplace(index, std::move(routes));
        }
    }
    if (adapters.empty()) {
        return;
    }
    // Each destination must be unresolved, written by route adapters only,
    // and covered exactly once by its routes.
    std::map<SignalId, std::vector<Route>> destinations;
    for (const auto& [index, routes] : adapters) {
        for (const auto& [signal, route] : routes) {
            destinations[signal].push_back(route);
        }
    }
    std::unordered_set<SignalId> rejected;
    for (auto& [signal, routes] : destinations) {
        const auto& info = design_.signal_info_[signal];
        const auto& runtime_signal = design_.signals_[signal];
        bool eligible = !runtime_signal.vhdl_resolver
            && !resolver_by_signal_.contains(signal)
            && !vhdl_function_resolvers_.contains(signal)
            && !vhdl_guarded_signal_kinds_.contains(signal)
            && !vhdl_unprotected_shared_signals_.contains(signal)
            && !input_targets.contains(signal)
            && info.systemverilog_net_type.empty()
            && !explicit_resolution(signal)
            && native_resolution(info) == ResolutionKind::none
            && signal_width(signal) != 0U;
        std::ranges::sort(routes, {}, &Route::offset);
        std::uint64_t covered { };
        for (const auto& route : routes) {
            const auto& formal = design_.signals_[route.formal];
            // An inout formal is also driven from its actual; a converted
            // formal settles through its own program.
            if (route.offset != covered || route.formal == signal
                || formal.vhdl_resolver || input_targets.contains(route.formal)
                || formal.value_kind != runtime_signal.value_kind) {
                eligible = false;
                break;
            }
            covered += route.width;
        }
        if (!eligible || covered != signal_width(signal)) {
            rejected.insert(signal);
        }
    }
    // An adapter is replaced only when every destination it writes is; a
    // destination only when all of its writers are replaced adapters.
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto& [signal, routes] : destinations) {
            if (rejected.contains(signal)) {
                continue;
            }
            const auto found = writers.find(signal);
            const bool foreign = found != writers.end()
                && std::ranges::any_of(found->second,
                    [&](const std::size_t writer) {
                        const auto adapter = adapters.find(writer);
                        return adapter == adapters.end()
                            || std::ranges::any_of(adapter->second,
                                [&](const auto& route) {
                                    return rejected.contains(route.first);
                                });
                    });
            if (foreign) {
                rejected.insert(signal);
                changed = true;
            }
        }
    }
    for (const auto& [index, routes] : adapters) {
        if (std::ranges::any_of(routes, [&](const auto& route) {
                return rejected.contains(route.first);
            })) {
            continue;
        }
        const auto adapter = design_.process_view(index);
        Process stub;
        stub.id = adapter.id();
        stub.name = adapter.name();
        stub.language_standard = adapter.language_standard();
        stub.compatibility_profile = adapter.compatibility_profile();
        stub.initialize = false;
        stub.operations.emplace_back(Halt { });
        design_.rebuild_process_record(index, std::move(stub));
    }
    // A program reading each route's formal into its place in the run of
    // `signal` the routes cover: the composed value is left in `output`.
    struct RouteProgram {
        ProcessId id { };
        RegisterId input { };
        RegisterId output { };
        std::vector<SignalId> sources;
    };
    const auto route_program = [&](const SignalId signal,
                                   const std::vector<Route>& routes,
                                   const std::string_view role) {
        const auto process_index = design_.process_count();
        Process program;
        program.id = static_cast<ProcessId>(process_index);
        if (static_cast<std::size_t>(program.id) != process_index) {
            throw std::length_error { "too many SimIR processes" };
        }
        const auto& name = design_.signal_info_[signal].name;
        const auto separator = name.find_last_of('.');
        program.name = (separator == std::string::npos
                ? std::string { }
                : name.substr(0U, separator + 1U))
            + std::string { role } + name.substr(separator + 1U);
        const auto kind = design_.signals_[signal].value_kind;
        const auto allocate = [&](const ValueKind value_kind) {
            program.register_value_kinds.push_back(value_kind);
            return static_cast<RegisterId>(program.register_count++);
        };
        RouteProgram result;
        result.id = program.id;
        // The resolver input is unused: the program has no drivers.
        result.input = allocate(ValueKind::logic4);
        std::unordered_map<SignalId, RegisterId> formals;
        std::vector<RegisterId> parts;
        for (const auto& route : routes | std::views::reverse) {
            auto [formal, inserted] = formals.try_emplace(route.formal);
            if (inserted) {
                formal->second = allocate(kind);
                program.operations.emplace_back(
                    ReadSignal { formal->second,
                        runtime::simir::SignalRef::direct(route.formal) });
                result.sources.push_back(route.formal);
            }
            if (route.formal_offset == 0U
                && route.width == signal_width(route.formal)) {
                parts.push_back(formal->second);
                continue;
            }
            const auto part = allocate(kind);
            program.operations.emplace_back(Extract { part, formal->second,
                route.formal_offset, route.width });
            parts.push_back(part);
        }
        result.output = allocate(kind);
        if (parts.size() == 1U) {
            program.operations.emplace_back(
                CopyRegister { result.output, parts[0] });
        } else {
            std::uint64_t width { };
            for (const auto& route : routes) {
                width += route.width;
            }
            program.operations.emplace_back(Concatenate { result.output,
                std::move(parts), static_cast<std::uint32_t>(width) });
        }
        program.operations.emplace_back(Halt { });
        program.initialize = false;
        // Named in the routed signal's scope (gate BE H5).
        design_.append_process_record(std::move(program), ElaboratedDesign::owner_of(design_.signal_owners_, signal));
        return result;
    };
    for (const auto& [signal, routes] : destinations) {
        if (rejected.contains(signal)) {
            continue;
        }
        auto program = route_program(signal, routes, "composer_");
        VhdlSignalResolver resolver {
            program.id, program.input, program.output, { } };
        resolver.sources = std::move(program.sources);
        design_.signals_[signal].vhdl_resolver = std::move(resolver);
    }
    // An adapter that only copies its formals into resolved actuals is a
    // source of each actual like a formal conversion (IEEE 1076-2019
    // 14.7.3.2): its driving value follows the formals in the same
    // simulation cycle. A formal associated with an element or slice of the
    // actual is a source of that subelement only (6.5.7.1), so each
    // contiguous run of the routes is one subelement driver.
    for (auto& [index, routes] : adapters) {
        std::map<SignalId, std::vector<Route>> placed_by_destination;
        for (const auto& [destination, route] : routes) {
            placed_by_destination[destination].push_back(route);
        }
        const auto adapter = design_.process_view(index);
        if (std::ranges::any_of(adapter.driver_regions(),
                [&](const auto& region) {
                    return !placed_by_destination.contains(region.signal);
                })) {
            continue;
        }
        bool eligible = true;
        std::map<SignalId, std::vector<std::vector<Route>>> runs_by_destination;
        for (auto& [destination, placed] : placed_by_destination) {
            const auto& info = design_.signal_info_[destination];
            const auto& runtime_signal = design_.signals_[destination];
            const bool resolved = runtime_signal.resolution
                    != ResolutionKind::none
                || resolver_by_signal_.contains(destination)
                || explicit_resolution(destination)
                        .value_or(native_resolution(info))
                    != ResolutionKind::none;
            // An inout formal split into its effective value (its resolver,
            // from its actual) and its driving value (its own drivers, the
            // mirror) takes the program as one of its drivers, as the inner
            // formal of a nested port is (IEEE 1076-2019 14.7.3.2).
            if (!rejected.contains(destination) || !resolved
                || (runtime_signal.vhdl_resolver
                    && !runtime_signal.vhdl_resolver->driving_mirror)
                || vhdl_guarded_signal_kinds_.contains(destination)
                || vhdl_unprotected_shared_signals_.contains(destination)
                || input_targets.contains(destination)
                || !info.systemverilog_net_type.empty()) {
                eligible = false;
                break;
            }
            std::ranges::sort(placed, {}, &Route::offset);
            auto& runs = runs_by_destination[destination];
            std::uint64_t covered { };
            for (const auto& route : placed) {
                const auto& formal = design_.signals_[route.formal];
                if (route.offset < covered || route.formal == destination || formal.vhdl_resolver
                    || input_targets.contains(route.formal)
                    || formal.value_kind != runtime_signal.value_kind) {
                    eligible = false;
                    break;
                }
                if (runs.empty() || route.offset != covered) {
                    runs.emplace_back();
                }
                runs.back().push_back(route);
                covered = std::uint64_t { route.offset } + route.width;
            }
            if (!eligible || covered > signal_width(destination)) {
                eligible = false;
                break;
            }
        }
        if (!eligible) {
            continue;
        }
        const auto whole = [&](const SignalId destination,
                               const std::vector<Route>& run) {
            return run.front().offset == 0U
                && std::uint64_t { run.back().offset } + run.back().width
                    == signal_width(destination);
        };
        // The adapter halts and keeps its drivers, which the programs set.
        const auto stub_id = adapter.id();
        Process stub;
        stub.id = stub_id;
        stub.name = adapter.name();
        stub.language_standard = adapter.language_standard();
        stub.compatibility_profile = adapter.compatibility_profile();
        stub.initialize = false;
        for (const auto& [destination, runs] : runs_by_destination) {
            for (const auto& run : runs) {
                stub.driver_regions.push_back(whole(destination, run)
                        ? Process::DriverRegion { destination, 0U, 0U, true }
                        : Process::DriverRegion { destination,
                              run.front().offset,
                              run.back().offset + run.back().width
                                  - run.front().offset,
                              false });
            }
        }
        stub.operations.emplace_back(Halt { });
        design_.rebuild_process_record(index, std::move(stub));
        for (const auto& [destination, runs] : runs_by_destination) {
            for (const auto& run : runs) {
                auto program = route_program(destination, run, "port_driver_");
                VhdlConversionDriver driver { stub_id, program.id,
                    program.output, std::move(program.sources) };
                if (!whole(destination, run)) {
                    driver.offset = run.front().offset;
                }
                design_.signals_[destination].vhdl_conversion_drivers
                    .push_back(std::move(driver));
            }
        }
    }
}

bool HierarchyBuilder::vhdl_output_port_read(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::DeclarationId port)
{
    namespace vhdl = semantic::vhdl;
    const auto output = [](const vhdl::Declaration& declaration) {
        return declaration.form == vhdl::DeclarationForm::port
            && (declaration.direction == vhdl::Direction::output
                || declaration.direction == vhdl::Direction::buffer);
    };
    if (!vhdl_read_output_ports_) {
        const auto& hir = specialization.design().vhdl_hir;
        std::unordered_set<std::uint32_t> outputs;
        for (const auto& declaration : hir.declarations()) {
            if (output(declaration)) {
                outputs.insert(declaration.id.value());
            }
        }
        // The names a value is written through rather than read: assignment
        // targets and the actuals of out and buffer formals, with the
        // prefixes they select from (IEEE 1076-2019 10.5.2.1, 6.5.7.1).
        std::unordered_set<std::uint32_t> written;
        const auto mark = [&](const auto& self,
                              const semantic::ExpressionId id,
                              const std::size_t depth) -> void {
            const auto expression = specialization.find_expression(id);
            if (!expression || expression->vhdl == nullptr) {
                return;
            }
            written.insert(id.value());
            const auto& source = *expression->vhdl;
            if ((source.kind == vhdl::ExpressionKind::index
                    || source.kind == vhdl::ExpressionKind::slice
                    || (source.kind == vhdl::ExpressionKind::call
                        && source.marker
                            == support::ExpressionMarker::vhdl_member))
                && !source.operands.empty()) {
                support::with_stack([&] { return self(self, source.operands.front(), depth + 1U); });
            } else if (source.kind == vhdl::ExpressionKind::aggregate) {
                for (const auto& association : source.associations) {
                    support::with_stack([&] { return self(self, association.value, depth + 1U); });
                }
            }
        };
        for (const auto& statement : hir.statements()) {
            if (statement.target) {
                mark(mark, *statement.target, 0U);
            }
        }
        // The prefix of a predefined attribute of its subtype (A'LENGTH,
        // A'RANGE, A'LEFT, ..., IEEE 1076-2019 16.2.2, 16.2.3) names the
        // object but does not read its value.
        for (const auto& expression : hir.expressions()) {
            if (expression.kind != vhdl::ExpressionKind::call
                || expression.operands.empty()
                || !expression.text.starts_with('\'')) {
                continue;
            }
            const auto designator = support::ascii_lower(
                std::string_view { expression.text }.substr(1U));
            static constexpr std::array<std::string_view, 9U> subtype_attributes {
                "left", "right", "high", "low", "range", "reverse_range",
                "length", "ascending", "element",
            };
            if (std::ranges::find(subtype_attributes, designator)
                != subtype_attributes.end()) {
                written.insert(expression.operands.front().value());
            }
        }
        const auto mark_port_map
            = [&](const std::vector<vhdl::Association>& port_map) {
                  for (const auto& association : port_map) {
                      if (!association.expression || !association.formal
                          || !association.formal->selected) {
                          continue;
                      }
                      const auto formal = specialization.find_declaration(
                          *association.formal->selected);
                      if (formal && formal->vhdl != nullptr
                          && output(*formal->vhdl)) {
                          mark(mark, *association.expression, 0U);
                      }
                  }
              };
        for (const auto& instance : hir.instances()) {
            mark_port_map(instance.port_map);
        }
        const auto blocks = [&](const auto& self,
                                const std::vector<vhdl::GenerateRegion>&
                                    generates) -> void {
            for (const auto& generate : generates) {
                mark_port_map(generate.port_map);
                self(self, generate.nested);
            }
        };
        for (const auto& unit : specialization.design().vhdl_units()) {
            blocks(blocks, unit.generates);
        }
        auto& read = vhdl_read_output_ports_.emplace();
        for (const auto& expression : hir.expressions()) {
            if (expression.referenced_name
                && expression.referenced_name->selected
                && outputs.contains(
                    expression.referenced_name->selected->value())
                && !written.contains(expression.id.value())) {
                read.insert(expression.referenced_name->selected->value());
            }
        }
    }
    return vhdl_read_output_ports_->contains(port.value());
}

SignalId HierarchyBuilder::add_vhdl_formal_driving_mirror(
    const SignalId formal)
{
    // The formal keeps its drivers; its resolver program gives its effective
    // value from the actual, and the runtime copies its drivers' value to a
    // mirror signal in the same cycle (IEEE 1076-2008 14.7.3.2).
    const auto mirror = static_cast<SignalId>(design_.signals_.size());
    if (static_cast<std::size_t>(mirror) != design_.signals_.size()) {
        throw std::length_error { "too many SimIR signals" };
    }
    auto info = design_.signal_info_[formal];
    info.id = mirror;
    info.name += "$driving";
    info.is_port = false;
    auto signal = design_.signals_[formal];
    signal.name = info.name;
    signal.resolution = ResolutionKind::none;
    signal.vhdl_resolver.reset();
    signal.vhdl_conversion_drivers.clear();
    design_.signal_by_name_.insert_or_assign(info.name, mirror);
    ElaboratedDesign::record_owner(design_.signal_owners_,
        design_.signal_info_.size(), ElaboratedDesign::owner_of(design_.signal_owners_, formal)); // gate BE H5
    design_.signal_info_.push_back(std::move(info));
    design_.signals_.push_back(std::move(signal));
    design_.signals_[formal].vhdl_resolver->driving_mirror = mirror;
    set_resolution(formal, ResolutionKind::user_function);
    vhdl_formal_driving_mirrors_.insert_or_assign(formal, mirror);
    return mirror;
}

void HierarchyBuilder::read_vhdl_formal_driving_values(
    Process& process, std::vector<SignalId>* const sources)
{
    // The out side of an inout formal reads the formal's driving value, not
    // its effective value (IEEE 1076-2008 14.7.3.2).
    if (vhdl_formal_driving_mirrors_.empty()) {
        return;
    }
    const auto retarget = runtime::simir::signal_field_rewrite([&](SignalId& signal) {
        const auto mirror = vhdl_formal_driving_mirrors_.find(signal);
        if (mirror == vhdl_formal_driving_mirrors_.end()) {
            return false;
        }
        signal = mirror->second;
        return true;
    });
    for (std::size_t index { }; index < process.operations.size(); ++index) {
        auto operation = process.operations.expanded(index);
        bool changed { };
        if (auto* const read = operation_get_if<ReadSignal>(&operation)) {
            changed = retarget(read->signal);
        } else if (auto* const wait = operation_get_if<WaitOn>(&operation)) {
            for (auto& signal : wait->signals) {
                changed = retarget(signal) || changed;
            }
        } else if (auto* const invoke
            = operation_get_if<InvokeSubprogram>(&operation)) {
            // The signals a contextual program's slots read (REPLAN R3).
            for (auto& signal : invoke->signals) {
                changed = retarget(signal) || changed;
            }
        }
        if (changed) {
            process.operations.replace(index, std::move(operation));
        }
    }
    for (auto& sensitivity : process.static_sensitivity) {
        (void)retarget(sensitivity.signal);
    }
    if (sources != nullptr) {
        for (auto& source : *sources) {
            (void)retarget(source);
        }
    }
}

bool HierarchyBuilder::lower_compiled_vhdl_formal_conversion(
    Lowerer& lowerer,
    const semantic::ExpressionId target,
    const semantic::ExpressionId value,
    const bool effective,
    const std::string_view path,
    const semantic::vhdl::Unit& owner)
{
    auto conversion = lowerer.lower_hir_vhdl_formal_conversion(
        target, value, effective, path);
    // A resolved actual combines its port's converted value with its other
    // sources through the resolution function; it keeps its driver. Its
    // resolution is assigned after elaboration, so its declared resolver
    // tells (IEEE 1076-2008 14.7.3.2).
    if (!conversion) {
        return false;
    }
    const auto destination = conversion->destination;
    if (design_.signals_[destination].vhdl_resolver) {
        return false;
    }
    const bool resolved = vhdl_conversion_destination_resolved(destination);
    auto& program = conversion->conversion;
    // An inout formal splits its effective value, the conversion of its
    // actual's (IEEE 1076-2019 14.7.3.3), from its driving value, which only
    // its own drivers give (14.7.3.2), whether or not its subtype is
    // resolved: the conversion of the actual is no source of the formal.
    if (conversion->effective) {
        auto& process = program.program.process;
        process.language_standard = owner.standard;
        process.compatibility_profile = owner.compatibility_profile;
        canonicalize_process_operations(process);
        const auto process_id = process.id;
        design_.append_process_record(
            std::move(process), lowerer.occurrence());
        VhdlSignalResolver resolver {
            process_id, program.program.input, program.program.output, { } };
        resolver.sources = std::move(program.sources);
        design_.signals_[destination].vhdl_resolver = std::move(resolver);
        add_vhdl_formal_driving_mirror(destination);
        return true;
    }
    install_compiled_vhdl_formal_conversion(
        std::move(program.program.process), program.program.input,
        program.program.output, std::move(program.sources), destination,
        conversion->slice, resolved, owner, lowerer.occurrence());
    return true;
}

void HierarchyBuilder::record_vhdl_port_source(
    const SignalId actual, VhdlPortSource source)
{
    auto& sources = vhdl_port_sources_[actual];
    vhdl_port_source_log_.emplace_back(actual, sources.size());
    sources.push_back(std::move(source));
}

void HierarchyBuilder::tag_vhdl_port_sources(
    const SpecializationId specialization)
{
    // The ports associated since the parent began this instance's port map
    // are the instance's: their drivers are the processes inside it (IEEE
    // 1076-2019 14.7.2).
    for (auto index = vhdl_port_sources_untagged_;
         index < vhdl_port_source_log_.size(); ++index) {
        const auto [actual, position] = vhdl_port_source_log_[index];
        vhdl_port_sources_.at(actual).at(position).specialization
            = specialization;
    }
    vhdl_port_sources_untagged_ = vhdl_port_source_log_.size();
}

bool HierarchyBuilder::vhdl_conversion_destination_resolved(
    const SignalId destination)
{
    // A resolved actual combines its port's converted value with its other
    // sources through the resolution function. Its resolution is assigned
    // after elaboration, so its declared resolver tells (IEEE 1076-2008
    // 14.7.3.2).
    return design_.signals_[destination].resolution != ResolutionKind::none
        || resolver_by_signal_.contains(destination)
        || explicit_resolution(destination)
                .value_or(native_resolution(design_.signal_info_[destination]))
            != ResolutionKind::none;
}

void HierarchyBuilder::install_compiled_vhdl_formal_conversion(
    Process&& process, const RegisterId input, const RegisterId output,
    std::vector<SignalId>&& sources, const SignalId destination,
    const std::optional<std::pair<std::uint32_t, std::uint32_t>>& slice,
    const bool resolved, const semantic::vhdl::Unit& owner,
    const std::optional<OccurrenceId> occurrence)
{
    process.language_standard = owner.standard;
    process.compatibility_profile = owner.compatibility_profile;
    read_vhdl_formal_driving_values(process, &sources);
    canonicalize_process_operations(process);
    const auto process_id = process.id;
    design_.append_process_record(std::move(process), occurrence);
    if (resolved || slice) {
        // The converted value is one driver of the resolved actual, or of a
        // subelement of the actual: a halted stub owns that driver, and the
        // runtime assigns it the program's result in the cycle a source
        // changes.
        const auto stub_index = design_.process_count();
        Process stub;
        stub.id = static_cast<ProcessId>(stub_index);
        if (static_cast<std::size_t>(stub.id) != stub_index) {
            throw std::length_error { "too many SimIR processes" };
        }
        const auto& name = design_.signal_info_[destination].name;
        stub.name = name.substr(0U, name.find_last_of('.') + 1U)
            + "conversion_driver_" + std::to_string(stub_index);
        stub.language_standard = owner.standard;
        stub.compatibility_profile = owner.compatibility_profile;
        stub.initialize = false;
        stub.driver_regions.push_back(slice
                ? Process::DriverRegion { destination, slice->first,
                      slice->second, false }
                : Process::DriverRegion { destination, 0U, 0U, true });
        stub.operations.emplace_back(Halt { });
        // Named in the destination's scope (gate BE H5).
        design_.append_process_record(std::move(stub),
            ElaboratedDesign::owner_of(design_.signal_owners_, destination));
        VhdlConversionDriver driver { static_cast<ProcessId>(stub_index),
            process_id, output, std::move(sources) };
        if (slice) {
            driver.offset = slice->first;
        }
        design_.signals_[destination].vhdl_conversion_drivers.push_back(
            std::move(driver));
        return;
    }
    VhdlSignalResolver resolver { process_id, input, output, { } };
    resolver.sources = std::move(sources);
    design_.signals_[destination].vhdl_resolver = std::move(resolver);
}

bool HierarchyBuilder::lower_compiled_vhdl_binding_formal_conversions(
    CompiledVhdlBindingConversionContext context)
{
    // `f(s) => d` in the port map of the binding indication: the entity's
    // port `s` is left unassociated, so it has its own signal in the bound
    // design entity, and the implied block drives the component's local
    // port `d` (the instance's actual for it, 14.5.4) with `f(s)` in the
    // same simulation cycle as `s` changes (IEEE 1076-2019 6.5.7.1,
    // 14.7.3.3), as a formal conversion of an instance's port map does.
    const auto& record = context.record;
    const auto& specialization = context.working_specialization;
    const auto source_of = [&](const semantic::vhdl::Association& association) {
        return compiled_source_span(*compiled_,
            association.source.valid() ? association.source : record.source);
    };
    // The bound entity's port in the child instance, by its declaration in
    // the child's occurrence (gate BE H6); the path only verifies it.
    const auto child_occurrence = context.working_occurrence
        ? design_.occurrences_.child(OccurrenceChildKey {
              *context.working_occurrence, OccurrenceKind::instance,
              record.id.value(), { } })
        : std::nullopt;
    const auto text_child_signal = [&](const std::string_view name)
        -> std::optional<SignalId> {
        const auto path = context.child_path + "." + std::string { name };
        if (const auto found = design_.signal_by_name_.find(path);
            found != design_.signal_by_name_.end()) {
            return found->second;
        }
        // BD2 E1 R2c: the first description (table order) whose name equals
        // `path` ignoring ASCII case, from the table's folded-name index.
        if (const auto* const positions
            = design_.signal_info_.positions_named_ignoring_case(path);
            positions != nullptr) {
            return design_.signal_info_[positions->front()].id;
        }
        return std::nullopt;
    };
    for (const auto* const association : context.conversions) {
        const auto group = association->expression
            ? specialization.find_expression(*association->expression)
            : std::nullopt;
        if (!group || group->vhdl == nullptr
            || group->vhdl->associations.size()
                != association->formal_conversion_calls.size()) {
            report("FSIM-ELAB-VHCOMP-009",
                "binding port map conversion for '" + record.name
                    + "' has no conversion call",
                source_of(*association));
            return false;
        }
        for (std::size_t index = 0U; index < group->vhdl->associations.size();
             ++index) {
            const auto& element = group->vhdl->associations[index];
            const auto call = association->formal_conversion_calls[index];
            // The converted port of the entity: the element's choice.
            const auto choice = element.choices.size() == 1U
                ? specialization.find_expression(element.choices.front())
                : std::nullopt;
            const auto port = choice && choice->vhdl != nullptr
                    && choice->vhdl->referenced_name
                    && choice->vhdl->referenced_name->selected
                ? specialization.find_declaration(
                      *choice->vhdl->referenced_name->selected)
                : std::nullopt;
            std::optional<SignalId> formal;
            if (port && port->vhdl != nullptr && child_occurrence) {
                if (const auto* const found = find_occurrence_storage(
                        design_.occurrences_, design_.declaration_signals_,
                        child_occurrence, port->vhdl->id,
                        StorageRole::value)) {
                    formal = *found;
                }
                if (semantic::lookup_verify_enabled()) {
                    if (const auto text = text_child_signal(port->vhdl->name);
                        text && text != formal) {
                        std::fprintf(stderr,
                            "binding conversion port '%s.%s': keyed %d, "
                            "path %u\n",
                            context.child_path.c_str(),
                            port->vhdl->name.c_str(),
                            formal ? static_cast<int>(*formal) : -1,
                            static_cast<unsigned>(*text));
                        semantic::lookup_mismatch("binding conversion port");
                    }
                }
            }
            // Without the child's occurrence the port has no signal here:
            // the path text never decided (gate BE H6 close-out).
            // The local port the conversion drives: the element's value.
            const auto value = specialization.find_expression(element.value);
            const auto local = value && value->vhdl != nullptr
                    && value->vhdl->kind == semantic::vhdl::ExpressionKind::name
                    && value->vhdl->referenced_name
                    && value->vhdl->referenced_name->selected
                ? specialization.find_declaration(
                      *value->vhdl->referenced_name->selected)
                : std::nullopt;
            const auto destination = local
                ? context.component_port_signals.find(
                      value->vhdl->referenced_name->selected->value())
                : context.component_port_signals.end();
            if (!port || !formal || !local || local->vhdl == nullptr
                || destination == context.component_port_signals.end()) {
                report("FSIM-ELAB-VHCOMP-009",
                    "binding port map conversion for '" + record.name
                        + "' must drive a local port whose actual is a "
                          "signal name from a port of the bound entity",
                    source_of(*association));
                return false;
            }
            if (design_.signals_[destination->second].vhdl_resolver) {
                report("FSIM-ELAB-VHCOMP-009",
                    "binding port map conversion for '" + record.name
                        + "' drives a signal that has a conversion already",
                    source_of(*association));
                return false;
            }
            Lowerer lowerer {
                design_,
                context.working_signals,
                context.working_read_only_signals,
                context.string_objects,
                context.read_only_strings,
                context.container_objects,
                context.read_only_containers,
                diagnostics_,
            };
            lowerer.set_specialized_hir_unit(&specialization);
            lowerer.set_occurrence(context.working_occurrence);
            lowerer.set_package_constant_signal(
                [&](const semantic::DeclarationId constant) {
                    return compiled_vhdl_package_constant_signal(
                        specialization, constant);
                });
            auto signals = context.component_port_signals;
            signals.insert_or_assign(port->vhdl->id.value(), *formal);
            lowerer.set_hir_vhdl_declaration_signals(&signals);
            auto program = lowerer.lower_hir_vhdl_conversion_program(
                call, destination->second, context.working_path,
                local->vhdl->subtype, std::nullopt, *formal);
            if (!program) {
                report("FSIM-ELAB-VHCOMP-009",
                    "binding port map conversion for '" + record.name
                        + "' could not be lowered"
                        + hir_lowering_rejection_detail(lowerer),
                    source_of(*association));
                return false;
            }
            for (auto& [generated, generated_owner] :
                lowerer.take_generated_processes()) {
                generated.language_standard = context.architecture.standard;
                generated.compatibility_profile
                    = context.architecture.compatibility_profile;
                canonicalize_process_operations(generated);
                design_.specializations_[context.specialization_id]
                    .processes.push_back(generated.id);
                design_.append_process_record(
                    std::move(generated), generated_owner);
            }
            install_compiled_vhdl_formal_conversion(
                std::move(program->program.process), program->program.input,
                program->program.output, std::move(program->sources),
                destination->second, std::nullopt,
                vhdl_conversion_destination_resolved(destination->second),
                context.architecture, lowerer.occurrence());
        }
    }
    return true;
}

namespace {

// 6.5.7.1: the actual part of an inout formal's association may be a
// conversion `g(d)` of the actual designator `d`: a call with one operand
// that typing resolved to a function, or a type conversion (its name a
// type mark). An indexed name `d(i)` is neither.
bool compiled_vhdl_actual_part_conversion(
    const semantic::CompiledDesign& compiled,
    const semantic::vhdl::Expression& actual)
{
    if (actual.kind != semantic::vhdl::ExpressionKind::call
        || actual.operands.size() != 1U) {
        return false;
    }
    if (actual.resolved_declaration
        || actual.resolved_standard != support::StandardDeclaration::none) {
        return true;
    }
    if (!actual.referenced_name) {
        return false;
    }
    if (actual.referenced_name->standard != support::StandardDeclaration::none) {
        return true;
    }
    const auto declaration = actual.referenced_name->selected
        ? compiled.find_declaration(*actual.referenced_name->selected)
        : std::nullopt;
    using Form = semantic::vhdl::DeclarationForm;
    return declaration && declaration->vhdl != nullptr
        && (declaration->vhdl->form == Form::type
            || declaration->vhdl->form == Form::subtype
            || declaration->vhdl->form == Form::function);
}

} // namespace

bool HierarchyBuilder::lower_compiled_vhdl_port_map_conversions(
    Lowerer& lowerer,
    const semantic::SpecializedHirUnit& specialization,
    const std::span<const semantic::vhdl::Association* const> conversions,
    const std::string_view path, const semantic::vhdl::Unit& owner,
    const std::string_view label, const semantic::SourceSpanId source)
{
    const auto fail = [&](const semantic::vhdl::Association& association,
                          const std::string_view why) {
        report("FSIM-ELAB-VHCOMP-009",
            "port map conversion for '" + std::string { label } + "' "
                + std::string { why } + hir_lowering_rejection_detail(lowerer),
            compiled_source_span(*compiled_,
                association.source.valid() ? association.source : source));
        return false;
    };
    for (const auto* const association : conversions) {
        const auto group = association->expression
            ? specialization.find_expression(*association->expression)
            : std::nullopt;
        if (!group || group->vhdl == nullptr
            || group->vhdl->associations.size()
                != association->formal_conversion_calls.size()) {
            return fail(*association, "has no conversion call");
        }
        for (std::size_t index = 0U; index < group->vhdl->associations.size();
             ++index) {
            const auto& element = group->vhdl->associations[index];
            const auto call = association->formal_conversion_calls[index];
            const auto choice = element.choices.size() == 1U
                ? specialization.find_expression(element.choices.front())
                : std::nullopt;
            const auto port = choice && choice->vhdl != nullptr
                    && choice->vhdl->referenced_name
                    && choice->vhdl->referenced_name->selected
                ? specialization.find_declaration(
                      *choice->vhdl->referenced_name->selected)
                : std::nullopt;
            const auto actual = specialization.find_expression(element.value);
            if (!port || port->vhdl == nullptr || !actual
                || actual->vhdl == nullptr) {
                return fail(*association, "names no port or actual");
            }
            auto driven = element.value;
            if (port->vhdl->direction == semantic::vhdl::Direction::inout) {
                // The effective value of the port is its actual's, through
                // the actual part's conversion (14.7.3.3), lowered first.
                if (!lower_compiled_vhdl_formal_conversion(lowerer,
                        element.choices.front(), element.value, true, path,
                        owner)) {
                    return fail(*association,
                        "could not give the inout port its effective value");
                }
                if (compiled_vhdl_actual_part_conversion(
                        *compiled_, *actual->vhdl)) {
                    driven = actual->vhdl->operands.front();
                }
            }
            if (!lower_compiled_vhdl_formal_conversion(lowerer, driven, call,
                    false, path, owner)) {
                return fail(*association,
                    "must drive a signal, or a static element or slice of "
                    "one, that no other conversion drives");
            }
        }
    }
    return true;
}

bool HierarchyBuilder::lower_compiled_vhdl_instance_formal_conversions(
    CompiledVhdlBindingConversionContext context,
    const semantic::vhdl::ComponentConfiguration* const selected_rule,
    const semantic::vhdl::Unit* const target_entity)
{
    const auto& record = context.record;
    const auto& specialization = context.working_specialization;
    const auto child_occurrence = context.working_occurrence
        ? design_.occurrences_.child(OccurrenceChildKey {
              *context.working_occurrence, OccurrenceKind::instance,
              record.id.value(), { } })
        : std::nullopt;
    // The entity port whose signal the conversion reads for the converted
    // port `port`: the port itself for an entity instance; for a component
    // instance the entity port associated with the local port, by the
    // binding indication's map (a plain local actual) or by the default
    // binding (the entity port of the same simple name, 7.3.3).
    const auto entity_port = [&](const semantic::vhdl::Declaration& port)
        -> std::optional<semantic::DeclarationId> {
        if (!record.component) {
            return port.id;
        }
        if (selected_rule != nullptr && !selected_rule->binding.port_map.empty()) {
            for (const auto& mapped : selected_rule->binding.port_map) {
                const auto value = mapped.expression && !mapped.formal_conversion
                    ? specialization.find_expression(*mapped.expression)
                    : std::nullopt;
                if (value && value->vhdl != nullptr
                    && value->vhdl->kind == semantic::vhdl::ExpressionKind::name
                    && value->vhdl->referenced_name
                    && value->vhdl->referenced_name->selected == port.id
                    && mapped.formal && mapped.formal->analyzed
                    && mapped.formal->selected) {
                    return *mapped.formal->selected;
                }
            }
            return std::nullopt;
        }
        if (target_entity == nullptr) {
            return std::nullopt;
        }
        const auto symbol = support::vhdl_symbol(port.name);
        for (const auto id : target_entity->declarations) {
            const auto declaration = compiled_->find_declaration(id);
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->form == semantic::vhdl::DeclarationForm::port
                && support::vhdl_symbol(declaration->vhdl->name) == symbol) {
                return id;
            }
        }
        return std::nullopt;
    };
    // Each converted port (the choices analysis bound) reads the signal of
    // its entity port in the instance.
    VhdlDeclarationSignals signals = context.component_port_signals;
    for (const auto* const association : context.conversions) {
        const auto group = association->expression
            ? specialization.find_expression(*association->expression)
            : std::nullopt;
        if (!group || group->vhdl == nullptr) {
            continue;
        }
        for (const auto& element : group->vhdl->associations) {
            const auto choice = element.choices.size() == 1U
                ? specialization.find_expression(element.choices.front())
                : std::nullopt;
            const auto port = choice && choice->vhdl != nullptr
                    && choice->vhdl->referenced_name
                    && choice->vhdl->referenced_name->selected
                ? specialization.find_declaration(
                      *choice->vhdl->referenced_name->selected)
                : std::nullopt;
            const auto bound = port && port->vhdl != nullptr
                ? entity_port(*port->vhdl)
                : std::nullopt;
            const auto* const found = bound && child_occurrence
                ? find_occurrence_storage(design_.occurrences_,
                      design_.declaration_signals_, child_occurrence,
                      *bound, StorageRole::value)
                : nullptr;
            if (found == nullptr) {
                report("FSIM-ELAB-VHCOMP-009",
                    "port map conversion for '" + record.name
                        + "' converts no port of the bound entity",
                    compiled_source_span(*compiled_,
                        association->source.valid() ? association->source
                                                    : record.source));
                return false;
            }
            signals.insert_or_assign(port->vhdl->id.value(), *found);
        }
    }
    Lowerer lowerer {
        design_,
        context.working_signals,
        context.working_read_only_signals,
        context.string_objects,
        context.read_only_strings,
        context.container_objects,
        context.read_only_containers,
        diagnostics_,
    };
    lowerer.set_specialized_hir_unit(&specialization);
    lowerer.set_occurrence(context.working_occurrence);
    lowerer.set_package_constant_signal(
        [&](const semantic::DeclarationId constant) {
            return compiled_vhdl_package_constant_signal(
                specialization, constant);
        });
    lowerer.set_hir_vhdl_declaration_signals(&signals);
    if (!lower_compiled_vhdl_port_map_conversions(lowerer, specialization,
            context.conversions, context.working_path, context.architecture,
            record.name, record.source)) {
        return false;
    }
    for (auto& [generated, generated_owner] :
        lowerer.take_generated_processes()) {
        generated.language_standard = context.architecture.standard;
        generated.compatibility_profile
            = context.architecture.compatibility_profile;
        canonicalize_process_operations(generated);
        design_.specializations_[context.specialization_id]
            .processes.push_back(generated.id);
        design_.append_process_record(std::move(generated), generated_owner);
    }
    return true;
}

bool HierarchyBuilder::install_compiled_vhdl_port_check(Lowerer& lowerer,
    const semantic::SpecializedHirUnit& actual_specialization,
    const semantic::ExpressionId actual_expression, const SignalId actual,
    const frontend::IntegerRange& range, const std::string& path,
    const std::optional<semantic::vhdl::SubtypeIndication>& context,
    const semantic::vhdl::Unit& owner,
    const std::optional<OccurrenceId> object_owner)
{
    if (actual >= design_.signals_.size() || actual >= design_.signal_info_.size()) {
        return false;
    }
    const auto key = std::tuple { actual, range.left, range.right, range.descending };
    if (vhdl_port_check_of_.contains(key)) {
        return true;
    }
    const auto id = static_cast<SignalId>(design_.signals_.size());
    const auto& actual_info = design_.signal_info_[actual];
    SignalInfo info;
    info.id = id;
    info.name = path + ".$check";
    info.origin = support::GeneratedObjectOrigin::actual_adapter;
    info.width = actual_info.width;
    info.type_name = actual_info.type_name;
    info.vhdl_std_logic_resolved = actual_info.vhdl_std_logic_resolved;
    info.vhdl_standard_mark = actual_info.vhdl_standard_mark;
    info.source_domain = actual_info.source_domain;
    info.is_signed = actual_info.is_signed;
    info.nominal_type = actual_info.nominal_type;
    info.builtin_nominal = actual_info.builtin_nominal;
    info.hir_type = actual_info.hir_type;
    info.enumeration_literals = actual_info.enumeration_literals;
    // The range the conversion checks.
    if (actual_info.source_domain != frontend::ValueDomain::Integer) {
        info.enumeration_range
            = frontend::EnumerationRange { range.left, range.right, range.descending };
    }
    if (actual_info.source_domain != frontend::ValueDomain::Logic9) {
        info.integer_range = range;
    }
    const auto& source = design_.signals_[actual];
    runtime::simir::Signal signal { info.name, source.initial_value,
        ResolutionKind::none, source.value_kind, std::nullopt,
        { StrengthRank::pull, StrengthRank::pull } };
    signal.vhdl_scalar_width = source.vhdl_scalar_width;
    ElaboratedDesign::record_owner(design_.signal_owners_,
        design_.signal_info_.size(), object_owner); // gate BE H5
    design_.signal_info_.push_back(std::move(info));
    design_.signals_.push_back(std::move(signal));
    vhdl_port_check_signals_.insert(id);
    if (!lower_compiled_vhdl_input_conversion(lowerer, actual_specialization,
            actual_expression, id, path, context, owner)) {
        return false;
    }
    vhdl_port_check_of_.emplace(key, id);
    return true;
}

bool HierarchyBuilder::lower_compiled_vhdl_input_conversion(
    Lowerer& lowerer,
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId actual,
    const SignalId destination,
    const std::string_view path,
    const std::optional<semantic::vhdl::SubtypeIndication>& context,
    const semantic::vhdl::Unit& owner)
{
    // A formal whose subtype has a resolution function of the design's own
    // (an inout one: only formals that drive their actual register it)
    // takes the actual's effective value through this program whatever the
    // actual; its own drivers resolve to its driving value, one source of
    // the actual (IEEE 1076-2019 14.7.3.2, 14.7.3.3).
    // A port check signal takes its actual's value through an identity
    // program that checks the boundary's range.
    if ((!vhdl_conversion_actual(specialization, actual)
            && !vhdl_function_resolvers_.contains(destination)
            && !vhdl_port_check_signals_.contains(destination))
        || destination >= design_.signals_.size()
        || design_.signals_[destination].vhdl_resolver) {
        return false;
    }
    auto program = lowerer.lower_hir_vhdl_conversion_program(
        actual, destination, path, context);
    if (!program) {
        return false;
    }
    auto& process = program->program.process;
    process.language_standard = owner.standard;
    process.compatibility_profile = owner.compatibility_profile;
    canonicalize_process_operations(process);
    const auto process_id = process.id;
    design_.append_process_record(std::move(process), lowerer.occurrence());
    VhdlSignalResolver resolver {
        process_id, program->program.input, program->program.output, { } };
    resolver.sources = std::move(program->sources);
    design_.signals_[destination].vhdl_resolver = std::move(resolver);
    return true;
}

} // namespace fsim::elaboration

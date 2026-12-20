// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::support {

/// The named trace channels of the compiler phases (analysis, typing,
/// specialization, elaboration, lowering); docs/trace-channels.md lists
/// them. FSIM_TRACE=<name>[,<name>...]|all turns channels on and
/// FSIM_TRACE_FILE=<path> appends the records to a file instead of stderr.
/// A channel is a documented feature: it records the decision a phase takes
/// at one site (the candidates, the choice and its reason), never a
/// per-token or per-event loop, and never generated kernel code or a
/// simulation-runtime path.
///
/// To add a channel, add its enumerator here and its row to trace_channels
/// (the one table of names and descriptions), and document it.
enum class TraceChannel : std::uint8_t {
    vhdl_lookup,
    vhdl_overload,
    vhdl_typing,
    vhdl_box_default,
    specialization,
    elab_binding,
    hir_parameter_units,
    hir_frames,
    hir_vhdl_shape,
    artifact_bytes,
    design_ir,
    elab_templates,
    elab_dpi_type,
    sv_coverage,
    sva,
    kernel_plan,
    sv_lookup,
    sv_names,
    sv_class_scope,
    sv_class_spec,
    sv_constant,
    elab_parameters,
    hir_lower_failures,
    hir_sv_value_path,
    hir_sv_signed,
    vhdl_operator_undecided,
    sv_constraint_binding,
    hir_hierarchical,
};

struct TraceChannelInfo {
    TraceChannel channel;
    std::string_view name;
    std::string_view description;
};

/// Every channel, in enumerator order: its FSIM_TRACE name and a one-line
/// description.
inline constexpr std::array trace_channels {
    TraceChannelInfo { TraceChannel::vhdl_lookup, "vhdl-lookup",
        "analysis: what each ordinary VHDL name resolves to by visibility "
        "(12.3, 12.4)" },
    TraceChannelInfo { TraceChannel::vhdl_overload, "vhdl-overload",
        "typing: the interpretation overload resolution chooses among "
        "several (12.5)" },
    TraceChannelInfo { TraceChannel::vhdl_typing, "vhdl-typing",
        "typing: complete contexts left untyped, ?? conversions and "
        "typing errors (9.2.9, 12.5)" },
    TraceChannelInfo { TraceChannel::vhdl_box_default, "vhdl-box-default",
        "analysis: the actual of a formal generic subprogram left to its "
        "default (6.5.6.2) and the entity an fsim::bind target names" },
    TraceChannelInfo { TraceChannel::specialization, "specialization",
        "specialization: design-unit specializations created, derived "
        "parameter specializations (with_parameter_bindings), record "
        "element reads of generics and refused 'SUBTYPE generic type "
        "actuals" },
    TraceChannelInfo { TraceChannel::elab_binding, "elab-binding",
        "elaboration: the unit an instance binds to and why (project "
        "binding, linked target or library search)" },
    TraceChannelInfo { TraceChannel::hir_parameter_units, "hir-parameter-units",
        "lowering: derived parameter units (derive, memo, refuse, budget, "
        "native exemption) and calls lowered generically past the budget" },
    TraceChannelInfo { TraceChannel::hir_frames, "hir-frames",
        "lowering: callable frames, new or reused, with their unit and key" },
    TraceChannelInfo { TraceChannel::hir_vhdl_shape, "hir-vhdl-shape",
        "lowering: how the prefix of a VHDL selected name (record element "
        "or access value) resolved: its subtype, array selection and target" },
    TraceChannelInfo { TraceChannel::artifact_bytes, "artifact-bytes",
        "artifact: byte accounting of the process-table codec sections" },
    TraceChannelInfo { TraceChannel::design_ir, "design-ir",
        "artifact: why the design IR projection of the runtime design was "
        "rejected" },
    TraceChannelInfo { TraceChannel::elab_templates, "elab-templates",
        "elaboration: why a cached concurrent-statement or iteration "
        "template was rejected or a statement is not iteration-invariant" },
    TraceChannelInfo { TraceChannel::elab_dpi_type, "elab-dpi-type",
        "elaboration: each DPI argument type reference mapped to a C type" },
    TraceChannelInfo { TraceChannel::sv_coverage, "sv-coverage",
        "frontend: covergroup instance and variable resolution" },
    TraceChannelInfo { TraceChannel::sva, "sva",
        "frontend: SVA directives rewritten to monitors (plan) or left to "
        "the earlier evaluator (reason)" },
    TraceChannelInfo { TraceChannel::kernel_plan, "kernel-plan",
        "kernel planning: collapse census, return-target pruning and member "
        "specialization results" },
    TraceChannelInfo { TraceChannel::sv_lookup, "sv-lookup",
        "after analysis: a retained SystemVerilog name a reader found no "
        "stored result for (K3: never looked up again), with the reader "
        "and the reason; also unstored qualifiers (X::t), linker type-slot "
        "anchors and expressions with no retained name" },
    TraceChannelInfo { TraceChannel::sv_names, "sv-names",
        "analysis: census of the SystemVerilog names the analysis binder "
        "resolves, one record per pass, by name form and outcome" },
    TraceChannelInfo { TraceChannel::sv_class_scope, "sv-class-scope",
        "after analysis: a typedef selected through a class scope (X::t, "
        "8.25.1) resolved in the unit the class's actuals derive, and the "
        "members of a structure or union so typed, read in that unit" },
    TraceChannelInfo { TraceChannel::sv_class_spec, "sv-class-spec",
        "specialization: the class specializations derived from the compiled "
        "HIR, their declarations and errors (8.25)" },
    TraceChannelInfo { TraceChannel::sv_constant, "sv-constant",
        "elaboration: the SystemVerilog constant evaluator (steps, typed "
        "pattern casts, constant-function program compilation)" },
    TraceChannelInfo { TraceChannel::elab_parameters, "elab-parameters",
        "elaboration: the SystemVerilog parameter value of each instance "
        "binding and its evaluation errors (23.10)" },
    TraceChannelInfo { TraceChannel::hir_lower_failures, "hir-lower-failures",
        "lowering: why a HIR construct was rejected and left unlowered" },
    TraceChannelInfo { TraceChannel::hir_sv_value_path, "hir-sv-value-path",
        "lowering: SystemVerilog structured value paths rejected, their "
        "leaf shapes and copy-out refusals (7.2, 7.4)" },
    TraceChannelInfo { TraceChannel::hir_sv_signed, "hir-sv-signed",
        "lowering: the receiver type a SystemVerilog array reduction's "
        "signedness is read from (7.12.3, 11.8.1)" },
    TraceChannelInfo { TraceChannel::vhdl_operator_undecided,
        "vhdl-operator-undecided",
        "typing census: each VHDL operator node typing leaves with neither "
        "a predefined operation nor a declared function (12.5), with the "
        "operator and the reason" },
    TraceChannelInfo { TraceChannel::sv_constraint_binding,
        "sv-constraint-binding",
        "specialization: each class constraint name bound in each "
        "specialization deriving its class (18.5), and each binding that "
        "differs from the one the compiled HIR held" },
    TraceChannelInfo { TraceChannel::hir_hierarchical, "hir-hierarchical",
        "lowering: each hierarchical name only the path-text walk resolves, "
        "not the occurrence walk (gate BE H3, IEEE 1800-2023 23.8)" },
};

static_assert(trace_channels.size() < 64U);
static_assert([] {
    for (std::size_t index { }; index < trace_channels.size(); ++index) {
        if (static_cast<std::size_t>(trace_channels[index].channel) != index) {
            return false;
        }
    }
    return true;
}());

/// The source position a record names; an empty path names none.
struct TraceLocation {
    std::string_view path;
    std::uint64_t line { };
    std::uint64_t column { };
};

/// An FSIM_TRACE value parsed: the channel mask and the names that are no
/// channel (in written order).
struct TraceSelection {
    std::uint64_t mask { };
    std::vector<std::string> unknown;
};

/// Parses an FSIM_TRACE value: comma-separated channel names, `all` for
/// every channel; blanks around a name and empty items are ignored.
[[nodiscard]] TraceSelection parse_trace_selection(std::string_view text);

/// The warning an FSIM_TRACE value with unknown names prints (one line,
/// listing the valid names); empty when every name is known.
[[nodiscard]] std::string trace_selection_warning(
    const TraceSelection& selection);

[[nodiscard]] std::string_view trace_channel_name(TraceChannel channel) noexcept;

namespace trace_detail {

/// Set while FSIM_TRACE has not been read yet.
inline constexpr std::uint64_t unconfigured = std::uint64_t { 1 } << 63U;

/// The process's channel mask. Constant-initialized: no guard, no call.
/// Each module keeps its own copy where inline variables are not shared
/// (Windows DLLs); every copy reads the one configured_mask().
inline constinit std::atomic<std::uint64_t> mask { unconfigured };

/// Reads FSIM_TRACE once per process (warning once on unknown names) and
/// gives the mask.
[[nodiscard]] std::uint64_t configured_mask() noexcept;

[[nodiscard]] inline std::uint64_t bit(const TraceChannel channel) noexcept
{
    return std::uint64_t { 1 } << static_cast<unsigned>(channel);
}

} // namespace trace_detail

/// Whether `channel` is on: one relaxed load and one bit test while no
/// channel is on (the first call reads FSIM_TRACE).
[[nodiscard]] inline bool trace_enabled(const TraceChannel channel) noexcept
{
    auto mask = trace_detail::mask.load(std::memory_order_relaxed);
    if ((mask & (trace_detail::bit(channel) | trace_detail::unconfigured))
        == 0U) [[likely]] {
        return false;
    }
    if ((mask & trace_detail::unconfigured) != 0U) {
        mask = trace_detail::configured_mask();
        trace_detail::mask.store(mask, std::memory_order_relaxed);
    }
    return (mask & trace_detail::bit(channel)) != 0U;
}

/// Writes one record, `fsim-trace <channel> <path>:<line>:<column>: <message>`
/// (no location part for an empty path), as one line written whole, to
/// FSIM_TRACE_FILE (appended) or stderr. A newline in `message` becomes a
/// blank. A channel that is off writes nothing; a caller asks
/// trace_enabled(channel) first so that it does not build the message.
void trace(TraceChannel channel, const TraceLocation& location,
    std::string_view message);
void trace(TraceChannel channel, std::string_view message);

} // namespace fsim::support

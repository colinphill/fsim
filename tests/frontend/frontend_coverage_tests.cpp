// SPDX-License-Identifier: Apache-2.0
#include "frontend_test_support.hpp"
#include "fsim/frontend/class_resolution.hpp"
#include "fsim/frontend/coverage_execution.hpp"
#include "fsim/frontend/coverage_observation.hpp"
#include "fsim/frontend/coverage_options.hpp"
#include "fsim/frontend/coverage_percentage.hpp"
#include "fsim/frontend/coverage_report.hpp"
#include "fsim/frontend/coverage_resolution.hpp"
#include "fsim/frontend/coverage_sampling.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/preprocessor.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/token.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace fsim::tests::frontend {

namespace {

    void require(const bool condition, const std::string_view message)
    {
        if (!condition) {
            throw std::runtime_error(std::string { message });
        }
    }

} // namespace

void test_systemverilog_coverage_resources_and_persistence(
    const fsim::frontend::SystemVerilogCovergroupDeclaration& explicit_group,
    const std::vector<fsim::frontend::SystemVerilogCovergroupSampleInput>&
        execution_input);

void test_systemverilog_covergroup_declarations()
{
    using namespace fsim::frontend;

    auto parsed = parse_text(
        "covergroups.sv",
        R"(
package coverage_pkg;
  covergroup package_group (int seed) @(posedge seed);
    seed_point: coverpoint seed;
  endgroup : package_group
endpackage : coverage_pkg

interface coverage_if;
  logic clock;
  covergroup interface_group @(posedge clock);
    clock_point: coverpoint clock;
  endgroup
endinterface : coverage_if

program coverage_program;
  covergroup program_group;
  endgroup : program_group
endprogram : coverage_program

module coverage_top;
  logic clock;
  covergroup unit_group @(posedge clock);
    clock_point: coverpoint clock {
      bins values[] = {0, 1};
    }
  endgroup : unit_group

  class Monitor;
    covergroup class_group;
      sample_point: coverpoint sample;
    endgroup : class_group
    int sample;
    task record;
      class_group.sample();
    endtask
  endclass : Monitor
endmodule : coverage_top
)",
        Language::SystemVerilog2017);
    require(parsed.ok(), "raw covergroup ownership source must parse");

    const auto unit_for = [&](const std::string_view name) {
        return std::ranges::find(
            parsed.design.units,
            name,
            &DesignUnit::name);
    };
    const auto package = unit_for("coverage_pkg");
    const auto interface = unit_for("coverage_if");
    const auto program = unit_for("coverage_program");
    const auto module = unit_for("coverage_top");
    require(
        package != parsed.design.units.end()
            && interface != parsed.design.units.end()
            && program != parsed.design.units.end()
            && module != parsed.design.units.end(),
        "package, interface, program, and module owners are retained");
    require(
        package->systemverilog_covergroups.size() == 1
            && interface->systemverilog_covergroups.size() == 1
            && program->systemverilog_covergroups.size() == 1
            && module->systemverilog_covergroups.size() == 1,
        "each design unit owns its covergroup declaration");

    const auto& package_group = package->systemverilog_covergroups.front();
    require(
        package_group.owner_kind
                == SystemVerilogCovergroupOwnerKind::DesignUnit
            && package_group.name == "package_group"
            && package_group.name_token
            && package_group.end_name == package_group.name
            && package_group.end_name_token
            && !package_group.name_span.empty()
            && !package_group.header_span.empty()
            && !package_group.body_span.empty()
            && !package_group.span.empty(),
        "design-unit covergroup name, end name, spans, and owner are exact");
    require(
        std::ranges::any_of(
            package_group.header_tokens,
            [](const Token& token) { return token.text == "posedge"; })
            && std::ranges::any_of(
                package_group.body_tokens,
                [](const Token& token) {
                    return token.text == "coverpoint";
                }),
        "header and body tokens are independently owned");
    require(
        package_group.formals.size() == 1
            && package_group.formals.front().name == "seed"
            && package_group.formals.front().name_token
            && package_group.formals.front().type_tokens.size() == 1
            && package_group.formals.front().type_tokens.front().text == "int"
            && package_group.sampling
            && package_group.sampling->kind
                == SystemVerilogCovergroupSamplingKind::Event
            && std::ranges::any_of(
                package_group.sampling->tokens,
                [](const Token& token) { return token.text == "posedge"; })
            && !package_group.formals.front().span.empty()
            && !package_group.sampling->span.empty(),
        "constructor formals and event sampling own exact structured source");

    require(
        module->systemverilog_classes.size() == 1
            && module->systemverilog_classes.front().covergroups.size() == 1,
        "a class independently owns its covergroup declaration");
    const auto& class_group = module->systemverilog_classes.front().covergroups.front();
    require(
        class_group.owner_kind == SystemVerilogCovergroupOwnerKind::Class
            && class_group.name == "class_group"
            && class_group.end_name == class_group.name
            && !class_group.body_span.empty(),
        "class covergroup ownership and source identity are exact");

    auto preprocessed = preprocess_verilog(
        SourceText {
            "coverage-macro.sv",
            R"(`define COVERAGE_NAME macro_group
module macro_owner;
  covergroup `COVERAGE_NAME;
    point: coverpoint value;
  endgroup : `COVERAGE_NAME
  int value;
endmodule
)" },
        Language::SystemVerilog2017);
    auto macro_parsed = parse_verilog(
        std::move(preprocessed.lexed), true);
    require(
        macro_parsed.ok()
            && macro_parsed.design.units.size() == 1
            && macro_parsed.design.units.front()
                    .systemverilog_covergroups.size()
                == 1,
        "macro-expanded covergroup names parse once");
    const auto& macro_group = macro_parsed.design.units.front()
                                  .systemverilog_covergroups.front();
    require(
        macro_group.name_token && macro_group.end_name_token
            && !macro_group.name_token->expansion_stack.empty()
            && !macro_group.end_name_token->expansion_stack.empty(),
        "name tokens retain macro definition and invocation ancestry");

    auto structured = parse_text(
        "covergroup-structure.sv",
        R"(module structured_owner;
  covergroup profiled_group (
    input int seed = 3,
    ref logic [3:0] sample_value
  ) with function sample (
    input logic [7:0] payload,
    const ref int lane
  );
    option.weight = seed;
    type_option.merge_instances = 1;
    payload_point: coverpoint payload iff (lane > 0) {
      option.at_least = 2;
      bins values[] = {[0:15]};
    }
    coverpoint sample_value;
    payload_lane: cross payload_point, sample_value iff (seed != 0) {
      bins selected = binsof(payload_point) intersect {[1:7]};
    }
  endgroup : profiled_group
endmodule
)",
        Language::SystemVerilog2017);
    require(
        structured.ok()
            && structured.design.units.size() == 1
            && structured.design.units.front()
                    .systemverilog_covergroups.size()
                == 1,
        "structured covergroup profile source must parse");
    const auto& profiled = structured.design.units.front()
                               .systemverilog_covergroups.front();
    require(
        profiled.formals.size() == 2
            && profiled.formals[0].direction == PortDirection::Input
            && profiled.formals[0].name == "seed"
            && profiled.formals[0].default_tokens.size() == 1
            && profiled.formals[0].default_tokens.front().text == "3"
            && profiled.formals[1].direction == PortDirection::Ref
            && profiled.formals[1].name == "sample_value"
            && profiled.sampling
            && profiled.sampling->kind
                == SystemVerilogCovergroupSamplingKind::WithFunctionSample
            && profiled.sampling->formals.size() == 2
            && profiled.sampling->formals[0].name == "payload"
            && profiled.sampling->formals[0].direction
                == PortDirection::Input
            && profiled.sampling->formals[1].name == "lane"
            && profiled.sampling->formals[1].direction
                == PortDirection::Ref
            && profiled.sampling->formals[1].const_ref
            && !profiled.sampling->formals[1].name_span.empty(),
        "constructor and with-function sample profiles retain exact formals");
    require(
        profiled.option_assignments.size() == 2
            && profiled.option_assignments[0].scope
                == SystemVerilogCovergroupOptionScope::Instance
            && profiled.option_assignments[0].name == "weight"
            && profiled.option_assignments[0].name_token
            && profiled.option_assignments[0].value_tokens.size() == 1
            && profiled.option_assignments[0].value_tokens.front().text == "seed"
            && profiled.option_assignments[1].scope
                == SystemVerilogCovergroupOptionScope::Type
            && profiled.option_assignments[1].name == "merge_instances"
            && profiled.option_assignments[1].value_tokens.front().text == "1"
            && profiled.option_assignments[1].span.source_name
                == "covergroup-structure.sv",
        "only declaration-scope instance/type options are retained in order");
    require(
        profiled.coverage_declarations.size() == 3
            && profiled.coverage_declarations[0].kind
                == SystemVerilogCoverageDeclarationKind::Coverpoint
            && profiled.coverage_declarations[0].explicit_name
            && profiled.coverage_declarations[0].name == "payload_point"
            && profiled.coverage_declarations[0].name_token
            && profiled.coverage_declarations[0].declaration_index == 0
            && profiled.coverage_declarations[0].expression_tokens.size() == 1
            && profiled.coverage_declarations[0]
                    .expression_tokens.front()
                    .text
                == "payload"
            && profiled.coverage_declarations[0].iff_tokens.size() == 3
            && profiled.coverage_declarations[0].iff_tokens.front().text == "lane"
            && std::ranges::any_of(
                profiled.coverage_declarations[0].body_tokens,
                [](const Token& token) { return token.text == "bins"; })
            && profiled.coverage_declarations[0].span.source_name
                == "covergroup-structure.sv",
        "an explicit coverpoint owns expression, iff, body, order, and source");
    require(
        profiled.coverage_declarations[1].kind
                == SystemVerilogCoverageDeclarationKind::Coverpoint
            && !profiled.coverage_declarations[1].explicit_name
            && profiled.coverage_declarations[1].name == "$coverpoint$1"
            && !profiled.coverage_declarations[1].name_token
            && profiled.coverage_declarations[1].declaration_index == 1
            && profiled.coverage_declarations[1].expression_tokens.front().text
                == "sample_value"
            && profiled.coverage_declarations[2].kind
                == SystemVerilogCoverageDeclarationKind::Cross
            && profiled.coverage_declarations[2].name == "payload_lane"
            && profiled.coverage_declarations[2].declaration_index == 2
            && profiled.coverage_declarations[2].cross_operands.size() == 2
            && profiled.coverage_declarations[2].cross_operands[0].name
                == "payload_point"
            && profiled.coverage_declarations[2].cross_operands[1].name
                == "sample_value"
            && profiled.coverage_declarations[2].iff_tokens.front().text == "seed"
            && !profiled.coverage_declarations[2].body_span.empty(),
        "synthesized coverpoint and explicit cross identities preserve order");

    std::vector<Diagnostic> resolution_diagnostics;
    require(
        resolve_systemverilog_covergroups(
            structured.design, resolution_diagnostics)
            && resolution_diagnostics.empty(),
        "structured coverage names resolve without diagnostics");
    const auto& resolved_profiled = structured.design.units.front()
                                        .systemverilog_covergroups.front();
    require(
        resolved_profiled.owner_identity == "work.structured_owner"
            && resolved_profiled.canonical_identity
                == "work.structured_owner::profiled_group"
            && resolved_profiled.specialization_identity.starts_with(
                resolved_profiled.canonical_identity)
            && resolved_profiled.runtime_identity_prefix
                == resolved_profiled.canonical_identity + "@"
            && resolved_profiled.coverage_declarations[0].references.size() == 2
            && resolved_profiled.coverage_declarations[0].references[0].kind
                == SystemVerilogCoverageReferenceKind::SampleFormal
            && resolved_profiled.coverage_declarations[0].references[1].kind
                == SystemVerilogCoverageReferenceKind::SampleFormal
            && resolved_profiled.coverage_declarations[2]
                    .cross_operands[0]
                    .resolved_declaration_index
                == 0
            && resolved_profiled.coverage_declarations[2]
                .cross_operands[1]
                .implicit_coverpoint,
        "canonical identities and formal/cross references resolve exactly");

    auto resolved_instances = parse_text(
        "covergroup-resolution.sv",
        R"(package coverage_types;
  covergroup packet_group (int seed = 1)
      with function sample (input int value);
    option.weight = seed;
    value_point: coverpoint value iff (seed > 0);
    value_seed: cross value_point, seed;
  endgroup : packet_group
endpackage

module coverage_user;
  coverage_types::packet_group monitor = new(7);
  initial begin
    monitor.stop();
    monitor.start();
    monitor.sample(3);
  end
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> class_diagnostics;
    const auto classes_resolved = resolve_systemverilog_classes(
        resolved_instances.design, class_diagnostics);
    std::vector<Diagnostic> instance_diagnostics;
    const auto instances_resolved = resolve_systemverilog_covergroups(
        resolved_instances.design, instance_diagnostics);
    std::string instance_failure_codes;
    for (const auto& diagnostic : resolved_instances.diagnostics) {
        instance_failure_codes += " parse:" + diagnostic.code;
    }
    for (const auto& diagnostic : instance_diagnostics) {
        instance_failure_codes += " resolve:" + diagnostic.code;
    }
    require(
        resolved_instances.ok()
            && classes_resolved
            && class_diagnostics.empty()
            && instances_resolved
            && instance_diagnostics.empty(),
        "package-qualified covergroup instances and sample calls resolve"
            + instance_failure_codes);
    const auto& resolved_type = resolved_instances.design.units[0].systemverilog_covergroups.front();
    require(
        resolved_type.canonical_identity
                == "work.coverage_types::packet_group"
            && resolved_type.coverage_declarations[0].references.size() == 2
            && resolved_type.coverage_declarations[0].references[0].kind
                == SystemVerilogCoverageReferenceKind::SampleFormal
            && resolved_type.coverage_declarations[0].references[1].kind
                == SystemVerilogCoverageReferenceKind::ConstructorFormal
            && resolved_type.coverage_declarations[1]
                    .cross_operands[0]
                    .resolved_declaration_index
                == 0
            && resolved_type.coverage_declarations[1]
                .cross_operands[1]
                .implicit_coverpoint,
        "package type, sample/constructor formals, and cross operands resolve");
    require(
        resolved_instances.design.systemverilog_covergroup_instances.size() == 1
            && resolved_instances.design
                    .systemverilog_covergroup_instance_syntax.size()
                == 1
            && resolved_instances.design.systemverilog_covergroup_instances[0]
                    .name
                == "monitor"
            && resolved_instances.design.systemverilog_covergroup_instances[0]
                    .declaration_identity
                == resolved_type.canonical_identity
            && resolved_instances.design
                    .systemverilog_covergroup_instance_syntax[0]
                    .constructor_actuals.size()
                == 1
            && resolved_instances.design.systemverilog_covergroup_instances[0]
                    .initial_option_state.size()
                == 1
            && resolved_instances.design.systemverilog_covergroup_instances[0]
                    .initial_option_state[0]
                    .name
                == "weight"
            && resolved_instances.design.systemverilog_covergroup_instances[0]
                    .runtime_identity.find("monitor@")
                != std::string::npos
            && resolved_instances.design
                    .systemverilog_covergroup_instance_syntax[0]
                    .sample_calls.size()
                == 1
            && resolved_instances.design
                    .systemverilog_covergroup_instance_syntax[0]
                    .sample_calls[0]
                    .actuals.size()
                == 1,
        "constructor/sample actuals and runtime instance identity are exact");
    const auto& resolved_process
        = resolved_instances.design.units[1].processes.front();
    const auto& sample_function
        = resolved_instances.design.units[1].functions.back();
    require(
        resolved_process.statements.size() == 3
            && resolved_process.statements[0].task_marker
                == fsim::support::ExpressionMarker::sv_coverage_control_stop
            && resolved_process.statements[1].task_marker
                == fsim::support::ExpressionMarker::sv_coverage_control_start
            && resolved_process.statements[2].task_name == sample_function.name
            && sample_function.statements.size() == 1
            && sample_function.statements[0].task_marker
                == fsim::support::ExpressionMarker::
                    sv_coverage_sample_procedural
            && resolved_process.statements[0].task_arguments.empty()
            && resolved_process.statements[1].task_arguments.empty(),
        "covergroup start/stop calls resolve to the stable runtime instance");

    std::vector<Diagnostic> class_resolution_diagnostics;
    require(
        resolve_systemverilog_covergroups(
            parsed.design, class_resolution_diagnostics)
            && class_resolution_diagnostics.empty()
            && std::ranges::any_of(
                parsed.design.systemverilog_covergroup_instances,
                [&](const SystemVerilogCovergroupInstance& instance) {
                    return instance.class_member_template
                        && instance.name == "class_group"
                        && instance.runtime_identity.ends_with("<object>")
                        && std::ranges::any_of(
                            parsed.design
                                .systemverilog_covergroup_instance_syntax,
                            [&](const SystemVerilogCovergroupInstanceSyntax&
                                    syntax) {
                                return syntax.runtime_identity
                                        == instance.runtime_identity
                                    && syntax.sample_calls.size() == 1;
                            });
                }),
        "class-owned covergroups retain deterministic per-object templates "
        "and method sample calls");

    auto scalar_bins = parse_text(
        "covergroup-bins.sv",
        R"(module bin_owner;
  covergroup bin_group with function sample (input int value);
    value_point: coverpoint value {
      bins low = {1, -2};
      ignore_bins skipped = {3};
      illegal_bins forbidden = {4};
      bins other = default;
    }
    coverpoint value;
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> bin_resolution_diagnostics;
    require(
        scalar_bins.ok()
            && resolve_systemverilog_covergroups(
                scalar_bins.design, bin_resolution_diagnostics)
            && bin_resolution_diagnostics.empty(),
        "scalar and automatic bin source resolves");
    const auto& bin_group = scalar_bins.design.units.front()
                                .systemverilog_covergroups.front();
    const auto& value_point = bin_group.coverage_declarations[0];
    const auto& automatic_point = bin_group.coverage_declarations[1];
    require(
        value_point.bins.size() == 4
            && value_point.bins[0].name == "low"
            && value_point.bins[0].values.size() == 2
            && value_point.bins[0].values[1].exact_value == -2
            && value_point.bins[1].kind
                == SystemVerilogCoverageBinKind::Ignore
            && value_point.bins[2].kind
                == SystemVerilogCoverageBinKind::Illegal
            && value_point.bins[3].selection
                == SystemVerilogCoverageBinSelection::Default
            && automatic_point.bins.size() == 1
            && automatic_point.bins.front().selection
                == SystemVerilogCoverageBinSelection::Automatic,
        "explicit, ignored, illegal, default, and automatic bins own source order");

    SystemVerilogCovergroupInstance bin_instance;
    bin_instance.declaration_identity = bin_group.canonical_identity;
    std::vector<Diagnostic> sample_diagnostics;
    const auto low_first = sample_systemverilog_coverpoint(
        bin_instance, bin_group, 0U, 1, sample_diagnostics);
    const auto low_second = sample_systemverilog_coverpoint(
        bin_instance, bin_group, 0U, 1, sample_diagnostics);
    const auto ignored = sample_systemverilog_coverpoint(
        bin_instance, bin_group, 0U, 3, sample_diagnostics);
    const auto illegal = sample_systemverilog_coverpoint(
        bin_instance, bin_group, 0U, 4, sample_diagnostics);
    const auto fallback = sample_systemverilog_coverpoint(
        bin_instance, bin_group, 0U, 9, sample_diagnostics);
    // The automatic coverpoint samples the `int` formal (32-bit signed):
    // 64 automatic bins of 2^26 values (IEEE 1800-2023 19.5.3), so 7 is in
    // [0:67108863] with 67108863, and 67108864 starts the next bin (checked
    // on xsim 2025.2.1: 1/64 then 2/64 coverage).
    const auto int_sample = [](const std::int64_t value) {
        return SystemVerilogCoverageSampleValue { value, 0U, 32U, { }, { }, true };
    };
    const auto automatic = sample_systemverilog_coverpoint(
        bin_instance, bin_group, 1U, int_sample(7), sample_diagnostics);
    const auto same_bucket = sample_systemverilog_coverpoint(
        bin_instance, bin_group, 1U, int_sample(67108863), sample_diagnostics);
    const auto next_bucket = sample_systemverilog_coverpoint(
        bin_instance, bin_group, 1U, int_sample(67108864), sample_diagnostics);
    require(
        low_first.hit_bin_identities.size() == 1
            && low_second.hit_bin_identities == low_first.hit_bin_identities
            && ignored.ignored && ignored.hit_bin_identities.empty()
            && illegal.illegal && illegal.hit_bin_identities.size() == 1
            && fallback.hit_bin_identities.size() == 1
            && automatic.hit_bin_identities.size() == 1
            && automatic.automatic_bins_created
            && automatic.hit_bin_identities.front().ends_with("$auto[0:67108863]")
            && same_bucket.hit_bin_identities == automatic.hit_bin_identities
            && !same_bucket.automatic_bins_created
            && next_bucket.hit_bin_identities.size() == 1
            && next_bucket.hit_bin_identities.front().ends_with(
                "$auto[67108864:134217727]")
            // low, forbidden and other, then the 64 automatic bins.
            && bin_instance.bin_hits.size() == 3U + 64U
            && bin_instance.bin_hits[0].hit_count == 2
            && bin_instance.illegal_bin_reports.size() == 1
            && sample_diagnostics.size() == 1
            && sample_diagnostics.front().code == "FSIM-SV-COV-001",
        "sampling updates exact hit state and reports illegal bins deterministically");

    auto expanded_bins = parse_text(
        "covergroup-expanded-bins.sv",
        R"(module expanded_bin_owner;
  covergroup expanded_group with function sample (input int value);
    value_point: coverpoint value {
      bins window = {[2:4], 8'hff, 4'shF};
      wildcard bins pattern = {4'b1?0?};
      bins lanes[] = {[5:8]} with (item % 2 == 1);
      bins groups[2] = {10, 11, 18, 19};
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> expanded_resolution_diagnostics;
    require(
        expanded_bins.ok()
            && resolve_systemverilog_covergroups(
                expanded_bins.design, expanded_resolution_diagnostics)
            && expanded_resolution_diagnostics.empty(),
        "ranged, wildcard, typed, and arrayed bin source resolves");
    const auto& expanded_group = expanded_bins.design.units.front()
                                     .systemverilog_covergroups.front();
    const auto& expanded_point = expanded_group.coverage_declarations.front();
    require(
        expanded_point.bins.size() == 6
            && expanded_point.bins[0].name == "window"
            && expanded_point.bins[0].values.size() == 3
            && expanded_point.bins[0].values[0].range_left == 2
            && expanded_point.bins[0].values[0].range_right == 4
            && expanded_point.bins[0].values[1].exact_value == 255
            && expanded_point.bins[0].values[2].exact_value == -1
            && expanded_point.bins[1].name == "pattern"
            && expanded_point.bins[1].wildcard
            && expanded_point.bins[1].values[0].wildcard_mask == 0xaU
            && expanded_point.bins[1].values[0].wildcard_value == 0x8U
            && expanded_point.bins[2].name == "lanes[0]"
            && expanded_point.bins[2].source_name == "lanes"
            && expanded_point.bins[2].array_index == 0
            && expanded_point.bins[2].values[0].exact_value == 5
            && expanded_point.bins[3].name == "lanes[1]"
            && expanded_point.bins[3].values[0].exact_value == 7
            && expanded_point.bins[4].name == "groups[0]"
            && expanded_point.bins[4].declared_array_size == 2
            && expanded_point.bins[4].values.size() == 2
            && expanded_point.bins[4].values[1].exact_value == 11
            && expanded_point.bins[5].name == "groups[1]"
            && expanded_point.bins[5].values.size() == 2
            && expanded_point.bins[5].values[1].exact_value == 19,
        "bin expansion filters candidates before preserving order, grouping, and stable identities");

    SystemVerilogCovergroupInstance expanded_instance;
    expanded_instance.declaration_identity = expanded_group.canonical_identity;
    std::vector<Diagnostic> expanded_sample_diagnostics;
    const auto ranged = sample_systemverilog_coverpoint(
        expanded_instance, expanded_group, 0U, 3,
        expanded_sample_diagnostics);
    const auto typed = sample_systemverilog_coverpoint(
        expanded_instance, expanded_group, 0U, -1,
        expanded_sample_diagnostics);
    const auto wildcard = sample_systemverilog_coverpoint(
        expanded_instance, expanded_group, 0U, 9,
        expanded_sample_diagnostics);
    const auto unsized_array = sample_systemverilog_coverpoint(
        expanded_instance, expanded_group, 0U, 5,
        expanded_sample_diagnostics);
    const auto sized_array = sample_systemverilog_coverpoint(
        expanded_instance, expanded_group, 0U, 19,
        expanded_sample_diagnostics);
    const auto sampled_identity = [](const auto& sample) {
        return sample.hit_bin_identities.empty()
            ? std::string { "<none>" }
            : sample.hit_bin_identities.front();
    };
    require(
        sampled_identity(ranged).ends_with(".window")
            && sampled_identity(typed).ends_with(".window")
            && sampled_identity(wildcard).ends_with(".pattern")
            && sampled_identity(unsized_array).ends_with(".lanes[0]")
            && sampled_identity(sized_array).ends_with(".groups[1]")
            && expanded_instance.bin_hits.size() == 4
            && expanded_sample_diagnostics.empty(),
        "sampling matches ranges, wildcards, conversions, and expanded identities: "
            + sampled_identity(ranged) + ", " + sampled_identity(typed) + ", "
            + sampled_identity(wildcard) + ", "
            + sampled_identity(unsized_array) + ", "
            + sampled_identity(sized_array) + ", hits="
            + std::to_string(expanded_instance.bin_hits.size()));

    auto wide_bins = parse_text(
        "covergroup-wide-bins.sv",
        R"(module wide_bin_owner;
  covergroup wide_group with function sample (input logic [136:0] value);
    value_point: coverpoint value {
      bins exact = {137'h1_0000000000000000_0000000000000000_01};
      bins range = {[137'h1_0000000000000000_0000000000000000_10:
                     137'h1_0000000000000000_0000000000000000_12]};
      wildcard bins pattern = {
          137'h1_0000000000000000_0000000000000000_0?};
      bins narrow = {2};
      bins decimal = {137'd340282366920938463463374607431768211457};
      bins unsized_decimal = {340282366920938463463374607431768211458};
      bins unsized_negative = {-340282366920938463463374607431768211457};
      bins exact_x = {137'bx};
      bins exact_z = {137'bz};
    }
    automatic_point: coverpoint value;
    filtered_point: coverpoint value {
      bins divisible = {
          137'h1_0000000000000000_0000000000000000_02,
          137'h1_0000000000000000_0000000000000000_03,
          137'h1_0000000000000000_0000000000000000_11
      } with (item % 3 == 0);
    }
    wide_pair: cross value_point, filtered_point {
      bins exact_pair = binsof(value_point)
          intersect {137'h1_0000000000000000_0000000000000000_02}
          && binsof(filtered_point);
    }
    wide_equal: cross value_point, filtered_point {
      bins equal = wide_equal
          with (value_point == filtered_point) matches (1);
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> wide_resolution_diagnostics;
    const auto wide_resolved = resolve_systemverilog_covergroups(
        wide_bins.design, wide_resolution_diagnostics);
    std::string wide_failure_codes;
    for (const auto& diagnostic : wide_bins.diagnostics)
        wide_failure_codes += " parse:" + diagnostic.code;
    for (const auto& diagnostic : wide_resolution_diagnostics)
        wide_failure_codes += " resolve:" + diagnostic.code + ":"
            + diagnostic.message;
    require(
        wide_bins.ok()
            && wide_resolved
            && wide_resolution_diagnostics.empty(),
        "137-bit exact, range, and wildcard coverage bins resolve"
            + wide_failure_codes);
    const auto& wide_group = wide_bins.design.units.front()
                                 .systemverilog_covergroups.front();
    const auto& wide_point = wide_group.coverage_declarations.front();
    const auto wide_value = [](const std::uint8_t low) {
        std::string result(137U, '0');
        result.front() = '1';
        for (std::uint32_t bit = 0U; bit < 8U; ++bit) {
            result[result.size() - bit - 1U] = ((low >> bit) & 1U) != 0U ? '1' : '0';
        }
        return result;
    };
    require(
        wide_point.bins.size() == 9U
            && !wide_point.bins[0].values[0].exact_value
            && wide_point.bins[0].values[0].width == 137U
            && wide_point.bins[0].values[0].exact_bits == wide_value(0x01U)
            && !wide_point.bins[1].values[0].range_left
            && !wide_point.bins[1].values[0].range_right
            && wide_point.bins[1].values[0].range_left_bits
                == wide_value(0x10U)
            && wide_point.bins[1].values[0].range_right_bits
                == wide_value(0x12U)
            && wide_point.bins[2].values[0].wildcard
            && wide_point.bins[2].values[0].wildcard_value_bits
                == wide_value(0x00U)
            && wide_point.bins[2].values[0].wildcard_mask_bits.size() == 137U
            && wide_point.bins[2].values[0].wildcard_mask_bits.ends_with("0000")
            && wide_point.bins[4].values[0].exact_bits.size() == 137U
            && wide_point.bins[4].values[0].exact_bits[8] == '1'
            && wide_point.bins[4].values[0].exact_bits.back() == '1'
            && wide_point.bins[5].values[0].width == 130U
            && wide_point.bins[5].values[0].exact_bits.size() == 130U
            && wide_point.bins[5].values[0].exact_bits[1] == '1'
            && wide_point.bins[5].values[0].exact_bits.ends_with("10")
            && wide_point.bins[6].values[0].width == 130U
            && wide_point.bins[6].values[0].exact_bits.size() == 130U
            && wide_point.bins[6].values[0].exact_bits.starts_with("10")
            && wide_point.bins[6].values[0].exact_bits.ends_with("11")
            && wide_point.bins[7].values[0].exact_bits
                == std::string(137U, '1')
            && wide_point.bins[7].values[0].exact_unknown_bits
                == std::string(137U, '1')
            && wide_point.bins[8].values[0].exact_bits
                == std::string(137U, '0')
            && wide_point.bins[8].values[0].exact_unknown_bits
                == std::string(137U, '1'),
        "wide bin planes preserve every declared bit without scalar truncation");

    SystemVerilogCovergroupInstance wide_instance;
    wide_instance.declaration_identity = wide_group.canonical_identity;
    std::vector<Diagnostic> wide_sample_diagnostics;
    const std::string known_wide(137U, '0');
    const auto sample_wide = [&](const std::string& bits,
                                 const std::string& unknown = std::string { }) {
        return sample_systemverilog_coverpoint(
            wide_instance, wide_group, 0U,
            SystemVerilogCoverageSampleValue {
                0, 0U, 137U, bits,
                unknown.empty() ? known_wide : unknown, false },
            wide_sample_diagnostics);
    };
    const auto wide_exact = sample_wide(wide_value(0x01U));
    const auto wide_range = sample_wide(wide_value(0x11U));
    const auto wide_wildcard = sample_wide(wide_value(0x0aU));
    auto narrow_value = std::string(137U, '0');
    narrow_value[narrow_value.size() - 2U] = '1';
    const auto wide_narrow = sample_wide(narrow_value);
    auto decimal_value = std::string(137U, '0');
    decimal_value[8] = '1';
    decimal_value.back() = '1';
    const auto wide_decimal = sample_wide(decimal_value);
    auto unsized_decimal_value = decimal_value;
    unsized_decimal_value.back() = '0';
    unsized_decimal_value[unsized_decimal_value.size() - 2U] = '1';
    const auto wide_unsized_decimal = sample_wide(unsized_decimal_value);
    auto unsized_negative_value = std::string(137U, '1');
    unsized_negative_value[8] = '0';
    const auto wide_unsized_negative = sample_wide(unsized_negative_value);
    auto dontcare_unknown = known_wide;
    dontcare_unknown.back() = '1';
    const auto wide_wildcard_unknown = sample_wide(
        wide_value(0x0aU), dontcare_unknown);
    auto known_bit_unknown = known_wide;
    known_bit_unknown.front() = '1';
    const auto wide_rejected_unknown = sample_wide(
        wide_value(0x0aU), known_bit_unknown);
    const auto wide_x = sample_wide(
        std::string(137U, '1'), std::string(137U, '1'));
    const auto wide_z = sample_wide(
        std::string(137U, '0'), std::string(137U, '1'));
    require(
        sampled_identity(wide_exact).ends_with(".exact")
            && sampled_identity(wide_range).ends_with(".range")
            && sampled_identity(wide_wildcard).ends_with(".pattern")
            && sampled_identity(wide_narrow).ends_with(".narrow")
            && sampled_identity(wide_decimal).ends_with(".decimal")
            && sampled_identity(wide_unsized_decimal).ends_with(".unsized_decimal")
            && sampled_identity(wide_unsized_negative).ends_with(".unsized_negative")
            && sampled_identity(wide_wildcard_unknown).ends_with(".pattern")
            && wide_rejected_unknown.hit_bin_identities.empty()
            && sampled_identity(wide_x).ends_with(".exact_x")
            && sampled_identity(wide_z).ends_with(".exact_z")
            && wide_instance.bin_hits.size() == 9U
            && wide_sample_diagnostics.empty(),
        "137-bit coverage sampling matches exact, range, wildcard, and unknown planes");

    SystemVerilogCovergroupInstance wide_automatic_instance;
    wide_automatic_instance.declaration_identity = wide_group.canonical_identity;
    std::vector<Diagnostic> wide_automatic_diagnostics;
    auto wide_automatic_first_value = known_wide;
    wide_automatic_first_value.front() = '1';
    auto wide_automatic_second_value = known_wide;
    wide_automatic_second_value[1] = '1';
    const auto wide_automatic_first = sample_systemverilog_coverpoint(
        wide_automatic_instance, wide_group, 1U,
        SystemVerilogCoverageSampleValue {
            0, 0U, 137U, wide_automatic_first_value, known_wide, false },
        wide_automatic_diagnostics);
    const auto wide_automatic_second = sample_systemverilog_coverpoint(
        wide_automatic_instance, wide_group, 1U,
        SystemVerilogCoverageSampleValue {
            0, 0U, 137U, wide_automatic_second_value, known_wide, false },
        wide_automatic_diagnostics);
    auto wide_automatic_unknown = known_wide;
    wide_automatic_unknown.front() = '1';
    const auto wide_automatic_rejected = sample_systemverilog_coverpoint(
        wide_automatic_instance, wide_group, 1U,
        SystemVerilogCoverageSampleValue {
            0, 0U, 137U, known_wide, wide_automatic_unknown, false },
        wide_automatic_diagnostics);
    // 137-bit unsigned: 64 automatic bins of 2^131 values (IEEE 1800-2023
    // 19.5.3). 2^136 and 2^135 (equal low words) start bins 32 and 16, kept
    // as exact planes.
    const auto wide_automatic_bin = [&](const SystemVerilogCoverageSampleResult& result)
        -> const SystemVerilogCoverageBinHit* {
        if (result.hit_bin_identities.size() != 1U)
            return nullptr;
        const auto found = std::ranges::find(wide_automatic_instance.bin_hits,
            result.hit_bin_identities.front(), &SystemVerilogCoverageBinHit::identity);
        return found == wide_automatic_instance.bin_hits.end() ? nullptr : &*found;
    };
    const auto* const wide_first_bin = wide_automatic_bin(wide_automatic_first);
    const auto* const wide_second_bin = wide_automatic_bin(wide_automatic_second);
    require(
        wide_first_bin != nullptr && wide_second_bin != nullptr
            && wide_automatic_first.hit_bin_identities
                != wide_automatic_second.hit_bin_identities
            && wide_automatic_rejected.hit_bin_identities.empty()
            && wide_automatic_instance.bin_hits.size() == 64U
            && !wide_first_bin->automatic_value
            && wide_first_bin->automatic_value_bits == wide_automatic_first_value
            && wide_second_bin->automatic_value_bits == wide_automatic_second_value
            && wide_first_bin->hit_count == 1U && wide_second_bin->hit_count == 1U
            && wide_first_bin->automatic_width == 137U
            && wide_automatic_instance.previous_samples.size() == 1U
            && wide_automatic_instance.previous_samples[0].value_bits
                == known_wide
            && wide_automatic_instance.previous_samples[0].unknown_bits
                == wide_automatic_unknown
            && wide_automatic_diagnostics.empty(),
        "wide automatic bins and previous samples retain exact planes without "
        "low-word collisions");

    SystemVerilogCovergroupInstance filtered_instance;
    filtered_instance.declaration_identity = wide_group.canonical_identity;
    std::vector<Diagnostic> filtered_diagnostics;
    const auto filtered_hit = sample_systemverilog_coverpoint(
        filtered_instance, wide_group, 2U,
        SystemVerilogCoverageSampleValue {
            0, 0U, 137U, wide_value(0x02U), known_wide, false },
        filtered_diagnostics);
    const auto filtered_miss = sample_systemverilog_coverpoint(
        filtered_instance, wide_group, 2U,
        SystemVerilogCoverageSampleValue {
            0, 0U, 137U, wide_value(0x03U), known_wide, false },
        filtered_diagnostics);
    require(
        wide_group.coverage_declarations.size() == 5U
            && wide_group.coverage_declarations[2].bins.size() == 1U
            && wide_group.coverage_declarations[2]
                    .bins.front()
                    .with_tokens.size()
                == 5U
            && sampled_identity(filtered_hit).ends_with(".divisible")
            && filtered_miss.hit_bin_identities.empty()
            && filtered_instance.bin_hits.size() == 1U
            && filtered_diagnostics.empty(),
        "coverpoint with filters evaluate item modulo over all 137 sample bits");

    SystemVerilogCovergroupInstance wide_cross_instance;
    wide_cross_instance.declaration_identity = wide_group.canonical_identity;
    std::vector<Diagnostic> wide_cross_diagnostics;
    const auto wide_cross_sample = sample_systemverilog_covergroup(
        wide_cross_instance,
        wide_group,
        std::array {
            SystemVerilogCovergroupSampleInput {
                0U,
                { 0, 0U, 137U, wide_value(0x02U), known_wide, false } },
            SystemVerilogCovergroupSampleInput {
                2U,
                { 0, 0U, 137U, wide_value(0x02U), known_wide, false } } },
        wide_cross_diagnostics);
    require(
        wide_cross_sample.hit_cross_bin_identities.size() == 2U
            && std::ranges::any_of(
                wide_cross_sample.hit_cross_bin_identities,
                [](const std::string& identity) {
                    return identity.ends_with("wide_pair.exact_pair");
                })
            && std::ranges::any_of(
                wide_cross_sample.hit_cross_bin_identities,
                [](const std::string& identity) {
                    return identity.ends_with("wide_equal.equal");
                })
            && wide_cross_diagnostics.empty(),
        "cross intersect and wildcard domains compare all 137 sample bits without scalar truncation");

    const auto wide_cross_with_sample = sample_systemverilog_covergroup(
        wide_cross_instance,
        wide_group,
        std::array {
            SystemVerilogCovergroupSampleInput {
                0U,
                { 0, 0U, 137U, wide_value(0x11U), known_wide, false } },
            SystemVerilogCovergroupSampleInput {
                2U,
                { 0, 0U, 137U, wide_value(0x11U), known_wide, false } } },
        wide_cross_diagnostics);
    require(
        wide_cross_with_sample.hit_cross_bin_identities.size() == 2U
            && std::ranges::any_of(
                wide_cross_with_sample.hit_cross_bin_identities,
                [](const std::string& identity) {
                    return identity.ends_with("wide_equal.equal");
                })
            && std::ranges::any_of(
                wide_cross_with_sample.hit_cross_bin_identities,
                [](const std::string& identity) {
                    return identity.find("wide_pair<") != std::string::npos;
                })
            && wide_cross_diagnostics.empty(),
        "cross with cardinality compares arbitrary-width value tuples exactly");

    auto transition_bins = parse_text(
        "covergroup-transition-bins.sv",
        R"(module transition_bin_owner;
  covergroup transition_group with function sample (input int value);
    value_point: coverpoint value {
      bins simple = (1 => 2 => 3);
      bins consecutive = (4[*2] => 5);
      bins jumped = (6[->2] => 7);
      bins nonconsecutive = (8[=2] => 9);
      bins delayed = (10 ##[2:3] 11);
      bins paths[] = (12 => 13), (14 => 15);
      bins overlap_first = (20 => 21);
      bins overlap_second = (20 => 21);
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> transition_resolution_diagnostics;
    require(
        transition_bins.ok()
            && resolve_systemverilog_covergroups(
                transition_bins.design, transition_resolution_diagnostics)
            && transition_resolution_diagnostics.empty(),
        "transition sequence source resolves");
    const auto& transition_group = transition_bins.design.units.front()
                                       .systemverilog_covergroups.front();
    const auto& transition_point = transition_group.coverage_declarations.front();
    require(
        transition_point.bins.size() == 9
            && transition_point.bins[0].transitions.front().steps.size() == 3
            && transition_point.bins[1].transitions.front().steps[0].repetition.kind
                == SystemVerilogCoverageTransitionRepetitionKind::Consecutive
            && transition_point.bins[1].transitions.front().steps[0].repetition.minimum == 2
            && transition_point.bins[2].transitions.front().steps[0].repetition.kind
                == SystemVerilogCoverageTransitionRepetitionKind::Goto
            && transition_point.bins[3].transitions.front().steps[0].repetition.kind
                == SystemVerilogCoverageTransitionRepetitionKind::Nonconsecutive
            && transition_point.bins[4].transitions.front().delays[0].minimum == 2
            && transition_point.bins[4].transitions.front().delays[0].maximum == 3
            && transition_point.bins[5].name == "paths[0]"
            && transition_point.bins[5].transitions.size() == 1
            && transition_point.bins[6].name == "paths[1]"
            && transition_point.bins[6].array_index == 1,
        "transition ownership retains sequence, repetition, delay, and array identity");

    SystemVerilogCovergroupInstance transition_instance;
    transition_instance.declaration_identity = transition_group.canonical_identity;
    std::vector<Diagnostic> transition_sample_diagnostics;
    const auto sample_transition = [&](const std::int64_t value) {
        return sample_systemverilog_coverpoint(
            transition_instance, transition_group, 0U, value,
            transition_sample_diagnostics);
    };
    (void)sample_transition(1);
    (void)sample_transition(2);
    const auto simple_transition = sample_transition(3);
    (void)sample_transition(4);
    (void)sample_transition(4);
    const auto consecutive_transition = sample_transition(5);
    (void)sample_transition(6);
    (void)sample_transition(0);
    (void)sample_transition(6);
    const auto goto_transition = sample_transition(7);
    (void)sample_transition(8);
    (void)sample_transition(0);
    (void)sample_transition(8);
    (void)sample_transition(0);
    const auto nonconsecutive_transition = sample_transition(9);
    (void)sample_transition(10);
    (void)sample_transition(0);
    const auto ranged_delay_transition = sample_transition(11);
    (void)sample_transition(12);
    const auto first_array_transition = sample_transition(13);
    (void)sample_transition(14);
    const auto second_array_transition = sample_transition(15);
    (void)sample_transition(20);
    const auto overlap_transition = sample_transition(21);
    require(
        sampled_identity(simple_transition).ends_with(".simple")
            && sampled_identity(consecutive_transition)
                .ends_with(".consecutive")
            && sampled_identity(goto_transition).ends_with(".jumped")
            && sampled_identity(nonconsecutive_transition)
                .ends_with(".nonconsecutive")
            && sampled_identity(ranged_delay_transition).ends_with(".delayed")
            && sampled_identity(first_array_transition).ends_with(".paths[0]")
            && sampled_identity(second_array_transition).ends_with(".paths[1]")
            && sampled_identity(overlap_transition).ends_with(".overlap_first")
            && transition_instance.bin_hits.size() == 8
            && transition_sample_diagnostics.empty(),
        "transition sampling advances per-instance state with source-order overlap");

    auto guarded_bins = parse_text(
        "covergroup-guarded-bins.sv",
        R"(module guarded_bin_owner;
  covergroup guarded_group with function sample (input int value);
    scalar_point: coverpoint value iff (value != 0) {
      bins regular = {1, 2};
      illegal_bins illegal = {2};
      ignore_bins ignored = {1};
      bins guarded = {4} iff (value > 3);
      bins overlap_first = {5};
      bins overlap_second = {5};
      bins fallback = default;
    }
    wildcard_point: coverpoint value {
      wildcard bins pattern = {4'b1?0?};
      bins fallback = default;
    }
    transition_point: coverpoint value {
      bins path = (10 => 11);
      bins other = default sequence;
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> guarded_resolution_diagnostics;
    std::string guarded_failure_codes;
    for (const auto& diagnostic : guarded_bins.diagnostics) {
        guarded_failure_codes += " parse:" + diagnostic.code + "="
            + diagnostic.message;
    }
    const bool guarded_resolved = resolve_systemverilog_covergroups(
        guarded_bins.design, guarded_resolution_diagnostics);
    for (const auto& diagnostic : guarded_resolution_diagnostics) {
        guarded_failure_codes += " resolve:" + diagnostic.code + "="
            + diagnostic.message;
    }
    require(
        guarded_bins.ok()
            && guarded_resolved
            && guarded_resolution_diagnostics.empty(),
        "guarded and default-sequence bin source resolves: "
            + guarded_failure_codes);
    const auto& guarded_group = guarded_bins.design.units.front()
                                    .systemverilog_covergroups.front();
    require(
        guarded_group.coverage_declarations[0].iff_tokens.size() == 3
            && guarded_group.coverage_declarations[0].bins[3].iff_tokens.size() == 3
            && guarded_group.coverage_declarations[2].bins[1].selection
                == SystemVerilogCoverageBinSelection::DefaultSequence,
        "coverpoint/bin guards and default-sequence selection retain ownership");

    SystemVerilogCovergroupInstance guarded_instance;
    guarded_instance.declaration_identity = guarded_group.canonical_identity;
    std::vector<Diagnostic> guarded_sample_diagnostics;
    const auto gated_coverpoint = sample_systemverilog_coverpoint(
        guarded_instance, guarded_group, 0U, 0,
        guarded_sample_diagnostics, { false, false });
    const auto ignored_precedence = sample_systemverilog_coverpoint(
        guarded_instance, guarded_group, 0U, 1,
        guarded_sample_diagnostics, { true, false });
    const auto illegal_precedence = sample_systemverilog_coverpoint(
        guarded_instance, guarded_group, 0U, 2,
        guarded_sample_diagnostics, { true, false });
    const auto guarded_match = sample_systemverilog_coverpoint(
        guarded_instance, guarded_group, 0U, 4,
        guarded_sample_diagnostics, { true, true });
    const auto overlap_match = sample_systemverilog_coverpoint(
        guarded_instance, guarded_group, 0U, 5,
        guarded_sample_diagnostics, { true, true });
    const auto wildcard_unknown_dontcare = sample_systemverilog_coverpoint(
        guarded_instance, guarded_group, 1U,
        SystemVerilogCoverageSampleValue { 8, 0x1U, 4U },
        guarded_sample_diagnostics);
    const auto wildcard_unknown_known_bit = sample_systemverilog_coverpoint(
        guarded_instance, guarded_group, 1U,
        SystemVerilogCoverageSampleValue { 8, 0x8U, 4U },
        guarded_sample_diagnostics);
    const auto first_unmatched_transition = sample_systemverilog_coverpoint(
        guarded_instance, guarded_group, 2U, 30,
        guarded_sample_diagnostics);
    const auto default_sequence = sample_systemverilog_coverpoint(
        guarded_instance, guarded_group, 2U, 31,
        guarded_sample_diagnostics);
    const auto transition_started = sample_systemverilog_coverpoint(
        guarded_instance, guarded_group, 2U, 10,
        guarded_sample_diagnostics);
    const auto transition_completed = sample_systemverilog_coverpoint(
        guarded_instance, guarded_group, 2U, 11,
        guarded_sample_diagnostics);
    require(
        gated_coverpoint.hit_bin_identities.empty()
            && ignored_precedence.ignored
            && illegal_precedence.illegal
            && sampled_identity(guarded_match).ends_with(".guarded")
            && sampled_identity(overlap_match).ends_with(".overlap_first")
            && sampled_identity(wildcard_unknown_dontcare).ends_with(".pattern")
            && sampled_identity(wildcard_unknown_known_bit).ends_with(".fallback")
            && first_unmatched_transition.hit_bin_identities.empty()
            && sampled_identity(default_sequence).ends_with(".other")
            && transition_started.hit_bin_identities.empty()
            && sampled_identity(transition_completed).ends_with(".path")
            && guarded_sample_diagnostics.size() == 1
            && guarded_sample_diagnostics.front().code == "FSIM-SV-COV-001",
        "one sampling path enforces guards, four-state matching, precedence, and defaults");

    auto automatic_cross = parse_text(
        "covergroup-automatic-cross.sv",
        R"(module cross_owner;
  covergroup cross_group with function sample (input int left, input int right);
    left_point: coverpoint left {
      bins low = {1};
      ignore_bins excluded = {2};
    }
    right_point: coverpoint right {
      bins high = {3};
    }
    pair: cross left_point, right_point {
      type_option.weight = 2;
      type_option.goal = 80;
      option.at_least = 2;
      bins selected = binsof(left_point.low)
          && binsof(right_point).high intersect {[3:4]};
      ignore_bins complement = !binsof(left_point.low)
          && binsof(right_point);
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> cross_resolution_diagnostics;
    require(
        automatic_cross.ok()
            && resolve_systemverilog_covergroups(
                automatic_cross.design, cross_resolution_diagnostics)
            && cross_resolution_diagnostics.empty(),
        "automatic cross source resolves");
    const auto& cross_group = automatic_cross.design.units.front()
                                  .systemverilog_covergroups.front();
    require(
        cross_group.coverage_declarations[2].bins.size() == 2
            && cross_group.coverage_declarations[2].bins[0].name == "selected"
            && !cross_group.coverage_declarations[2].bins[0].cross_selection_tokens.empty()
            && cross_group.coverage_declarations[2].bins[1].kind
                == SystemVerilogCoverageBinKind::Ignore
            // type_option weight and goal are the type coverage's
            // (19.7.1); the instance's bins keep option defaults.
            && cross_group.coverage_declarations[2].bins[0].weight == 1
            && cross_group.coverage_declarations[2].bins[0].goal == 100
            && cross_group.coverage_declarations[2].bins[0].at_least == 2,
        "explicit cross bins retain named, Boolean, complement, and intersect source");
    SystemVerilogCovergroupInstance cross_instance;
    cross_instance.declaration_identity = cross_group.canonical_identity;
    std::vector<Diagnostic> cross_sample_diagnostics;
    const std::vector<SystemVerilogCovergroupSampleInput> included_inputs {
        { 0U, { 1, 0U, 64U } }, { 1U, { 3, 0U, 64U } }
    };
    const auto included_cross_first = sample_systemverilog_covergroup(
        cross_instance, cross_group, included_inputs,
        cross_sample_diagnostics);
    const auto included_cross_second = sample_systemverilog_covergroup(
        cross_instance, cross_group, included_inputs,
        cross_sample_diagnostics);
    const std::vector<SystemVerilogCovergroupSampleInput> excluded_inputs {
        { 0U, { 2, 0U, 64U } }, { 1U, { 3, 0U, 64U } }
    };
    const auto excluded_cross = sample_systemverilog_covergroup(
        cross_instance, cross_group, excluded_inputs,
        cross_sample_diagnostics);
    const auto cross_state_before_invalid = cross_instance.cross_bin_state;
    const std::vector<SystemVerilogCovergroupSampleInput> duplicate_inputs {
        { 0U, { 1, 0U, 64U } }, { 0U, { 3, 0U, 64U } }
    };
    const auto invalid_cross_transaction = sample_systemverilog_covergroup(
        cross_instance, cross_group, duplicate_inputs,
        cross_sample_diagnostics);
    auto selected_state = std::ranges::find_if(
        cross_instance.cross_bin_state,
        [](const auto& state) {
            return state.identity.ends_with("pair.selected");
        });
    const auto complement_state = std::ranges::find_if(
        cross_instance.cross_bin_state,
        [](const auto& state) {
            return state.identity.ends_with("pair.complement");
        });
    require(
        included_cross_first.coverpoints.size() == 2
            && included_cross_first.hit_cross_bin_identities.size() == 1
            && included_cross_first.hit_cross_bin_identities.front()
                    .ends_with("pair.selected")
            && included_cross_second.hit_cross_bin_identities
                == included_cross_first.hit_cross_bin_identities
            && excluded_cross.excluded_cross_bin_identities.size() == 1
            && cross_instance.cross_bin_state.size() == 2
            && selected_state != cross_instance.cross_bin_state.end()
            && selected_state->hit_count == 2
            && selected_state->weight == 1
            && selected_state->goal == 100
            && selected_state->at_least == 2
            && selected_state->covered
            && !selected_state->excluded
            && selected_state->operand_bin_identities.empty()
            && complement_state != cross_instance.cross_bin_state.end()
            && complement_state->excluded
            && complement_state->exclusion_count == 1
            && invalid_cross_transaction.coverpoints.empty()
            && cross_instance.cross_bin_state.size()
                == cross_state_before_invalid.size()
            && cross_sample_diagnostics.empty(),
        "automatic cross tuples sample transactionally with stable hit/exclusion state");

    selected_state->hit_count = std::numeric_limits<std::uint64_t>::max();
    const auto cross_overflow = sample_systemverilog_covergroup(
        cross_instance, cross_group, included_inputs,
        cross_sample_diagnostics);
    require(
        cross_overflow.hit_cross_bin_identities.empty()
            && selected_state->hit_count
                == std::numeric_limits<std::uint64_t>::max()
            && cross_sample_diagnostics.size() == 1
            && cross_sample_diagnostics.front().code == "FSIM-SV-COV-002",
        "cross hit counts stop exactly at the uint64 resource bound");

    auto cross_with_source = parse_text(
        "covergroup-cross-with.sv",
        R"(module cross_with_owner;
  covergroup cross_with_group with function sample (input int left, input int right);
    left_point: coverpoint left { bins values = {[1:3]}; }
    right_point: coverpoint right { bins values = {[3:4]}; }
    enough_pair: cross left_point, right_point {
      bins enough = enough_pair with (left_point < right_point) matches ((1 << 2) + 1);
    }
    all_pair: cross left_point, right_point {
      bins all_values = all_pair with (left_point <= right_point) matches ($);
    }
    too_many_pair: cross left_point, right_point {
      bins too_many = too_many_pair with (left_point < right_point) matches (6);
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> cross_with_resolution_diagnostics;
    require(
        cross_with_source.ok()
            && resolve_systemverilog_covergroups(
                cross_with_source.design,
                cross_with_resolution_diagnostics)
            && cross_with_resolution_diagnostics.empty(),
        "cross with and matches source resolves");
    const auto& cross_with_group = cross_with_source.design.units.front()
                                       .systemverilog_covergroups.front();
    SystemVerilogCovergroupInstance cross_with_instance;
    cross_with_instance.declaration_identity = cross_with_group.canonical_identity;
    std::vector<Diagnostic> cross_with_sample_diagnostics;
    const std::vector<SystemVerilogCovergroupSampleInput> cross_with_inputs {
        { 0U, { 1, 0U, 64U } }, { 1U, { 3, 0U, 64U } }
    };
    const auto cross_with_sample = sample_systemverilog_covergroup(
        cross_with_instance,
        cross_with_group,
        cross_with_inputs,
        cross_with_sample_diagnostics);
    require(
        cross_with_sample.hit_cross_bin_identities.size() == 3U
            && std::ranges::any_of(
                cross_with_sample.hit_cross_bin_identities,
                [](const std::string& identity) {
                    return identity.ends_with("enough_pair.enough");
                })
            && std::ranges::any_of(
                cross_with_sample.hit_cross_bin_identities,
                [](const std::string& identity) {
                    return identity.ends_with("all_pair.all_values");
                })
            && std::ranges::none_of(
                cross_with_sample.hit_cross_bin_identities,
                [](const std::string& identity) {
                    return identity.ends_with("too_many_pair.too_many");
                })
            && std::ranges::any_of(
                cross_with_sample.hit_cross_bin_identities,
                [](const std::string& identity) {
                    return identity.find("too_many_pair<")
                        != std::string::npos;
                })
            && cross_with_sample_diagnostics.empty(),
        "cross with applies exact value-tuple cardinality for matches(n) and matches($)");

    auto default_cross_source = parse_text(
        "covergroup-default-cross-with.sv",
        R"(module default_cross_with_owner;
  covergroup default_cross_with_group with function sample (
      input bit [1:0] left, input bit [1:0] right);
    left_point: coverpoint left {
      bins zero = {0};
      bins remaining = default;
    }
    right_point: coverpoint right { bins upper = {[2:3]}; }
    pair: cross left_point, right_point {
      bins ordered = pair with (left_point < right_point) matches (3);
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> default_cross_resolution_diagnostics;
    require(
        default_cross_source.ok()
            && resolve_systemverilog_covergroups(
                default_cross_source.design,
                default_cross_resolution_diagnostics)
            && default_cross_resolution_diagnostics.empty(),
        "default-bin cross with source resolves");
    const auto& default_cross_group = default_cross_source.design.units.front()
                                          .systemverilog_covergroups.front();
    SystemVerilogCovergroupInstance default_cross_instance;
    default_cross_instance.declaration_identity
        = default_cross_group.canonical_identity;
    std::vector<Diagnostic> default_cross_sample_diagnostics;
    const auto default_cross_sample = sample_systemverilog_covergroup(
        default_cross_instance,
        default_cross_group,
        std::vector<SystemVerilogCovergroupSampleInput> {
            { 0U, { 1, 0U, 2U } }, { 1U, { 2, 0U, 2U } } },
        default_cross_sample_diagnostics);
    require(
        default_cross_sample.hit_cross_bin_identities.size() == 1U
            && default_cross_sample.hit_cross_bin_identities.front().ends_with(
                "pair.ordered")
            && default_cross_sample_diagnostics.empty(),
        "cross with enumerates governed default-bin complements exactly");

    auto excessive_default_cross_source = parse_text(
        "covergroup-excessive-default-cross-with.sv",
        R"(module excessive_default_cross_with_owner;
  covergroup excessive_default_cross_with_group with function sample (
      input bit [20:0] left, input bit right);
    left_point: coverpoint left {
      bins zero = {0};
      bins remaining = default;
    }
    right_point: coverpoint right;
    pair: cross left_point, right_point {
      bins selected = pair with (left_point > right_point) matches (1);
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> excessive_default_resolution_diagnostics;
    require(
        excessive_default_cross_source.ok()
            && resolve_systemverilog_covergroups(
                excessive_default_cross_source.design,
                excessive_default_resolution_diagnostics)
            && excessive_default_resolution_diagnostics.empty(),
        "resource-governed default-bin cross source resolves");
    const auto& excessive_default_group
        = excessive_default_cross_source.design.units.front()
              .systemverilog_covergroups.front();
    SystemVerilogCovergroupInstance excessive_default_instance;
    excessive_default_instance.declaration_identity
        = excessive_default_group.canonical_identity;
    std::vector<Diagnostic> excessive_default_diagnostics;
    const auto excessive_default_sample = sample_systemverilog_covergroup(
        excessive_default_instance,
        excessive_default_group,
        std::vector<SystemVerilogCovergroupSampleInput> {
            { 0U, { 1, 0U, 21U } }, { 1U, { 0, 0U, 1U } } },
        excessive_default_diagnostics);
    require(
        excessive_default_sample.coverpoints.empty()
            && excessive_default_instance.bin_hits.empty()
            && excessive_default_instance.transition_progress.empty()
            && excessive_default_instance.previous_samples.empty()
            && excessive_default_instance.cross_bin_state.empty()
            && excessive_default_instance.illegal_bin_reports.empty()
            && excessive_default_diagnostics.size() == 1U
            && excessive_default_diagnostics.front().code
                == "FSIM-SV-COV-005",
        "default-bin cross candidate overflow rejects transactionally: coverpoints="
            + std::to_string(excessive_default_sample.coverpoints.size())
            + " hits="
            + std::to_string(excessive_default_instance.bin_hits.size())
            + " previous="
            + std::to_string(excessive_default_instance.previous_samples.size())
            + " cross="
            + std::to_string(excessive_default_instance.cross_bin_state.size())
            + " diagnostics="
            + (excessive_default_diagnostics.empty()
                    ? std::string { "none" }
                    : excessive_default_diagnostics.front().code));

    auto weighted_options = parse_text(
        "covergroup-weighted-options.sv",
        R"(module option_owner;
  covergroup option_group with function sample (input int value);
    type_option.goal = 80;
    type_option.merge_instances = 1;
    option.goal = 50;
    option.per_instance = 1;
    excluded_point: coverpoint value {
      type_option.weight = 4;
      type_option.goal = 80;
      option.weight = 0;
      option.goal = 90;
      option.at_least = 2;
      bins excluded = {1};
    }
    threshold_point: coverpoint value {
      type_option.weight = 2;
      type_option.goal = 80;
      option.at_least = 2;
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> option_resolution_diagnostics;
    require(
        weighted_options.ok()
            && resolve_systemverilog_covergroups(
                weighted_options.design, option_resolution_diagnostics)
            && option_resolution_diagnostics.empty(),
        "bounded coverage options resolve");
    const auto& option_group = weighted_options.design.units.front()
                                   .systemverilog_covergroups.front();
    const auto& excluded_point = option_group.coverage_declarations[0];
    const auto& threshold_point = option_group.coverage_declarations[1];
    require(
        option_group.effective_type_goal == 80
            && option_group.effective_instance_goal == 50
            && option_group.effective_merge_instances
            && option_group.effective_per_instance
            && excluded_point.option_assignments.size() == 5
            && excluded_point.effective_weight == 0
            && excluded_point.effective_goal == 90
            && excluded_point.effective_at_least == 2
            && excluded_point.bins.front().weight == 0
            && excluded_point.bins.front().goal == 90
            && excluded_point.bins.front().at_least == 2
            && threshold_point.effective_weight == 1
            && threshold_point.effective_goal == 100
            && threshold_point.effective_at_least == 2
            && threshold_point.bins.size() == 1
            && threshold_point.bins.front().selection
                == SystemVerilogCoverageBinSelection::Automatic
            && threshold_point.bins.front().weight == 1
            && threshold_point.bins.front().goal == 100
            && threshold_point.bins.front().at_least == 2,
        "instance options propagate to every bin; type options stay with the type (19.7.1)");
    SystemVerilogCovergroupInstance option_instance;
    option_instance.declaration_identity = option_group.canonical_identity;
    std::vector<Diagnostic> option_sample_diagnostics;
    const auto zero_weight = sample_systemverilog_coverpoint(
        option_instance, option_group, 0U, 1, option_sample_diagnostics);
    // The `int` formal: 32-bit signed (64 automatic bins, 19.5.3).
    const SystemVerilogCoverageSampleValue threshold_value { 2, 0U, 32U, { }, { }, true };
    const auto threshold_first = sample_systemverilog_coverpoint(
        option_instance, option_group, 1U, threshold_value, option_sample_diagnostics);
    const auto threshold_second = sample_systemverilog_coverpoint(
        option_instance, option_group, 1U, threshold_value, option_sample_diagnostics);
    // option.weight 0 only removes the coverpoint from the instance's
    // coverage (19.7): its bins are still sampled.
    const auto threshold_hit = threshold_second.hit_bin_identities.size() == 1U
        ? std::ranges::find(option_instance.bin_hits,
              threshold_second.hit_bin_identities.front(),
              &SystemVerilogCoverageBinHit::identity)
        : option_instance.bin_hits.end();
    const auto zero_weight_hit = std::ranges::find(option_instance.bin_hits,
        excluded_point.declaration_index,
        &SystemVerilogCoverageBinHit::coverage_declaration_index);
    require(
        zero_weight.selected_bin_identity
            && zero_weight.hit_bin_identities.size() == 1
            && !threshold_first.threshold_reached
            && threshold_second.threshold_reached
            // The zero-weight bin, then the automatic coverpoint's 64 bins.
            && option_instance.bin_hits.size() == 1U + 64U
            && zero_weight_hit != option_instance.bin_hits.end()
            && zero_weight_hit->hit_count == 1
            && !zero_weight_hit->covered
            && threshold_hit != option_instance.bin_hits.end()
            && threshold_hit->hit_count == 2
            && threshold_hit->at_least == 2
            && threshold_hit->covered
            && option_sample_diagnostics.empty(),
        "zero-weight bins are sampled and at_least changes coverage at the exact hit");
    threshold_hit->hit_count = std::numeric_limits<std::uint64_t>::max();
    const auto option_overflow = sample_systemverilog_coverpoint(
        option_instance, option_group, 1U, 2, option_sample_diagnostics);
    require(
        option_overflow.hit_count_overflow
            && option_overflow.hit_bin_identities.empty()
            && threshold_hit->hit_count
                == std::numeric_limits<std::uint64_t>::max()
            && option_sample_diagnostics.size() == 1
            && option_sample_diagnostics.front().code == "FSIM-SV-COV-002",
        "coverpoint hit counts stop exactly at the uint64 resource bound");

    const auto cross_percentage = calculate_systemverilog_covergroup_instance_percentage(
        cross_group, cross_instance);
    require(
        cross_percentage.declarations.size() == 3
            && cross_percentage.declarations[2].kind
                == SystemVerilogCoverageDeclarationKind::Cross
            && cross_percentage.declarations[2].eligible_weight == 1
            && cross_percentage.declarations[2].covered_weight == 1
            && cross_percentage.declarations[2].coverage.basis_points == 10'000,
        "explicit cross percentages use logical regular bins and ignore exclusions");

    auto percentages = parse_text(
        "covergroup-percentages.sv",
        R"(module percentage_owner;
  covergroup percentage_group with function sample (input int value);
    option.goal = 80;
    option.per_instance = 1;
    type_option.goal = 50;
    type_option.merge_instances = 0;
    thirds: coverpoint value {
      bins one = {1};
      bins two = {2};
      bins three = {3};
    }
    excluded: coverpoint value {
      option.weight = 0;
      bins irrelevant = {9};
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> percentage_resolution_diagnostics;
    require(
        percentages.ok()
            && resolve_systemverilog_covergroups(
                percentages.design, percentage_resolution_diagnostics)
            && percentage_resolution_diagnostics.empty(),
        "percentage source resolves");
    auto& percentage_group = percentages.design.units.front()
                                 .systemverilog_covergroups.front();
    SystemVerilogCovergroupInstance percentage_z;
    percentage_z.declaration_identity = percentage_group.canonical_identity;
    percentage_z.runtime_identity = "z-instance";
    SystemVerilogCovergroupInstance percentage_a;
    percentage_a.declaration_identity = percentage_group.canonical_identity;
    percentage_a.runtime_identity = "a-instance";
    std::vector<Diagnostic> percentage_sample_diagnostics;
    (void)sample_systemverilog_coverpoint(
        percentage_z, percentage_group, 0U, 1,
        percentage_sample_diagnostics);
    const auto instance_percentage = calculate_systemverilog_covergroup_instance_percentage(
        percentage_group, percentage_z);
    const std::vector<SystemVerilogCovergroupInstance>
        percentage_instances { percentage_z, percentage_a };
    const auto unmerged_percentage = calculate_systemverilog_covergroup_type_percentage(
        percentage_group, percentage_instances);
    const auto empty_percentage = calculate_systemverilog_covergroup_type_percentage(
        percentage_group,
        std::span<const SystemVerilogCovergroupInstance> { });
    require(
        instance_percentage.declarations.size() == 2
            && instance_percentage.declarations[0].coverage.basis_points
                == 3'333
            // option.weight 0 keeps the coverpoint's bins (19.7): 0 of 1
            // covered; the instance's average leaves it out.
            && !instance_percentage.declarations[1].coverage.empty
            && instance_percentage.declarations[1].coverage.basis_points == 0
            // The goal 80 does not scale the coverage (19.11).
            && instance_percentage.coverage.basis_points == 3'333
            && !instance_percentage.coverage.goal_reached
            && unmerged_percentage.per_instance
            && !unmerged_percentage.merge_instances
            && unmerged_percentage.instances.size() == 2
            && unmerged_percentage.instances[0].runtime_identity == "a-instance"
            && unmerged_percentage.instances[1].runtime_identity == "z-instance"
            // sum(Wi * Ii) / sum(Wi) of the instances' own coverage (19.11.3):
            // (33.33 + 0) / 2; the type goal 50 does not scale it.
            && unmerged_percentage.coverage.basis_points == 1'667
            && empty_percentage.coverage.empty
            && empty_percentage.coverage.basis_points == 0
            && percentage_sample_diagnostics.empty(),
        "instance/type percentages round half-up, retain empty zero, and order identities");
    (void)sample_systemverilog_coverpoint(
        percentage_a, percentage_group, 0U, 2,
        percentage_sample_diagnostics);
    const std::vector<SystemVerilogCovergroupInstance>
        merged_instances { percentage_z, percentage_a };
    percentage_group.effective_merge_instances = true;
    const auto merged_percentage = calculate_systemverilog_covergroup_type_percentage(
        percentage_group, merged_instances);
    require(
        merged_percentage.merge_instances
            // The union with the type options (19.11.3, Table 19-4): thirds
            // 2 of 3 bins and excluded 0 of 1 at type_option.weight 1: the
            // type goal 50 is not reached.
            && merged_percentage.coverage.basis_points == 3'334
            && !merged_percentage.coverage.goal_reached,
        "merge_instances unions instance hit state; goals do not scale coverage");
    auto complete_group = percentage_group;
    complete_group.canonical_identity += "::complete";
    complete_group.effective_instance_goal = 100;
    complete_group.effective_type_goal = 100;
    complete_group.effective_type_weight = 1;
    complete_group.effective_instance_weight = 1;
    auto complete_z = percentage_z;
    complete_z.declaration_identity = complete_group.canonical_identity;
    auto complete_a = percentage_a;
    complete_a.declaration_identity = complete_group.canonical_identity;
    (void)sample_systemverilog_coverpoint(
        complete_a, complete_group, 0U, 3,
        percentage_sample_diagnostics);
    auto partial_group = percentage_group;
    partial_group.canonical_identity += "::partial";
    partial_group.effective_instance_goal = 100;
    partial_group.effective_type_goal = 100;
    partial_group.effective_type_weight = 3;
    partial_group.effective_instance_weight = 3;
    auto partial_z = percentage_z;
    partial_z.declaration_identity = partial_group.canonical_identity;
    const std::array overall_declarations { complete_group, partial_group };
    const std::array overall_instances { complete_z, complete_a, partial_z };
    const auto overall_percentage
        = calculate_systemverilog_overall_coverage_percentage(
            overall_declarations, overall_instances);
    require(
        !overall_percentage.empty
            // Merged types with excluded at type_option.weight 1 (19.7.1):
            // complete (3/3 + 0) / 2 = 50, partial (1/3 + 0) / 2 = 16.67,
            // overall (1 * 50 + 3 * 16.67) / 4 = 25.
            && overall_percentage.basis_points == 2'500,
        "overall coverage weights covergroup types");
    const auto percentage_report = build_systemverilog_coverage_report(
        percentage_group, merged_instances);
    const std::vector<SystemVerilogCovergroupInstance>
        reversed_report_instances { percentage_a, percentage_z };
    const auto reversed_percentage_report = build_systemverilog_coverage_report(
        percentage_group, reversed_report_instances);
    const auto percentage_text = render_systemverilog_coverage_report(percentage_report);
    const auto reversed_percentage_text = render_systemverilog_coverage_report(reversed_percentage_report);
    const auto* queried_instance = query_systemverilog_coverage_instance(
        percentage_report, "a-instance");
    const auto* queried_item = query_systemverilog_coverage_item(
        percentage_report,
        percentage_report.instances[0].items[0].identity);
    const auto first_bin_identity = percentage_report.instances[1].items[0].bins[0].identity;
    const auto* queried_bin = query_systemverilog_coverage_bin(
        percentage_report, first_bin_identity);
    require(
        percentage_report.instances.size() == 2
            && percentage_report.instances[0].runtime_identity == "a-instance"
            && percentage_report.instances[1].runtime_identity == "z-instance"
            && queried_instance
            && queried_instance->items.size() == 2
            && queried_item
            && queried_item->bins.size() == 3
            && queried_bin
            && queried_bin->source_name == "one"
            && queried_bin->hit_count == 1
            && queried_bin->covered
            && queried_bin->span.source_name == "covergroup-percentages.sv"
            && query_systemverilog_coverage_bin(
                   percentage_report, "missing")
                == nullptr
            && percentage_text == reversed_percentage_text
            // The merged type line, 33.34% at type goal 50.
            && percentage_text.find("coverage=33.34%")
                != std::string::npos
            && percentage_text.find("hits=1 exclusions=0")
                != std::string::npos
            && percentage_text.find("source=covergroup-percentages.sv")
                != std::string::npos,
        "structured queries and text reports retain complete stable ordered state");
    cross_instance.runtime_identity = "cross-instance";
    const std::vector<SystemVerilogCovergroupInstance> cross_report_instances {
        cross_instance
    };
    const auto cross_report = build_systemverilog_coverage_report(
        cross_group, cross_report_instances);
    require(
        cross_report.instances.size() == 1
            && cross_report.instances[0].items.size() == 3
            && cross_report.instances[0].items[2].bins.size() == 2
            && cross_report.instances[0].items[2].bins[0].weight == 1
            && cross_report.instances[0].items[2].bins[0].goal == 100
            && cross_report.instances[0].items[2].bins[0].at_least == 2
            && cross_report.instances[0].items[2].bins[0].covered
            && cross_report.instances[0].items[2].bins[1].excluded
            && cross_report.instances[0].items[2].bins[1].exclusion_count == 1,
        "cross reports expose hit, exclusion, goal, threshold, and tuple identity");

    // Coverage item type coverage (19.9, 19.11.3): merged, thirds' union
    // {1, 2} is 2 of 3 bins; unmerged, its 1/3 in each instance at weight 1.
    const auto merged_item = calculate_systemverilog_coverage_item_type_percentage(
        percentage_group, merged_instances, 0U);
    auto type_options = systemverilog_covergroup_initial_type_options(
        percentage_group);
    require(
        merged_item.basis_points == 6'667
            && type_options.merge_instances
            && type_options.covergroup.goal == 50
            && type_options.covergroup.weight == 1
            && type_options.items.size() == 2
            && type_options.items[1].weight == 1,
        "merged item type coverage and the definition's type options");
    // Live type options (19.7.1): excluded at type_option.weight 0 leaves
    // thirds alone in the merged instance, 2/3, reaching the type goal 50.
    require(
        !assign_systemverilog_coverage_type_option(type_options, 2U,
            SystemVerilogCoverageOption::weight, 0)
            && assign_systemverilog_coverage_type_option(type_options, 2U,
                SystemVerilogCoverageOption::weight, 65'537)
            && assign_systemverilog_coverage_type_option(type_options, 0U,
                SystemVerilogCoverageOption::goal, 101)
            && assign_systemverilog_coverage_type_option(type_options, 0U,
                SystemVerilogCoverageOption::strobe, 1)
            && systemverilog_coverage_type_option_value(type_options, 2U,
                   SystemVerilogCoverageOption::weight)
                == 0,
        "type option writes check their range and the definition-only strobe");
    assign_systemverilog_coverage_type_option_text(type_options, 0U,
        SystemVerilogCoverageOption::comment, "merged \"type\"");
    const auto live_type = calculate_systemverilog_covergroup_type_percentage(
        percentage_group, merged_instances, &type_options);
    require(
        live_type.coverage.basis_points == 6'667
            && live_type.coverage.goal_reached
            && systemverilog_coverage_type_option_text(type_options, 0U,
                   SystemVerilogCoverageOption::comment)
                == "merged \"type\"",
        "type coverage reads the live type option values");
    const auto live_report = build_systemverilog_coverage_report(
        percentage_group, merged_instances, &type_options);
    require(
        live_report.comment == "merged \"type\""
            && render_systemverilog_coverage_report(live_report).find(
                   "comment=\"merged \\\"type\\\"\"")
                != std::string::npos,
        "the report carries type_option.comment, escaped");
    require(
        !assign_systemverilog_coverage_type_option(type_options, 0U,
            SystemVerilogCoverageOption::merge_instances, 0)
            && calculate_systemverilog_coverage_item_type_percentage(
                   percentage_group, merged_instances, 0U, &type_options)
                       .basis_points
                == 3'333,
        "unmerged item type coverage averages the instances' item coverage");

    auto commented = parse_text(
        "covergroup-report-options.sv",
        R"(module report_owner;
  covergroup report_group with function sample (input int left, input int right);
    option.comment = "group";
    left_point: coverpoint left {
      option.comment = "left";
      bins x = {1};
      bins y = {2};
    }
    right_point: coverpoint right {
      bins c = {3};
      bins d = {4};
    }
    pair: cross left_point, right_point {
      option.cross_num_print_missing = 1;
      type_option.comment = "pairs";
      bins s1 = binsof(left_point.x);
      bins s2 = binsof(left_point.y);
      bins s3 = binsof(right_point.d);
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> commented_diagnostics;
    require(
        commented.ok()
            && resolve_systemverilog_covergroups(
                commented.design, commented_diagnostics)
            && commented_diagnostics.empty(),
        "report option source resolves");
    const auto& commented_group = commented.design.units.front()
                                      .systemverilog_covergroups.front();
    SystemVerilogCovergroupInstance commented_instance;
    commented_instance.declaration_identity
        = commented_group.canonical_identity;
    commented_instance.runtime_identity = "commented";
    (void)sample_systemverilog_covergroup(commented_instance, commented_group,
        std::vector<SystemVerilogCovergroupSampleInput> {
            { 0U, { 1, 0U, 64U } }, { 1U, { 3, 0U, 64U } } },
        commented_diagnostics);
    const std::vector<SystemVerilogCovergroupInstance> commented_instances {
        commented_instance
    };
    const auto commented_report = build_systemverilog_coverage_report(
        commented_group, commented_instances);
    const auto commented_text
        = render_systemverilog_coverage_report(commented_report);
    // (1, 3) covers s1 only; with cross_num_print_missing 1 the report
    // names the first uncovered bin, s2 (Table 19-1).
    require(
        commented_diagnostics.empty()
            && commented_report.instances.size() == 1
            && commented_report.instances[0].comment == "group"
            && commented_report.instances[0].items.size() == 3
            && commented_report.instances[0].items[0].comment == "left"
            && commented_report.instances[0].items[2].type_comment == "pairs"
            && commented_report.instances[0].items[1].missing_bins.empty()
            && commented_report.instances[0].items[2].missing_bins.size() == 1
            && commented_report.instances[0].items[2].missing_bins[0].ends_with(
                "pair.s2")
            && commented_text.find("comment=\"left\"") != std::string::npos
            && commented_text.find("type_comment=\"pairs\"")
                != std::string::npos
            && commented_text.find("      missing ") != std::string::npos,
        "reports carry option comments and the first missing cross bins");

    // option.detect_overlap (Table 19-1): a warning for each two bins of a
    // coverpoint whose values or transitions overlap; none for disjoint
    // bins or with the option off.
    const auto overlaps = parse_text(
        "covergroup-detect-overlap.sv",
        R"(module overlap_owner;
  covergroup overlap_group with function sample (input bit [3:0] value);
    option.detect_overlap = 1;
    ranges: coverpoint value {
      bins low = {[0:5]};
      bins high = {[5:9]};
      bins top = {[10:$]};
    }
    wild: coverpoint value {
      wildcard bins odd = {4'b???1};
      bins even = {2, 4};
      bins three = {3};
    }
    steps: coverpoint value {
      bins one = (1 => 2 => 3);
      bins two = (1 => 2[*2]);
      bins three = (1 => 4);
    }
    quiet: coverpoint value {
      option.detect_overlap = 0;
      bins a = {[0:3]};
      bins b = {[2:4]};
    }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<std::string> overlap_messages;
    for (const auto& diagnostic : overlaps.diagnostics) {
        if (diagnostic.code == "FSIM-SV-SEM-479") {
            require(diagnostic.severity == DiagnosticSeverity::Warning,
                "a bin overlap is a warning");
            overlap_messages.push_back(diagnostic.message);
        }
    }
    // low/high share 5; odd/three share 3; one (1, 2, 3) and two (1, 2, 2)
    // differ at their last step, three is shorter.
    require(
        overlaps.ok() && overlap_messages.size() == 2
            && overlap_messages[0].find("'low' and 'high'")
                != std::string::npos
            && overlap_messages[1].find("'odd' and 'three'")
                != std::string::npos,
        "detect_overlap warns exactly for overlapping bins");
    const std::vector<SystemVerilogCoverageRoot> observation_roots {
        { "top.coverage", percentage_report },
        { "secondary.coverage", cross_report }
    };
    const std::vector<SystemVerilogCoverageAlias> observation_aliases {
        { "alias.coverage", "top.coverage" }
    };
    const auto debug_snapshot = build_systemverilog_coverage_debug_snapshot(
        observation_roots, observation_aliases);
    require(
        !debug_snapshot.empty()
            && std::ranges::is_sorted(
                debug_snapshot, { }, &SystemVerilogCoverageObservation::path)
            && std::ranges::any_of(
                debug_snapshot,
                [](const SystemVerilogCoverageObservation& value) {
                    return value.path.starts_with("secondary.coverage")
                        && value.vcd_compatible;
                })
            && std::ranges::any_of(
                debug_snapshot,
                [](const SystemVerilogCoverageObservation& value) {
                    return value.path.starts_with("alias.coverage")
                        && value.canonical_path.starts_with("top.coverage");
                })
            && std::ranges::all_of(
                debug_snapshot,
                [](const SystemVerilogCoverageObservation& value) {
                    return value.path.find("0x") == std::string::npos;
                }),
        "debug snapshots expose sorted multiple roots, aliases, and VCD scalars");

    auto execution_profiles = parse_text(
        "covergroup-execution-profiles.sv",
        R"(module execution_owner;
  int value;
  logic clock;
  covergroup explicit_group;
    point: coverpoint value {
      bins one = {1};
      illegal_bins forbidden = {2};
    }
  endgroup
  covergroup event_group @(posedge clock);
    point: coverpoint value { bins one = {1}; }
  endgroup
  covergroup procedural_group
      with function sample (input int sample_value);
    point: coverpoint sample_value { bins one = {1}; }
  endgroup
endmodule
)",
        Language::SystemVerilog2017);
    std::vector<Diagnostic> execution_resolution_diagnostics;
    require(
        execution_profiles.ok()
            && resolve_systemverilog_covergroups(
                execution_profiles.design, execution_resolution_diagnostics)
            && execution_resolution_diagnostics.empty(),
        "explicit, event, and procedural execution profiles resolve");
    const auto& execution_groups = execution_profiles.design.units.front()
                                       .systemverilog_covergroups;
    const auto& explicit_group = execution_groups[0];
    const auto& event_group = execution_groups[1];
    const auto& procedural_group = execution_groups[2];
    const std::vector<SystemVerilogCovergroupSampleInput> execution_input {
        { 0U, { 1, 0U, 64U } }
    };

    std::vector<std::string> parity_signatures;
    std::vector<std::string> differential_signatures;
    std::optional<SystemVerilogCoverageExecutionResult> parity_execution;
    constexpr SystemVerilogCoverageExecutionMode execution_modes[] = {
        SystemVerilogCoverageExecutionMode::Interpreter,
        SystemVerilogCoverageExecutionMode::LlvmO0,
        SystemVerilogCoverageExecutionMode::LlvmO2
    };
    for (const auto mode : execution_modes) {
        SystemVerilogCovergroupInstance mode_instance;
        mode_instance.declaration_identity = procedural_group.canonical_identity;
        mode_instance.runtime_identity = "procedural-instance";
        SystemVerilogCoverageExecutionState mode_state;
        std::vector<Diagnostic> mode_diagnostics;
        std::vector<SystemVerilogCoverageCallbackEvent> callback_events;
        const std::vector<SystemVerilogCoverageCallback> callbacks {
            [&](const SystemVerilogCoverageCallbackEvent& event) {
                callback_events.push_back(event);
            }
        };
        const auto executed = execute_systemverilog_covergroup_sample(
            mode_instance,
            procedural_group,
            SystemVerilogCoverageSampleTrigger::Procedural,
            mode,
            execution_input,
            callbacks,
            mode_state,
            mode_diagnostics);
        std::string signature;
        for (const auto& event : executed.events) {
            signature += std::to_string(static_cast<int>(event.kind));
            signature += event.bin_identity.value_or("-");
            require(event.mode == mode, "callbacks retain the selected execution mode");
        }
        parity_signatures.push_back(signature);
        const std::array mode_instances { mode_instance };
        const auto mode_report = build_systemverilog_coverage_report(
            procedural_group, mode_instances);
        signature += render_systemverilog_coverage_report(mode_report);
        const std::array mode_roots {
            SystemVerilogCoverageRoot { "primary.coverage", mode_report },
            SystemVerilogCoverageRoot { "secondary.coverage", mode_report }
        };
        const std::array mode_aliases {
            SystemVerilogCoverageAlias {
                "alias.coverage", "primary.coverage" }
        };
        for (const auto& observation :
            build_systemverilog_coverage_debug_snapshot(
                mode_roots, mode_aliases)) {
            signature += observation.path + "="
                + std::to_string(observation.unsigned_value) + ";";
        }
        for (const auto& event : build_systemverilog_coverage_trace_events(
                 executed, 42U, 7U, mode_aliases)) {
            signature += event.path + "="
                + std::to_string(static_cast<int>(event.kind)) + ";";
        }
        differential_signatures.push_back(std::move(signature));
        if (!parity_execution)
            parity_execution = executed;
        require(
            executed.accepted
                && !executed.reentrant_rejected
                && !executed.trigger_rejected
                && executed.events.size() == 3
                && callback_events.size() == executed.events.size()
                && executed.events.front().kind
                    == SystemVerilogCoverageCallbackKind::PreSample
                && executed.events[1].kind
                    == SystemVerilogCoverageCallbackKind::Hit
                && executed.events.back().kind
                    == SystemVerilogCoverageCallbackKind::PostSample
                && !mode_state.sampling
                && mode_diagnostics.empty(),
            "procedural sampling emits ordered pre, hit, and post callbacks");
    }
    require(
        parity_signatures[0] == parity_signatures[1]
            && parity_signatures[1] == parity_signatures[2],
        "interpreter and LLVM O0/O2 coverage schedules are identical");
    require(
        differential_signatures[0] == differential_signatures[1]
            && differential_signatures[1] == differential_signatures[2],
        "interpreter and LLVM O0/O2 reports, debugger roots/aliases, and traces are identical");
    const std::vector<SystemVerilogCoverageAlias> trace_aliases {
        { "alias-procedural", "procedural-instance" }
    };
    const auto trace_events = build_systemverilog_coverage_trace_events(
        *parity_execution, 42U, 7U, trace_aliases);
    require(
        trace_events.size() == parity_execution->events.size() * 2U
            && std::ranges::all_of(
                trace_events,
                [](const SystemVerilogCoverageTraceEvent& event) {
                    return event.time == 42U && event.delta == 7U;
                })
            && std::ranges::count_if(
                   trace_events,
                   [](const SystemVerilogCoverageTraceEvent& event) {
                       return event.sequence == 0U;
                   })
                == 2
            && std::ranges::any_of(
                trace_events,
                [](const SystemVerilogCoverageTraceEvent& event) {
                    return event.path.starts_with("alias-procedural")
                        && event.canonical_path.starts_with(
                            "procedural-instance");
                })
            && std::ranges::count_if(
                   trace_events,
                   [](const SystemVerilogCoverageTraceEvent& event) {
                       return event.vcd_compatible;
                   })
                == 2,
        "trace events preserve callback parity, aliases, time/delta, and VCD hits");

    SystemVerilogCovergroupInstance event_instance;
    event_instance.declaration_identity = event_group.canonical_identity;
    event_instance.runtime_identity = "event-instance";
    SystemVerilogCoverageExecutionState event_state;
    std::vector<Diagnostic> event_diagnostics;
    const auto event_execution = execute_systemverilog_covergroup_sample(
        event_instance,
        event_group,
        SystemVerilogCoverageSampleTrigger::Event,
        SystemVerilogCoverageExecutionMode::Interpreter,
        execution_input,
        std::span<const SystemVerilogCoverageCallback> { },
        event_state,
        event_diagnostics);
    require(
        event_execution.accepted
            && event_execution.events.size() == 3
            && event_diagnostics.empty(),
        "event-driven sampling executes through the shared callback scheduler");
    const auto event_explicit_execution = execute_systemverilog_covergroup_sample(
        event_instance,
        event_group,
        SystemVerilogCoverageSampleTrigger::Explicit,
        SystemVerilogCoverageExecutionMode::Interpreter,
        execution_input,
        std::span<const SystemVerilogCoverageCallback> { },
        event_state,
        event_diagnostics);
    require(
        event_explicit_execution.accepted
            && event_explicit_execution.events.size() == 3
            && event_diagnostics.empty(),
        "event-sampled covergroups also retain the predefined explicit sample method");

    SystemVerilogCovergroupInstance explicit_instance;
    explicit_instance.declaration_identity = explicit_group.canonical_identity;
    explicit_instance.runtime_identity = "explicit-instance";
    SystemVerilogCoverageExecutionState explicit_state;
    std::vector<Diagnostic> explicit_diagnostics;
    std::optional<SystemVerilogCoverageExecutionResult> nested_execution;
    const std::vector<SystemVerilogCoverageCallback> reentrant_callback {
        [&](const SystemVerilogCoverageCallbackEvent& event) {
            if (event.kind != SystemVerilogCoverageCallbackKind::PreSample) {
                return;
            }
            nested_execution = execute_systemverilog_covergroup_sample(
                explicit_instance,
                explicit_group,
                SystemVerilogCoverageSampleTrigger::Explicit,
                SystemVerilogCoverageExecutionMode::Interpreter,
                execution_input,
                std::span<const SystemVerilogCoverageCallback> { },
                explicit_state,
                explicit_diagnostics);
        }
    };
    const auto explicit_execution = execute_systemverilog_covergroup_sample(
        explicit_instance,
        explicit_group,
        SystemVerilogCoverageSampleTrigger::Explicit,
        SystemVerilogCoverageExecutionMode::Interpreter,
        execution_input,
        reentrant_callback,
        explicit_state,
        explicit_diagnostics);
    require(
        explicit_execution.accepted
            && nested_execution
            && nested_execution->reentrant_rejected
            && explicit_instance.bin_hits.size() == 1
            && explicit_instance.bin_hits.front().hit_count == 1
            && explicit_diagnostics.size() == 1
            && explicit_diagnostics.front().code == "FSIM-SV-COV-003",
        "reentrant callbacks reject before mutation while the outer sample completes");

    std::vector<SystemVerilogCoverageCallbackEvent> illegal_events;
    const std::vector<SystemVerilogCoverageCallback> illegal_callback {
        [&](const SystemVerilogCoverageCallbackEvent& event) {
            illegal_events.push_back(event);
        }
    };
    const std::vector<SystemVerilogCovergroupSampleInput> illegal_input {
        { 0U, { 2, 0U, 64U } }
    };
    std::vector<Diagnostic> illegal_execution_diagnostics;
    const auto illegal_execution = execute_systemverilog_covergroup_sample(
        explicit_instance,
        explicit_group,
        SystemVerilogCoverageSampleTrigger::Explicit,
        SystemVerilogCoverageExecutionMode::LlvmO2,
        illegal_input,
        illegal_callback,
        explicit_state,
        illegal_execution_diagnostics);
    require(
        illegal_execution.accepted
            && std::ranges::any_of(
                illegal_events,
                [](const SystemVerilogCoverageCallbackEvent& event) {
                    return event.kind
                        == SystemVerilogCoverageCallbackKind::IllegalBin;
                })
            && illegal_execution_diagnostics.size() == 1
            && illegal_execution_diagnostics.front().code == "FSIM-SV-COV-001",
        "illegal-bin callbacks follow the hit and retain backend parity");
    std::vector<Diagnostic> trigger_diagnostics;
    const auto wrong_trigger = execute_systemverilog_covergroup_sample(
        explicit_instance,
        explicit_group,
        SystemVerilogCoverageSampleTrigger::Event,
        SystemVerilogCoverageExecutionMode::Interpreter,
        execution_input,
        std::span<const SystemVerilogCoverageCallback> { },
        explicit_state,
        trigger_diagnostics);
    require(
        wrong_trigger.trigger_rejected
            && !wrong_trigger.accepted
            && trigger_diagnostics.size() == 1
            && trigger_diagnostics.front().code == "FSIM-SV-COV-004",
        "sampling-profile mismatches reject before callbacks or mutation");

    test_systemverilog_coverage_resources_and_persistence(
        explicit_group, execution_input);
}

} // namespace fsim::tests::frontend

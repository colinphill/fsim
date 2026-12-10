// SPDX-License-Identifier: Apache-2.0
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/vcd_writer.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

struct TemporaryDirectory {
    std::filesystem::path path;

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

struct Capture {
    fsim::runtime::RunResult result;
    std::array<std::string, 23> values;
    fsim::runtime::simir::ContainerValue returned;
    fsim::runtime::simir::ContainerValue qualified_returned;
    fsim::runtime::simir::ContainerValue selected;
    fsim::runtime::simir::ContainerValue dynamic_returned;
    fsim::runtime::simir::ContainerValue queue_returned;
    fsim::runtime::simir::ContainerValue associative_returned;
    fsim::runtime::simir::ContainerValue partial_queue_first;
    fsim::runtime::simir::ContainerValue partial_queue_second;
    fsim::runtime::simir::ContainerValue conditional_returned;
    fsim::runtime::simir::ContainerValue located_returned;
    std::vector<std::string> keys;
    std::vector<fsim::runtime::simir::ExecutionPoint> points;
    std::vector<std::string> locals;
    std::string vcd;
    std::string recursive;
    std::size_t compiled_processes { };
    std::size_t compiled_modules { };
    fsim::app::NativeCacheStatistics cache;
};

fsim::project::Config make_config(
    const std::filesystem::path& directory,
    const std::filesystem::path& package_source,
    const std::filesystem::path& top_source,
    const fsim::project::Optimization optimization)
{
    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = "sv-functions";
    config.project.top = "sv:work.function_top";
    config.project.time_resolution = "1ns";
    config.build.optimization = optimization;
    config.build.cache_path = directory
        / (optimization == fsim::project::Optimization::o0
                ? "cache-o0"
                : "cache-o2");
    config.run.max_deltas = 1000;

    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::system_verilog;
    sources.standard = "2017";
    sources.library = "work";
    sources.compilation_unit = "file";
    sources.files = { package_source, top_source };
    config.source_sets.push_back(std::move(sources));
    return config;
}

void print_diagnostics(
    const fsim::diagnostic::Engine& diagnostics)
{
    for (const auto& diagnostic : diagnostics.diagnostics()) {
        std::cerr << diagnostic.span.path << ':'
                  << diagnostic.span.begin.line << ':'
                  << diagnostic.span.begin.column << ": "
                  << diagnostic.code << ": "
                  << diagnostic.message << '\n';
    }
}

Capture run_once(
    const fsim::project::Config& config,
    const fsim::app::SimulationEngine engine)
{
    fsim::diagnostic::Engine diagnostics;
    auto project = fsim::app::build_project(config, diagnostics);
    if (!project) {
        print_diagnostics(diagnostics);
    }
    assert(project);
    assert(project->design.specializations().size() == 1);

    Capture capture;
    capture.keys = project->specialization_cache_keys;
    assert(project->design.processes().size() == 1);
    // The debug locals the process's calls reach: its own (calls lowered
    // inline) and, transitively, those of the shared subprogram programs it
    // invokes (gate BF P1).
    {
        const auto& subprograms = project->design.subprograms();
        std::vector<const fsim::runtime::simir::Process*> work {
            &project->design.processes().front()
        };
        std::vector<std::uint8_t> seen(subprograms.size(), 0U);
        while (!work.empty()) {
            const auto* program = work.back();
            work.pop_back();
            for (const auto& local : program->debug_locals) {
                capture.locals.push_back(local.name);
            }
            for (const auto& local : program->debug_container_locals) {
                capture.locals.push_back(local.name);
            }
            for (std::size_t index = 0U; index < program->operations.size();
                 ++index) {
                const auto operation = program->operations.expanded(index);
                if (const auto* invoke = fsim::runtime::simir::operation_get_if<
                        fsim::runtime::simir::InvokeSubprogram>(&operation);
                    invoke != nullptr && invoke->callee < subprograms.size()
                    && seen[invoke->callee] == 0U) {
                    seen[invoke->callee] = 1U;
                    work.push_back(&subprograms[invoke->callee]);
                }
            }
        }
    }

    fsim::app::Simulation simulation {
        std::move(*project), config.run.max_deltas, engine
    };
    capture.compiled_processes = simulation.compiled_process_count();
    capture.compiled_modules = simulation.compiled_module_count();
    capture.cache = simulation.native_cache_statistics();
    simulation.set_execution_point_hook(
        [&capture](
            fsim::runtime::Scheduler&,
            const fsim::runtime::simir::ExecutionPoint& point) {
            capture.points.push_back(point);
        });

    constexpr std::array<std::string_view, 23> paths {
        "function_top.imported_result",
        "function_top.qualified_result",
        "function_top.array_witness",
        "function_top.reset_witness",
        "function_top.nonstatic_witness",
        "function_top.nonstatic_reset_witness",
        "function_top.task_witness",
        "function_top.consumer_query",
        "function_top.consumer_reduction",
        "function_top.consumer_condition",
        "function_top.dynamic_equality",
        "function_top.queue_case_equality",
        "function_top.conditional_case_inequality",
        "function_top.membership_value",
        "function_top.membership_package",
        "function_top.membership_wildcard",
        "function_top.membership_unknown",
        "function_top.case_inside_value",
        "function_top.case_inside_package",
        "function_top.case_inside_unknown",
        "function_top.case_matches_value",
        "function_top.case_matches_package",
        "function_top.case_matches_unknown"
    };
    std::array<fsim::runtime::simir::SignalId, paths.size()>
        signals { };
    for (std::size_t index = 0; index < paths.size(); ++index) {
        const auto signal = simulation.find_signal(paths[index]);
        assert(signal);
        signals[index] = *signal;
    }
    std::ostringstream vcd_output;
    fsim::runtime::VcdWriter vcd { vcd_output, "1ns", 32 };
    const auto witness_trace = vcd.declare_signal(
        "function_top.array_witness", 8);
    const auto nonstatic_witness_trace = vcd.declare_signal(
        "function_top.nonstatic_witness", 8);
    const auto consumer_trace = vcd.declare_signal(
        "function_top.consumer_condition", 8);
    const auto membership_trace = vcd.declare_signal(
        "function_top.membership_value", 1);
    const auto case_inside_trace = vcd.declare_signal(
        "function_top.case_inside_value", 4);
    const auto case_matches_trace = vcd.declare_signal(
        "function_top.case_matches_value", 4);
    vcd.begin(simulation.now());
    vcd.change(
        witness_trace, simulation.read_signal(signals[2]));
    vcd.change(
        nonstatic_witness_trace,
        simulation.read_signal(signals[4]));
    vcd.change(consumer_trace, simulation.read_signal(signals[9]));
    vcd.change(membership_trace, simulation.read_signal(signals[13]));
    vcd.change(case_inside_trace, simulation.read_signal(signals[17]));
    vcd.change(case_matches_trace, simulation.read_signal(signals[20]));
    simulation.set_signal_change_hook(
        [&](const fsim::runtime::simir::SignalId signal,
            const fsim::runtime::PackedLogic4& value,
            const fsim::runtime::SimulationTick time,
            const std::uint64_t) {
            if (signal == signals[2]) {
                vcd.set_time(time);
                vcd.change(witness_trace, value);
            } else if (signal == signals[4]) {
                vcd.set_time(time);
                vcd.change(nonstatic_witness_trace, value);
            } else if (signal == signals[9]) {
                vcd.set_time(time);
                vcd.change(consumer_trace, value);
            } else if (signal == signals[13]) {
                vcd.set_time(time);
                vcd.change(membership_trace, value);
            } else if (signal == signals[17]) {
                vcd.set_time(time);
                vcd.change(case_inside_trace, value);
            } else if (signal == signals[20]) {
                vcd.set_time(time);
                vcd.change(case_matches_trace, value);
            }
        });
    capture.result = simulation.run();
    vcd.flush();
    capture.vcd = vcd_output.str();
    for (std::size_t index = 0; index < signals.size(); ++index) {
        capture.values[index] = simulation.read_signal(signals[index]).to_msb_string();
    }
    const auto recursive = simulation.find_signal(
        "function_top.recursive_witness");
    assert(recursive);
    capture.recursive = simulation.read_signal(*recursive).to_msb_string();
    const auto returned = simulation.design().find_container(
        "function_top.returned");
    const auto selected = simulation.design().find_container(
        "function_top.selected");
    const auto qualified_returned = simulation.design().find_container(
        "function_top.qualified_returned");
    const auto dynamic_returned = simulation.design().find_container(
        "function_top.dynamic_returned");
    const auto queue_returned = simulation.design().find_container(
        "function_top.queue_returned");
    const auto associative_returned = simulation.design().find_container(
        "function_top.associative_returned");
    const auto partial_queue_first = simulation.design().find_container(
        "function_top.partial_queue_first");
    const auto partial_queue_second = simulation.design().find_container(
        "function_top.partial_queue_second");
    const auto conditional_returned = simulation.design().find_container(
        "function_top.conditional_returned");
    const auto located_returned = simulation.design().find_container(
        "function_top.located_returned");
    assert(
        returned && qualified_returned && selected
        && dynamic_returned && queue_returned
        && associative_returned && partial_queue_first
        && partial_queue_second && conditional_returned
        && located_returned);
    capture.returned = simulation.read_container_object(*returned);
    capture.qualified_returned = simulation.read_container_object(*qualified_returned);
    capture.selected = simulation.read_container_object(*selected);
    capture.dynamic_returned = simulation.read_container_object(*dynamic_returned);
    capture.queue_returned = simulation.read_container_object(*queue_returned);
    capture.associative_returned = simulation.read_container_object(*associative_returned);
    capture.partial_queue_first = simulation.read_container_object(*partial_queue_first);
    capture.partial_queue_second = simulation.read_container_object(*partial_queue_second);
    capture.conditional_returned = simulation.read_container_object(*conditional_returned);
    capture.located_returned = simulation.read_container_object(*located_returned);
    return capture;
}

void verify(
    const Capture& capture,
    const std::array<std::string, 23>& expected)
{
    assert(capture.result.status == fsim::runtime::RunStatus::stopped);
    assert(capture.result.time == 1);
    if (capture.values != expected) {
        for (std::size_t index = 0; index < expected.size(); ++index) {
            std::cerr << "function value " << index << " expected "
                      << expected[index] << " observed "
                      << capture.values[index] << '\n';
        }
        const auto print_container = [](const std::string_view name,
                                         const auto& value) {
            std::cerr << name << " size " << value.elements.size()
                      << " values";
            for (const auto& element : value.elements) {
                std::cerr << ' ' << element.low_word().aval;
            }
            std::cerr << '\n';
        };
        print_container("dynamic", capture.dynamic_returned);
        print_container("queue", capture.queue_returned);
        print_container("associative", capture.associative_returned);
    }
    assert(capture.values == expected);
    std::string expected_recursive(137, '0');
    expected_recursive[0] = '1';
    expected_recursive[64] = '1';
    expected_recursive[133] = '1';
    expected_recursive[136] = '1';
    assert(capture.recursive == expected_recursive);
    const auto calls = std::ranges::count_if(
        capture.points,
        [](const auto& point) {
            return point.kind
                == fsim::runtime::simir::ExecutionPointKind::call;
        });
    // The depth-four recursive call tree contributes 31 boundaries; the
    // remaining direct, nested-container, and unknown-conditional calls
    // contribute 57.  Unknown conditional container expressions execute
    // both alternatives before the four-state merge.
    constexpr std::size_t expected_call_points = 88U;
    if (calls != expected_call_points) {
        std::cerr << "unexpected function call point count: "
                  << calls << '\n';
    }
    assert(calls == expected_call_points);
    // `failing(8'd0)` is a user function call in procedural code, not a
    // constant expression context: its two calls are lowered and run when
    // the expression does (IEEE 1800-2023 13.4.3), whether the call is
    // lowered inline or invokes a shared subprogram program (gate BF P1).
    // Its body is lowered: the formal of `failing` is a debug local the
    // process's calls reach (inline or in the shared program), and the run
    // makes its calls (the call points above count them).
    const bool failing_lowered = std::ranges::find(
        capture.locals, "failing.divisor") != capture.locals.end();
    if (!failing_lowered) {
        std::cerr << "debug locals reached:";
        for (const auto& name : capture.locals) {
            std::cerr << ' ' << name;
        }
        std::cerr << '\n';
    }
    assert(failing_lowered);
    assert(std::ranges::find(
               capture.locals, "inner.temporary")
        != capture.locals.end());
    assert(std::ranges::find(
               capture.locals, "relay.relay")
        != capture.locals.end());
    assert(std::ranges::find(
               capture.locals, "nested_dynamic.nested_dynamic")
        != capture.locals.end());
    assert(std::ranges::find(
               capture.locals, "nested_dynamic.scratch")
        != capture.locals.end());
    assert(
        capture.returned.type.fixed
        && capture.returned.type.index_left == 10
        && capture.returned.type.index_right == 7
        && capture.returned.elements.size() == 4
        && capture.qualified_returned.type.fixed
        && capture.qualified_returned.type.index_left == 3
        && capture.qualified_returned.type.index_right == 0
        && capture.qualified_returned.elements.size() == 4
        && capture.selected.type.fixed
        && capture.selected.type.index_left == 5
        && capture.selected.type.index_right == 0
        && capture.selected.elements.size() == 6);
    for (std::size_t ordinal = 0; ordinal < 4; ++ordinal) {
        const auto expected_element = UINT64_C(41) + ordinal
            + (expected[0] == "00101011" ? UINT64_C(1) : UINT64_C(0));
        assert(
            capture.returned.elements[ordinal].low_word().aval
            == expected_element);
        const auto shifted_expected = ordinal < 3
            ? expected_element + 1U
            : UINT64_C(0xee);
        assert(
            capture.selected.elements[ordinal + 1]
                .low_word()
                .aval
            == shifted_expected);
        const auto qualified_expected = UINT64_C(2) + ordinal
            + (expected[0] == "00101011"
                    ? UINT64_C(1)
                    : UINT64_C(0));
        if (capture.qualified_returned.elements[ordinal]
                .low_word()
                .aval
            != qualified_expected) {
            std::cerr << "qualified return ordinal " << ordinal
                      << " expected " << qualified_expected
                      << " observed "
                      << capture.qualified_returned.elements[ordinal]
                             .low_word()
                             .aval
                      << '\n';
        }
        assert(
            capture.qualified_returned.elements[ordinal]
                .low_word()
                .aval
            == qualified_expected);
    }
    assert(
        capture.selected.elements.front().low_word().aval == 0xee
        && capture.selected.elements.back().low_word().aval == 0xee
        && capture.vcd.find(
               expected[2] == "00101100"
                   ? "b00101100"
                   : "b00101101")
            != std::string::npos
        && capture.vcd.find("b01001011") != std::string::npos
        && capture.vcd.find("membership_value") != std::string::npos
        && capture.vcd.find("case_inside_value") != std::string::npos
        && capture.vcd.find("case_matches_value") != std::string::npos);
    const auto avals = [](const auto& value) {
        std::vector<std::uint64_t> result;
        for (const auto& element : value.elements) {
            result.push_back(element.low_word().aval);
        }
        return result;
    };
    assert(
        !capture.dynamic_returned.type.fixed
        && !capture.dynamic_returned.type.queue
        && !capture.dynamic_returned.type.associative
        && avals(capture.dynamic_returned)
            == std::vector<std::uint64_t>({ 51, 52, 53 }));
    assert(
        capture.queue_returned.type.queue
        && capture.queue_returned.type.maximum_elements
            == std::optional<std::uint32_t> { 4 }
        && avals(capture.queue_returned)
            == std::vector<std::uint64_t>({ 61, 62, 63 })
        && capture.partial_queue_first == capture.queue_returned
        && capture.partial_queue_second.elements.empty());
    assert(
        capture.associative_returned.type.associative
        && capture.associative_returned.keys.size() == 2
        && capture.associative_returned.keys[0].low_word().aval
            == UINT64_C(0xfffffffe)
        && capture.associative_returned.keys[1].low_word().aval == 5
        && avals(capture.associative_returned)
            == std::vector<std::uint64_t>({ 71, 75 }));
    assert(
        avals(capture.conditional_returned)
            == std::vector<std::uint64_t>({ 51, 0, 53 })
        && avals(capture.located_returned)
            == std::vector<std::uint64_t>({ 62, 63 })
        && capture.vcd.find("b00000000") != std::string::npos);
}

bool same_points(
    const std::vector<fsim::runtime::simir::ExecutionPoint>& left,
    const std::vector<fsim::runtime::simir::ExecutionPoint>& right)
{
    return std::ranges::equal(
        left,
        right,
        [](const auto& first, const auto& second) {
            return first.process == second.process
                && first.instruction == second.instruction
                && first.kind == second.kind
                && first.source == second.source;
        });
}

} // namespace

int main()
{
    const auto serial = std::chrono::steady_clock::now().time_since_epoch().count();
    TemporaryDirectory directory {
        std::filesystem::temp_directory_path()
        / ("fsim-sv-functions-" + std::to_string(serial))
    };
    std::filesystem::create_directories(directory.path);
    const auto package_source = directory.path / "function_package.sv";
    const auto top_source = directory.path / "function_top.sv";

    const auto write_package =
        [&](const unsigned increment) {
            std::ofstream output(
                package_source,
                std::ios::binary | std::ios::trunc);
            output
                << "package function_pkg;\n"
                << "  typedef int key_t;\n"
                << "  function automatic logic [7:0] package_step(\n"
                << "      input logic [7:0] value);\n"
                << "    return value + " << increment << ";\n"
                << "  endfunction\n"
                << "  function automatic logic [7:0] package_words[3:0](\n"
                << "      input logic [7:0] value);\n"
                << "    package_words[3] = value + " << increment << ";\n"
                << "    package_words[2] = value + " << increment + 1 << ";\n"
                << "    package_words[1] = value + " << increment + 2 << ";\n"
                << "    package_words[0] = value + " << increment + 3 << ";\n"
                << "  endfunction\n"
                << "  function automatic byte package_dynamic[](\n"
                << "      input byte value[]);\n"
                << "    return value;\n"
                << "  endfunction\n"
                << "  function automatic byte package_queue[$:3](\n"
                << "      input byte value[$:3]);\n"
                << "    package_queue = value;\n"
                << "  endfunction\n"
                << "  function automatic byte package_associative[key_t](\n"
                << "      input byte value[key_t]);\n"
                << "    return value;\n"
                << "  endfunction\n"
                << "endpackage\n";
            assert(output.good());
        };
    write_package(1);
    {
        std::ofstream output(top_source, std::ios::binary);
        output << R"(
module function_top #(
    parameter int RETURN_LEFT = 10,
    parameter int QUEUE_MAXIMUM = 3);
  import function_pkg::*;

  function automatic int constant_failing(input int divisor);
    return 1 / divisor;
  endfunction

  function automatic int width_for(input int value);
    logic [31:0] width;
    width = 4;
    for (int index = 0; index < 2; index++)
      width = width + 2;
    case (value) inside
      1, [5:5], constant_failing(0): return width;
      default: return 4;
    endcase
  endfunction

  localparam int WIDTH = width_for(5);
  logic [WIDTH-1:0] imported_result;
  logic [WIDTH-1:0] qualified_result;
  logic [7:0] returned[RETURN_LEFT:RETURN_LEFT-3];
  logic [7:0] qualified_returned[3:0];
  logic [7:0] selected[5:0];
  logic [7:0] partial_first[3:0];
  logic [7:0] partial_second[3:0];
  logic [7:0] array_witness;
  logic reset_witness;
  byte dynamic_source[];
  byte dynamic_returned[];
  byte queue_source[$:QUEUE_MAXIMUM];
  byte queue_returned[$:QUEUE_MAXIMUM];
  byte associative_source[key_t];
  byte associative_returned[key_t];
  byte partial_queue_first[$:QUEUE_MAXIMUM];
  byte partial_queue_second[$:QUEUE_MAXIMUM];
  byte consumer_alternative[];
  byte conditional_returned[];
  byte located_returned[$];
  logic [7:0] nonstatic_witness;
  logic nonstatic_reset_witness;
  logic [7:0] task_witness;
  logic [31:0] consumer_query;
  logic [7:0] consumer_reduction;
  logic [7:0] consumer_condition;
  logic dynamic_equality;
  logic queue_case_equality;
  logic conditional_case_inequality;
  logic membership_value;
  logic membership_package;
  logic membership_wildcard;
  logic membership_unknown;
  logic [3:0] case_inside_value;
  logic [3:0] case_inside_package;
  logic [3:0] case_inside_unknown;
  logic [3:0] case_matches_value;
  logic [3:0] case_matches_package;
  logic [3:0] case_matches_unknown;
  logic [136:0] recursive_witness;

  function automatic logic [136:0] recursive_mix(
      input int depth,
      input logic [136:0] retained);
    logic [136:0] first;
    if (depth == 0)
      return retained;
    first = recursive_mix(depth - 1, retained);
    return first ^ recursive_mix(depth - 1, '0);
  endfunction

  function automatic logic [WIDTH-1:0] inner(
      input logic [WIDTH-1:0] value);
    logic [WIDTH-1:0] temporary;
    begin : calculate
      temporary = value;
      for (int index = 0; index < 2; index++)
        temporary = temporary + 1;
      case (value[0])
        1'b0: temporary = temporary - 1;
        default: temporary = temporary - 1;
      endcase
      if (value == value)
        return temporary;
      return value;
    end
  endfunction

  function automatic logic [WIDTH-1:0] outer(
      input logic [WIDTH-1:0] value);
    outer = inner(value);
  endfunction

  function automatic logic [WIDTH-1:0] failing(
      input logic [WIDTH-1:0] divisor);
    return 8'hff / divisor;
  endfunction

  function automatic logic [7:0] relay[
      RETURN_LEFT:RETURN_LEFT-3](
      input logic [7:0] value);
    return package_words(value);
  endfunction

  function automatic logic [7:0] slice_return[3:0](
      input logic [7:0] value[
          RETURN_LEFT:RETURN_LEFT-3]);
    return value[RETURN_LEFT -: 4];
  endfunction

  function automatic logic [7:0] partial[3:0](
      input logic complete);
    partial[3] = 8'h91;
    if (complete) begin
      partial[2] = 8'h82;
      partial[1] = 8'h73;
      partial[0] = 8'h64;
    end
  endfunction

  function automatic byte nested_dynamic[](
      input byte value[]);
    byte scratch[];
    scratch = package_dynamic(value);
    return package_dynamic(scratch);
  endfunction

  function automatic byte partial_queue[$:QUEUE_MAXIMUM](
      input logic complete,
      input byte value[$:QUEUE_MAXIMUM]);
    if (complete)
      partial_queue = value;
  endfunction

  task automatic consume_queue(
      input byte value[$:QUEUE_MAXIMUM],
      output logic [7:0] observed);
    observed = value[1];
  endtask

  initial begin
    recursive_witness = '0;
    recursive_witness[136] = 1'b1;
    recursive_witness[72] = 1'b1;
    recursive_witness[3] = 1'b1;
    recursive_witness[0] = 1'b1;
    recursive_witness = recursive_mix(4, recursive_witness);
    imported_result = package_step(outer(8'd40));
    qualified_result =
        function_pkg::package_step(outer(8'd1));
    returned = relay(8'd40);
    qualified_returned =
        function_pkg::package_words(8'd1);
    selected = '{default: 8'hee};
    selected[4 -: 4] = slice_return(returned);
    selected[4 -: 4] =
        slice_return(selected[3 -: 4]);
    partial_first = partial(1'b1);
    partial_second = partial(1'b0);
    dynamic_source = '{51, 52, 53};
    queue_source = '{61, 62, 63};
    associative_source = '{-2: 71, 5: 75};
    consumer_alternative = '{51, 99, 53};
    dynamic_returned = nested_dynamic(dynamic_source);
    queue_returned =
        function_pkg::package_queue(queue_source);
    associative_returned =
        package_associative(associative_source);
    partial_queue_first = partial_queue(1'b1, queue_source);
    partial_queue_second = partial_queue(1'b0, queue_source);
    array_witness = selected[2];
    reset_witness =
        $isunknown(partial_second[2])
        && $isunknown(partial_second[1])
        && $isunknown(partial_second[0]);
    nonstatic_witness = associative_returned[5];
    nonstatic_reset_witness =
        partial_queue_first.size() == 3
        && partial_queue_second.size() == 0;
    consume_queue(package_queue(queue_source), task_witness);
    consumer_query = $bits(nested_dynamic(dynamic_source))
        + package_queue(queue_source).size();
    consumer_reduction =
        nested_dynamic(dynamic_source).sum() with (
            item.index == 1 ? item : 0);
    conditional_returned = 1'bx
        ? nested_dynamic(dynamic_source)
        : package_dynamic(consumer_alternative);
    consumer_condition = conditional_returned[1];
    located_returned =
        package_queue(queue_source).find() with (item > 61);
    dynamic_equality =
        nested_dynamic(dynamic_source)
        == package_dynamic(dynamic_source);
    queue_case_equality =
        package_queue(queue_source) === package_queue(queue_source);
    conditional_case_inequality =
        (1'bx ? nested_dynamic(dynamic_source)
              : package_dynamic(consumer_alternative))
        !== nested_dynamic(dynamic_source);
    membership_value = outer(8'd40) inside {
        8'd1, [8'd40:8'd42], failing(8'd0)};
    membership_package =
        package_step(imported_result) inside {[8'd40:8'd45]};
    membership_wildcard =
        8'ha5 inside {8'b10xz_0101};
    membership_unknown =
        8'bx001_0001 inside {8'b0001_0001};
    case (outer(8'd40)) inside
      8'd1, [8'd40:8'd42], failing(8'd0):
        case_inside_value = 4'h1;
      default: case_inside_value = 4'hf;
    endcase
    case (package_step(imported_result)) inside
      [8'd40:8'd45]: case_inside_package = 4'h2;
      default: case_inside_package = 4'hf;
    endcase
    case (8'bx001_0001) inside
      8'b0001_0001: case_inside_unknown = 4'h3;
      8'bxxxx_xxxx: case_inside_unknown = 4'h4;
      default: case_inside_unknown = 4'hf;
    endcase
    case (imported_result) matches
      8'd42: case_matches_value = 4'h1;
      .*: case_matches_value = 4'hf;
    endcase
    case (qualified_result) matches
      8'd3: case_matches_package = 4'h2;
      .*: case_matches_package = 4'hf;
    endcase
    case (8'bx001_0001) matches
      8'bx001_0001: case_matches_unknown = 4'h3;
      .*: case_matches_unknown = 4'h4;
    endcase
    #1;
    $finish;
  end
endmodule
)";
        assert(output.good());
    }

    std::vector<std::string> baseline_o2_keys;
    for (const auto optimization :
        { fsim::project::Optimization::o0,
            fsim::project::Optimization::o2 }) {
        const auto config = make_config(
            directory.path,
            package_source,
            top_source,
            optimization);
        const auto reference = run_once(config, fsim::app::SimulationEngine::interpreter);
        const auto cold = run_once(config, fsim::app::SimulationEngine::compiled);
        const auto warm = run_once(config, fsim::app::SimulationEngine::compiled);
        const std::array<std::string, 23> expected {
            "00101010", "00000011", "00101100", "1",
            "01001011", "1", "00111110",
            "00000000000000000000000000011011",
            "00110100", "00000000", "1", "1", "1",
            "1", "1", "1", "X", "0001", "0010", "0100",
            "0001", "0010", "0011"
        };
        verify(reference, expected);
        verify(cold, expected);
        verify(warm, expected);
        assert(same_points(reference.points, cold.points));
        assert(same_points(cold.points, warm.points));
        assert(reference.keys == cold.keys);
        assert(cold.keys == warm.keys);
        if (optimization == fsim::project::Optimization::o2) {
            baseline_o2_keys = warm.keys;
        }
        assert(cold.compiled_processes == 0);
        assert(cold.compiled_modules == 0);
    }

    write_package(2);
    const auto changed = run_once(
        make_config(
            directory.path,
            package_source,
            top_source,
            fsim::project::Optimization::o2),
        fsim::app::SimulationEngine::compiled);
    verify(
        changed,
        { "00101011", "00000100", "00101101", "1",
            "01001011", "1", "00111110",
            "00000000000000000000000000011011",
            "00110100", "00000000", "1", "1", "1",
            "1", "1", "1", "X", "0001", "0010", "0100",
            "1111", "1111", "0011" });
    assert(baseline_o2_keys.size() == 1);
    assert(changed.keys.size() == 1);
    assert(changed.keys.front() != baseline_o2_keys.front());
#if defined(FSIM_HAS_LLVM)
    // The edit changes the kernel's bindings (constants), not its template
    // code, so the earlier runs' code is reused; the verify above proves
    // the edit took effect (REPLAN C2, owner 12-10 "hits > 0").
    assert(changed.cache.hits > 0);
#endif
    return 0;
}

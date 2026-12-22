// SPDX-License-Identifier: Apache-2.0
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/app/design_artifact.hpp"
#include "fsim/runtime/fst_reader.hpp"
#include "fsim/runtime/fst_value_encoder.hpp"
#include "fsim/runtime/fst_writer.hpp"
#include "fsim/runtime/vcd_writer.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

void test_fst_reader_vcd_equivalence()
{
    using namespace fsim::runtime;
    TraceDeclarationBuilder builder;
    const auto bit = builder.add_variable("top.bit", 1U);
    const auto bus = builder.add_variable("top.bus", 4U);
    const auto model = std::move(builder).freeze();
    std::ostringstream vcd_text;
    VcdWriter vcd { vcd_text };
    const auto handles = vcd.declare_model(model);
    vcd.begin(2U);
    std::ostringstream fst_bytes(std::ios::binary);
    FstWriter fst { fst_bytes };
    fst.declare(model);
    fst.begin(2U);
    const auto emit = [&](const TraceSignalId signal,
                          const SimulationTick time,
                          const std::string_view value) {
        const auto packed = PackedLogic4::from_msb_string(value);
        const TraceEvent event {
            signal, time, 0U, TraceRegion::Active, time
        };
        vcd.set_event(event);
        vcd.change(handles.at(signal.value - 1U), packed);
        fst.change(event, encode_fst_logic_value(packed));
    };
    emit(bit, 2U, "0");
    emit(bus, 3U, "10xz");
    emit(bit, 4U, "1");
    vcd.flush();
    fst.close(4U);

    const auto read = read_fst(fst_bytes.str());
    assert(read.ok());
    assert(read.trace->initial_time == 2U);
    assert(read.trace->final_time == 4U);
    assert(read.trace->timestamps
        == std::vector<SimulationTick>({ 2U, 3U, 4U }));
    assert(read.trace->values.size() == 3U);
    assert(read.trace->values[0].signal == bit);
    assert(read.trace->values[0].payload == "0");
    assert(read.trace->values[1].signal == bit);
    assert(read.trace->values[1].payload == "1");
    assert(read.trace->values[2].signal == bus);
    assert(read.trace->values[2].payload == "10xz");
    assert(vcd_text.str().find("#2") != std::string::npos);
    assert(vcd_text.str().find("b10xz") != std::string::npos);
    assert(vcd_text.str().find("#4") != std::string::npos);
}

struct TemporaryDirectory {
    std::filesystem::path path;
    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

fsim::project::Config config_for(
    const std::filesystem::path& directory,
    const std::filesystem::path& source,
    const fsim::project::Optimization optimization)
{
    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = "vcd-control-test";
    config.project.top = "sv:work.vcd_control_test";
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
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));
    return config;
}

std::string execute(
    fsim::app::BuiltProject project,
    const fsim::app::SimulationEngine engine,
    const std::filesystem::path& output)
{
    {
        fsim::app::Simulation simulation { std::move(project), 1000, engine };
        const auto compiled = simulation.compiled_process_count();
        const auto result = simulation.run();
        assert(result.status == fsim::runtime::RunStatus::completed);
        if (engine == fsim::app::SimulationEngine::compiled) {
            assert(compiled == 0);
        }
    }
    std::ifstream input(output, std::ios::binary);
    assert(input);
    return { std::istreambuf_iterator<char> { input }, { } };
}

std::string run_once(
    const fsim::project::Config& config,
    const fsim::app::SimulationEngine engine,
    const std::filesystem::path& output)
{
    fsim::diagnostic::Engine diagnostics;
    auto project = fsim::app::build_project(config, diagnostics);
    if (!project) {
        for (const auto& diagnostic : diagnostics.diagnostics()) {
            std::cerr << diagnostic.code << ": " << diagnostic.message << '\n';
        }
    }
    assert(project);
    const auto encoded = fsim::app::serialize_runtime_state(
        project->design, diagnostics);
    assert(encoded && !diagnostics.has_error());
    auto restored = fsim::app::deserialize_runtime_state(
        *encoded, "vcd-control-runtime", diagnostics);
    assert(restored && !diagnostics.has_error());
    assert(fsim::app::serialize_runtime_state(*restored, diagnostics)
        == encoded);
    project->design = std::move(*restored);
    return execute(std::move(*project), engine, output);
}

void check_trace(const std::string& trace)
{
    const auto contains = [&](const std::string_view text) {
        return trace.find(text) != std::string::npos;
    };
    assert(contains("$timescale 1ns $end"));
    assert(contains("$scope module vcd_control_test $end"));
    assert(contains("$var reg 137"));
    assert(contains("$dumpvars\n"));
    assert(contains("$dumpoff\n"));
    assert(contains("$dumpon\n"));
    assert(contains("$dumpall\n"));
    assert(contains("#1\n"));
    assert(contains("#2\n"));
    assert(contains("#3\n"));
    assert(contains(std::string(137, 'x')));
    assert(contains(std::string(137, '1')));
    assert(!contains("ignored"));
}

void test_vcd_controls(
    const std::filesystem::path& directory,
    const std::filesystem::path& source,
    const fsim::project::Optimization optimization)
{
    const auto config = config_for(directory, source, optimization);
    const auto output = directory / "hdl-control.vcd";
    const auto interpreted = run_once(
        config, fsim::app::SimulationEngine::interpreter, output);
    check_trace(interpreted);
    const auto compiled = run_once(
        config, fsim::app::SimulationEngine::compiled, output);
    check_trace(compiled);
    assert(interpreted == compiled);
}

void test_invalid_vcd_control(const std::filesystem::path& directory)
{
    const auto source = directory / "invalid_vcd_control.sv";
    std::ofstream(source) << R"(
module vcd_control_test;
  initial $dumplimit;
endmodule
)";
    auto config = config_for(
        directory, source, fsim::project::Optimization::o0);
    fsim::diagnostic::Engine diagnostics;
    const auto project = fsim::app::build_project(config, diagnostics);
    assert(!project && diagnostics.has_error());
    assert(std::ranges::any_of(
        diagnostics.diagnostics(),
        [](const fsim::diagnostic::Diagnostic& diagnostic) {
            return diagnostic.code == "FSIM-ELAB-SVVCD-001";
        }));
}

void test_default_file_and_limit(const std::filesystem::path& directory)
{
    const auto source = directory / "default_vcd_control.sv";
    std::ofstream(source) << R"(
module vcd_control_test;
  logic value;
  initial begin
    value = 1'b0;
    $dumplimit(1);
    $dumpvars;
    #1 value = 1'b1;
  end
endmodule
)";
    const auto config = config_for(
        directory, source, fsim::project::Optimization::o0);
    const auto trace = run_once(
        config,
        fsim::app::SimulationEngine::interpreter,
        directory / "dump.vcd");
    assert(trace.find("$comment dump limit reached $end")
        != std::string::npos);
}

// The dump of `body` in module vcd_control_test, the same on both engines.
void check_dump(const std::filesystem::path& directory,
    const std::string_view name, const std::string_view body,
    const std::function<void(const std::string&)>& check)
{
    const auto source = directory / (std::string { name } + ".sv");
    std::ofstream(source) << "module vcd_control_test;\n" << body
                          << "\nendmodule\n";
    const auto config = config_for(
        directory, source, fsim::project::Optimization::o0);
    const auto interpreted = run_once(config,
        fsim::app::SimulationEngine::interpreter, directory / "dump.vcd");
    check(interpreted);
    assert(run_once(config, fsim::app::SimulationEngine::compiled,
               directory / "dump.vcd")
        == interpreted);
}

// The run trace of an event that is never triggered declares it and lists it
// nowhere (IEEE 1800-2023 21.7.2.2).
void test_run_trace_event(const std::filesystem::path& directory)
{
    const auto source = directory / "run_trace_event.sv";
    std::ofstream(source) << R"(
module vcd_control_test;
  event never;
  logic value = 0;
  initial #5 value = 1;
endmodule
)";
    auto config = config_for(
        directory, source, fsim::project::Optimization::o0);
    config.run.trace_file = directory / "run-trace.vcd";
    config.run.trace_format = fsim::project::TraceFormat::vcd;
    fsim::diagnostic::Engine diagnostics;
    auto project = fsim::app::build_project(config, diagnostics);
    assert(project);
    fsim::app::Simulation simulation { std::move(*project), 1000,
        fsim::app::SimulationEngine::interpreter };
    const auto trace = fsim::app::TraceRuntime::attach(
        simulation, config, diagnostics);
    assert(trace);
    assert(simulation.run().status == fsim::runtime::RunStatus::completed);
    assert(trace->close(diagnostics));
    std::ifstream input(directory / "run-trace.vcd", std::ios::binary);
    const std::string text { std::istreambuf_iterator<char> { input }, { } };
    const auto declared = text.find("$var event 1 ! never $end");
    assert(declared != std::string::npos);
    assert(text.find('!', text.find("$enddefinitions")) == std::string::npos);
    assert(text.find("#5\n1\"") != std::string::npos);
}

// The text of the time increment `time`: from its line to the next one.
std::string increment(const std::string& trace, const std::string_view time)
{
    const auto line = "\n#" + std::string { time } + "\n";
    const auto begin = trace.find(line);
    if (begin == std::string::npos) {
        return { };
    }
    const auto end = trace.find("\n#", begin + line.size() - 1U);
    return trace.substr(begin + 1U,
        end == std::string::npos ? end : end - begin);
}

void test_dump_increments(const std::filesystem::path& directory)
{
    // An event triggered in a time step is listed there, however often (IEEE
    // 1800-2023 21.7.2.2), and declared as an event (21.7.2.1).
    check_dump(directory, "event_triggers", R"(
  event pulse;
  initial begin
    $dumpvars;
    #5 -> pulse;
    #1 -> pulse;
    #0 -> pulse;
  end)",
        [](const std::string& trace) {
            assert(trace.find("$var event 1 ! pulse $end")
                != std::string::npos);
            assert(increment(trace, "5").find('!') != std::string::npos);
            assert(increment(trace, "6").find('!') != std::string::npos);
        });
    // A checkpoint lists the values of variables; an event has none (21.7.1.3,
    // 21.7.1.4, 21.7.2.2).
    check_dump(directory, "event_checkpoints", R"(
  event pulse;
  logic value = 0;
  initial begin
    $dumpvars;
    #5 -> pulse;
    #1 $dumpall;
    #1 $dumpoff;
    #1 $dumpon;
  end)",
        [](const std::string& trace) {
            assert(trace.find("$var event 1 ! pulse $end")
                != std::string::npos);
            for (const auto* const time : { "6", "7", "8" }) {
                const auto text = increment(trace, time);
                assert(text.find('"') != std::string::npos);
                assert(text.find('!') == std::string::npos);
            }
        });
    // The limit is noticed in the last step that has changes too (21.7.1.5).
    check_dump(directory, "limit_last_step", R"(
  logic [999:0] value = '0;
  initial begin
    $dumplimit(2000);
    $dumpvars;
    #5 value = '1;
  end)",
        [](const std::string& trace) {
            assert(increment(trace, "5").find(
                       "1 !\n$comment dump limit reached $end\n")
                != std::string::npos);
        });
    // The value the limit stops at is an end-of-step value.
    check_dump(directory, "limit_end_of_step", R"(
  logic [999:0] value = '0;
  initial begin
    $dumplimit(2000);
    $dumpvars;
    #5 value = 1;
    #0 value = 3;
    #5 value = 5;
    #0 value = 7;
  end)",
        [](const std::string& trace) {
            assert(increment(trace, "5").find(
                       "0011 !\n$comment dump limit reached $end\n")
                != std::string::npos);
            assert(trace.find("0001 !") == std::string::npos);
            assert(trace.find("#10") == std::string::npos);
        });
    // A dump that starts in a later step is stamped with that step
    // (21.7.1.3, 21.7.2) and holds its end-of-step values.
    check_dump(directory, "late_start", R"(
  logic [3:0] value = 0;
  initial begin
    #5 $dumpvars;
    value = 9;
    #1 value = 6;
  end)",
        [](const std::string& trace) {
            assert(trace.find("\n#0\n") == std::string::npos);
            assert(increment(trace, "5").find("$dumpvars\nb1001 !\n$end")
                != std::string::npos);
            assert(increment(trace, "6").find("b0110 !")
                != std::string::npos);
        });
    // The changes of a step are listed in declaration order.
    check_dump(directory, "declaration_order", R"(
  logic first = 0, second = 0, third = 0;
  always @(posedge third) first = 1;
  initial begin
    $dumpvars;
    #5 third = 1;
    second = 1;
  end)",
        [](const std::string& trace) {
            assert(increment(trace, "5").find("#5\n1!\n1\"\n1#\n")
                != std::string::npos);
        });
}

void check_extended_trace(const std::string& trace)
{
    const auto contains = [&](const std::string_view text) {
        return trace.find(text) != std::string::npos;
    };
    assert(contains("$timescale 1ns $end"));
    assert(contains("$scope module vcd_control_test.selected $end"));
    assert(contains("$var port [136:0] <0 in_port $end"));
    assert(contains("$var port [136:0] <1 out_port $end"));
    assert(!contains("nested_port"));
    assert(contains("$dumpports\n"));
    assert(contains("$dumpportsoff\n"));
    assert(contains("$dumpportson\n"));
    assert(contains("$dumpportsall\n"));
    assert(contains("p" + std::string(137, 'D') + " 6 0 <0\n"));
    assert(contains("p" + std::string(137, 'L') + " 6 0 <1\n"));
    assert(contains("p" + std::string(137, 'U') + " 0 6 <0\n"));
    assert(contains("p" + std::string(137, 'H') + " 0 6 <1\n"));
    assert(contains("p" + std::string(137, 'N') + " 6 6 <0\n"));
    assert(contains("p" + std::string(137, 'X') + " 6 6 <1\n"));
    assert(contains("$vcdclose #3 $end"));
}

void test_extended_vcd_controls(
    const std::filesystem::path& directory,
    const fsim::project::Optimization optimization)
{
    const auto source = directory
        / (optimization == fsim::project::Optimization::o0
                ? "extended_vcd_o0.sv"
                : "extended_vcd_o2.sv");
    std::ofstream(source) << R"(
module nested(input logic [136:0] nested_port);
endmodule

module selected(
    input logic [136:0] in_port,
    output logic [136:0] out_port);
  nested below(in_port);
  assign out_port = in_port;
endmodule

module vcd_control_test;
  logic [136:0] source;
  logic [136:0] result;
  string dump_name;
  selected selected(source, result);
  initial begin
    source = '0;
    dump_name = "ports-control.vcd";
    $dumpports(selected, dump_name);
    $dumpportslimit(1000000, "ports-control.vcd");
    #1 source = '1;
    #1 $dumpportsoff("ports-control.vcd");
    source = '0;
    #1 $dumpportson("ports-control.vcd");
    $dumpportsall;
    $dumpportsflush;
  end
endmodule
)";
    const auto config = config_for(directory, source, optimization);
    const auto output = directory / "ports-control.vcd";
    const auto interpreted = run_once(
        config, fsim::app::SimulationEngine::interpreter, output);
    check_extended_trace(interpreted);
    const auto compiled = run_once(
        config, fsim::app::SimulationEngine::compiled, output);
    check_extended_trace(compiled);
    assert(interpreted == compiled);
}

void test_extended_default_scope(const std::filesystem::path& directory)
{
    const auto source = directory / "extended_vcd_default.sv";
    std::ofstream(source) << R"(
module vcd_control_test(
    input logic input_port,
    output logic output_port);
  assign output_port = input_port;
  initial begin
    $dumpports(, "null-scope.vcd");
    $dumpportsflush("null-scope.vcd");
  end
endmodule
)";
    const auto config = config_for(
        directory, source, fsim::project::Optimization::o0);
    const auto trace = run_once(config,
        fsim::app::SimulationEngine::interpreter,
        directory / "null-scope.vcd");
    assert(trace.find("$scope module vcd_control_test $end")
        != std::string::npos);
    assert(trace.find("$var port 1 <0 input_port $end")
        != std::string::npos);
    assert(trace.find("$var port 1 <1 output_port $end")
        != std::string::npos);
}

void test_extended_verilog_default_file(
    const std::filesystem::path& directory)
{
    const auto source = directory / "extended_vcd_verilog.v";
    std::ofstream(source) << R"(
module vcd_control_test(input_port, output_port);
  input input_port;
  output output_port;
  wire output_port;
  assign output_port = input_port;
  initial begin
    $dumpports;
    $dumpportsflush;
  end
endmodule
)";
    auto config = config_for(
        directory, source, fsim::project::Optimization::o0);
    config.source_sets.front().language = fsim::project::Language::verilog;
    config.source_sets.front().standard = "2005";
    const auto trace = run_once(config,
        fsim::app::SimulationEngine::interpreter,
        directory / "dumpports.vcd");
    assert(trace.find("$scope module vcd_control_test $end")
        != std::string::npos);
    assert(trace.find("$var port 1 <0 input_port $end")
        != std::string::npos);
    assert(trace.find("$vcdclose #0 $end") != std::string::npos);
}

} // namespace

int main()
{
    test_fst_reader_vcd_equivalence();
    const auto nonce = std::chrono::steady_clock::now()
                           .time_since_epoch()
                           .count();
    TemporaryDirectory directory {
        std::filesystem::temp_directory_path()
        / ("fsim-vcd-control-test-" + std::to_string(nonce))
    };
    std::filesystem::create_directories(directory.path);
    const auto source = directory.path / "vcd_control_test.sv";
    std::ofstream(source) << R"(
module vcd_control_test;
  logic [136:0] wide;
  logic ignored;
  initial begin
    wide = '0;
    ignored = 1'b0;
    $dumpfile("hdl-control.vcd");
    $dumplimit(1000000);
    $dumpvars(1, vcd_control_test.wide);
    #1 wide = {137{1'b1}};
    #1 $dumpoff;
    wide = '0;
    #1 $dumpon;
    $dumpall;
    $dumpflush;
  end
endmodule
)";
    test_vcd_controls(
        directory.path, source, fsim::project::Optimization::o0);
    test_vcd_controls(
        directory.path, source, fsim::project::Optimization::o2);
    test_invalid_vcd_control(directory.path);
    test_default_file_and_limit(directory.path);
    test_dump_increments(directory.path);
    test_run_trace_event(directory.path);
    test_extended_vcd_controls(
        directory.path, fsim::project::Optimization::o0);
    test_extended_vcd_controls(
        directory.path, fsim::project::Optimization::o2);
    test_extended_default_scope(directory.path);
    test_extended_verilog_default_file(directory.path);
    std::cout << "VCD control application tests passed\n";
    return 0;
}

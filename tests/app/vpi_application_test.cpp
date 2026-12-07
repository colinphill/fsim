// SPDX-License-Identifier: Apache-2.0
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/vpi_control.hpp"
#include "../../src/app/application_direct_read_map_cache.hpp"
#include "fsim/artifact/coverage_database_codec.hpp"
#include "fsim/frontend/coverage_point_identity.hpp"
#include "fsim/runtime/vpi_type_descriptor.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace {

using fsim::runtime::SystemVerilogVpiCallbackEvent;
using fsim::runtime::SystemVerilogVpiCallbackKind;
using fsim::runtime::SystemVerilogVpiLanguage;
using fsim::runtime::SystemVerilogVpiObjectInfo;
using fsim::runtime::SystemVerilogVpiObjectKind;
using fsim::runtime::SystemVerilogVpiObjectRegistry;
using fsim::runtime::SystemVerilogVpiStoredValue;

constexpr std::size_t kWideWidth = 137;
constexpr std::size_t kMemoryWidth = 71;

static_assert(static_cast<unsigned>(SystemVerilogVpiLanguage::Verilog2005)
    == 0U);
static_assert(
    static_cast<unsigned>(SystemVerilogVpiLanguage::SystemVerilog2017) == 1U);

struct TemporaryDirectory {
    std::filesystem::path path;

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

struct EventCapture {
    SystemVerilogVpiCallbackKind kind {
        SystemVerilogVpiCallbackKind::ValueChange
    };
    std::string value;
    fsim::runtime::SimulationTick time { };
    std::uint64_t delta { };

    friend bool operator==(const EventCapture&, const EventCapture&) = default;
};

struct RunPoint {
    fsim::runtime::RunStatus status { fsim::runtime::RunStatus::completed };
    fsim::runtime::SimulationTick time { };
    std::uint64_t delta { };

    friend bool operator==(const RunPoint&, const RunPoint&) = default;
};

struct Capture {
    std::vector<EventCapture> value_events;
    std::vector<EventCapture> named_events;
    std::vector<EventCapture> memory_events;
    EventCapture start;
    EventCapture finish;
    RunPoint stopped;
    RunPoint finished;
    std::vector<std::pair<fsim::runtime::SimulationTick, std::uint64_t>>
        time_queries;
    std::string stored_at_five;
    std::string deposited_beneath_force;
    std::string stored_at_ten;
    std::string released_at_ten;
    std::string stored_at_fifteen;
    std::string memory_probe_at_ten;
    std::vector<std::string> unresolved_drivers_at_zero;
    std::vector<std::string> unresolved_drivers_at_five;
    std::size_t compiled_processes { };

    [[nodiscard]] bool observably_equal(const Capture& other) const
    {
        return value_events == other.value_events
            && named_events == other.named_events
            && memory_events == other.memory_events && start == other.start
            && finish == other.finish && stopped == other.stopped
            && finished == other.finished
            && time_queries == other.time_queries
            && stored_at_five == other.stored_at_five
            && deposited_beneath_force == other.deposited_beneath_force
            && stored_at_ten == other.stored_at_ten
            && released_at_ten == other.released_at_ten
            && stored_at_fifteen == other.stored_at_fifteen
            && memory_probe_at_ten == other.memory_probe_at_ten
            && unresolved_drivers_at_zero
            == other.unresolved_drivers_at_zero
            && unresolved_drivers_at_five
            == other.unresolved_drivers_at_five;
    }
};

[[nodiscard]] std::string make_bits(
    const std::initializer_list<std::size_t> ones)
{
    std::string result(kWideWidth, '0');
    for (const auto index : ones) {
        assert(index < result.size());
        result[index] = '1';
    }
    return result;
}

[[nodiscard]] SystemVerilogVpiStoredValue stored_value(
    const std::string_view bits)
{
    SystemVerilogVpiStoredValue result;
    result.payload = fsim::runtime::PackedLogic4::from_msb_string(bits);
    return result;
}

[[nodiscard]] std::string packed_bits(
    const SystemVerilogVpiStoredValue& value)
{
    const auto* packed
        = std::get_if<fsim::runtime::PackedLogic4>(&value.payload);
    assert(packed && packed->width() == kWideWidth);
    return packed->to_msb_string();
}

[[nodiscard]] const fsim::runtime::SystemVerilogVpiObjectState& object_state(
    const fsim::runtime::SystemVerilogVpiObjectStateSnapshot& snapshot,
    const fsim_vpi_handle_v1 object)
{
    const auto found = std::ranges::find_if(
        snapshot.objects, [object](const auto& candidate) {
            return candidate.source_handle == object;
        });
    assert(found != snapshot.objects.end());
    return *found;
}

[[nodiscard]] std::string stored_bits(
    const SystemVerilogVpiObjectRegistry& registry,
    const fsim_vpi_handle_v1 object)
{
    const auto snapshot = registry.snapshot_values();
    assert(snapshot);
    const auto& state = object_state(snapshot, object);
    assert(state.value);
    return packed_bits(*state.value);
}

[[nodiscard]] std::string parameter_bits(
    const SystemVerilogVpiObjectRegistry& registry,
    const fsim_vpi_handle_v1 object,
    const std::size_t expected_width)
{
    const auto snapshot = registry.snapshot_values();
    assert(snapshot);
    const auto& state = object_state(snapshot, object);
    assert(state.value && !state.forced_value);
    const auto* packed
        = std::get_if<fsim::runtime::PackedLogic4>(&state.value->payload);
    assert(packed && packed->width() == expected_width);
    return packed->to_msb_string();
}

[[nodiscard]] std::string forced_bits(
    const SystemVerilogVpiObjectRegistry& registry,
    const fsim_vpi_handle_v1 object)
{
    const auto snapshot = registry.snapshot_values();
    assert(snapshot);
    const auto& state = object_state(snapshot, object);
    assert(state.forced_value);
    return packed_bits(*state.forced_value);
}

void collect_hierarchy(
    SystemVerilogVpiObjectRegistry& registry,
    const fsim_vpi_handle_v1 parent,
    std::vector<SystemVerilogVpiObjectInfo>& objects)
{
    const auto iterator = registry.iterate_children(parent);
    assert(iterator);
    while (true) {
        const auto child = registry.scan(iterator.value);
        if (child.error == fsim::runtime::SystemVerilogVpiIteratorError::End) {
            break;
        }
        assert(child);
        const auto info = registry.lookup(child.value);
        assert(info);
        objects.push_back(*info.value);
        collect_hierarchy(registry, child.value, objects);
    }
    assert(registry.release_iterator(iterator.value)
        == fsim::runtime::SystemVerilogVpiIteratorError::None);
}

[[nodiscard]] RunPoint run_point(const fsim::runtime::RunResult& result)
{
    return { result.status, result.time, result.delta };
}

[[nodiscard]] fsim::project::Config make_config(
    const std::filesystem::path& directory,
    const std::filesystem::path& source,
    const fsim::project::Optimization optimization)
{
    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = "vpi-application";
    config.project.top = "verilog:work.vpi_app";
    config.project.time_resolution = "2ps";
    config.build.optimization = optimization;
    config.build.cache_path = directory
        / (optimization == fsim::project::Optimization::o0 ? "cache-o0"
                                                           : "cache-o2");
    config.run.max_deltas = 1'000;
    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::verilog;
    sources.standard = "2005";
    sources.library = "work";
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));
    return config;
}

[[nodiscard]] fsim::project::Config make_systemverilog_metadata_config(
    const std::filesystem::path& directory,
    const std::filesystem::path& source)
{
    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = "vpi-systemverilog-metadata";
    config.project.top = "sv:work.vpi_metadata";
    config.project.time_resolution = "1ns";
    config.build.optimization = fsim::project::Optimization::o2;
    config.build.cache_path = directory / "cache-systemverilog-metadata";
    config.coverage.enabled = true;
    config.run.max_deltas = 1'000;
    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::system_verilog;
    sources.standard = "2005";
    sources.library = "work";
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));
    return config;
}

[[nodiscard]] fsim::app::BuiltProject build_project(
    const fsim::project::Config& config)
{
    fsim::diagnostic::Engine diagnostics;
    auto project = fsim::app::build_project(config, diagnostics);
    if (!project) {
        fsim::diagnostic::print_text(std::cerr, diagnostics);
    }
    assert(project && !diagnostics.has_error());
    return std::move(*project);
}

void verify_four_state_parameter_identities(
    const fsim::app::BuiltProject& project)
{
    const auto require_identity = [&](const std::string_view instance,
                                      const std::string_view parameter,
                                      const std::string_view bits) {
        const auto specialization = std::ranges::find_if(
            project.design.specializations(), [&](const auto& candidate) {
                return candidate.instance == instance;
            });
        assert(specialization != project.design.specializations().end());
        const auto identity = std::ranges::find_if(
            specialization->parameter_identity_values,
            [&](const auto& candidate) {
                return candidate.first == parameter;
            });
        assert(identity != specialization->parameter_identity_values.end());
        const auto expected
            = std::string { "svconst-v3:b=0:w=12:s=0:u=0:d=2:n=0::v=" }
            + std::string { bits };
        assert(identity->second == expected);
    };
    require_identity("vpi_app", "STATE_PARAM", "10xz01zx1100");
    require_identity(
        "vpi_app.leaf", "LEAF_STATE_PARAM", "01zx10xz0011");
    require_identity(
        "vpi_app.leaf_default", "LEAF_STATE_PARAM", "10xz01zx1100");
}

void test_dormant_runtime_updates(
    const fsim::project::Config& config,
    const std::string_view final_value)
{
    auto project = build_project(config);
    fsim::app::Simulation simulation {
        std::move(project),
        config.run.max_deltas,
        fsim::app::SimulationEngine::interpreter,
        fsim::app::SystemVerilogVpiRuntimeUpdates::disabled
    };
    auto& registry = simulation.systemverilog_vpi_objects();
    const auto object = registry.find("vpi_app.evolving");
    const auto signal = simulation.find_signal("vpi_app.evolving");
    assert(object && signal);
    const auto registry_before = stored_bits(registry, object.value->handle);

    const auto run = simulation.run();
    assert(run.status == fsim::runtime::RunStatus::stopped
        && simulation.finished());
    assert(simulation.read_signal(*signal).to_msb_string() == final_value);
    assert(stored_bits(registry, object.value->handle) == registry_before);
}

void test_retained_array_memory_vpi(const std::filesystem::path& directory)
{
    const auto source = directory / "element-net-memory-vpi.sv";
    {
        std::ofstream output(source, std::ios::binary);
        output << R"(
module element_net_memory_vpi;
  reg [7:0] source;
  wire [7:0] words [3:2];
  assign words[3] = source;
  initial begin
    source = 8'h1a;
    #5 source = 8'h2b;
    #5 $finish;
  end
endmodule
)";
        assert(output.good());
    }

    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = "vpi-element-net-memory";
    config.project.top = "sv:work.element_net_memory_vpi";
    config.project.time_resolution = "1ns";
    config.build.optimization = fsim::project::Optimization::o2;
    config.build.cache_path = directory / "cache-element-net-memory-vpi";
    config.run.max_deltas = 1'000;
    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::system_verilog;
    sources.standard = "2017";
    sources.library = "work";
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));

    auto project = build_project(config);
    const auto object
        = project.design.find_container("element_net_memory_vpi.words");
    assert(object);
    const auto alias_count = std::ranges::count_if(
        project.design.container_element_signal_aliases(),
        [&](const auto& alias) { return alias.object == *object; });
    const bool require_physical_aliases
        = std::getenv("FSIM_REQUIRE_A1_PHYSICAL_ALIASES") != nullptr;
    assert(alias_count == 0U || alias_count == 2U);
    assert(!require_physical_aliases || alias_count == 2U);
    const auto aggregate_alias_count = std::ranges::count_if(
        project.design.container_aggregate_signal_aliases(),
        [&](const auto& alias) { return alias.object == *object; });
    assert(aggregate_alias_count == (alias_count == 0U ? 0U : 1U));

    fsim::app::Simulation simulation {
        std::move(project), config.run.max_deltas,
        fsim::app::SimulationEngine::interpreter
    };
    auto& registry = simulation.systemverilog_vpi_objects();
    auto& callbacks = simulation.systemverilog_vpi_callbacks();
    auto& values = simulation.systemverilog_vpi_values();
    const auto memory = registry.find("element_net_memory_vpi.words");
    const auto word_three = registry.find("element_net_memory_vpi.words[3]");
    const auto word_two = registry.find("element_net_memory_vpi.words[2]");
    const auto aggregate_signal
        = simulation.find_signal("element_net_memory_vpi.words");
    assert(memory && word_three && word_two && aggregate_signal
        && memory.value->kind == SystemVerilogVpiObjectKind::Memory
        // The words of a net array are nets (IEEE 1800-2023 37.16).
        && word_three.value->kind == SystemVerilogVpiObjectKind::Net
        && word_two.value->kind == SystemVerilogVpiObjectKind::Net
        && word_three.value->parent == memory.value->handle
        && word_two.value->parent == memory.value->handle);
    const auto memory_type = registry.type_info(memory.value->handle);
    const auto word_three_type
        = registry.type_info(word_three.value->handle);
    const std::vector<fsim::runtime::SystemVerilogVpiRange> memory_ranges {
        { 3, 2 }
    };
    const auto indexed_word = registry.find_child(
        memory.value->handle, "[3]");
    assert(memory_type && memory_type.value->descriptor
        && memory_type.value->descriptor->kind
            == fsim::runtime::SystemVerilogVpiDescriptorKind::UnpackedArray
        && memory_type.value->descriptor->ranges == memory_ranges
        && memory_type.value->descriptor->children.size() == 1U
        && memory_type.value->descriptor->children.front().width == 8U
        && word_three_type && word_three_type.value->width == 8U
        && word_three_type.value->direction
            == fsim::runtime::SystemVerilogVpiDirection::None
        && indexed_word
        && indexed_word.value->handle == word_three.value->handle);

    std::vector<EventCapture> word_three_events;
    const auto callback = callbacks.register_callback(
        { SystemVerilogVpiCallbackKind::ValueChange,
            word_three.value->handle, std::nullopt, 1,
            [&](const SystemVerilogVpiCallbackEvent& event) {
                assert(event.object == word_three.value->handle
                    && event.value);
                const auto* packed
                    = std::get_if<fsim::runtime::PackedLogic4>(
                        &event.value->payload);
                assert(packed && packed->width() == 8U);
                word_three_events.push_back({
                    event.kind, packed->to_msb_string(),
                    event.time.ticks, event.time.delta });
            } });
    assert(callback);

    const auto initial_run = simulation.run(0U);
    assert(initial_run.status == fsim::runtime::RunStatus::time_limit
        && initial_run.time == 0U);
    const auto source_update = simulation.run(5U);
    const bool source_update_matches
        = source_update.status == fsim::runtime::RunStatus::time_limit
        && source_update.time == 5U
        && word_three_events.size() == 3U
        && word_three_events[0].value == "XXXXXXXX"
        && word_three_events[0].time == 0U
        // The first simulation cycle at time zero is delta 1 (owner
        // decision 11-14).
        && word_three_events[0].delta == 1U
        && word_three_events[1].value == "00011010"
        && word_three_events[1].time == 0U
        && word_three_events[1].delta == 1U
        && word_three_events[2].value == "00101011"
        && word_three_events[2].time == 5U
        && word_three_events[2].delta == 0U;
    assert(source_update_matches);

    // Retained aggregate storage can recompute an undriven sibling on a later
    // source-driver update, so exercise this deposit after the final update.
    fsim::runtime::SystemVerilogVpiStoredValue deposited_word;
    deposited_word.payload
        = fsim::runtime::PackedLogic4::from_msb_string("11000011");
    assert(values.apply(word_two.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Deposit,
               deposited_word)
        == fsim::runtime::SystemVerilogVpiValueError::None);
    const auto deposited_value
        = std::get<fsim::runtime::PackedLogic4>(deposited_word.payload);
    assert(simulation.read_container_object(*object).elements.at(1U)
        == std::get<fsim::runtime::PackedLogic4>(deposited_word.payload));
    std::array<std::uint64_t, 2U> published_word { };
    const auto published_word_read = registry.read_value(
        word_two.value->handle,
        fsim::runtime::SystemVerilogVpiValueFormat::Logic4Vector,
        { published_word, { } });
    assert(published_word_read
        && published_word_read.required_words == published_word.size()
        && published_word[0] == 0xc3U
        && published_word[1] == 0U);
    // A word of a net array is a net (IEEE 1800-2023 37.17): a force holds
    // its value, and the release returns it to the undriven net's deposited
    // value (10.6.2, 38.34).
    fsim::runtime::SystemVerilogVpiStoredValue forced_word;
    forced_word.payload
        = fsim::runtime::PackedLogic4::from_msb_string("10100101");
    const auto forced_value
        = std::get<fsim::runtime::PackedLogic4>(forced_word.payload);
    assert(values.apply(word_two.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Force,
               forced_word)
        == fsim::runtime::SystemVerilogVpiValueError::None);
    std::array<std::uint64_t, 2U> forced_read { };
    const auto forced_word_read = registry.read_value(
        word_two.value->handle,
        fsim::runtime::SystemVerilogVpiValueFormat::Logic4Vector,
        { forced_read, { } });
    assert(forced_word_read && forced_read[0] == 0xa5U
        && forced_read[1] == 0U
        && simulation.read_container_object(*object).elements.at(1U)
            == forced_value);
    assert(values.apply(word_two.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Release)
            == fsim::runtime::SystemVerilogVpiValueError::None
        && simulation.read_container_object(*object).elements.at(1U)
            == deposited_value);

    const auto result = simulation.run(10U);
    const auto& final_array = simulation.read_container_object(*object);
    const bool final_state_matches
        = result.status == fsim::runtime::RunStatus::stopped
        && result.time == 10U
        && final_array.elements.at(0U)
            == fsim::runtime::PackedLogic4::from_msb_string("00101011")
        && final_array.elements.at(1U) == deposited_value
        && simulation.read_signal(*aggregate_signal)
            == fsim::runtime::PackedLogic4::from_msb_string(
                "0010101111000011")
        && word_three_events.size() == 3U
        && word_three_events[0].value == "XXXXXXXX"
        && word_three_events[0].time == 0U
        && word_three_events[0].delta == 1U
        && word_three_events[1].value == "00011010"
        && word_three_events[1].time == 0U
        && word_three_events[1].delta == 1U
        && word_three_events[2].value == "00101011"
        && word_three_events[2].time == 5U
        && word_three_events[2].delta == 0U;
    if (!final_state_matches) {
        std::cerr << "retained array VPI final-state mismatch: status="
                  << static_cast<unsigned>(result.status)
                  << " time=" << result.time
                  << " element_count=" << final_array.elements.size();
        for (std::size_t index = 0;
            index < final_array.elements.size(); ++index) {
            std::cerr << " element[" << index << "]=\"";
            std::cerr << final_array.elements[index].to_msb_string();
            std::cerr << '\"';
        }
        std::cerr << " aggregate=\""
                  << simulation.read_signal(*aggregate_signal).to_msb_string()
                  << "\" callbacks=";
        for (const auto& event : word_three_events) {
            std::cerr << " [kind=" << static_cast<unsigned>(event.kind)
                      << " value=" << event.value << " @" << event.time
                      << '/' << event.delta << ']';
        }
        std::cerr << '\n';
    }
    assert(final_state_matches);
}

void test_multidimensional_array_memory_vpi(
    const std::filesystem::path& directory)
{
    const auto source = directory / "multidimensional-net-memory-vpi.sv";
    {
        std::ofstream output(source, std::ios::binary);
        output << R"(
module multidimensional_net_memory_vpi;
  reg [7:0] source;
  wire [7:0] words [3:2][-1:0];
  logic [7:0] selected;
  wire [7:0] static_selected;
  assign static_selected = words[3][-1];
  integer row;
  integer column;
  assign words[3][-1] = source;
  assign words[2][0] = ~source;
  always_comb begin
    if ((row === 3 || row === 2)
        && (column === -1 || column === 0))
      selected = words[row][column];
    else
      selected = 8'hxx;
  end
  initial begin
    source = 8'h1a;
    row = 3;
    column = -1;
    #1;
    assert (selected === 8'h1a);
    assert (static_selected === 8'h1a);
    #4;
    source = 8'h2b;
    row = 2;
    column = 0;
    #1;
    assert (selected === 8'hd4);
    assert (static_selected === 8'h2b);
    #4 $finish;
  end
endmodule
)";
        assert(output.good());
    }
    for (const auto mode : { 0U, 1U, 2U }) {
        fsim::project::Config config;
        config.base_directory = directory;
        config.project.name = "vpi-multidimensional-net-memory";
        config.project.top = "sv:work.multidimensional_net_memory_vpi";
        config.project.time_resolution = "1ns";
        config.build.optimization = mode == 1U
            ? fsim::project::Optimization::o0 : fsim::project::Optimization::o2;
        config.build.cache_path = directory
            / ("cache-multidimensional-net-memory-" + std::to_string(mode));
        config.run.max_deltas = 1'000;
        fsim::project::SourceSet sources;
        sources.language = fsim::project::Language::system_verilog;
        sources.standard = "2017";
        sources.library = "work";
        sources.files.push_back(source);
        config.source_sets.push_back(std::move(sources));
        auto project = build_project(config);
        const auto object = project.design.find_container(
            "multidimensional_net_memory_vpi.words");
        assert(object);
        assert(std::ranges::count_if(
            project.design.container_element_signal_aliases(),
            [&](const auto& alias) { return alias.object == *object; }) == 4U);
        assert(project.design.find_signal(
            "multidimensional_net_memory_vpi.words[3][-1]"));
        assert(project.design.find_signal(
            "multidimensional_net_memory_vpi.words[3][0]"));
        assert(project.design.find_signal(
            "multidimensional_net_memory_vpi.words[2][-1]"));
        assert(project.design.find_signal(
            "multidimensional_net_memory_vpi.words[2][0]"));
        assert(std::ranges::any_of(project.design.processes(),
            [&](const fsim::runtime::simir::Process& process) {
                return std::ranges::any_of(process.operations,
                    [&](const fsim::runtime::simir::Operation& operation) {
                        const auto* read = fsim::runtime::simir::operation_get_if<
                            fsim::runtime::simir::ReadContainerObject>(&operation);
                        return read != nullptr && read->object == ::fsim::runtime::simir::ContainerRef::direct(*object);
                    });
            }));
        fsim::app::Simulation simulation {
            std::move(project), config.run.max_deltas,
            mode == 0U ? fsim::app::SimulationEngine::interpreter
                       : fsim::app::SimulationEngine::compiled
        };
        auto& registry = simulation.systemverilog_vpi_objects();
        auto& callbacks = simulation.systemverilog_vpi_callbacks();
        auto& values = simulation.systemverilog_vpi_values();
        const auto memory = registry.find("multidimensional_net_memory_vpi.words");
        const auto driven = registry.find(
            "multidimensional_net_memory_vpi.words[3][-1]");
        const auto undriven = registry.find(
            "multidimensional_net_memory_vpi.words[3][0]");
        const auto aggregate = simulation.find_signal(
            "multidimensional_net_memory_vpi.words");
        assert(memory && driven && undriven && aggregate);
        assert(memory.value->kind == SystemVerilogVpiObjectKind::Memory);
        assert(driven.value->parent == memory.value->handle);
        assert(undriven.value->parent == memory.value->handle);
        const auto type = registry.type_info(memory.value->handle);
        assert(type && type.value->descriptor);
        const auto& outer = *type.value->descriptor;
        using Range = fsim::runtime::SystemVerilogVpiRange;
        assert((outer.ranges == std::vector<Range> { { 3, 2 } }));
        assert(outer.children.size() == 1U);
        const auto& inner = outer.children.front();
        assert((inner.ranges == std::vector<Range> { { -1, 0 } }));
        assert(inner.children.size() == 1U
            && inner.children.front().width == 8U);
        const auto child = registry.find_child(memory.value->handle, "[3][-1]");
        assert(child && child.value->handle == driven.value->handle);

        assert(simulation.run(0U).status == fsim::runtime::RunStatus::time_limit);
        assert(simulation.read_signal(*aggregate).to_msb_string()
            == "00011010ZZZZZZZZZZZZZZZZ11100101");
        std::vector<EventCapture> events;
        const auto callback = callbacks.register_callback({
            SystemVerilogVpiCallbackKind::ValueChange,
            driven.value->handle, std::nullopt, 1,
            [&](const SystemVerilogVpiCallbackEvent& event) {
                assert(event.value && event.object == driven.value->handle);
                const auto* packed = std::get_if<fsim::runtime::PackedLogic4>(
                    &event.value->payload);
                assert(packed);
                events.push_back({ event.kind, packed->to_msb_string(),
                    event.time.ticks, event.time.delta });
            }
        });
        assert(callback);
        assert(simulation.run(5U).status == fsim::runtime::RunStatus::time_limit);
        assert(events.size() == 1U && events[0].value == "00101011"
            && events[0].time == 5U && events[0].delta == 0U);
        const auto& retained = simulation.read_container_object(*object);
        assert(retained.elements.size() == 4U);
        assert(retained.elements[0].to_msb_string() == "00101011");
        assert(retained.elements[3].to_msb_string() == "11010100");
        fsim::runtime::SystemVerilogVpiStoredValue deposited;
        deposited.payload = fsim::runtime::PackedLogic4::from_msb_string("11000011");
        assert(values.apply(undriven.value->handle,
            fsim::runtime::SystemVerilogVpiWriteKind::Deposit, deposited)
            == fsim::runtime::SystemVerilogVpiValueError::None);
        assert(retained.elements[1].to_msb_string() == "11000011");
        assert(simulation.read_signal(*aggregate).to_msb_string()
            == "0010101111000011ZZZZZZZZ11010100");
        std::array<std::uint64_t, 2U> word { };
        const auto read = registry.read_value(undriven.value->handle,
            fsim::runtime::SystemVerilogVpiValueFormat::Logic4Vector,
            { word, { } });
        assert(read && word[0] == 0xc3U && word[1] == 0U);
        assert(simulation.run(10U).status == fsim::runtime::RunStatus::stopped);
        assert(events.size() == 1U);
    }
}

void test_public_aggregate_array_signal_deposit(
    const std::filesystem::path& directory)
{
    const auto source = directory / "aggregate-array-signal-deposit.sv";
    {
        std::ofstream output(source, std::ios::binary);
        output << R"(
module aggregate_array_signal_deposit;
  reg [7:0] source;
  wire [7:0] words [0:1];
  assign words[0] = source;
  assign words[1] = ~source;
  initial begin
    source = 8'h12;
    #5 source = 8'h34;
  end
endmodule
)";
        assert(output.good());
    }

    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = "aggregate-array-signal-deposit";
    config.project.top = "sv:work.aggregate_array_signal_deposit";
    config.project.time_resolution = "1ns";
    config.build.optimization = fsim::project::Optimization::o2;
    config.build.cache_path
        = directory / "cache-aggregate-array-signal-deposit";
    config.run.max_deltas = 1'000;
    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::system_verilog;
    sources.standard = "2023";
    sources.library = "work";
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));

    auto project = build_project(config);
    const auto object = project.design.find_container(
        "aggregate_array_signal_deposit.words");
    assert(object);
    const auto leaf_alias_count = std::ranges::count_if(
        project.design.container_element_signal_aliases(),
        [&](const auto& alias) { return alias.object == *object; });
    const auto proxy_count = std::ranges::count_if(
        project.design.container_aggregate_signal_aliases(),
        [&](const auto& alias) { return alias.object == *object; });
    const bool require_physical_split
        = std::getenv("FSIM_REQUIRE_A1_PHYSICAL_ALIASES") != nullptr;
    std::optional<fsim::runtime::simir::SignalId> expected_proxy_signal;
    if (leaf_alias_count == 0U) {
        // The current admission gate is intentionally disabled. This branch
        // keeps the public API regression usable before physical splitting.
        assert(!require_physical_split);
        assert(proxy_count == 0U);
    } else {
        assert(leaf_alias_count == 2U && proxy_count == 1U);
        const auto proxy = std::ranges::find_if(
            project.design.container_aggregate_signal_aliases(),
            [&](const auto& alias) { return alias.object == *object; });
        assert(proxy != project.design.container_aggregate_signal_aliases().end()
            && proxy->readable && proxy->writable);
        expected_proxy_signal = proxy->signal;
    }

    fsim::app::Simulation simulation {
        std::move(project), config.run.max_deltas,
        fsim::app::SimulationEngine::interpreter
    };
    const auto aggregate_signal = simulation.find_signal(
        "aggregate_array_signal_deposit.words");
    assert(aggregate_signal
        && (!expected_proxy_signal
            || *aggregate_signal == *expected_proxy_signal));
    const auto initial = simulation.run(0U);
    assert(initial.status == fsim::runtime::RunStatus::time_limit
        && initial.time == 0U);

    const auto deposited
        = fsim::runtime::PackedLogic4::from_msb_string("1010010110010110");
    simulation.deposit_signal(*aggregate_signal, deposited);
    assert(simulation.read_signal(*aggregate_signal) == deposited);
    const auto& array = simulation.read_container_object(*object);
    assert(array.elements.size() == 2U
        && array.elements[0]
            == fsim::runtime::PackedLogic4::from_msb_string("10100101")
        && array.elements[1]
            == fsim::runtime::PackedLogic4::from_msb_string("10010110"));
}

Capture execute(
    const fsim::project::Config& config,
    const fsim::app::SimulationEngine engine,
    const std::string_view initial,
    const std::string_view middle,
    const std::string_view next,
    const std::string_view late,
    const std::string_view deposited,
    const std::string_view forced)
{
    auto project = build_project(config);
    auto foreign_project = build_project(config);
    verify_four_state_parameter_identities(project);
    verify_four_state_parameter_identities(foreign_project);
    fsim::app::Simulation simulation {
        std::move(project), config.run.max_deltas, engine
    };
    Capture capture;
    capture.compiled_processes = simulation.compiled_process_count();
    fsim::app::Simulation foreign_simulation {
        std::move(foreign_project), config.run.max_deltas, engine
    };

    auto& registry = simulation.systemverilog_vpi_objects();
    auto& callbacks = simulation.systemverilog_vpi_callbacks();
    auto& values = simulation.systemverilog_vpi_values();
    auto& control = simulation.systemverilog_vpi_control();
    auto& time = simulation.systemverilog_vpi_time();
    auto& data_read = simulation.systemverilog_vpi_data_read();
    const auto identity = registry.simulation_identity();
    assert(identity != 0 && control.simulation_identity() == identity
        && data_read.valid());
    constexpr fsim::runtime::SystemVerilogVpiTimeProfile expected_profile {
        -12, -12, 2
    };
    assert(time.profile() == expected_profile);
    assert(control.submit(
                      { fsim::runtime::SystemVerilogVpiControlOperation::Reset,
                          std::nullopt,
                          std::nullopt })
               .error
        == fsim::runtime::SystemVerilogVpiControlError::InvalidOperation);

    const auto root = registry.find("vpi_app");
    const auto module = registry.find("vpi_app.leaf");
    const auto target = registry.find("vpi_app.evolving");
    const auto unresolved = registry.find("vpi_app.unresolved");
    const auto input_port = registry.find("vpi_app.leaf.input_value");
    const auto output_port = registry.find("vpi_app.leaf.mirror");
    const auto integer = registry.find("vpi_app.signed_counter");
    const auto retained = registry.find("vpi_app.retained");
    const auto pulled = registry.find("vpi_app.pulled");
    const auto combined = registry.find("vpi_app.combined");
    const auto unique = registry.find("vpi_app.unique_net");
    const auto named_event = registry.find("vpi_app.fired");
    const auto generated_zero = registry.find("vpi_app.generated[0]");
    const auto generated_one = registry.find("vpi_app.generated[1]");
    const auto eight_parameter = registry.find("vpi_app.EIGHT_PARAM");
    const auto sixteen_parameter = registry.find("vpi_app.SIXTEEN_PARAM");
    const auto signed_parameter = registry.find("vpi_app.SIGNED_PARAM");
    const auto state_parameter = registry.find("vpi_app.STATE_PARAM");
    const auto implicit_parameter = registry.find("vpi_app.IMPLICIT_PARAM");
    const auto overridden_byte
        = registry.find("vpi_app.leaf.BYTE_PARAM");
    const auto default_byte
        = registry.find("vpi_app.leaf_default.BYTE_PARAM");
    const auto overridden_signed
        = registry.find("vpi_app.leaf.LEAF_SIGNED_PARAM");
    const auto default_signed
        = registry.find("vpi_app.leaf_default.LEAF_SIGNED_PARAM");
    const auto overridden_state
        = registry.find("vpi_app.leaf.LEAF_STATE_PARAM");
    const auto default_state
        = registry.find("vpi_app.leaf_default.LEAF_STATE_PARAM");
    const auto memory = registry.find("vpi_app.words");
    const auto memory_word_three = registry.find("vpi_app.words[3]");
    const auto memory_word_two = registry.find("vpi_app.words[2]");
    const auto memory_probe = registry.find("vpi_app.memory_probe");
    const auto strength_net = registry.find("vpi_app.strength_net");
    assert(root && module && target && unresolved && input_port && output_port
        && integer && retained && pulled && combined && unique && named_event
        && generated_zero && generated_one && eight_parameter
        && sixteen_parameter && signed_parameter && state_parameter
        && implicit_parameter
        && overridden_byte && default_byte && overridden_signed
        && default_signed && overridden_state && default_state && memory
        && memory_word_three && memory_word_two && memory_probe
        && strength_net);
    assert(data_read.load(target.value->handle)
        == fsim::runtime::SystemVerilogVpiDataReadError::None);
    const auto target_traverse
        = data_read.create_traverse(target.value->handle);
    assert(target_traverse);
    const auto root_provenance = registry.type_info(root.value->handle);
    const auto target_provenance = registry.type_info(target.value->handle);
    assert(root_provenance && target_provenance);
    assert(root_provenance.value->semantic_unit_id);
    assert(root_provenance.value->source_id);
    assert(root_provenance.value->semantic_unit == "work::vpi_app");
    assert(root_provenance.value->standard == "verilog-2005");
    assert(root_provenance.value->compatibility_profile == "none");
    assert(!root_provenance.value->source_path.empty());
    assert(root_provenance.value->source_line != 0U);
    assert(target_provenance.value->semantic_unit
        == root_provenance.value->semantic_unit);
    assert(target_provenance.value->standard
        == root_provenance.value->standard);
    assert(target_provenance.value->compatibility_profile
        == root_provenance.value->compatibility_profile);
    assert(root.value->kind == SystemVerilogVpiObjectKind::Root);
    assert(module.value->kind == SystemVerilogVpiObjectKind::Module
        && module.value->parent == root.value->handle);
    assert(target.value->kind == SystemVerilogVpiObjectKind::Variable
        && target.value->parent == root.value->handle);

    fsim::runtime::SystemVerilogVpiTypeDescriptor wide_enum_descriptor;
    wide_enum_descriptor.kind
        = fsim::runtime::SystemVerilogVpiDescriptorKind::Enum;
    wide_enum_descriptor.category
        = fsim::runtime::SystemVerilogVpiValueCategory::Logic4;
    wide_enum_descriptor.width = 129;
    wide_enum_descriptor.is_signed = true;
    wide_enum_descriptor.enum_literals = {
        { "Minimum", fsim::runtime::PackedLogic4::from_msb_string("1" + std::string(128, '0')) },
        { "Unknown", fsim::runtime::PackedLogic4::from_msb_string("X" + std::string(127, '0') + "Z") },
        { "Maximum", fsim::runtime::PackedLogic4::from_msb_string("0" + std::string(128, '1')) },
    };
    fsim::runtime::SystemVerilogVpiTypeInfo wide_enum_info;
    wide_enum_info.category = wide_enum_descriptor.category;
    wide_enum_info.width = wide_enum_descriptor.width;
    wide_enum_info.is_signed = wide_enum_descriptor.is_signed;
    wide_enum_info.descriptor
        = std::make_shared<fsim::runtime::SystemVerilogVpiTypeDescriptor>(
            wide_enum_descriptor);
    const auto wide_enum = registry.create(
        { SystemVerilogVpiObjectKind::Variable, root.value->handle,
            "wide_enum_api", std::nullopt, wide_enum_info });
    assert(wide_enum);
    wide_enum_descriptor.enum_literals[1].value
        = fsim::runtime::PackedLogic4::from_msb_string(
            std::string(129, '0'));
    const auto wide_enum_type = registry.type_info(wide_enum.value);
    assert(wide_enum_type && wide_enum_type.value->descriptor
        && wide_enum_type.value->descriptor->width == 129
        && wide_enum_type.value->descriptor->enum_literals.size() == 3
        && wide_enum_type.value->descriptor->enum_literals[0]
                .value.to_msb_string()
            == "1" + std::string(128, '0')
        && wide_enum_type.value->descriptor->enum_literals[1]
                .value.to_msb_string()
            == "X" + std::string(127, '0') + "Z"
        && fsim::runtime::validate_systemverilog_vpi_descriptor(
            *wide_enum_type.value->descriptor));
    const auto target_type = registry.type_info(target.value->handle);
    const auto input_type = registry.type_info(input_port.value->handle);
    const auto output_type = registry.type_info(output_port.value->handle);
    assert(target_type && input_type && output_type);
    assert(target_type.value->language
            == fsim::runtime::SystemVerilogVpiLanguage::Verilog2005
        && target_type.value->category
            == fsim::runtime::SystemVerilogVpiValueCategory::Logic4
        && target_type.value->width == kWideWidth);
    const std::vector<fsim::runtime::SystemVerilogVpiRange> target_ranges {
        { 136, 0 }
    };
    assert(target_type.value->descriptor
        && target_type.value->descriptor->kind
            == fsim::runtime::SystemVerilogVpiDescriptorKind::PackedArray
        && target_type.value->descriptor->ranges == target_ranges
        && target_type.value->descriptor->children.size() == 1
        && target_type.value->descriptor->children.front().kind
            == fsim::runtime::SystemVerilogVpiDescriptorKind::Scalar
        && target_type.value->descriptor->children.front().category
            == fsim::runtime::SystemVerilogVpiValueCategory::Logic4
        && target_type.value->descriptor->children.front().width == 1);
    const auto target_layout
        = fsim::runtime::validate_systemverilog_vpi_descriptor(
            *target_type.value->descriptor);
    assert(target_layout && target_layout.value.fixed_bits == kWideWidth);
    assert(input_port.value->kind == SystemVerilogVpiObjectKind::Port
        && input_type.value->direction
            == fsim::runtime::SystemVerilogVpiDirection::Input
        && input_type.value->width == kWideWidth);
    assert(output_port.value->kind == SystemVerilogVpiObjectKind::Port
        && output_type.value->direction
            == fsim::runtime::SystemVerilogVpiDirection::Output
        && output_type.value->width == kWideWidth);
    const auto integer_type = registry.type_info(integer.value->handle);
    const auto retained_type = registry.type_info(retained.value->handle);
    const auto pulled_type = registry.type_info(pulled.value->handle);
    const auto combined_type = registry.type_info(combined.value->handle);
    const auto unique_type = registry.type_info(unique.value->handle);
    const auto named_event_type = registry.type_info(named_event.value->handle);
    assert(integer_type && retained_type && pulled_type && combined_type
        && unique_type && named_event_type);
    assert(integer.value->kind == SystemVerilogVpiObjectKind::Variable
        && integer_type.value->category
            == fsim::runtime::SystemVerilogVpiValueCategory::Integer4
        && integer_type.value->width == 32 && integer_type.value->is_signed);
    assert(retained.value->kind == SystemVerilogVpiObjectKind::Net
        && retained_type.value->net_kind
            == fsim::runtime::SystemVerilogVpiNetKind::TriReg);
    assert(pulled.value->kind == SystemVerilogVpiObjectKind::Net
        && pulled_type.value->net_kind
            == fsim::runtime::SystemVerilogVpiNetKind::Tri0);
    assert(combined.value->kind == SystemVerilogVpiObjectKind::Net
        && combined_type.value->net_kind
            == fsim::runtime::SystemVerilogVpiNetKind::Wand);
    assert(unique.value->kind == SystemVerilogVpiObjectKind::Net
        && unique_type.value->net_kind
            == fsim::runtime::SystemVerilogVpiNetKind::Uwire);
    assert(named_event.value->kind == SystemVerilogVpiObjectKind::NamedEvent
        && named_event_type.value->category
            == fsim::runtime::SystemVerilogVpiValueCategory::Event
        && named_event_type.value->width == 0);
    assert(generated_zero.value->kind
            == SystemVerilogVpiObjectKind::GenerateScope
        && generated_one.value->kind
            == SystemVerilogVpiObjectKind::GenerateScope);
    const auto memory_type = registry.type_info(memory.value->handle);
    const auto memory_word_type
        = registry.type_info(memory_word_three.value->handle);
    const std::vector<fsim::runtime::SystemVerilogVpiRange> memory_ranges {
        { 3, 1 }
    };
    assert(memory.value->kind == SystemVerilogVpiObjectKind::Memory
        && memory_type && memory_type.value->descriptor
        && memory_type.value->descriptor->kind
            == fsim::runtime::SystemVerilogVpiDescriptorKind::UnpackedArray
        && memory_type.value->descriptor->ranges == memory_ranges
        && memory_type.value->descriptor->children.size() == 1
        && memory_type.value->descriptor->children.front().width
            == kMemoryWidth
        && memory_word_three.value->kind
            == SystemVerilogVpiObjectKind::Variable
        && memory_word_three.value->parent == memory.value->handle
        && memory_word_type && memory_word_type.value->width == kMemoryWidth);

    const auto eight_type
        = registry.type_info(eight_parameter.value->handle);
    const auto sixteen_type
        = registry.type_info(sixteen_parameter.value->handle);
    const auto signed_type
        = registry.type_info(signed_parameter.value->handle);
    const auto state_type
        = registry.type_info(state_parameter.value->handle);
    const auto implicit_type
        = registry.type_info(implicit_parameter.value->handle);
    assert(eight_parameter.value->kind
            == SystemVerilogVpiObjectKind::Parameter
        && sixteen_parameter.value->kind
            == SystemVerilogVpiObjectKind::Parameter
        && signed_parameter.value->kind
            == SystemVerilogVpiObjectKind::Parameter
        && state_parameter.value->kind
            == SystemVerilogVpiObjectKind::Parameter
        && eight_parameter.value->parent == root.value->handle
        && overridden_byte.value->parent == module.value->handle);
    assert(eight_type && sixteen_type && signed_type && state_type
        && implicit_type);
    assert(eight_type.value->language
            == fsim::runtime::SystemVerilogVpiLanguage::Verilog2005
        && eight_type.value->category
            == fsim::runtime::SystemVerilogVpiValueCategory::Logic4
        && eight_type.value->width == 8 && !eight_type.value->is_signed
        && eight_type.value->is_constant
        && sixteen_type.value->width == 16
        && !sixteen_type.value->is_signed
        && sixteen_type.value->is_constant
        && signed_type.value->width == 16 && signed_type.value->is_signed
        && signed_type.value->is_constant
        && state_type.value->width == 12 && state_type.value->is_constant
        && implicit_type.value->width == 32
        && implicit_type.value->is_signed
        && implicit_type.value->is_constant);
    const std::vector<fsim::runtime::SystemVerilogVpiRange>
        eight_parameter_ranges { { 7, 0 } };
    assert(eight_type.value->descriptor
        && eight_type.value->descriptor->kind
            == fsim::runtime::SystemVerilogVpiDescriptorKind::PackedArray
        && eight_type.value->descriptor->ranges == eight_parameter_ranges);
    assert(parameter_bits(registry, eight_parameter.value->handle, 8)
            == "11111111"
        && parameter_bits(registry, sixteen_parameter.value->handle, 16)
            == "0000000011111111"
        && parameter_bits(registry, signed_parameter.value->handle, 16)
            == "1111111111111001"
        && parameter_bits(registry, state_parameter.value->handle, 12)
            == "10XZ01ZX1100"
        && parameter_bits(registry, implicit_parameter.value->handle, 32)
            == "00000000000000000000000000000101"
        && parameter_bits(registry, overridden_byte.value->handle, 8)
            == "10100101"
        && parameter_bits(registry, default_byte.value->handle, 8)
            == "00010001"
        && parameter_bits(registry, overridden_signed.value->handle, 16)
            == "1111111111110111"
        && parameter_bits(registry, default_signed.value->handle, 16)
            == "1111111111111110"
        && parameter_bits(registry, overridden_state.value->handle, 12)
            == "01ZX10XZ0011"
        && parameter_bits(registry, default_state.value->handle, 12)
            == "10XZ01ZX1100");
    const auto overridden_signed_type
        = registry.type_info(overridden_signed.value->handle);
    const auto default_signed_type
        = registry.type_info(default_signed.value->handle);
    assert(overridden_signed_type && default_signed_type
        && overridden_signed_type.value->width == 16
        && overridden_signed_type.value->is_signed
        && default_signed_type.value->width == 16
        && default_signed_type.value->is_signed);
    assert(values.apply(eight_parameter.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Deposit,
               stored_value("00000000"))
            == fsim::runtime::SystemVerilogVpiValueError::ReadOnly
        && values.apply(state_parameter.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Force,
               stored_value("000000000000"))
            == fsim::runtime::SystemVerilogVpiValueError::ReadOnly);

    std::vector<SystemVerilogVpiObjectInfo> hierarchy { *root.value };
    collect_hierarchy(registry, root.value->handle, hierarchy);
    const auto has_kind = [&](const SystemVerilogVpiObjectKind kind) {
        return std::ranges::any_of(hierarchy, [kind](const auto& object) {
            return object.kind == kind;
        });
    };
    assert(has_kind(SystemVerilogVpiObjectKind::Root)
        && has_kind(SystemVerilogVpiObjectKind::Module)
        && has_kind(SystemVerilogVpiObjectKind::Port)
        && has_kind(SystemVerilogVpiObjectKind::Net)
        && has_kind(SystemVerilogVpiObjectKind::Variable)
        && has_kind(SystemVerilogVpiObjectKind::Memory)
        && has_kind(SystemVerilogVpiObjectKind::Parameter)
        && has_kind(SystemVerilogVpiObjectKind::Process)
        && has_kind(SystemVerilogVpiObjectKind::Driver));
    const auto driver = std::ranges::find_if(
        hierarchy, [&](const auto& object) {
            return object.kind == SystemVerilogVpiObjectKind::Driver
                && object.parent == target.value->handle;
        });
    assert(driver != hierarchy.end());
    const auto driver_type = registry.type_info(driver->handle);
    assert(driver_type && driver_type.value->width == kWideWidth
        && driver_type.value->is_constant && driver_type.value->driver_range
        && driver_type.value->driver_range->offset == 0
        && driver_type.value->driver_range->width == kWideWidth
        && driver_type.value->driver_range->whole);
    const auto strength_driver = std::ranges::find_if(
        hierarchy, [&](const auto& object) {
            return object.kind == SystemVerilogVpiObjectKind::Driver
                && object.parent == strength_net.value->handle;
        });
    assert(strength_driver != hierarchy.end());
    const auto strength_value = registry.read_value(strength_driver->handle,
        fsim::runtime::SystemVerilogVpiValueFormat::Strength);
    assert(strength_value && strength_value.strength.drive.zero == fsim::runtime::SystemVerilogVpiStrengthRank::Pull
        && strength_value.strength.drive.one
            == fsim::runtime::SystemVerilogVpiStrengthRank::Supply);
    std::vector<fsim_vpi_handle_v1> unresolved_drivers;
    for (const auto& object : hierarchy) {
        if (object.kind == SystemVerilogVpiObjectKind::Driver
            && object.parent == unresolved.value->handle) {
            unresolved_drivers.push_back(object.handle);
        }
    }
    assert(unresolved_drivers.size() == 3);
    const auto capture_unresolved_drivers = [&] {
        std::vector<std::string> result;
        for (const auto object : unresolved_drivers) {
            result.push_back(stored_bits(registry, object));
        }
        std::ranges::sort(result);
        return result;
    };

    const auto released_iterator
        = registry.iterate_children(root.value->handle);
    assert(released_iterator
        && registry.release_iterator(released_iterator.value)
            == fsim::runtime::SystemVerilogVpiIteratorError::None);
    const auto replacement_iterator
        = registry.iterate_children(root.value->handle);
    assert(replacement_iterator
        && registry.scan(released_iterator.value).error
            == fsim::runtime::SystemVerilogVpiIteratorError::StaleHandle
        && registry.release_iterator(replacement_iterator.value)
            == fsim::runtime::SystemVerilogVpiIteratorError::None);

    auto& foreign_registry
        = foreign_simulation.systemverilog_vpi_objects();
    assert(foreign_registry.simulation_identity() != identity
        && foreign_registry.lookup(target.value->handle).error
            == fsim::runtime::SystemVerilogVpiObjectError::CrossSimulation);
    const auto foreign_callback
        = foreign_simulation.systemverilog_vpi_callbacks().register_callback(
            { SystemVerilogVpiCallbackKind::ValueChange,
                target.value->handle,
                std::nullopt,
                91,
                [](const SystemVerilogVpiCallbackEvent&) { } });
    assert(foreign_callback.error
            == fsim::runtime::SystemVerilogVpiCallbackError::CrossSimulation
        && foreign_callback.object_error
            == fsim::runtime::SystemVerilogVpiObjectError::CrossSimulation
        && foreign_simulation.systemverilog_vpi_values().apply(
               target.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Deposit,
               stored_value(initial))
            == fsim::runtime::SystemVerilogVpiValueError::CrossSimulation);

    const auto capture_event = [&](const SystemVerilogVpiCallbackEvent& event) {
        assert(event.simulation_identity == identity);
        EventCapture captured { event.kind, { }, event.time.ticks,
            event.time.delta };
        if (event.value) {
            captured.value = packed_bits(*event.value);
        }
        return captured;
    };
    const auto start_callback = callbacks.register_callback(
        { SystemVerilogVpiCallbackKind::StartOfSimulation,
            std::nullopt,
            std::nullopt,
            1,
            [&](const SystemVerilogVpiCallbackEvent& event) {
                capture.start = capture_event(event);
            } });
    const auto value_callback = callbacks.register_callback(
        { SystemVerilogVpiCallbackKind::ValueChange,
            target.value->handle,
            std::nullopt,
            2,
            [&](const SystemVerilogVpiCallbackEvent& event) {
                assert(event.object == target.value->handle && event.value);
                capture.value_events.push_back(capture_event(event));
            } });
    const auto finish_callback = callbacks.register_callback(
        { SystemVerilogVpiCallbackKind::EndOfSimulation,
            std::nullopt,
            std::nullopt,
            3,
            [&](const SystemVerilogVpiCallbackEvent& event) {
                capture.finish = capture_event(event);
            } });
    const auto named_event_callback = callbacks.register_callback(
        { SystemVerilogVpiCallbackKind::ValueChange,
            named_event.value->handle,
            std::nullopt,
            4,
            [&](const SystemVerilogVpiCallbackEvent& event) {
                assert(event.object == named_event.value->handle
                    && !event.value);
                capture.named_events.push_back(capture_event(event));
            } });
    const auto memory_callback = callbacks.register_callback(
        { SystemVerilogVpiCallbackKind::ValueChange,
            memory_word_two.value->handle,
            std::nullopt,
            5,
            [&](const SystemVerilogVpiCallbackEvent& event) {
                assert(event.object == memory_word_two.value->handle
                    && event.value);
                const auto* packed = std::get_if<fsim::runtime::PackedLogic4>(
                    &event.value->payload);
                assert(packed && packed->width() == kMemoryWidth);
                capture.memory_events.push_back(
                    { event.kind, packed->to_msb_string(), event.time.ticks,
                        event.time.delta });
            } });
    assert(start_callback && value_callback && finish_callback
        && named_event_callback && memory_callback);

    assert(values.apply(target.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Force,
               stored_value(forced))
        == fsim::runtime::SystemVerilogVpiValueError::None);
    const auto memory_deposit
        = std::string(kMemoryWidth - 4U, '0') + "1011";
    assert(values.apply(memory_word_three.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Force,
               stored_value(memory_deposit))
            == fsim::runtime::SystemVerilogVpiValueError::ReadOnly
        && values.apply(memory_word_three.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Release)
            == fsim::runtime::SystemVerilogVpiValueError::NotForced);
    const auto signal = simulation.find_signal("vpi_app.evolving");
    assert(signal && simulation.signal_is_forced(*signal)
        && simulation.read_signal(*signal).to_msb_string() == forced
        && forced_bits(registry, target.value->handle) == forced);

    const auto zero_run = simulation.run(0);
    assert(zero_run.status == fsim::runtime::RunStatus::time_limit
        && zero_run.time == 0);
    const auto driven_strength = registry.read_value(strength_driver->handle,
        fsim::runtime::SystemVerilogVpiValueFormat::Strength);
    assert(driven_strength
        && driven_strength.strength.state == fsim::runtime::Logic4::one
        && driven_strength.strength.drive == strength_value.strength.drive);
    capture.unresolved_drivers_at_zero = capture_unresolved_drivers();
    assert(std::ranges::find(capture.unresolved_drivers_at_zero, initial)
        != capture.unresolved_drivers_at_zero.end());

    const auto first_run = simulation.run(5);
    assert(first_run.status == fsim::runtime::RunStatus::time_limit
        && first_run.time == 5);
    capture.stored_at_five = stored_bits(registry, target.value->handle);
    capture.unresolved_drivers_at_five = capture_unresolved_drivers();
    assert(capture.stored_at_five == middle
        && simulation.read_signal(*signal).to_msb_string() == forced
        && stored_bits(registry, driver->handle) == middle
        && std::ranges::find(capture.unresolved_drivers_at_five, next)
            != capture.unresolved_drivers_at_five.end()
        && capture.unresolved_drivers_at_zero
            != capture.unresolved_drivers_at_five);
    const auto target_reader_maximum = data_read.go_to(
        target_traverse.value,
        fsim::runtime::SystemVerilogVpiDataReadControl::MaximumTime);
    assert(target_reader_maximum
        && data_read.property(
               fsim::runtime::SystemVerilogVpiDataReadProperty::HasDataValueChange,
               target_reader_maximum.value).value
        && packed_bits(*data_read.value(target_reader_maximum.value).value)
            == forced);

    assert(values.apply(target.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Deposit,
               stored_value(deposited))
        == fsim::runtime::SystemVerilogVpiValueError::None);
    assert(values.apply(memory_word_three.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Deposit,
               stored_value(memory_deposit))
        == fsim::runtime::SystemVerilogVpiValueError::None);
    capture.deposited_beneath_force
        = stored_bits(registry, target.value->handle);
    assert(capture.deposited_beneath_force == deposited
        && forced_bits(registry, target.value->handle) == forced
        && simulation.read_signal(*signal).to_msb_string() == forced);

    const auto second_run = simulation.run(10);
    assert(second_run.status == fsim::runtime::RunStatus::time_limit
        && second_run.time == 10);
    capture.stored_at_ten = stored_bits(registry, target.value->handle);
    const auto at_ten
        = time.query(fsim::runtime::SystemVerilogVpiTimeFormat::IntegerTicks);
    assert(at_ten && at_ten.ticks == simulation.now()
        && at_ten.delta == simulation.delta() && at_ten.value.high == 0
        && at_ten.value.low == 20);
    capture.time_queries.emplace_back(at_ten.ticks, at_ten.delta);
    capture.memory_probe_at_ten
        = parameter_bits(registry, memory_probe.value->handle, kMemoryWidth);
    assert(capture.stored_at_ten == next
        && forced_bits(registry, target.value->handle) == forced
        && simulation.read_signal(*signal).to_msb_string() == forced
        && stored_bits(registry, driver->handle) == next
        && capture.memory_probe_at_ten == memory_deposit);

    assert(values.apply(target.value->handle,
               fsim::runtime::SystemVerilogVpiWriteKind::Release)
        == fsim::runtime::SystemVerilogVpiValueError::None);
    capture.released_at_ten
        = simulation.read_signal(*signal).to_msb_string();
    // A released variable keeps its forced value until its next procedural
    // assignment (IEEE 1800-2023 10.6.2, 38.34).
    assert(!simulation.signal_is_forced(*signal)
        && capture.released_at_ten == forced);

    const auto stop = control.submit(
        { fsim::runtime::SystemVerilogVpiControlOperation::Stop,
            std::nullopt,
            std::nullopt });
    assert(stop);
    const auto stopped = simulation.run();
    capture.stopped = run_point(stopped);
    assert(stopped.status == fsim::runtime::RunStatus::stopped
        && stopped.time == 10
        && control.status(stop.value).status
            == fsim::runtime::SystemVerilogVpiControlStatus::Applied
        && control.state()
            == fsim::runtime::SystemVerilogVpiControlState::Stopped
        && control.resume()
            == fsim::runtime::SystemVerilogVpiControlError::None);

    const auto third_run = simulation.run(15);
    assert(third_run.status == fsim::runtime::RunStatus::time_limit
        && third_run.time == 15);
    capture.stored_at_fifteen = stored_bits(registry, target.value->handle);
    const auto at_fifteen
        = time.query(fsim::runtime::SystemVerilogVpiTimeFormat::IntegerTicks);
    assert(at_fifteen && at_fifteen.ticks == simulation.now()
        && at_fifteen.delta == simulation.delta()
        && at_fifteen.value.high == 0 && at_fifteen.value.low == 30);
    capture.time_queries.emplace_back(at_fifteen.ticks, at_fifteen.delta);
    assert(capture.stored_at_fifteen == late
        && simulation.read_signal(*signal).to_msb_string() == late);

    const auto finish = control.submit(
        { fsim::runtime::SystemVerilogVpiControlOperation::Finish,
            std::nullopt,
            std::nullopt });
    assert(finish);
    const auto finished = simulation.run();
    capture.finished = run_point(finished);
    assert(finished.status == fsim::runtime::RunStatus::stopped
        && finished.time == 15 && simulation.finished()
        && control.status(finish.value).status
            == fsim::runtime::SystemVerilogVpiControlStatus::Applied
        && control.state()
            == fsim::runtime::SystemVerilogVpiControlState::Finished
        && control.resume()
            == fsim::runtime::SystemVerilogVpiControlError::Terminal);

    assert(capture.start.kind
            == SystemVerilogVpiCallbackKind::StartOfSimulation
        && capture.start.time == 0);
    assert(capture.finish.kind
            == SystemVerilogVpiCallbackKind::EndOfSimulation
        && capture.finish.time == 15);
    // The release at 10 keeps the forced value, so the next change is the
    // assignment at 15.
    if (capture.value_events.size() != 2) {
        std::cerr << "unexpected VPI value events:";
        for (const auto& event : capture.value_events) {
            std::cerr << ' ' << static_cast<unsigned>(event.kind) << '@'
                      << event.time << ':' << event.delta << '=' << event.value;
        }
        std::cerr << '\n';
        assert(capture.value_events.size() == 2);
    }
    assert(capture.value_events[0].kind
            == SystemVerilogVpiCallbackKind::ValueChange
        && capture.value_events[0].value == forced
        && capture.value_events[0].time == 0);
    assert(capture.value_events[1].kind
            == SystemVerilogVpiCallbackKind::ValueChange
        && capture.value_events[1].value == late
        && capture.value_events[1].time == 15);
    assert(capture.memory_events.size() == 2
        && capture.memory_events[0].time == 0
        && capture.memory_events[0].value
            == std::string(kMemoryWidth - 4U, '0') + "10XZ"
        && capture.memory_events[1].time == 5
        && capture.memory_events[1].value
            == std::string(kMemoryWidth - 4U, '0') + "01ZX");
    assert(callbacks.status(start_callback.value).status
            == fsim::runtime::SystemVerilogVpiCallbackStatus::Fired
        && callbacks.status(finish_callback.value).status
            == fsim::runtime::SystemVerilogVpiCallbackStatus::Fired
        && callbacks.status(value_callback.value).status
            == fsim::runtime::SystemVerilogVpiCallbackStatus::Active
        && callbacks.remove_callback(value_callback.value)
            == fsim::runtime::SystemVerilogVpiCallbackError::None
        && callbacks.status(value_callback.value).status
            == fsim::runtime::SystemVerilogVpiCallbackStatus::Removed);
    return capture;
}

void test_verilog_1995_profile(
    const std::filesystem::path& directory,
    const std::filesystem::path& source)
{
    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = "vpi-verilog-1995";
    config.project.top = "verilog:work.legacy_vpi";
    config.project.time_resolution = "1ns";
    config.build.cache_path = directory / "cache-verilog-1995";
    config.run.max_deltas = 1'000;
    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::verilog;
    sources.standard = "1995";
    sources.library = "work";
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));

    auto project = build_project(config);
    fsim::app::Simulation simulation { std::move(project),
        config.run.max_deltas, fsim::app::SimulationEngine::interpreter };
    auto& registry = simulation.systemverilog_vpi_objects();
    const auto root = registry.find("legacy_vpi");
    const auto value = registry.find("legacy_vpi.value");
    assert(root && value);
    const auto root_type = registry.type_info(root.value->handle);
    const auto value_type = registry.type_info(value.value->handle);
    assert(root_type && value_type);
    assert(root_type.value->language == SystemVerilogVpiLanguage::Verilog1995
        && value_type.value->language
            == SystemVerilogVpiLanguage::Verilog1995
        && value_type.value->width == 129
        && value_type.value->category
            == fsim::runtime::SystemVerilogVpiValueCategory::Logic4);

    std::vector<SystemVerilogVpiObjectInfo> hierarchy { *root.value };
    collect_hierarchy(registry, root.value->handle, hierarchy);
    assert(std::ranges::none_of(hierarchy, [](const auto& object) {
        return object.kind == SystemVerilogVpiObjectKind::Interface
            || object.kind == SystemVerilogVpiObjectKind::Program
            || object.kind == SystemVerilogVpiObjectKind::Package
            || object.kind == SystemVerilogVpiObjectKind::Class
            || object.kind == SystemVerilogVpiObjectKind::ClassProperty
            || object.kind == SystemVerilogVpiObjectKind::Assertion;
    }));
    const auto run = simulation.run();
    assert(run.status == fsim::runtime::RunStatus::stopped
        && simulation.finished());
    const auto snapshot = registry.snapshot_values();
    assert(snapshot);
    const auto& value_state = object_state(snapshot, value.value->handle);
    assert(value_state.value);
    const auto* packed = std::get_if<fsim::runtime::PackedLogic4>(
        &value_state.value->payload);
    assert(packed && packed->width() == 129
        && packed->to_msb_string() == std::string(129, 'X'));
}

void test_systemverilog_metadata(
    const std::filesystem::path& directory,
    const std::filesystem::path& source)
{
    auto config = make_systemverilog_metadata_config(directory, source);
    const auto instrumented = build_project(config);
    const auto& discovered = instrumented.design.code_coverage_inventory();
    assert(discovered && discovered->total_points == 16U);
    config.coverage.enabled = false;
    auto project = build_project(config);
    std::ifstream source_input(source, std::ios::binary);
    const std::string source_text(
        std::istreambuf_iterator<char> { source_input },
        std::istreambuf_iterator<char> { });
    const auto source_identity
        = fsim::frontend::make_code_coverage_source_identity(
            directory, source,
            std::as_bytes(std::span { source_text.data(), source_text.size() }));
    assert(!project.code_coverage_enabled && source_identity.ok()
        && !project.design.specializations().empty());
    const std::array inventory_sources {
        fsim::elaboration::CoverageInventorySource {
            project.design.specializations().front().source,
            *source_identity.identity }
    };
    const auto point_identity
        = fsim::frontend::make_code_coverage_point_identity(
            inventory_sources.front().identity,
            fsim::frontend::CodeCoverageLanguage::SystemVerilog,
            fsim::frontend::CodeCoverageConstructKind::Statement,
            { 1U, 2U });
    assert(point_identity.ok());
    std::vector<fsim::elaboration::CoverageInstanceInventoryDraft> drafts;
    for (const auto& specialization : project.design.specializations()) {
        drafts.push_back({ specialization.id,
            { { *point_identity.identity,
                fsim::runtime::CodeCoverageMetric::Statement,
                0U, { 1U, 2U }, 1U, { } } }, { } });
    }
    assert(project.design
            .attach_code_coverage_inventory(inventory_sources, drafts)
            .ok());
    project.code_coverage_enabled = true;
    fsim::app::Simulation simulation { std::move(project),
        config.run.max_deltas, fsim::app::SimulationEngine::interpreter };
    auto& registry = simulation.systemverilog_vpi_objects();
    auto& callbacks = simulation.systemverilog_vpi_callbacks();
    auto& assertions = simulation.systemverilog_vpi_assertions();
    auto& coverage = simulation.systemverilog_vpi_coverage();

    const auto root = registry.find("vpi_metadata");
    const auto interface_instance = registry.find("vpi_metadata.bus");
    const auto program_instance = registry.find("vpi_metadata.stimulus");
    // A package's scope is `pkg::` (IEEE 1800-2023 3.13, 37.10).
    const auto package = registry.find("vpi_metadata_pkg::");
    const auto packet = registry.find("vpi_metadata_pkg::packet");
    // A class defn member's full name joins with `::` (37.10 detail 5).
    const auto payload = registry.find("vpi_metadata_pkg::packet::payload");
    assert(root && interface_instance && program_instance && package && packet
        && payload);
    const auto has_2005_profile = [&](const fsim_vpi_handle_v1 handle) {
        const auto type = registry.type_info(handle);
        return type && type.value->language
            == SystemVerilogVpiLanguage::SystemVerilog2005;
    };
    assert(has_2005_profile(root.value->handle)
        && has_2005_profile(interface_instance.value->handle)
        && has_2005_profile(program_instance.value->handle)
        && has_2005_profile(package.value->handle)
        && has_2005_profile(packet.value->handle)
        && has_2005_profile(payload.value->handle));
    assert(root.value->kind == SystemVerilogVpiObjectKind::Root);
    assert(interface_instance.value->kind
        == SystemVerilogVpiObjectKind::Interface);
    assert(interface_instance.value->parent == root.value->handle);
    assert(program_instance.value->kind
        == SystemVerilogVpiObjectKind::Program);
    assert(program_instance.value->parent == root.value->handle);
    assert(package.value->kind == SystemVerilogVpiObjectKind::Package);
    assert(packet.value->kind == SystemVerilogVpiObjectKind::Class
        && packet.value->parent == package.value->handle);
    assert(payload.value->kind
            == SystemVerilogVpiObjectKind::ClassProperty
        && payload.value->parent == packet.value->handle);

    const auto packet_type = registry.type_info(packet.value->handle);
    const auto payload_type = registry.type_info(payload.value->handle);
    assert(packet_type && packet_type.value->descriptor);
    assert(packet_type.value->descriptor->kind
            == fsim::runtime::SystemVerilogVpiDescriptorKind::Class
        && packet_type.value->descriptor->nominal_name
            == "work::vpi_metadata_pkg::packet"
        && packet_type.value->descriptor->member_names
            == std::vector<std::string> { "payload" });
    assert(payload_type && payload_type.value->descriptor);
    assert(payload_type.value->descriptor->kind
            == fsim::runtime::SystemVerilogVpiDescriptorKind::PackedArray
        && payload_type.value->width == 129
        && payload_type.value->is_signed);
    const std::vector<fsim::runtime::SystemVerilogVpiRange> payload_ranges {
        { 128, 0 }
    };
    assert(payload_type.value->descriptor->ranges == payload_ranges);

    std::vector<SystemVerilogVpiObjectInfo> hierarchy { *root.value };
    collect_hierarchy(registry, root.value->handle, hierarchy);
    const auto assertion = std::ranges::find_if(
        hierarchy, [](const auto& object) {
            return object.kind == SystemVerilogVpiObjectKind::Assertion;
        });
    assert(assertion != hierarchy.end());
    assert(assertion->name == "$assertion");
    assert(has_2005_profile(assertion->handle));
    std::vector<fsim::runtime::SystemVerilogVpiAssertionEvent> events;
    const auto collect = [&](const SystemVerilogVpiCallbackEvent& event) {
        assert(event.assertion && event.object == assertion->handle);
        events.push_back(*event.assertion);
    };
    const auto success = callbacks.register_callback(
        { SystemVerilogVpiCallbackKind::AssertionSuccess, assertion->handle,
            std::nullopt, 101, collect });
    const auto failure = callbacks.register_callback(
        { SystemVerilogVpiCallbackKind::AssertionFailure, assertion->handle,
            std::nullopt, 102, collect });
    using CoverageControl
        = fsim::runtime::SystemVerilogVpiCoverageControl;
    using CoverageType = fsim::runtime::SystemVerilogVpiCoverageType;
    using CoverageProperty
        = fsim::runtime::SystemVerilogVpiCoverageProperty;
    using CoverageStatus
        = fsim::runtime::simir::SystemVerilogCoverageStatus;
    const auto stopped = coverage.control({ CoverageControl::Stop,
        CoverageType::Assertion, assertion->handle, { } });
    const auto started = coverage.control({ CoverageControl::Start,
        CoverageType::Assertion, assertion->handle, { } });
    assert(success && failure && stopped && started
        && stopped.value == static_cast<std::int32_t>(CoverageStatus::ok)
        && started.value == static_cast<std::int32_t>(CoverageStatus::ok)
        && assertions.status(assertion->handle).enabled
        && coverage.property(CoverageProperty::AssertCoverage,
               assertion->handle)
                   .value
            == 1);

    const auto run = simulation.run();
    assert(run.status == fsim::runtime::RunStatus::stopped
        && simulation.finished());
    assert(std::ranges::any_of(events, [](const auto& event) {
        return event.name == "request_check"
            && event.kind
            == fsim::runtime::SystemVerilogVpiAssertionKind::Assertion
            && event.outcome
            == fsim::runtime::SystemVerilogVpiAssertionOutcome::Failure;
    }));
    assert(std::ranges::any_of(events, [](const auto& event) {
        return event.name == "request_check"
            && event.outcome
            == fsim::runtime::SystemVerilogVpiAssertionOutcome::Success;
    }));
    assert(callbacks.status(success.value).status
            == fsim::runtime::SystemVerilogVpiCallbackStatus::Active
        && callbacks.status(failure.value).status
            == fsim::runtime::SystemVerilogVpiCallbackStatus::Active);
    const auto assertion_status = assertions.status(assertion->handle);
    assert(assertion_status
        && assertion_status.kind
            == fsim::runtime::SystemVerilogVpiAssertionKind::Assertion
        && assertion_status.statistics.attempts == events.size()
        && assertion_status.statistics.successes > 0
        && assertion_status.statistics.failures > 0);
    const auto coverage_check = coverage.control({ CoverageControl::Check,
        CoverageType::Assertion, assertion->handle, { } });
    assert(coverage_check
        && coverage_check.value
            == static_cast<std::int32_t>(CoverageStatus::ok)
        && coverage.property(CoverageProperty::AssertAttemptCovered,
               assertion->handle)
                   .value
            == static_cast<std::int32_t>(
                assertion_status.statistics.attempts)
        && coverage.property(CoverageProperty::AssertSuccessCovered,
               assertion->handle)
                   .value
            == static_cast<std::int32_t>(
                assertion_status.statistics.successes)
        && coverage.property(CoverageProperty::AssertFailureCovered,
               assertion->handle)
                   .value
            == static_cast<std::int32_t>(
                assertion_status.statistics.failures));

    const auto database_name = "vpi-standard-coverage.fsimcov";
    const auto saved = coverage.control({ CoverageControl::Save,
        CoverageType::Statement, std::nullopt, database_name });
    assert(saved
        && saved.value == static_cast<std::int32_t>(CoverageStatus::ok));
    const auto database = fsim::artifact::read_coverage_database(
        directory / database_name);
    assert(database.ok() && !database.contents->metrics.empty()
        && std::ranges::all_of(
            database.contents->metrics, [](const auto& metric) {
                return metric.name_space
                        == fsim::artifact::CoverageDatabaseNamespace::Code
                    && (metric.family
                            == fsim::artifact::CoverageDatabaseMetricFamily::Statement
                        || metric.family
                            == fsim::artifact::CoverageDatabaseMetricFamily::Branch
                        || metric.family
                            == fsim::artifact::CoverageDatabaseMetricFamily::Line);
            }));
    const auto duplicate_merge = coverage.control({ CoverageControl::Merge,
        CoverageType::Statement, std::nullopt, database_name });
    const auto unavailable_save = coverage.control({ CoverageControl::Save,
        CoverageType::Toggle, std::nullopt, "toggle.fsimcov" });
    assert(duplicate_merge
        && duplicate_merge.value
            == static_cast<std::int32_t>(CoverageStatus::error)
        && unavailable_save
        && unavailable_save.value
            == static_cast<std::int32_t>(CoverageStatus::no_coverage)
        && !std::filesystem::exists(directory / "toggle.fsimcov")
        && fsim::artifact::read_coverage_database(
               directory / database_name)
               .contents
            == database.contents);

    const auto reset = coverage.control({ CoverageControl::Reset,
        CoverageType::Assertion, assertion->handle, { } });
    assert(reset
        && reset.value == static_cast<std::int32_t>(CoverageStatus::ok)
        && assertions.status(assertion->handle).statistics
            == fsim::runtime::SystemVerilogVpiAssertionStatistics { }
        && coverage.property(CoverageProperty::AssertAttemptCovered,
               assertion->handle)
                   .value
            == 0);
}

void test_direct_read_map_cache_invalidation()
{
    using fsim::app::application_detail::DirectReadMapCache;
    using fsim::app::application_detail::DirectReadPlaneLayoutKey;
    using fsim::runtime::simir::DirectSignalReadCapabilityKey;

    constexpr auto unsupported = std::numeric_limits<std::uint32_t>::max();
    const std::array<std::uint32_t, 2> static_signals { 3U, 4U };
    std::array<std::uint32_t, 2> runtime_signals { unsupported, unsupported };
    std::array<std::uint64_t, 8> plane_storage { };
    std::array<std::uint64_t, 8> replacement_plane_storage { };
    DirectReadPlaneLayoutKey plane_layout;
    plane_layout.buffers[0] = {
        plane_storage.data(), plane_storage.size()
    };
    DirectReadMapCache cache;
    std::size_t support_queries = 0U;
    const auto mixed_support = [&support_queries](const std::uint32_t signal) {
        ++support_queries;
        return signal == 3U;
    };
    const auto first_owner
        = fsim::runtime::simir::allocate_direct_signal_read_owner_token();
    const auto second_owner
        = fsim::runtime::simir::allocate_direct_signal_read_owner_token();
    assert(first_owner != 0U && second_owner != 0U
        && first_owner != second_owner);

    assert(!cache.refresh(
        static_signals, runtime_signals,
        DirectSignalReadCapabilityKey { first_owner, 1U }, plane_layout,
        true, plane_storage.size(), mixed_support));
    assert(support_queries == 2U);
    assert(runtime_signals[0] == 3U && runtime_signals[1] == unsupported);

    // A stable owner and epoch reuse the per-slot map without re-querying.
    assert(!cache.refresh(
        static_signals, runtime_signals,
        DirectSignalReadCapabilityKey { first_owner, 1U }, plane_layout,
        true, plane_storage.size(), mixed_support));
    assert(support_queries == 2U);
    plane_storage[0] = std::uint64_t { 0x55U };
    assert(!cache.refresh(
        static_signals, runtime_signals,
        DirectSignalReadCapabilityKey { first_owner, 1U }, plane_layout,
        true, plane_storage.size(), mixed_support));
    assert(support_queries == 2U);

    std::array<std::uint32_t, 2> replacement_runtime_signals {
        unsupported, unsupported
    };
    assert(!cache.refresh(
        static_signals, replacement_runtime_signals,
        DirectSignalReadCapabilityKey { first_owner, 1U }, plane_layout,
        true, plane_storage.size(), mixed_support));
    assert(support_queries == 4U);
    assert(replacement_runtime_signals[0] == 3U
        && replacement_runtime_signals[1] == unsupported);

    // The destination buffer, direct-plane bound, and validity result are
    // explicit cache inputs too; changed inputs cannot reuse stale slots.
    assert(!cache.refresh(
        static_signals, replacement_runtime_signals,
        DirectSignalReadCapabilityKey { first_owner, 1U }, plane_layout,
        true, 4U, mixed_support));
    assert(support_queries == 5U);
    assert(replacement_runtime_signals[0] == 3U
        && replacement_runtime_signals[1] == unsupported);
    assert(!cache.refresh(
        static_signals, replacement_runtime_signals,
        DirectSignalReadCapabilityKey { first_owner, 1U }, plane_layout,
        false, plane_storage.size(), mixed_support));
    assert(support_queries == 5U);
    assert(replacement_runtime_signals[0] == unsupported
        && replacement_runtime_signals[1] == unsupported);
    assert(!cache.refresh(
        static_signals, replacement_runtime_signals,
        DirectSignalReadCapabilityKey { first_owner, 1U }, plane_layout,
        true, plane_storage.size(), mixed_support));
    assert(support_queries == 7U);
    assert(replacement_runtime_signals[0] == 3U
        && replacement_runtime_signals[1] == unsupported);

    // Capability changes must advance the epoch and rebuild every slot.
    const auto all_supported = [&support_queries](const std::uint32_t) {
        ++support_queries;
        return true;
    };
    assert(cache.refresh(
        static_signals, runtime_signals,
        DirectSignalReadCapabilityKey { first_owner, 2U }, plane_layout,
        true, plane_storage.size(), all_supported));
    assert(support_queries == 9U);
    assert(runtime_signals == static_signals);

    // Distinct lifetime tokens prevent an allocator-reused Impl address from
    // inheriting the prior lifetime's permissions at the same plane address.
    assert(!cache.refresh(
        static_signals, runtime_signals,
        DirectSignalReadCapabilityKey { second_owner, 1U }, plane_layout,
        true, plane_storage.size(), mixed_support));
    assert(support_queries == 11U);
    assert(runtime_signals[0] == 3U && runtime_signals[1] == unsupported);

    // Plane reallocation invalidates the map even when the capability key is
    // unchanged, because its storage identity is part of the cache key.
    plane_layout.buffers[0] = {
        replacement_plane_storage.data(), replacement_plane_storage.size()
    };
    assert(cache.refresh(
        static_signals, runtime_signals,
        DirectSignalReadCapabilityKey { second_owner, 1U }, plane_layout,
        true, replacement_plane_storage.size(), all_supported));
    assert(support_queries == 13U);
    assert(runtime_signals == static_signals);

    // Custom contexts with the default zero key are dynamic and are checked
    // on every resume, so permissions can change without stale map entries.
    bool dynamic_support = false;
    const auto dynamic_query = [&support_queries, &dynamic_support](
                                   const std::uint32_t) {
        ++support_queries;
        return dynamic_support;
    };
    assert(!cache.refresh(
        static_signals, replacement_runtime_signals,
        DirectSignalReadCapabilityKey { }, plane_layout,
        true, replacement_plane_storage.size(), dynamic_query));
    assert(replacement_runtime_signals[0] == unsupported
        && replacement_runtime_signals[1] == unsupported);
    assert(!cache.refresh(
        static_signals, replacement_runtime_signals,
        DirectSignalReadCapabilityKey { }, plane_layout,
        true, replacement_plane_storage.size(), dynamic_query));
    assert(support_queries == 17U);
    dynamic_support = true;
    assert(cache.refresh(
        static_signals, replacement_runtime_signals,
        DirectSignalReadCapabilityKey { }, plane_layout,
        true, replacement_plane_storage.size(), dynamic_query));
    assert(support_queries == 19U);
    assert(replacement_runtime_signals == static_signals);
}

} // namespace

int main()
{
    const auto nonce = std::chrono::steady_clock::now()
                           .time_since_epoch()
                           .count();
    TemporaryDirectory temporary {
        std::filesystem::temp_directory_path()
        / ("fsim-vpi-application-" + std::to_string(nonce))
    };
    std::filesystem::create_directories(temporary.path);
    test_direct_read_map_cache_invalidation();
    const auto legacy_source = temporary.path / "vpi-verilog-1995.v";
    {
        std::ofstream output(legacy_source, std::ios::binary);
        output << R"(module legacy_vpi;
  reg [128:0] value;
  initial begin
    value = {129{1'bx}};
    #1 $finish;
  end
endmodule
)";
        assert(output.good());
    }
    test_verilog_1995_profile(temporary.path, legacy_source);
    test_retained_array_memory_vpi(temporary.path);
    test_multidimensional_array_memory_vpi(temporary.path);
    test_public_aggregate_array_signal_deposit(temporary.path);
    const auto source = temporary.path / "vpi-application.v";
    const auto initial = make_bits({ 0, 68, 136 });
    const auto middle = make_bits({ 1, 37, 97, 135 });
    const auto next = make_bits({ 2, 41, 89, 134 });
    const auto late = make_bits({ 3, 47, 83, 133 });
    const auto deposited = make_bits({ 4, 53, 79, 132 });
    auto forced = make_bits({ 5, 59, 73, 131 });
    forced[0] = 'X';
    forced[1] = 'Z';
    const std::string unknown(kWideWidth, 'x');
    {
        std::ofstream output(source, std::ios::binary);
        output << "module vpi_leaf #(\n"
               << "  parameter [7:0] BYTE_PARAM = 8'h11,\n"
               << "  parameter signed [15:0] LEAF_SIGNED_PARAM = -16'sd2,\n"
               << "  parameter [11:0] LEAF_STATE_PARAM = 12'b10xz01zx1100\n"
               << ") (input [136:0] input_value, output [136:0] mirror);\n"
               << "  assign mirror = input_value;\n"
               << "endmodule\n"
               << "module vpi_app #(\n"
               << "  parameter [7:0] EIGHT_PARAM = 8'hff,\n"
               << "  parameter [15:0] SIXTEEN_PARAM = 16'h00ff,\n"
               << "  parameter signed [15:0] SIGNED_PARAM = -16'sd7,\n"
               << "  parameter [11:0] STATE_PARAM = 12'b10xz01zx1100\n"
               << ");\n"
               << "  reg [136:0] evolving;\n"
               << "  localparam IMPLICIT_PARAM = 5;\n"
               << "  reg [136:0] hidden_a;\n"
               << "  reg [136:0] hidden_b;\n"
               << "  wire [136:0] unresolved;\n"
               << "  wire [136:0] mirror;\n"
               << "  wire [136:0] default_mirror;\n"
               << "  integer signed_counter;\n"
               << "  trireg retained;\n"
               << "  tri0 pulled;\n"
               << "  wand combined;\n"
               << "  uwire unique_net;\n"
               << "  event fired;\n"
               << "  reg event_seen;\n"
               << "  reg [70:0] words [3:1];\n"
               << "  reg [70:0] memory_probe;\n"
               << "  wire strength_net;\n"
               << "  assign (pull0, supply1) strength_net = 1'b1;\n"
               << "  always @(fired) event_seen = 1'b1;\n"
               << "  vpi_leaf #(\n"
               << "    .BYTE_PARAM(8'ha5),\n"
               << "    .LEAF_SIGNED_PARAM(-16'sd9),\n"
               << "    .LEAF_STATE_PARAM(12'b01zx10xz0011)\n"
               << "  ) leaf(evolving, mirror);\n"
               << "  vpi_leaf leaf_default(evolving, default_mirror);\n"
               << "  genvar lane;\n"
               << "  generate\n"
               << "    for (lane = 0; lane < 2; lane = lane + 1) begin : generated\n"
               << "      reg leaf_value;\n"
               << "      initial leaf_value = lane;\n"
               << "    end\n"
               << "  endgenerate\n"
               << "  assign unresolved = hidden_a;\n"
               << "  assign unresolved = hidden_b;\n"
               << "  assign unresolved = 137'b" << unknown << ";\n"
               << "  initial begin\n"
               << "    words[3] = 71'b"
               << std::string(kMemoryWidth - 4U, '0') << "1101;\n"
               << "    words[2] = 71'b"
               << std::string(kMemoryWidth - 4U, '0') << "10xz;\n"
               << "    #5 words[2] = 71'b"
               << std::string(kMemoryWidth - 4U, '0') << "01zx;\n"
               << "    #5 memory_probe = words[3];\n"
               << "  end\n"
               << "  initial begin\n"
               << "    signed_counter = -1;\n"
               << "    -> fired;\n"
               << "    hidden_a = 137'b" << initial << ";\n"
               << "    hidden_b = 137'b" << middle << ";\n"
               << "    #5 hidden_a = 137'b" << next << ";\n"
               << "  end\n"
               << "  initial begin\n"
               << "    evolving = 137'b" << initial << ";\n"
               << "    #5 evolving = 137'b" << middle << ";\n"
               << "    #5 evolving = 137'b" << next << ";\n"
               << "    #5 evolving = 137'b" << late << ";\n"
               << "    #5 $finish;\n"
               << "  end\n"
               << "endmodule\n";
        assert(output.good());
    }

    const auto interpreter = execute(
        make_config(temporary.path, source, fsim::project::Optimization::o2),
        fsim::app::SimulationEngine::interpreter,
        initial, middle, next, late, deposited, forced);
    const auto compiled_o0 = execute(
        make_config(temporary.path, source, fsim::project::Optimization::o0),
        fsim::app::SimulationEngine::debug,
        initial, middle, next, late, deposited, forced);
    const auto compiled_o2 = execute(
        make_config(temporary.path, source, fsim::project::Optimization::o2),
        fsim::app::SimulationEngine::compiled,
        initial, middle, next, late, deposited, forced);
    assert(interpreter.compiled_processes == 0);
    assert(compiled_o0.compiled_processes == 0
        && compiled_o2.compiled_processes == 0);
    assert(interpreter.observably_equal(compiled_o0)
        && interpreter.observably_equal(compiled_o2));
    assert(interpreter.named_events.size() == 1
        && interpreter.named_events.front().value.empty());
    test_dormant_runtime_updates(
        make_config(temporary.path, source, fsim::project::Optimization::o2),
        late);

    const auto metadata_source = temporary.path / "vpi-metadata.sv";
    {
        std::ofstream output(metadata_source, std::ios::binary);
        output << R"(
package vpi_metadata_pkg;
class packet;
  logic signed [128:0] payload;
endclass
endpackage

interface vpi_metadata_if;
  logic ready;
endinterface

program vpi_metadata_program;
initial #100;
endprogram

module vpi_metadata;
  vpi_metadata_if bus();
  vpi_metadata_program stimulus();
  logic clock;
  logic request;
  property requested;
    @(posedge clock) request;
  endproperty
  request_check: assert property (requested)
    $display("vpi assertion pass");
    else $display("vpi assertion failure");
  initial begin
    clock = 1'b0;
    forever #1 clock = ~clock;
  end
  initial begin
    request = 1'b0;
    #2 request = 1'b1;
    #3 $finish;
  end
endmodule
)";
        assert(output.good());
    }
    test_systemverilog_metadata(temporary.path, metadata_source);
    return 0;
}

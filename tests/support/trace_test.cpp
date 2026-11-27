// SPDX-License-Identifier: Apache-2.0
// The compiler-phase trace channels (docs/trace-channels.md): FSIM_TRACE
// parsing, the unknown-name warning, and the record format written to
// FSIM_TRACE_FILE.
#include "fsim/support/trace.hpp"

#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

namespace {

using fsim::support::TraceChannel;

[[nodiscard]] std::uint64_t bit(const TraceChannel channel)
{
    return std::uint64_t { 1 } << static_cast<unsigned>(channel);
}

void test_table_names_every_channel()
{
    for (std::size_t index { }; index < fsim::support::trace_channels.size(); ++index) {
        const auto& info = fsim::support::trace_channels[index];
        assert(static_cast<std::size_t>(info.channel) == index);
        assert(!info.name.empty());
        assert(!info.description.empty());
        assert(fsim::support::trace_channel_name(info.channel) == info.name);
        // Names are distinct and parse back to their own channel.
        const auto parsed = fsim::support::parse_trace_selection(info.name);
        assert(parsed.mask == bit(info.channel));
        assert(parsed.unknown.empty());
    }
    assert(fsim::support::trace_channel_name(TraceChannel::vhdl_overload)
        == "vhdl-overload");
    assert(fsim::support::trace_channel_name(TraceChannel::hir_frames) == "hir-frames");
}

void test_names_and_all()
{
    const auto two = fsim::support::parse_trace_selection(
        "vhdl-overload, vhdl-box-default");
    assert(two.mask == (bit(TraceChannel::vhdl_overload) | bit(TraceChannel::vhdl_box_default)));
    assert(two.unknown.empty());
    assert(fsim::support::trace_selection_warning(two).empty());

    std::uint64_t every { };
    for (const auto& info : fsim::support::trace_channels) {
        every |= bit(info.channel);
    }
    assert(fsim::support::parse_trace_selection("all").mask == every);
    assert(fsim::support::parse_trace_selection("elab-binding,all").mask == every);
}

void test_empty()
{
    for (const std::string_view text : { "", ",", " , ,", "  " }) {
        const auto selection = fsim::support::parse_trace_selection(text);
        assert(selection.mask == 0U);
        assert(selection.unknown.empty());
        assert(fsim::support::trace_selection_warning(selection).empty());
    }
}

void test_unknown_names_warn_once()
{
    const auto selection = fsim::support::parse_trace_selection(
        "vhdl-lookup,VHDL-LOOKUP,no-such-channel");
    // Names are exact (configuration parsing, not HDL names).
    assert(selection.mask == bit(TraceChannel::vhdl_lookup));
    assert(selection.unknown.size() == 2U);
    assert(selection.unknown[0] == "VHDL-LOOKUP");
    assert(selection.unknown[1] == "no-such-channel");
    const auto warning = fsim::support::trace_selection_warning(selection);
    // One line naming the unknown names and every valid one.
    assert(warning.find('\n') == warning.size() - 1U);
    assert(warning.find("'VHDL-LOOKUP', 'no-such-channel'") != std::string::npos);
    assert(warning.find("valid names: all") != std::string::npos);
    for (const auto& info : fsim::support::trace_channels) {
        assert(warning.find(info.name) != std::string::npos);
    }
}

void set_environment(const char* name, const std::string& value)
{
#if defined(_WIN32)
    const int result = _putenv_s(name, value.c_str());
#else
    const int result = setenv(name, value.c_str(), 1);
#endif
    assert(result == 0);
}

// The process reads FSIM_TRACE once, on the first trace_enabled call: set
// before it, the environment selects the channels and the file.
void test_records_go_to_the_file(const std::filesystem::path& directory)
{
    const auto file = directory / "trace.log";
    set_environment("FSIM_TRACE", "vhdl-typing,specialization");
    set_environment("FSIM_TRACE_FILE", file.string());
    assert(fsim::support::trace_enabled(TraceChannel::vhdl_typing));
    assert(fsim::support::trace_enabled(TraceChannel::specialization));
    assert(!fsim::support::trace_enabled(TraceChannel::vhdl_lookup));
    assert(!fsim::support::trace_enabled(TraceChannel::hir_frames));
    // Read once: a later change of the environment changes nothing.
    set_environment("FSIM_TRACE", "all");
    assert(!fsim::support::trace_enabled(TraceChannel::vhdl_lookup));

    fsim::support::trace(TraceChannel::vhdl_typing,
        fsim::support::TraceLocation { "a.vhd", 12U, 3U }, "chose x\nnext");
    fsim::support::trace(TraceChannel::specialization, "no location");
    std::ifstream in { file };
    const std::string text { std::istreambuf_iterator<char> { in },
        std::istreambuf_iterator<char> { } };
    assert(text
        == "fsim-trace vhdl-typing a.vhd:12:3: chose x next\n"
           "fsim-trace specialization: no location\n");
}

} // namespace

int main()
{
    test_table_names_every_channel();
    test_names_and_all();
    test_empty();
    test_unknown_names_warn_once();

    std::error_code error;
    const auto base = std::filesystem::temp_directory_path(error);
    assert(!error);
    const auto directory = base
        / ("fsim-trace-test-"
            + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory, error);
    assert(!error);
    test_records_go_to_the_file(directory);
    std::filesystem::remove(directory / "trace.log", error);
    std::filesystem::remove(directory, error);
    return 0;
}

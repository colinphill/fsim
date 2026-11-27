// SPDX-License-Identifier: Apache-2.0
// The build self-check of the design-IR builder indexes (gate BD2 K6): the
// indexes are built for one design and checked against a fresh build of
// them. Run by fsim.verify-index-guard-design-ir-<name>
// (CheckVerifyIndexGuard.cmake: FSIM_VERIFY_LOOKUP_CORRUPT=design-ir:<name>
// must abort it in verify mode and nowhere else).
#include "fsim/app/built_project.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/project/project.hpp"

#include "../../src/app/application_internal.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>

namespace {

struct TemporaryDirectory {
    std::filesystem::path path;

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

} // namespace

int main()
{
    const auto nonce
        = std::chrono::steady_clock::now().time_since_epoch().count();
    TemporaryDirectory directory { std::filesystem::temp_directory_path()
        / ("fsim-design-ir-index-guard-" + std::to_string(nonce)) };
    std::filesystem::create_directories(directory.path);
    const auto source = directory.path / "top.sv";
    {
        std::ofstream output { source, std::ios::binary | std::ios::trunc };
        output << "module leaf #(parameter int W = 2) (input logic [W-1:0] i, "
                  "output logic o);\n"
                  "  function automatic logic first(input logic [W-1:0] v);\n"
                  "    return v[0];\n"
                  "  endfunction\n"
                  "  always_comb o = first(i);\n"
                  "endmodule\n"
                  "module top;\n"
                  "  logic [1:0] a = 2'b01;\n"
                  "  logic q;\n"
                  "  leaf #(.W(2)) child (.i(a), .o(q));\n"
                  "  initial #1 $display(\"%b\", q);\n"
                  "endmodule\n";
    }
    fsim::project::Config config;
    config.base_directory = directory.path;
    config.project.name = "design-ir-index-guard";
    config.project.top = "sv:work.top";
    config.project.time_resolution = "1ns";
    config.build.cache_path = directory.path / "cache";
    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::system_verilog;
    sources.standard = "2017";
    sources.library = "work";
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));
    fsim::diagnostic::Engine diagnostics;
    const auto built = fsim::app::build_project(config, diagnostics);
    if (!built) {
        fsim::diagnostic::print_text(std::cerr, diagnostics);
        std::cerr << "design-ir-index-guard: the project did not build\n";
        return 2;
    }
    return 0;
}

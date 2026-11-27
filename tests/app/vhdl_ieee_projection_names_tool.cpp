// SPDX-License-Identifier: Apache-2.0
// Prints the names the compiler-supplied IEEE packages declare for each VHDL
// standard (the declarations of the precompiled standard library's units; no
// package is projected from a name list any more, gate BD2 E2), so that the
// derived per-standard package sources can be compared against them
// (cmake/RunIeeeNameAgreement.cmake). Usage: tool WORK_DIRECTORY OUTPUT_FILE.
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/project/project.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::array<std::string_view, 5> standards {
    "1987", "1993", "2002", "2008", "2019"
};
struct ProbedPackage {
    std::string_view name;
    // An uninstantiated package (IEEE 1076-2008 4.7): a use clause shall not
    // name it (12.4), so the probe references it by an instantiation, which
    // whose generic map gives an actual only to each generic without a
    // default (4.9, 6.5.7.2): float_generic_pkg's formal generic package
    // fixed_pkg (IEEE 1076-2008 G.5) takes an instance of fixed_generic_pkg.
    bool uninstantiated { };
    std::string_view generic_map { };
};

constexpr std::array<ProbedPackage, 13> packages { {
    { "std_logic_1164" }, { "std_logic_textio" }, { "numeric_bit" },
    { "numeric_std" }, { "math_real" }, { "math_complex" },
    { "numeric_bit_unsigned" }, { "numeric_std_unsigned" },
    { "fixed_float_types" }, { "fixed_generic_pkg", true }, { "fixed_pkg" },
    { "float_generic_pkg", true, "fixed_pkg => work.probe_fixed" },
    { "float_pkg" }
} };

} // namespace

int main(const int argc, const char* const argv[])
{
    if (argc != 3) {
        std::cerr << "usage: tool WORK_DIRECTORY OUTPUT_FILE\n";
        return 2;
    }
    const std::filesystem::path directory { argv[1] };
    std::filesystem::create_directories(directory);
    std::ofstream output { argv[2] };
    for (const auto standard : standards) {
        for (const auto& probed : packages) {
            const auto package = probed.name;
            const auto source = directory / "probe.vhd";
            {
                std::ofstream stream { source };
                if (probed.uninstantiated) {
                    // A context clause applies to its own design unit only
                    // (IEEE 1076-2008 13.1); the earlier instance is a
                    // library unit of WORK (13.2).
                    if (!probed.generic_map.empty()) {
                        stream << "library ieee;\npackage probe_fixed is new "
                                  "ieee.fixed_generic_pkg;\n";
                    }
                    stream << "library ieee;\npackage probe_instance is new ieee."
                           << package;
                    if (!probed.generic_map.empty()) {
                        stream << "\n  generic map (" << probed.generic_map
                               << ")";
                    }
                    stream << ";\nentity probe is\nend probe;\n";
                } else {
                    stream << "library ieee;\nuse ieee." << package
                           << ".all;\nentity probe is\nend probe;\n";
                }
            }
            fsim::project::Config config;
            config.base_directory = directory;
            config.project.name = "ieee-names";
            config.project.top = "vhdl:work.probe";
            config.project.time_resolution = "1ns";
            config.build.cache_path = directory / "cache";
            fsim::project::SourceSet sources;
            sources.language = fsim::project::Language::vhdl;
            sources.standard = std::string { standard };
            sources.library = "work";
            sources.files.push_back(source);
            config.source_sets.push_back(std::move(sources));
            fsim::diagnostic::Engine diagnostics;
            const auto checked = fsim::app::check_project(config, diagnostics);
            if (!checked) {
                std::string code = "none";
                for (const auto& diagnostic : diagnostics.diagnostics()) {
                    if (diagnostic.severity
                        == fsim::diagnostic::Severity::error) {
                        code = diagnostic.code;
                        break;
                    }
                }
                output << "UNAVAILABLE\t" << standard << '\t' << package
                       << '\t' << code << '\n';
                continue;
            }
            const auto& units = checked->vhdl_hir.units();
            const auto found = std::ranges::find_if(
                units, [&](const fsim::semantic::vhdl::Unit& unit) {
                    return unit.kind == fsim::semantic::vhdl::UnitKind::package
                        && unit.library == "ieee" && unit.name == package;
                });
            if (found == units.end()) {
                output << "UNAVAILABLE\t" << standard << '\t' << package
                       << "\tabsent\n";
                continue;
            }
            // The NAMES line is kept (empty) for the checker's format: the
            // names of a package are its declarations below.
            output << "NAMES\t" << standard << '\t' << package << '\n';
            // The declarations of the compiler-supplied unit.
            const auto& hir = checked->vhdl_hir;
            std::vector<std::string> declared;
            std::map<std::uint32_t,
                const fsim::semantic::vhdl::TypeDefinition*> enumerations;
            for (const auto& type : hir.types()) {
                if (type.form == fsim::semantic::vhdl::TypeForm::enumeration
                    && type.declaration.valid()) {
                    enumerations.emplace(type.declaration.value(), &type);
                }
            }
            // Declaration ids are not positions: a precompiled standard
            // library's units keep their own ids in the linked design.
            for (const auto id : found->declarations) {
                const auto* declaration = hir.find_declaration(id);
                if (declaration == nullptr) {
                    return 3;
                }
                // The generics of a package template are interface
                // declarations of its generic clause (IEEE 1076-2019
                // 6.5.6.2), not declarations of its declarative part (4.7).
                if (fsim::semantic::vhdl::is_generic_formal(
                        declaration->form)) {
                    continue;
                }
                declared.push_back(
                    fsim::support::ascii_lower(declaration->name));
                // A type declaration declares its enumeration literals
                // (IEEE 1076-2019 5.2.2.1), which the unit's declaration
                // list holds as children of the type. The checker compares
                // identifier literals: character literals are not names.
                const auto type = enumerations.find(declaration->id.value());
                if (type == enumerations.end()) {
                    continue;
                }
                for (const auto& literal : type->second->enumeration_literals) {
                    if (!literal.spelling.empty()
                        && literal.spelling.front() != '\'') {
                        declared.push_back(
                            fsim::support::ascii_lower(literal.spelling));
                    }
                }
            }
            std::ranges::sort(declared);
            declared.erase(
                std::unique(declared.begin(), declared.end()), declared.end());
            output << "DECLARED\t" << standard << '\t' << package;
            for (const auto& name : declared) {
                output << '\t' << name;
            }
            output << '\n';
        }
    }
    return output ? 0 : 1;
}

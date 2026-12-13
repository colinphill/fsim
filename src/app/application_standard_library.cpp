// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "application_standard_library_artifact_internal.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/sha256.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/vhdl_standard_package_form.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/compiler/object_cache.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/library/artifact.hpp"
#include "fsim/project/project.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/environment.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <ios>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace fsim::app::application_detail {

namespace {

    struct StdPackageSource {
        std::string_view name;
        std::string_view path;
        std::string_view hash;
    };

    constexpr std::string_view kIeeePackageRevision = "ieee-p1076:1076-2019:16a012320947d378611cc7457f64ed76cb52bac4";

    constexpr std::array kStdPackages {
        StdPackageSource { "standard", "std/standard.vhdl",
            "0c091149ab228e6a2a53cc9bf1a377ca393e2208384dfb92bccc4f24b8e5deef" },
        StdPackageSource { "reflection", "std/reflection.vhdl",
            "66f6366e77c67385c2b66ecb2e746bed091090f41d870742886aa5576042d698" },
    };

    template <typename Range>
    void append_strings(std::vector<std::string>& target, const Range& values)
    {
        target.insert(target.end(), values.begin(), values.end());
    }

    frontend::VhdlPredefinedEnvironment predefined_environment(
        const frontend::VhdlStandard standard,
        const std::string_view library)
    {
        frontend::VhdlPredefinedEnvironment result;
        result.identity = "ieee-1076-standard:"
            + std::string { frontend::to_string(standard) } + ":fsim-v3";
        result.working_library = library.empty() ? "work" : std::string { library };
        result.implicit_libraries = { "std", "work" };
        result.implicit_packages = { "std.standard.all" };
        result.declarations = {
            "boolean", "bit", "character", "severity_level", "integer",
            "real", "time", "natural", "positive", "string", "bit_vector",
            "universal_integer", "universal_real"
        };
        if (standard >= frontend::VhdlStandard::Vhdl1993) {
            append_strings(
                result.declarations,
                std::array<std::string, 3> {
                    "file_open_kind", "file_open_status", "delay_length" });
        }
        if (standard >= frontend::VhdlStandard::Vhdl2008) {
            append_strings(
                result.declarations,
                std::array<std::string, 4> {
                    "boolean_vector", "integer_vector", "real_vector",
                    "time_vector" });
        }
        if (standard >= frontend::VhdlStandard::Vhdl2019) {
            result.declarations.emplace_back("range_direction");
        }
        result.operator_profiles = {
            "and(boolean,boolean)->boolean", "or(boolean,boolean)->boolean",
            "nand(boolean,boolean)->boolean", "nor(boolean,boolean)->boolean",
            "xor(boolean,boolean)->boolean", "not(boolean)->boolean",
            "and(bit,bit)->bit", "or(bit,bit)->bit", "nand(bit,bit)->bit",
            "nor(bit,bit)->bit", "xor(bit,bit)->bit", "not(bit)->bit",
            "+(universal_integer,universal_integer)->universal_integer",
            "-(universal_integer,universal_integer)->universal_integer",
            "*(universal_integer,universal_integer)->universal_integer",
            "/(universal_integer,universal_integer)->universal_integer",
            "mod(universal_integer,universal_integer)->universal_integer",
            "rem(universal_integer,universal_integer)->universal_integer",
            "**(universal_integer,universal_integer)->universal_integer",
            "+(universal_real,universal_real)->universal_real",
            "-(universal_real,universal_real)->universal_real",
            "*(universal_real,universal_real)->universal_real",
            "/(universal_real,universal_real)->universal_real",
            "*(time,universal_integer)->time",
            "/(time,universal_integer)->time",
            "/(time,time)->universal_integer",
            "&(bit_vector,bit_vector)->bit_vector",
            "&(string,string)->string"
        };
        if (standard >= frontend::VhdlStandard::Vhdl1993) {
            append_strings(
                result.operator_profiles,
                std::array<std::string, 8> {
                    "xnor(boolean,boolean)->boolean", "xnor(bit,bit)->bit",
                    "sll(bit_vector,integer)->bit_vector",
                    "srl(bit_vector,integer)->bit_vector",
                    "sla(bit_vector,integer)->bit_vector",
                    "sra(bit_vector,integer)->bit_vector",
                    "rol(bit_vector,integer)->bit_vector",
                    "ror(bit_vector,integer)->bit_vector" });
        }
        if (standard >= frontend::VhdlStandard::Vhdl2008) {
            append_strings(
                result.operator_profiles,
                std::array<std::string, 9> {
                    "and(boolean_vector)->boolean", "or(boolean_vector)->boolean",
                    "nand(boolean_vector)->boolean", "nor(boolean_vector)->boolean",
                    "xor(boolean_vector)->boolean", "xnor(boolean_vector)->boolean",
                    "?"
                    "?(boolean)->boolean",
                    "minimum(integer,integer)->integer",
                    "maximum(integer,integer)->integer" });
        }
        result.time_units = { "fs", "ps", "ns", "us", "ms", "sec", "min", "hr" };
        result.default_time_unit = "fs";
        result.attributes = {
            "left", "right", "high", "low", "range", "length", "pos",
            "val", "succ", "pred", "leftof", "rightof", "event", "last_value",
            "stable"
        };
        if (standard >= frontend::VhdlStandard::Vhdl1993) {
            append_strings(
                result.attributes,
                std::array<std::string, 15> {
                    "reverse_range", "ascending", "image", "value", "delayed",
                    "quiet", "transaction", "active", "last_event", "last_active",
                    "driving", "driving_value", "simple_name", "instance_name",
                    "path_name" });
        }
        if (standard >= frontend::VhdlStandard::Vhdl2008) {
            append_strings(
                result.attributes,
                std::array<std::string, 2> { "subtype", "element" });
        }
        if (standard >= frontend::VhdlStandard::Vhdl2019) {
            append_strings(
                result.attributes,
                std::array<std::string, 3> { "reflect", "converse", "record" });
        }
        return result;
    }

    void stamp_predefined_environments(frontend::ParsedDesign& parsed)
    {
        for (auto& unit : parsed.units) {
            if (unit.language != frontend::Language::Vhdl2008) {
                continue;
            }
            unit.vhdl_predefined_environment = predefined_environment(
                unit.vhdl_standard,
                unit.library.empty() ? std::string_view { "work" }
                                     : std::string_view { unit.library });
        }
    }

    frontend::VhdlStandard ieee_package_minimum_standard(
        const std::string_view package)
    {
        // VITAL is served in every edition (1995 profiles in VHDL-1987,
        // 2000 elsewhere); VITAL_Memory only exists in the 2000 revision.
        if (package == "numeric_bit" || package == "numeric_std"
            || package == "math_real" || package == "math_complex"
            || package == "vital_memory") {
            return frontend::VhdlStandard::Vhdl1993;
        }
        if (package == "numeric_bit_unsigned"
            || package == "numeric_std_unsigned"
            || package == "fixed_float_types" || package == "fixed_generic_pkg"
            || package == "fixed_pkg" || package == "float_generic_pkg"
            || package == "float_pkg") {
            return frontend::VhdlStandard::Vhdl2008;
        }
        return frontend::VhdlStandard::Vhdl1987;
    }

    // The packages served from the standard library artifacts (gate BD D2).
    struct ArtifactPackage {
        std::string_view library;
        std::string_view name;
    };

    constexpr std::array kArtifactPackages {
        ArtifactPackage { "std", "textio" },
        ArtifactPackage { "std", "env" },
        ArtifactPackage { "ieee", "std_logic_1164" },
        ArtifactPackage { "ieee", "numeric_bit" },
        ArtifactPackage { "ieee", "numeric_std" },
        ArtifactPackage { "ieee", "numeric_bit_unsigned" },
        ArtifactPackage { "ieee", "numeric_std_unsigned" },
        ArtifactPackage { "ieee", "math_real" },
        ArtifactPackage { "ieee", "math_complex" },
        ArtifactPackage { "ieee", "std_logic_textio" },
        ArtifactPackage { "ieee", "std_logic_arith" },
        ArtifactPackage { "ieee", "std_logic_signed" },
        ArtifactPackage { "ieee", "std_logic_unsigned" },
        ArtifactPackage { "ieee", "std_logic_misc" },
        ArtifactPackage { "ieee", "fixed_float_types" },
        ArtifactPackage { "ieee", "fixed_generic_pkg" },
        ArtifactPackage { "ieee", "fixed_pkg" },
        ArtifactPackage { "ieee", "float_generic_pkg" },
        ArtifactPackage { "ieee", "float_pkg" },
        ArtifactPackage { "ieee", "vital_timing" },
        ArtifactPackage { "ieee", "vital_primitives" },
        ArtifactPackage { "ieee", "vital_memory" },
    };

    const ArtifactPackage* artifact_package(
        const std::string_view library, const std::string_view name)
    {
        const auto found = std::ranges::find_if(
            kArtifactPackages, [&](const ArtifactPackage& package) {
                return package.library == library && package.name == name;
            });
        return found == kArtifactPackages.end() ? nullptr : &*found;
    }

    // "library.name" as the package omission of the linker spells it.
    std::string artifact_package_key(const ArtifactPackage& package)
    {
        return std::string { package.library } + "." + std::string { package.name };
    }

    frontend::VhdlStandard artifact_package_minimum_standard(
        const ArtifactPackage& package)
    {
        if (package.library == "std") {
            return package.name == "env" ? frontend::VhdlStandard::Vhdl2008
                                         : frontend::VhdlStandard::Vhdl1987;
        }
        return ieee_package_minimum_standard(package.name);
    }

    std::optional<frontend::VhdlStandard> requested_ieee_standard(
        const frontend::ParsedDesign& parsed,
        diagnostic::Engine& diagnostics)
    {
        std::optional<frontend::VhdlStandard> selected;
        for (const auto& unit : parsed.units) {
            if (unit.language != frontend::Language::Vhdl2008) {
                continue;
            }
            for (const auto& item : unit.vhdl_context) {
                if (item.kind != frontend::VhdlContextItemKind::UseClause) {
                    continue;
                }
                for (const auto& name : item.selected_names) {
                    // The packages of IEEE and the STD packages served from
                    // the standard library artifacts.
                    const auto library_end = name.find('.');
                    if (library_end == std::string::npos) {
                        continue;
                    }
                    const auto library = std::string_view { name }.substr(
                        0U, library_end);
                    if (library != "ieee" && library != "std") {
                        continue;
                    }
                    const auto package_end = name.find('.', library_end + 1U);
                    const auto package = std::string_view { name }.substr(
                        library_end + 1U,
                        package_end == std::string::npos
                            ? std::string::npos
                            : package_end - library_end - 1U);
                    const auto* served = artifact_package(library, package);
                    if (library == "std" && served == nullptr) {
                        continue;
                    }
                    const auto minimum = served != nullptr
                        ? artifact_package_minimum_standard(*served)
                        : ieee_package_minimum_standard(package);
                    if (unit.vhdl_standard < minimum) {
                        diagnostics.error(
                            "FSIM-FE-VHSTD-003",
                            "compiler-supplied " + std::string { library }
                                + "." + std::string { package }
                                + " requires VHDL-"
                                + std::string { frontend::to_string(minimum) }
                                + ", but the owning source selects VHDL-"
                                + std::string { frontend::to_string(unit.vhdl_standard) }
                                + "; select the newer revision or use a compatible package",
                            span(item.span));
                        return std::nullopt;
                    }
                    if (!selected) {
                        selected = unit.vhdl_standard;
                    } else if (*selected != unit.vhdl_standard) {
                        diagnostics.error(
                            "FSIM-FE-VHSTD-005",
                            "compiler-supplied IEEE packages cannot be shared by VHDL-"
                                + std::string { frontend::to_string(*selected) }
                                + " and VHDL-"
                                + std::string { frontend::to_string(unit.vhdl_standard) }
                                + " sources in one analyzed library; analyze them into "
                                  "separate libraries",
                            span(item.span));
                        return std::nullopt;
                    }
                }
            }
        }
        return selected;
    }

    const StdPackageSource* std_package_source(const std::string_view name)
    {
        const auto found = std::ranges::find(kStdPackages, name,
            &StdPackageSource::name);
        return found == kStdPackages.end() ? nullptr : &*found;
    }

    bool uses_package(
        const frontend::ParsedDesign& parsed,
        const std::string_view package,
        const std::string_view library = "ieee")
    {
        const auto prefix = std::string { library } + "." + std::string { package };
        for (const auto& unit : parsed.units) {
            if (unit.language != frontend::Language::Vhdl2008) {
                continue;
            }
            for (const auto& item : unit.vhdl_context) {
                if (item.kind != frontend::VhdlContextItemKind::UseClause) {
                    continue;
                }
                for (const auto& name : item.selected_names) {
                    if (name == prefix || name.starts_with(prefix + ".")) {
                        return true;
                    }
                }
            }
            // A use clause of any declarative region, or an expanded name
            // (STD.ENV.STOP; STD is implicitly visible, 13.2).
            if (std::ranges::binary_search(
                    unit.vhdl_library_unit_references, prefix)) {
                return true;
            }
        }
        return false;
    }

    // Whether a unit references the IEEE context `context` (16.9).
    bool uses_context(
        const frontend::ParsedDesign& parsed,
        const std::string_view context)
    {
        const auto name = "ieee." + std::string { context };
        for (const auto& unit : parsed.units) {
            if (unit.language != frontend::Language::Vhdl2008) {
                continue;
            }
            for (const auto& item : unit.vhdl_context) {
                if (item.kind
                        == frontend::VhdlContextItemKind::ContextReference
                    && std::ranges::find(item.selected_names, name)
                        != item.selected_names.end()) {
                    return true;
                }
            }
        }
        return false;
    }

    // The standard synthesis contexts of library IEEE (IEEE 1076-2019 16.9).
    constexpr std::string_view kIeeeBitContextSource = R"vhdl(-- SPDX-License-Identifier: Apache-2.0
context ieee_bit_context is
  library ieee;
  use ieee.numeric_bit.all;
end context ieee_bit_context;
)vhdl";

    constexpr std::string_view kIeeeStdContextSource = R"vhdl(-- SPDX-License-Identifier: Apache-2.0
context ieee_std_context is
  library ieee;
  use ieee.std_logic_1164.all;
  use ieee.numeric_std.all;
end context ieee_std_context;
)vhdl";

    std::filesystem::path library_root()
    {
        if (const auto override = support::environment_variable("FSIM_IEEE_LIBRARY");
            override && !override->empty()) {
            return std::filesystem::path { *override }.lexically_normal();
        }
#if defined(FSIM_IEEE_LIBRARY_SOURCE_DIR)
        return std::filesystem::path { FSIM_IEEE_LIBRARY_SOURCE_DIR }
            .lexically_normal();
#else
        return { };
#endif
    }

    std::optional<std::string> checked_source_text(
        const std::filesystem::path& path,
        const std::string_view expected,
        diagnostic::Engine& diagnostics)
    {
        auto stream = support::native_fs::open_ifstream(path, std::ios::binary);
        if (!stream) {
            diagnostics.error(
                "FSIM-FE-VHSTD-001",
                "bundled IEEE 1076-2019 source is unavailable: "
                    + fsim::support::path_to_utf8(path));
            return std::nullopt;
        }
        std::string text {
            std::istreambuf_iterator<char>(stream),
            std::istreambuf_iterator<char>()
        };
        if (!stream.good() && !stream.eof()) {
            diagnostics.error(
                "FSIM-FE-VHSTD-001",
                "bundled IEEE 1076-2019 source could not be read: "
                    + fsim::support::path_to_utf8(path));
            return std::nullopt;
        }
        const auto digest = support::Sha256::hex(
            support::Sha256::digest(text));
        if (digest != expected) {
            diagnostics.error(
                "FSIM-FE-VHSTD-002",
                "bundled IEEE 1076-2019 source failed its pinned checksum: "
                    + fsim::support::path_to_utf8(path));
            return std::nullopt;
        }
        return text;
    }

    CheckedSource checked_source(
        const std::filesystem::path& path,
        const std::string_view text,
        std::filesystem::path backing_path = { })
    {
        CheckedSource source;
        source.path = path;
        source.backing_path = std::move(backing_path);
        source.content_digest = support::Sha256::hex(
            support::Sha256::digest(text));
        compiler::CacheKeyBuilder key;
        key.add(
            "compilation-unit-snapshot-schema",
            "fsim-hdl-compilation-unit-v2-relocatable");
        key.add(
            "input-name",
            fsim::support::path_to_utf8(path.filename()));
        key.add("input-content", source.content_digest);
        source.compilation_unit_digest = key.finish();
        return source;
    }

    void stamp_projected_unit_identities(
        std::vector<frontend::DesignUnit>& units,
        const CheckedSource& declaration_source,
        const CheckedSource* body_source = nullptr)
    {
        for (auto& unit : units) {
            unit.compilation_unit_identity
                = !unit.primary_name.empty() && body_source != nullptr
                ? body_source->compilation_unit_digest
                : declaration_source.compilation_unit_digest;
        }
    }

    struct GovernedPackageIdentity {
        std::string revision;
        std::string source_digest;
    };

    std::optional<GovernedPackageIdentity> governed_package_identity(
        const std::string_view qualified_name,
        const frontend::VhdlStandard standard)
    {
        const auto separator = qualified_name.find('.');
        if (separator != std::string_view::npos) {
            const auto* served = artifact_package(
                qualified_name.substr(0U, separator),
                qualified_name.substr(separator + 1U));
            if (served != nullptr) {
                if (standard < artifact_package_minimum_standard(*served)) {
                    return std::nullopt;
                }
                const auto key = expected_standard_library_artifact_key(standard);
                return GovernedPackageIdentity {
                    standard_library_package_revision(standard), key.sources_digest
                };
            }
        }
        if (qualified_name.starts_with("std.")) {
            if (standard != frontend::VhdlStandard::Vhdl2019) {
                return std::nullopt;
            }
            const auto* source = std_package_source(qualified_name.substr(4U));
            if (source == nullptr) {
                return std::nullopt;
            }
            return GovernedPackageIdentity {
                std::string { kIeeePackageRevision },
                std::string { source->hash }
            };
        }
        return std::nullopt;
    }

} // namespace

std::string_view vhdl_compatibility_profile() noexcept
{
    // This identity versions the compiler-owned Synopsys compatibility surface
    // independently from the selected IEEE 1076 revision. Change 11 adds the
    // declaration/provenance surface; Change 12 will advance it for bodies.
    return "fsim-synopsys-ieee-compat-v2";
}

std::string vhdl_compatibility_profile(
    const std::string_view source_profile)
{
    std::string result { vhdl_compatibility_profile() };
    if (!source_profile.empty()) {
        result.push_back(',');
        result.append(source_profile);
    }
    return result;
}

std::optional<std::string_view> vhdl_source_compatibility_from_profile(
    const std::string_view profile) noexcept
{
    if (profile == vhdl_compatibility_profile()) {
        return std::string_view { };
    }
    constexpr std::string_view legacy_profile {
        "fsim-synopsys-ieee-compat-v2,legacy-unprotected-shared-variable"
    };
    if (profile == legacy_profile) {
        return "legacy-unprotected-shared-variable";
    }
    return std::nullopt;
}

void stamp_vhdl_predefined_context(frontend::ParsedDesign& parsed)
{
    for (auto& unit : parsed.units) {
        if (unit.language != frontend::Language::Vhdl2008) {
            continue;
        }
        if (unit.vhdl_compatibility_profile.empty()) {
            unit.vhdl_compatibility_profile = vhdl_compatibility_profile();
        }
    }
    stamp_predefined_environments(parsed);
}

void inject_vhdl_standard_libraries(
    CompilationWorkspace& checked,
    diagnostic::Engine& diagnostics,
    const StandardLibraryLoader& load_standard_libraries,
    const bool complete_environment,
    const semantic::CompiledDesign* const environment,
    const StandardLibraryClosure* const closure)
{
    stamp_vhdl_predefined_context(checked.parsed);
    const auto root = library_root();
    const bool has_vhdl = std::ranges::any_of(
        checked.parsed.units, [](const frontend::DesignUnit& unit) {
            return unit.language == frontend::Language::Vhdl2008;
        });
    const bool populate_complete_environment
        = complete_environment && has_vhdl;
    const bool has_vhdl_2019 = std::ranges::any_of(
        checked.parsed.units, [](const frontend::DesignUnit& unit) {
            return unit.language == frontend::Language::Vhdl2008
                && unit.vhdl_standard == frontend::VhdlStandard::Vhdl2019;
        });
    if (has_vhdl_2019) {
        for (const auto& package : kStdPackages) {
            const bool conflict = std::ranges::any_of(
                checked.parsed.units,
                [&](const frontend::DesignUnit& unit) {
                    return unit.language == frontend::Language::Vhdl2008
                        && unit.kind == frontend::UnitKind::VhdlPackage
                        && unit.library == "std" && unit.name == package.name;
                });
            if (conflict) {
                diagnostics.error(
                    "FSIM-FE-VHSTD-004",
                    "the compiler-supplied std."
                        + std::string { package.name }
                        + " package cannot be redeclared by a project source");
                return;
            }
            const auto backing_path = root / std::filesystem::path { package.path };
            const auto source = checked_source_text(
                backing_path, package.hash, diagnostics);
            if (!source) {
                return;
            }
            checked.standard_sources.push_back(checked_source(
                std::filesystem::path { "fsim-standard" } / "2019"
                    / std::filesystem::path { package.path },
                *source, backing_path));
        }
    }
    const auto diagnostic_count = diagnostics.diagnostics().size();
    auto requested_standard = requested_ieee_standard(
        checked.parsed, diagnostics);
    if (!requested_standard
        && diagnostics.diagnostics().size() != diagnostic_count) {
        return;
    }
    // A design that names a standard package only by expanded name (no use
    // clause) loads the edition of its own VHDL units (owner 11-19: each
    // source set maps the std/ieee pair of its standard).
    if (!requested_standard) {
        const auto source = std::ranges::find_if(
            checked.parsed.units, [](const frontend::DesignUnit& unit) {
                return unit.language == frontend::Language::Vhdl2008;
            });
        if (source != checked.parsed.units.end()) {
            requested_standard = source->vhdl_standard;
        }
    }
    const bool vital_memory = uses_package(checked.parsed, "vital_memory");
    const bool vital_primitives = vital_memory
        || uses_package(checked.parsed, "vital_primitives");
    const bool vital_timing = vital_primitives
        || uses_package(checked.parsed, "vital_timing");
    const bool bit_context = uses_context(checked.parsed, "ieee_bit_context");
    const bool std_context = uses_context(checked.parsed, "ieee_std_context");
    const bool numeric_bit_unsigned = uses_package(
        checked.parsed, "numeric_bit_unsigned");
    const bool numeric_bit = numeric_bit_unsigned || bit_context
        || uses_package(checked.parsed, "numeric_bit");
    const bool numeric_std_unsigned = uses_package(
        checked.parsed, "numeric_std_unsigned");
    const bool math_complex = uses_package(checked.parsed, "math_complex");
    const bool float_pkg = uses_package(checked.parsed, "float_pkg");
    const bool float_generic = float_pkg
        || uses_package(checked.parsed, "float_generic_pkg");
    const bool fixed_pkg = uses_package(checked.parsed, "fixed_pkg");
    const bool fixed_generic = float_generic || fixed_pkg
        || uses_package(checked.parsed, "fixed_generic_pkg");
    const bool fixed_types = fixed_generic
        || uses_package(checked.parsed, "fixed_float_types");
    const bool math_real = fixed_generic || math_complex
        || uses_package(checked.parsed, "math_real");
    const bool numeric_std = fixed_generic || numeric_std_unsigned
        || std_context || uses_package(checked.parsed, "numeric_std");
    const bool std_textio = uses_package(checked.parsed, "textio", "std");
    const bool std_env = uses_package(checked.parsed, "env", "std");
    const bool logic_textio = uses_package(checked.parsed, "std_logic_textio");
    const bool std_logic_signed = uses_package(checked.parsed, "std_logic_signed");
    const bool std_logic_unsigned = uses_package(checked.parsed, "std_logic_unsigned");
    const bool std_logic_misc = uses_package(checked.parsed, "std_logic_misc");
    const bool std_logic_arith = std_logic_signed || std_logic_unsigned
        || uses_package(checked.parsed, "std_logic_arith");
    const bool std_logic = vital_timing || numeric_std || numeric_std_unsigned
        || logic_textio
        || std_logic_arith || std_logic_misc
        || uses_package(checked.parsed, "std_logic_1164");
    if (!populate_complete_environment
        && !std_logic && !logic_textio && !numeric_bit && !numeric_bit_unsigned
        && !numeric_std && !numeric_std_unsigned && !math_real && !math_complex
        && !fixed_types && !fixed_generic && !fixed_pkg
        && !float_generic && !float_pkg && !std_logic_arith
        && !std_logic_signed && !std_logic_unsigned && !std_logic_misc && !vital_timing
        && !vital_primitives && !vital_memory && !std_textio && !std_env) {
        return;
    }
    const auto standard = requested_standard.value_or(
        frontend::VhdlStandard::Vhdl2008);
    // The packages of the standard library artifact of `standard` that the
    // design requests (IEEE 1076-2019 16.4, 16.5, 16.8, 16.10; 16.2, 16.3):
    // the artifact is loaded and linked with the design, less the packages
    // nothing requests.
    {
        std::set<std::string> kept;
        for (const auto& package : kArtifactPackages) {
            const bool available
                = standard >= artifact_package_minimum_standard(package);
            const auto name = package.name;
            const bool requested = populate_complete_environment && available
                ? true
                : package.library == "std"
                    ? (name == "textio" ? std_textio : std_env)
                    : name == "std_logic_1164" ? std_logic
                    : name == "numeric_bit"    ? numeric_bit
                    : name == "numeric_bit_unsigned" ? numeric_bit_unsigned
                    : name == "numeric_std"    ? numeric_std
                    : name == "numeric_std_unsigned" ? numeric_std_unsigned
                    : name == "math_real"      ? math_real
                    : name == "math_complex"   ? math_complex
                    : name == "std_logic_textio" ? logic_textio
                    : name == "std_logic_arith"  ? std_logic_arith
                    : name == "std_logic_signed" ? std_logic_signed
                    : name == "std_logic_unsigned" ? std_logic_unsigned
                    : name == "std_logic_misc"   ? std_logic_misc
                    : name == "fixed_float_types" ? fixed_types
                    : name == "fixed_generic_pkg" ? fixed_generic
                    : name == "fixed_pkg"        ? fixed_pkg || float_generic
                    : name == "float_generic_pkg" ? float_generic
                    : name == "float_pkg"        ? float_pkg
                    : name == "vital_timing"     ? vital_timing
                    : name == "vital_primitives" ? vital_primitives
                                                 : vital_memory;
            if (!available || !requested) {
                continue;
            }
            const bool conflict = std::ranges::any_of(
                checked.parsed.units,
                [&](const frontend::DesignUnit& unit) {
                    return unit.language == frontend::Language::Vhdl2008
                        && unit.kind == frontend::UnitKind::VhdlPackage
                        && unit.library == package.library
                        && unit.name == name;
                });
            if (conflict) {
                diagnostics.error(
                    "FSIM-FE-VHSTD-004",
                    "the compiler-supplied " + std::string { package.library }
                        + "." + std::string { name }
                        + " package cannot be redeclared by a project source");
                return;
            }
            kept.insert(artifact_package_key(package));
        }
        // A compile environment that already holds every package of the
        // edition's precompiled libraries these need (the same revision)
        // serves them: they are not loaded a second time, and the link of
        // the environment needs no projection (analysis plan step A2). Their
        // dependency records come from the environment's packages
        // (vhdl_package_dependencies records every compiler package of the
        // linked design).
        // The packages (library, name) the environment serves, else none.
        const auto served_by_environment = [&](const std::vector<std::string>& packages)
            -> std::optional<std::vector<std::pair<std::string, std::string>>> {
            if (environment == nullptr || closure == nullptr || packages.empty()) {
                return std::nullopt;
            }
            diagnostic::Engine quiet;
            auto needed = (*closure)(standard, packages, quiet);
            if (!needed || needed->empty()) {
                return std::nullopt;
            }
            const std::string edition { frontend::to_string(standard) };
            const auto revision = standard_library_package_revision(standard);
            const bool all_served = std::ranges::all_of(*needed, [&](const auto& package) {
                return std::ranges::any_of(environment->vhdl_units(),
                    [&](const semantic::vhdl::Unit& unit) {
                        return unit.kind == semantic::vhdl::UnitKind::package
                            && unit.primary_name.empty()
                            && unit.standard == edition
                            && unit.standard_package_revision == revision
                            && support::ascii_lower(unit.library)
                                == support::ascii_lower(package.first)
                            && support::ascii_lower(unit.name)
                                == support::ascii_lower(package.second);
                    });
            });
            return all_served ? std::move(needed) : std::nullopt;
        };
        const auto served = kept.empty()
            ? std::nullopt
            : served_by_environment(std::vector<std::string> { kept.begin(), kept.end() });
        if (served) {
            // The records a load would make (the lowered-body store keys on
            // them): one per package of the closure.
            const auto key = expected_standard_library_artifact_key(standard);
            for (const auto& [library, name] : *served) {
                const auto package = support::ascii_lower(library) + "." + support::ascii_lower(name);
                checked.precompiled_vhdl_package_dependencies.push_back({
                    std::string { frontend::to_string(standard) },
                    predefined_environment(standard,
                        support::ascii_lower(library) == "std"
                            ? std::string_view { "std" }
                            : std::string_view { "ieee" })
                        .identity,
                    package,
                    standard_library_package_revision(standard),
                    key.sources_digest });
            }
        }
        if (!kept.empty() && !served) {
            const std::vector<std::string> packages { kept.begin(), kept.end() };
            auto libraries = load_standard_libraries(standard, packages, diagnostics);
            if (!libraries) {
                return;
            }
            // The objects compiled from this design record the precompiled
            // packages, so elaboration loads them (and a library built from
            // other sources is reported stale, FSIM-ART-VHDEP-001).
            const auto key = expected_standard_library_artifact_key(standard);
            for (const auto& unit : libraries->vhdl_units()) {
                if (unit.kind != semantic::vhdl::UnitKind::package
                    || !unit.primary_name.empty()) {
                    continue;
                }
                const auto package = support::ascii_lower(unit.library) + "."
                    + support::ascii_lower(unit.name);
                checked.precompiled_vhdl_package_dependencies.push_back({
                    std::string { frontend::to_string(standard) },
                    predefined_environment(standard,
                        support::ascii_lower(unit.library) == "std"
                            ? std::string_view { "std" }
                            : std::string_view { "ieee" })
                        .identity,
                    package,
                    standard_library_package_revision(standard),
                    key.sources_digest });
            }
            checked.mapped_compiled_designs.push_back(std::move(*libraries));
        }
    }
    std::vector<CheckedSource> sources;
    std::vector<frontend::DesignUnit> units;
    // The IEEE contexts below are the only compiler-supplied units still
    // injected as source; every package is served from the artifacts.
    const auto inject_context = [&](const std::string_view context,
                                    const std::string_view source_text) {
        const bool conflict = std::ranges::any_of(
            checked.parsed.units,
            [&](const frontend::DesignUnit& unit) {
                return unit.language == frontend::Language::Vhdl2008
                    && unit.kind == frontend::UnitKind::VhdlContext
                    && unit.library == "ieee" && unit.name == context;
            });
        if (conflict) {
            diagnostics.error(
                "FSIM-FE-VHSTD-004",
                "the compiler-supplied ieee." + std::string { context }
                    + " context cannot be redeclared by a project source");
            return false;
        }
        const auto path = std::filesystem::path { "fsim-standard" }
            / std::string { frontend::to_string(standard) } / "ieee"
            / (std::string { context } + ".vhdl");
        const auto source_name = fsim::support::path_to_utf8(path);
        auto parsed = frontend::parse(
            frontend::SourceText { source_name, std::string { source_text } },
            frontend::Language::Vhdl2008, standard);
        if (!parsed.diagnostics.empty() || parsed.design.units.size() != 1U) {
            diagnostics.error(
                "FSIM-FE-VHSTD-003",
                "internal ieee." + std::string { context }
                    + " context declaration is invalid",
                { source_name, { }, { } });
            return false;
        }
        auto unit = std::move(parsed.design.units.front());
        unit.library = "ieee";
        unit.vhdl_predefined_environment
            = predefined_environment(standard, "ieee");
        unit.standard_package_form
            = support::VhdlStandardPackageForm::projection;
        // The injected context is analyzed with the referencing units, so
        // it carries their compatibility profile into unit provenance.
        const auto name = "ieee." + std::string { context };
        const auto referencing = std::ranges::find_if(
            checked.parsed.units, [&](const frontend::DesignUnit& item) {
                return item.language == frontend::Language::Vhdl2008
                    && std::ranges::any_of(
                        item.vhdl_context, [&](const auto& context_item) {
                            return context_item.kind
                                == frontend::VhdlContextItemKind::
                                    ContextReference
                                && std::ranges::find(
                                       context_item.selected_names, name)
                                != context_item.selected_names.end();
                        });
            });
        unit.vhdl_compatibility_profile
            = referencing == checked.parsed.units.end()
            ? vhdl_compatibility_profile()
            : referencing->vhdl_compatibility_profile;
        std::vector<frontend::DesignUnit> context_units;
        context_units.push_back(std::move(unit));
        auto source = checked_source(path, source_text);
        stamp_projected_unit_identities(context_units, source);
        sources.push_back(std::move(source));
        units.push_back(std::move(context_units.front()));
        return true;
    };
    if (standard >= frontend::VhdlStandard::Vhdl2008
        && ((bit_context
                && !inject_context("ieee_bit_context", kIeeeBitContextSource))
            || (std_context
                && !inject_context(
                    "ieee_std_context", kIeeeStdContextSource)))) {
        return;
    }
    checked.standard_sources.insert(
        checked.standard_sources.end(),
        std::make_move_iterator(sources.begin()),
        std::make_move_iterator(sources.end()));
    checked.parsed.units.insert(
        checked.parsed.units.begin(),
        std::make_move_iterator(units.begin()),
        std::make_move_iterator(units.end()));
}

std::vector<library::VhdlPackageDependency>
vhdl_package_dependencies(const CheckedProject& checked)
{
    std::vector<library::VhdlPackageDependency> result;
    const auto append = [&](const frontend::VhdlStandard standard,
                            const std::string& package,
                            const std::string& revision,
                            const std::string& source_digest) {
        result.push_back({
            std::string { frontend::to_string(standard) },
            predefined_environment(standard, package.starts_with("std.")
                    ? std::string_view { "std" }
                    : std::string_view { "ieee" })
                .identity,
            package,
            revision,
            source_digest });
    };
    for (const auto& source : checked.standard_sources) {
        if (source.path.parent_path().filename() != "std"
            || source.path.extension() != ".vhdl") {
            continue;
        }
        const auto package = "std." + source.path.stem().string();
        const auto identity = governed_package_identity(
            package, frontend::VhdlStandard::Vhdl2019);
        if (identity) {
            append(frontend::VhdlStandard::Vhdl2019, package,
                identity->revision, identity->source_digest);
        }
    }
    for (const auto& object : checked.objects) {
        result.insert(result.end(),
            object.vhdl_package_dependencies.begin(),
            object.vhdl_package_dependencies.end());
    }
    for (const auto& mapped : checked.mapped_libraries) {
        result.insert(result.end(),
            mapped.vhdl_package_dependencies.begin(),
            mapped.vhdl_package_dependencies.end());
    }
    result.insert(result.end(),
        checked.precompiled_vhdl_package_dependencies.begin(),
        checked.precompiled_vhdl_package_dependencies.end());
    for (const auto& unit : checked.vhdl_hir.units()) {
        if (unit.kind != semantic::vhdl::UnitKind::package
            || !unit.primary_name.empty()
            || unit.standard_package_revision.empty()) {
            continue;
        }
        const auto standard = project::parse_vhdl_standard(unit.standard);
        if (!standard) {
            continue;
        }
        const auto vhdl_standard = frontend_vhdl_standard(*standard);
        const auto package = unit.library + "." + unit.name;
        const auto identity = governed_package_identity(
            package, vhdl_standard);
        if (!identity || identity->revision != unit.standard_package_revision) {
            continue;
        }
        append(vhdl_standard, package,
            identity->revision, identity->source_digest);
    }
    // Objects of several standards in one package family each keep their
    // own entry for a shared package.
    std::ranges::sort(result, [](const library::VhdlPackageDependency& left,
                                  const library::VhdlPackageDependency& right) {
        return std::tie(left.package, left.standard)
            < std::tie(right.package, right.standard);
    });
    result.erase(std::ranges::unique(result,
        [](const library::VhdlPackageDependency& left,
            const library::VhdlPackageDependency& right) {
            return left.package == right.package
                && left.standard == right.standard;
        }).begin(), result.end());
    return result;
}

bool validate_vhdl_package_dependencies(
    const std::span<const library::VhdlPackageDependency> archived,
    const std::string_view artifact,
    diagnostic::Engine& diagnostics)
{
    for (const auto& dependency : archived) {
        const auto standard = project::parse_vhdl_standard(dependency.standard);
        const auto current_standard = standard
            ? frontend_vhdl_standard(*standard)
            : frontend::VhdlStandard::Vhdl2008;
        const auto current = governed_package_identity(
            dependency.package, current_standard);
        if (standard && current
            && dependency.revision == current->revision
            && dependency.predefined_environment
                == predefined_environment(current_standard,
                    dependency.package.starts_with("std.")
                        ? std::string_view { "std" }
                        : std::string_view { "ieee" })
                    .identity
            && dependency.source_digest == current->source_digest) {
            continue;
        }
        const auto current_revision = current
            ? current->revision : std::string { "unavailable" };
        const auto current_digest = current
            ? current->source_digest : std::string { "unavailable" };
        diagnostics.error(
            "FSIM-ART-VHDEP-001",
            std::string { artifact }
                + " requires stale or unavailable compiler-supplied VHDL package '"
                + dependency.package + "' revision '" + dependency.revision
                + "' for " + dependency.standard
                + "; this build provides revision '"
                + current_revision
                + "', predefined environment '"
                + predefined_environment(current_standard,
                    dependency.package.starts_with("std.")
                        ? std::string_view { "std" }
                        : std::string_view { "ieee" })
                    .identity
                + "', and source digest '" + current_digest
                + "'; recompile the artifact with this fsim build");
        return false;
    }
    return true;
}

std::optional<VhdlMixedEnvironmentPlan> plan_vhdl_mixed_environment(
    const std::span<const VhdlObjectEnvironment> objects,
    diagnostic::Engine& diagnostics)
{
    VhdlMixedEnvironmentPlan plan;
    std::string first;
    for (const auto& object : objects) {
        if (object.standard.empty()) {
            continue;
        }
        if (first.empty()) {
            first = object.standard;
            continue;
        }
        // Every edition mixes (owner 11-23): each object keeps its own
        // edition's compiler packages; types of compiler-served packages
        // meet through their canonical (newest edition's) identity.
        if (object.standard != first) {
            plan.mixed = true;
        }
    }
    if (!plan.mixed) {
        return plan;
    }
    // The compatibility profile versions the compiler-owned Synopsys
    // surface independently of the standard; mixed packages come from one.
    const VhdlObjectEnvironment* profile_owner { };
    for (const auto& object : objects) {
        if (object.standard.empty()) {
            continue;
        }
        if (profile_owner == nullptr) {
            profile_owner = &object;
        } else if (object.compatibility_profile
            != profile_owner->compatibility_profile) {
            diagnostics.error(
                "FSIM-ART-VHDEP-001",
                "workspace objects select different VHDL compatibility "
                "profiles ('" + profile_owner->compatibility_profile
                    + "' and '" + object.compatibility_profile
                    + "'); recompile them with one profile");
            return std::nullopt;
        }
    }
    // Four-digit years order as text.
    std::string newest;
    for (const auto& object : objects) {
        if (!object.standard.empty() && object.standard > newest) {
            newest = object.standard;
        }
    }
    plan.newest = newest;
    // A compiler package of one edition is the same copy in every object
    // of that edition (one revision, one source digest).
    std::map<std::string, const library::VhdlPackageDependency*> chosen;
    for (std::size_t index { }; index < objects.size(); ++index) {
        for (const auto& dependency : objects[index].dependencies) {
            const auto dot = dependency.package.find('.');
            const bool artifact_package_dependency = dot != std::string::npos
                && artifact_package(
                       support::ascii_lower(dependency.package.substr(0U, dot)),
                       support::ascii_lower(dependency.package.substr(dot + 1U)))
                    != nullptr;
            const auto [found, inserted] = chosen.try_emplace(
                objects[index].standard + '\0' + support::ascii_lower(dependency.package),
                &dependency);
            if (!inserted && !artifact_package_dependency
                && (found->second->revision != dependency.revision
                    || found->second->source_digest != dependency.source_digest)) {
                diagnostics.error(
                    "FSIM-ART-VHDEP-001",
                    "workspace objects contain incompatible compiler-supplied "
                    "VHDL package '" + dependency.package
                        + "' (different revision or source digest); "
                          "recompile them with this fsim build");
                return std::nullopt;
            }
        }
    }
    return plan;
}

bool compiled_vhdl_package_dependencies_match(
    const semantic::CompiledDesign& design,
    const std::span<const library::VhdlPackageDependency> archived,
    const std::string_view artifact,
    diagnostic::Engine& diagnostics)
{
    std::set<std::string> expected_packages;
    for (const auto& dependency : archived) {
        if (!expected_packages.insert(dependency.package).second) {
            diagnostics.error(
                "FSIM-ART-VHDEP-001",
                std::string { artifact }
                    + " repeats compiler-supplied VHDL package identity '"
                    + dependency.package + "'");
            return false;
        }
        const auto separator = dependency.package.find('.');
        if (separator == std::string::npos || separator == 0
            || separator + 1U == dependency.package.size()) {
            diagnostics.error(
                "FSIM-ART-VHDEP-001",
                std::string { artifact }
                    + " contains malformed compiler-supplied VHDL package "
                      "identity '"
                    + dependency.package + "'");
            return false;
        }
        const auto library_name = std::string_view { dependency.package }
                                      .substr(0, separator);
        const auto package_name = std::string_view { dependency.package }
                                      .substr(separator + 1U);
        // A standard library artifact's package is identified by the
        // revision of its artifact alone.
        const bool artifact_served
            = artifact_package(library_name, package_name) != nullptr;
        // It is supplied by the precompiled library of its edition (whose
        // key checks its revision), not carried in the object's bundle.
        if (artifact_served) {
            continue;
        }
        std::size_t matches { };
        // BD2 E1 R2: the VHDL units whose name equals the package name
        // ignoring ASCII case (a superset of the exact compare below).
        const auto passes = [&](const semantic::vhdl::Unit& unit) {
            return unit.kind == semantic::vhdl::UnitKind::package
                && unit.primary_name.empty()
                && unit.library == library_name
                && unit.name == package_name
                && unit.standard == dependency.standard
                && unit.predefined_environment.identity
                    == dependency.predefined_environment
                && unit.standard_package_revision == dependency.revision;
        };
        const auto& all_units = design.vhdl_hir.units();
        // The units named like the package that pass the filter; the old
        // walk over every unit is compared with them in verify mode.
        const auto candidates = semantic::checked_find(
            "application_standard_library.cpp:compiled_vhdl_package_"
            "dependencies_match: units of a package dependency",
            [&] {
                std::vector<std::size_t> positions;
                for (const auto position :
                    design.vhdl_units_named_ignoring_case(package_name)) {
                    if (passes(all_units[position])) {
                        positions.push_back(position);
                    }
                }
                return positions;
            },
            [&] {
                std::vector<std::size_t> positions;
                for (std::size_t position { }; position < all_units.size();
                     ++position) {
                    if (passes(all_units[position])) {
                        positions.push_back(position);
                    }
                }
                return positions;
            });
        for (const auto position : candidates) {
            const auto& unit = design.vhdl_hir.units()[position];
            if (unit.kind != semantic::vhdl::UnitKind::package
                || !unit.primary_name.empty()
                || unit.library != library_name
                || unit.name != package_name
                || unit.standard != dependency.standard
                || unit.predefined_environment.identity
                    != dependency.predefined_environment
                || unit.standard_package_revision
                    != dependency.revision) {
                continue;
            }
            if (artifact_served) {
                ++matches;
                continue;
            }
            if (!unit.source.valid()
                || unit.source.value()
                    >= design.semantics.source_spans().size()) {
                continue;
            }
            const auto file = design.semantics.source_spans()[
                unit.source.value()].file;
            if (!file.valid()
                || file.value() >= design.semantics.source_files().size()) {
                continue;
            }
            const auto& source
                = design.semantics.source_files()[file.value()];
            const std::string_view expected_source_digest
                = dependency.source_digest;
            if (source.content_digest != expected_source_digest) {
                continue;
            }
            ++matches;
        }
        if (matches == 0U && library_name == "std" && !artifact_served) {
            matches = static_cast<std::size_t>(std::ranges::count_if(
                design.semantics.source_files(), [&](const auto& source) {
                    const auto path = std::filesystem::path {
                        source.physical_name
                    };
                    return path.stem().string() == package_name
                        && path.parent_path().filename() == "std"
                        && source.content_digest
                            == dependency.source_digest;
                }));
        }
        if (matches != 1U) {
            diagnostics.error(
                "FSIM-ART-VHDEP-001",
                std::string { artifact }
                    + " compiled-HIR bundle does not contain exactly one "
                      "matching compiler-supplied VHDL package '"
                    + dependency.package + "' revision '"
                    + dependency.revision + "' (found "
                    + std::to_string(matches) + ")");
            return false;
        }
    }
    for (const auto& unit : design.vhdl_hir.units()) {
        if (unit.kind != semantic::vhdl::UnitKind::package
            || !unit.primary_name.empty()
            || unit.standard_package_revision.empty()) {
            continue;
        }
        const auto identity = unit.library + "." + unit.name;
        if (!expected_packages.contains(identity)) {
            diagnostics.error(
                "FSIM-ART-VHDEP-001",
                std::string { artifact }
                    + " compiled-HIR bundle contains unindexed "
                      "compiler-supplied VHDL package '"
                    + identity + "'");
            return false;
        }
    }
    return true;
}

} // namespace fsim::app::application_detail

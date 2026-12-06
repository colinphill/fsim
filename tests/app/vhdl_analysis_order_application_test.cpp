// SPDX-License-Identifier: Apache-2.0
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/project/project.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#include <cstddef>

namespace {

struct TemporaryDirectory {
    std::filesystem::path path;

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

struct Source {
    std::string name;
    std::string library;
    std::string text;
    fsim::project::Language language { fsim::project::Language::vhdl };
    std::string standard { "2008" };
};

struct CheckResult {
    bool accepted { };
    std::vector<std::string> codes;
    std::vector<std::string> units;
    std::vector<std::string> unit_profiles;
    std::vector<std::string> source_profiles;
    bool deferred_constant_hir { };
    bool attribute_group_hir { };
    bool nested_attribute_group_hir { };
    bool psl_hir { };
};

CheckResult check(
    const std::filesystem::path& directory,
    const std::string_view case_name,
    const std::vector<Source>& sources)
{
    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = std::string { case_name };
    config.build.jobs = 8;

    for (std::size_t index = 0; index < sources.size(); ++index) {
        const auto path = directory
            / (std::string { case_name } + "-" + std::to_string(index)
                + "-" + sources[index].name);
        std::ofstream output(path, std::ios::binary);
        output << sources[index].text;
        assert(output.good());

        fsim::project::SourceSet source_set;
        source_set.language = sources[index].language;
        source_set.standard = sources[index].standard;
        source_set.library = sources[index].library;
        source_set.compilation_unit = "file";
        source_set.files.push_back(path);
        config.source_sets.push_back(std::move(source_set));
    }

    fsim::diagnostic::Engine diagnostics;
    auto checked = fsim::app::check_project(config, diagnostics);
    CheckResult result;
    result.accepted = checked.has_value();
    for (const auto& diagnostic : diagnostics.diagnostics()) {
        result.codes.push_back(diagnostic.code);
        if (!checked && case_name == "valid") {
            std::cerr << diagnostic.code << ": " << diagnostic.message << '\n';
        }
    }
    if (checked) {
        for (const auto& source : checked->hdl_sources) {
            result.source_profiles.push_back(
                source.language + ":" + source.standard);
        }
        for (const auto& unit : checked->vhdl_hir.units()) {
            result.units.push_back(unit.library + ":" + unit.name);
            result.unit_profiles.push_back(
                "vhdl:" + unit.standard + ":" + unit.library + ":"
                + unit.name);
        }
        bool attribute_seen = false;
        bool attribute_specification_seen = false;
        bool group_template_seen = false;
        bool group_instance_seen = false;
        bool nested_attribute_seen = false;
        bool nested_group_seen = false;
        bool entity_psl_seen = false;
        bool architecture_psl_seen = false;
        bool verification_unit_psl_seen = false;
        for (const auto& unit : checked->vhdl_hir.units()) {
            const auto repeated = std::ranges::find(
                unit.psl_declarations, std::string_view { "repeated" },
                &fsim::semantic::vhdl::PslDeclaration::name);
            entity_psl_seen |= unit.name == "psl_target" && unit.psl_directives.size() == 1
                && unit.psl_directives.front().label == "entity_assert"
                && unit.psl_directives.front().comment_embedded;
            architecture_psl_seen |= unit.name == "psl_arch" && unit.psl_declarations.size() == 2
                && unit.psl_declarations.front().kind
                    == fsim::semantic::vhdl::PslDeclarationKind::default_clock
                && repeated != unit.psl_declarations.end()
                && repeated->formals.size() == 1
                && repeated->formals.front().expression_class
                    == fsim::semantic::vhdl::PslExpressionClass::static_integer
                && repeated->analyzed_expression
                && repeated->analyzed_expression->temporal_operators.size() == 1
                && repeated->analyzed_expression->temporal_operators.front().range
                && !repeated->analyzed_expression->temporal_operators.front()
                        .range->minimum
                && repeated->analyzed_expression->temporal_operators.front()
                        .range->minimum_formal
                    == "count"
                // NATIVE_ASSERT only: the directives of vunit psl_monitor,
                // bound to psl_target, stay with that unit (IEEE 1850-2010
                // 7.2).
                && unit.psl_directives.size() == 1
                && unit.psl_directives.front().kind
                    == fsim::semantic::vhdl::PslDirectiveKind::assert_directive
                && unit.psl_directives.front().analyzed_property
                && unit.psl_directives.front().analyzed_property->clock
                && unit.psl_directives.front().analyzed_property->expression_class
                    == fsim::semantic::vhdl::PslExpressionClass::property
                && !unit.psl_directives.front().comment_embedded;
            verification_unit_psl_seen |= unit.name == "psl_monitor" && unit.psl_verification_unit
                && unit.psl_verification_unit->kind
                    == fsim::semantic::vhdl::PslVerificationUnitKind::unit
                && unit.psl_verification_unit->target_tokens.size() == 1
                && unit.psl_declarations.size() == 2
                && unit.psl_declarations.front().kind
                    == fsim::semantic::vhdl::PslDeclarationKind::default_clock
                && unit.psl_declarations.back().name == "ready"
                && unit.psl_declarations.back().analyzed_expression
                && unit.psl_declarations.back().analyzed_expression->expression_class
                    == fsim::semantic::vhdl::PslExpressionClass::boolean
                && unit.psl_directives.size() == 1
                && unit.psl_directives.front().analyzed_property
                && unit.psl_directives.front().analyzed_property->clock;
        }
        for (const auto& declaration : checked->vhdl_hir.declarations()) {
            if (declaration.name == "amount"
                && declaration.form
                    == fsim::semantic::vhdl::DeclarationForm::constant
                && declaration.deferred && declaration.completion
                && declaration.completion_source && !declaration.initializer) {
                result.deferred_constant_hir = true;
            }
            attribute_seen |= declaration.form
                    == fsim::semantic::vhdl::DeclarationForm::attribute_declaration
                && declaration.attribute && declaration.attribute->subtype;
            attribute_specification_seen |= declaration.form
                    == fsim::semantic::vhdl::DeclarationForm::attribute_specification
                && declaration.attribute
                && declaration.attribute->entity_class == "constant"
                && declaration.attribute->value;
            group_template_seen |= declaration.form
                    == fsim::semantic::vhdl::DeclarationForm::group_template
                && declaration.group && declaration.group->template_declaration;
            group_instance_seen |= declaration.form
                    == fsim::semantic::vhdl::DeclarationForm::group_instance
                && declaration.group && declaration.group->template_name
                && declaration.group->entries.size() == 1;
            nested_attribute_seen |= declaration.name == "local_mark" && declaration.attribute;
            nested_group_seen |= declaration.name == "local_group" && declaration.group;
        }
        result.attribute_group_hir = attribute_seen
            && attribute_specification_seen && group_template_seen
            && group_instance_seen;
        result.nested_attribute_group_hir = nested_attribute_seen && nested_group_seen;
        result.psl_hir = entity_psl_seen && architecture_psl_seen
            && verification_unit_psl_seen;
    }
    return result;
}

void expect_code(
    const std::filesystem::path& directory,
    const std::string_view case_name,
    const std::vector<Source>& sources,
    const std::string_view code)
{
    const auto first = check(directory, case_name, sources);
    const auto second = check(directory, case_name, sources);
    assert(!first.accepted);
    assert(first.codes == second.codes);
    if (std::ranges::find(first.codes, code) == first.codes.end()) {
        std::cerr << "missing " << code << " for " << case_name << ":";
        for (const auto& observed : first.codes) {
            std::cerr << ' ' << observed;
        }
        std::cerr << '\n';
    }
    assert(std::ranges::find(first.codes, code) != first.codes.end());
}

const Source package_declaration {
    // FSIM-CONFORMANCE CF-VHDL-LIB-001 source=SRC-IEEE-P1076 expectation=accept
    // FSIM-CONFORMANCE CF-VHDL-DECL-001 source=SRC-IEEE-P1076 expectation=accept
    // FSIM-CONFORMANCE CF-VHDL-TYPE-001 source=SRC-UVVM expectation=accept
    "package.vhd", "liba", R"(
package values is
  constant amount : integer;
  attribute marking : integer;
  attribute marking of amount : constant is 1;
  group related is (constant <>);
  group constants : related (amount);
end package;
)"
};

const Source package_body {
    "package_body.vhd", "liba", R"(
package body values is
  constant amount : integer := 7;
end package body;
)"
};

const Source context_declaration {
    // FSIM-CONFORMANCE CF-VHDL-CONTEXT-001 source=SRC-IEEE-P1076 expectation=accept
    "context.vhd", "libb", R"(
library liba;
use liba.values.all;
context analysis_context is
  library liba;
  use liba.values.all;
end context;
)"
};

const Source entity_declaration {
    // FSIM-CONFORMANCE CF-VHDL-GENERIC-001 source=SRC-UVVM expectation=accept
    "entity.vhd", "libb", R"(
context work.analysis_context;
entity leaf is
end entity;
)"
};

const Source architecture_declaration {
    "architecture.vhd", "libb", R"(
architecture rtl of leaf is
  function local_value return integer is
    constant nested_value : integer := 1;
    attribute local_mark : integer;
    attribute local_mark of nested_value : constant is 1;
    group local_template is (constant <>);
    group local_group : local_template (nested_value);
  begin
    return nested_value;
  end function;
begin
end architecture;
)"
};

const Source psl_declaration {
    "psl.vhd", "libb", R"(
entity psl_target is
  port (clk : in bit);
begin
  -- psl ENTITY_ASSERT: assert true;
end entity;

architecture psl_arch of psl_target is
  -- psl default clock is rising_edge(clk);
  -- psl sequence repeated(const count) is {true[*count]};
begin
  NATIVE_ASSERT: assert property true;
end architecture;

-- psl vunit psl_monitor (psl_target) {
-- psl   default clock is rising_edge(clk);
-- psl   boolean ready is true;
-- psl   CHECK_READY: cover ready;
-- psl }
)"
};

const Source configuration_declaration {
    // FSIM-CONFORMANCE CF-VHDL-CONFIG-001 source=SRC-IEEE-P1076 expectation=accept
    "configuration.vhd", "libb", R"(
configuration leaf_configuration of leaf is
  for rtl
  end for;
end configuration;
)"
};

void test_structural_conformance(
    const std::filesystem::path& directory)
{
    // This compact fixture is independently authored from the bounded
    // structural expectations identified by SRC-IEEE-P1076 and SRC-UVVM.
    // FSIM-CONFORMANCE CF-VHDL-COMPONENT-001 source=SRC-UVVM expectation=accept
    // FSIM-CONFORMANCE CF-VHDL-GENERATE-001 source=SRC-IEEE-P1076 expectation=accept
    // The package and the context are in library SUPPORT: a context
    // declaration names no library as WORK (IEEE 1076-2008 13.3).
    constexpr std::string_view support_source = R"(package structural_types is
  subtype element_t is integer range 0 to 15;
  constant lane_count : integer := 2;
end package structural_types;

context structural_context is
  library support;
  use support.structural_types.all;
end context structural_context;
)";
    constexpr std::string_view source = R"(library support;
context support.structural_context;
entity structural_leaf is
  generic (offset : element_t := 1);
  port (
    value : in integer;
    observed : out integer);
end entity structural_leaf;

library support;
context support.structural_context;
architecture rtl of structural_leaf is
begin
  observed <= value + offset;
end architecture rtl;

library support;
context support.structural_context;
entity structural_top is
  generic (lanes : integer := lane_count);
end entity structural_top;

library support;
context support.structural_context;
architecture structure of structural_top is
  component structural_leaf is
    generic (offset : element_t := 1);
    port (
      value : in integer;
      observed : out integer);
  end component structural_leaf;
  for all : structural_leaf
    use entity work.structural_leaf(rtl);
begin
  generated: for lane in 0 to lanes - 1 generate
    signal observed : integer;
  begin
    child: structural_leaf
      generic map (offset => lane + 1)
      port map (value => lane, observed => observed);
  end generate generated;
end architecture structure;

configuration structural_selected of structural_top is
  for structure
    for generated(0)
      for all : structural_leaf
        use entity work.structural_leaf(rtl);
      end for;
    end for;
  end for;
end configuration structural_selected;
)";
    const auto support_parsed = fsim::frontend::parse_text(
        "structural-conformance-support.vhd",
        support_source,
        fsim::frontend::Language::Vhdl2008);
    assert(support_parsed.ok());
    assert(support_parsed.design.units.size() == 2);
    assert(support_parsed.design.find(
        fsim::frontend::UnitKind::VhdlPackage,
        "structural_types"));
    assert(support_parsed.design.find(
        fsim::frontend::UnitKind::VhdlContext,
        "structural_context"));
    const auto parsed = fsim::frontend::parse_text(
        "structural-conformance.vhd",
        source,
        fsim::frontend::Language::Vhdl2008);
    assert(parsed.ok());
    assert(parsed.design.units.size() == 5);
    assert(parsed.design.find(
        fsim::frontend::UnitKind::VhdlConfiguration,
        "structural_selected"));

    const auto support_path
        = directory / "structural-conformance-support.vhd";
    {
        std::ofstream output(support_path, std::ios::binary);
        output << support_source;
        assert(output.good());
    }
    const auto path = directory / "structural-conformance.vhd";
    {
        std::ofstream output(path, std::ios::binary);
        output << source;
        assert(output.good());
    }
    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = "vhdl-structural-conformance";
    config.build.jobs = 8;
    fsim::project::SourceSet support_set;
    support_set.language = fsim::project::Language::vhdl;
    support_set.standard = "2008";
    support_set.library = "support";
    support_set.files = { support_path };
    config.source_sets.push_back(std::move(support_set));
    fsim::project::SourceSet source_set;
    source_set.language = fsim::project::Language::vhdl;
    source_set.standard = "2008";
    source_set.library = "work";
    source_set.files = { path };
    config.source_sets.push_back(std::move(source_set));
    fsim::diagnostic::Engine diagnostics;
    const auto compiled = fsim::app::check_project(config, diagnostics);
    assert(compiled && !diagnostics.has_error());
    const auto elaborated = fsim::elaboration::elaborate(
        *compiled, "vhdl:work.structural_top(structure)");
    assert(elaborated.ok());
    assert(elaborated.design->find_signal(
        "structural_top.generated[0].observed"));
    assert(elaborated.design->find_signal(
        "structural_top.generated[1].observed"));
}

} // namespace

int main()
{
    const auto serial = std::chrono::steady_clock::now().time_since_epoch().count();
    TemporaryDirectory directory {
        std::filesystem::temp_directory_path()
        / ("fsim-vhdl-analysis-order-" + std::to_string(serial))
    };
    std::filesystem::create_directories(directory.path);

    const std::vector<Source> valid {
        package_declaration,
        package_body,
        context_declaration,
        entity_declaration,
        architecture_declaration,
        configuration_declaration,
    };
    // FSIM-CONFORMANCE CF-VHDL-ORDER-P01 source=SRC-IEEE-P1076 expectation=accept
    const auto accepted = check(directory.path, "valid", valid);
    if (!accepted.accepted) {
        std::cerr << "unexpected diagnostics for valid VHDL analysis order:";
        for (const auto& code : accepted.codes) {
            std::cerr << ' ' << code;
        }
        std::cerr << '\n';
    }
    assert(accepted.accepted);
    assert(accepted.codes.empty());
    assert(accepted.deferred_constant_hir);
    assert(accepted.attribute_group_hir);
    assert(accepted.nested_attribute_group_hir);
    assert((accepted.units == std::vector<std::string> { "liba:values", "liba:values", "libb:analysis_context", "libb:leaf", "libb:rtl", "libb:leaf_configuration" }));

    const Source revision_package {
        "revision_package.vhd", "profiles", R"(
package revision_values is
  constant amount : integer := 7;
end package;
)",
        fsim::project::Language::vhdl, "1993"
    };
    const Source revision_consumer {
        "revision_consumer.vhd", "profiles", R"(
use work.revision_values.all;
entity revision_consumer is
end entity;
)",
        fsim::project::Language::vhdl, "1993"
    };
    const Source mixed_systemverilog {
        "mixed_profile.sv", "profiles", R"(
module mixed_profile;
endmodule
)",
        fsim::project::Language::system_verilog, "2017"
    };
    const auto revision_profiles = check(
        directory.path, "revision-profiles",
        { revision_package, revision_consumer, mixed_systemverilog });
    assert(revision_profiles.accepted);
    assert(revision_profiles.codes.empty());
    assert((revision_profiles.source_profiles
        == std::vector<std::string> {
            "vhdl:1993", "vhdl:1993", "systemverilog:2017" }));
    assert(std::ranges::find(
               revision_profiles.unit_profiles,
               "vhdl:1993:profiles:revision_values")
        != revision_profiles.unit_profiles.end());
    assert(std::ranges::find(
               revision_profiles.unit_profiles,
               "vhdl:1993:profiles:revision_consumer")
        != revision_profiles.unit_profiles.end());

    // Every edition mixes (owner 11-23): a newer unit uses an older one
    // (1993 package, 2002 or 2008 consumer) ...
    auto family_consumer = revision_consumer;
    family_consumer.standard = "2002";
    const auto family_mixed = check(
        directory.path, "family-package-dependency",
        { revision_package, family_consumer });
    assert(family_mixed.accepted);
    assert(family_mixed.codes.empty());

    auto newer_consumer = revision_consumer;
    newer_consumer.standard = "2008";
    const auto newer_mixed = check(
        directory.path, "newer-package-dependency",
        { revision_package, newer_consumer });
    assert(newer_mixed.accepted);
    assert(newer_mixed.codes.empty());

    // ... but never depends on a user unit of a newer edition.
    auto newer_package = revision_package;
    newer_package.standard = "2008";
    expect_code(
        directory.path, "older-consumer-of-newer-package",
        { newer_package, revision_consumer },
        "FSIM-FE-VHORDER-011");

    auto incompatible_reanalysis = revision_package;
    incompatible_reanalysis.standard = "2008";
    expect_code(
        directory.path, "incompatible-reanalysis",
        { revision_package, incompatible_reanalysis },
        "FSIM-FE-VHORDER-011");

    const auto psl_accepted = check(
        directory.path, "psl-ownership", { psl_declaration });
    assert(psl_accepted.accepted);
    assert(psl_accepted.codes.empty());
    assert(psl_accepted.psl_hir);
    assert((psl_accepted.units == std::vector<std::string> { "libb:psl_target", "libb:psl_arch", "libb:psl_monitor" }));
    expect_code(
        directory.path,
        "duplicate-psl-verification-unit",
        { psl_declaration, psl_declaration },
        "FSIM-FE-VHORDER-009");

    // FSIM-CONFORMANCE CF-VHDL-ORDER-N01 source=SRC-IEEE-P1076 expectation=FSIM-FE-VHORDER-001
    expect_code(
        directory.path,
        "architecture-before-entity",
        { architecture_declaration, entity_declaration },
        "FSIM-FE-VHORDER-001");
    // FSIM-CONFORMANCE CF-VHDL-ORDER-N02 source=SRC-IEEE-P1076 expectation=FSIM-FE-VHORDER-002
    expect_code(
        directory.path,
        "body-before-package",
        { package_body, package_declaration },
        "FSIM-FE-VHORDER-002");
    // FSIM-CONFORMANCE CF-VHDL-ORDER-N03 source=SRC-IEEE-P1076 expectation=FSIM-FE-VHORDER-003
    expect_code(
        directory.path,
        "reference-before-context",
        { entity_declaration, context_declaration, package_declaration },
        "FSIM-FE-VHORDER-003");
    // FSIM-CONFORMANCE CF-VHDL-ORDER-N04 source=SRC-UVVM expectation=FSIM-FE-VHORDER-004
    expect_code(
        directory.path,
        "use-before-package",
        { context_declaration, package_declaration },
        "FSIM-FE-VHORDER-004");
    // FSIM-CONFORMANCE CF-VHDL-ORDER-N05 source=SRC-IEEE-P1076 expectation=FSIM-FE-VHORDER-005
    expect_code(
        directory.path,
        "configuration-before-entity",
        { configuration_declaration, entity_declaration,
            architecture_declaration },
        "FSIM-FE-VHORDER-005");
    // FSIM-CONFORMANCE CF-VHDL-ORDER-N06 source=SRC-IEEE-P1076 expectation=FSIM-FE-VHORDER-006
    expect_code(
        directory.path,
        "configuration-before-architecture",
        { entity_declaration, configuration_declaration,
            architecture_declaration, context_declaration,
            package_declaration },
        "FSIM-FE-VHORDER-006");

    const Source entity_binding {
        "entity_binding.vhd", "libb", R"(
entity host is
end entity;
architecture rtl of host is
  component leaf is
  end component;
  for all : leaf use entity work.leaf(rtl);
begin
end architecture;
)"
    };
    // FSIM-CONFORMANCE CF-VHDL-ORDER-N07 source=SRC-UVVM expectation=FSIM-FE-VHORDER-007
    expect_code(
        directory.path,
        "binding-before-entity",
        { entity_binding, entity_declaration, architecture_declaration,
            context_declaration, package_declaration },
        "FSIM-FE-VHORDER-007");

    const Source configuration_binding {
        "configuration_binding.vhd", "libb", R"(
entity host is
end entity;
architecture rtl of host is
  component leaf is
  end component;
  for all : leaf use configuration work.leaf_configuration;
begin
end architecture;
)"
    };
    // FSIM-CONFORMANCE CF-VHDL-ORDER-N08 source=SRC-UVVM expectation=FSIM-FE-VHORDER-008
    expect_code(
        directory.path,
        "binding-before-configuration",
        { package_declaration, context_declaration, entity_declaration,
            architecture_declaration, configuration_binding,
            configuration_declaration },
        "FSIM-FE-VHORDER-008");

    const Source direct_configuration_instance {
        "direct_configuration_instance.vhd", "libb", R"(
entity configuration_host is
end entity;
architecture rtl of configuration_host is
begin
  child: configuration work.leaf_configuration;
end architecture;
)"
    };
    expect_code(
        directory.path,
        "instance-before-configuration",
        { direct_configuration_instance, configuration_declaration,
            entity_declaration, architecture_declaration,
            context_declaration, package_declaration },
        "FSIM-FE-VHORDER-008");

    // IEEE 1076-2008 3.4.2: a block configuration of a case generate
    // statement, or of an if generate statement whose first condition has
    // an alternative label, names one of its alternative labels.
    const auto alternative_source = [](const char* name, const char* items) {
        return Source { name, "libb", std::string { R"(
entity alternative_host is
end entity;
architecture rtl of alternative_host is
begin
  case_gen: case 1 generate
    when chosen: 1 =>
    when others =>
  end generate;
  if_gen: if first: true generate
  else last: generate
  end generate;
end architecture;
configuration alternative_configuration of alternative_host is
  for rtl
)" } + items + R"(
  end for;
end configuration;
)" };
    };
    expect_code(directory.path, "case-generate-without-alternative",
        { alternative_source("case_generate_without_alternative.vhd",
            "    for case_gen end for;\n") },
        "FSIM-FE-VHCONFIG-003");
    expect_code(directory.path, "if-generate-without-alternative",
        { alternative_source("if_generate_without_alternative.vhd",
            "    for if_gen end for;\n") },
        "FSIM-FE-VHCONFIG-003");
    expect_code(directory.path, "unknown-alternative-label",
        { alternative_source("unknown_alternative_label.vhd",
            "    for case_gen (missing) end for;\n") },
        "FSIM-FE-VHCONFIG-003");
    expect_code(directory.path, "alternative-label-as-block",
        { alternative_source("alternative_label_as_block.vhd",
            "    for chosen end for;\n") },
        "FSIM-FE-VHCONFIG-001");

    expect_code(
        directory.path,
        "duplicate-primary-unit",
        { entity_declaration, entity_declaration },
        "FSIM-FE-VHORDER-009");
    const Source colliding_package {
        "colliding_package.vhd", "libb", R"(
package leaf is
end package;
)"
    };
    expect_code(
        directory.path,
        "cross-kind-primary-identity",
        { package_declaration, context_declaration, entity_declaration,
            colliding_package },
        "FSIM-FE-VHORDER-009");
    expect_code(
        directory.path,
        "duplicate-architecture",
        { entity_declaration, architecture_declaration,
            architecture_declaration },
        "FSIM-FE-VHORDER-010");

    const Source deferred_missing {
        "deferred_missing.vhd", "liba", R"(
package deferred_missing is
  constant value : integer;
end package;
)"
    };
    expect_code(
        directory.path,
        "deferred-constant-missing",
        { deferred_missing },
        "FSIM-FE-VHDECL-001");

    const Source deferred_mismatch_declaration {
        "deferred_mismatch.vhd", "liba", R"(
package deferred_mismatch is
  constant value : integer;
end package;
)"
    };
    const Source deferred_mismatch_body {
        "deferred_mismatch_body.vhd", "liba", R"(
package body deferred_mismatch is
  constant value : boolean := true;
end package body;
)"
    };
    expect_code(
        directory.path,
        "deferred-constant-mismatch",
        { deferred_mismatch_declaration, deferred_mismatch_body },
        "FSIM-FE-VHDECL-002");

    const Source nondeferred_declaration {
        "nondeferred.vhd", "liba", R"(
package nondeferred is
  constant value : integer := 1;
end package;
)"
    };
    const Source nondeferred_body {
        "nondeferred_body.vhd", "liba", R"(
package body nondeferred is
  constant value : integer := 2;
end package body;
)"
    };
    expect_code(
        directory.path,
        "nondeferred-constant-redeclaration",
        { nondeferred_declaration, nondeferred_body },
        "FSIM-FE-VHDECL-003");
    expect_code(
        directory.path,
        "duplicate-package-body",
        { package_declaration, package_body, package_body },
        "FSIM-FE-VHORDER-010");

    const Source later_local_function {
        "later_local_function.vhd", "libb", R"(
entity later_local_function is
end entity;
architecture rtl of later_local_function is
begin
  testing: process
    variable value : integer := local_function(1);
    function local_function(argument : integer) return integer is
    begin
      return argument;
    end function;
  begin
    wait;
  end process;
end architecture;
)"
    };
    expect_code(
        directory.path,
        "later-local-function-use",
        { later_local_function },
        // Not yet declared at the call (12.3): no visible declaration.
        "FSIM-VHDL-NAME-001");

    const Source earlier_local_function {
        "earlier_local_function.vhd", "libb", R"(
entity earlier_local_function is
end entity;
architecture rtl of earlier_local_function is
begin
  testing: process
    function local_function(argument : integer) return integer is
    begin
      return argument;
    end function;
    variable value : integer := local_function(1);
  begin
    wait;
  end process;
end architecture;
)"
    };
    const auto earlier_local_function_result = check(
        directory.path, "earlier-local-function-use",
        { earlier_local_function });
    assert(earlier_local_function_result.accepted);
    assert(earlier_local_function_result.codes.empty());

    const Source prior_forward_declaration {
        "prior_forward_declaration.vhd", "libb", R"(
entity prior_forward_declaration is
end entity;
architecture rtl of prior_forward_declaration is
begin
  testing: process
    function local_function(argument : integer) return integer;
    variable value : integer := local_function(1);
    function local_function(argument : integer) return integer is
    begin
      return argument;
    end function;
  begin
    wait;
  end process;
end architecture;
)"
    };
    const auto prior_forward_declaration_result = check(
        directory.path, "prior-forward-declaration",
        { prior_forward_declaration });
    assert(prior_forward_declaration_result.accepted);
    assert(prior_forward_declaration_result.codes.empty());

    const Source sibling_subprogram_name {
        "sibling_subprogram_name.vhd", "libb", R"(
package sibling_name is
  function FA(value : integer) return integer;
  function FB(value : integer) return integer;
end package;
package body sibling_name is
  function FA(value : integer) return integer is
    constant C : integer := 6;
  begin
    return value;
  end function;
  function FB(value : integer) return integer is
  begin
    return C;
  end function;
end package body;
)"
    };
    expect_code(
        directory.path,
        "sibling-subprogram-name",
        { sibling_subprogram_name },
        // C of FA is not visible in FB (12.1, 12.3).
        "FSIM-VHDL-NAME-001");

    const Source package_visibility_controls {
        "package_visibility_controls.vhd", "libb", R"(
package package_visibility_controls is
  constant C : integer := 5;
  function FA(value : integer) return integer;
  function FB(value : integer) return integer;
  function FC(value : integer) return integer;
end package;
package body package_visibility_controls is
  function FA(value : integer) return integer is
    constant C : integer := 6;
  begin
    return C + value;
  end function;
  function FB(value : integer) return integer is
  begin
    return C + value;
  end function;
  function FC(value : integer) return integer is
    constant C : integer := 7;
  begin
    return C + value;
  end function;
end package body;
)"
    };
    const auto package_visibility_controls_result = check(
        directory.path, "package-visibility-controls",
        { package_visibility_controls });
    assert(package_visibility_controls_result.accepted);
    assert(package_visibility_controls_result.codes.empty());

    const Source out_access_prefix_1993 {
        "out_access_prefix_1993.vhd", "libb", R"(
entity out_access_prefix_1993 is
end entity;
architecture rtl of out_access_prefix_1993 is
begin
  testing: process
    type record_type is record
      y : integer;
    end record;
    type pointer_type is access record_type;
    procedure write_field(x : out pointer_type) is
    begin
      x.y := 1;
    end procedure;
  begin
    wait;
  end process;
end architecture;
)", fsim::project::Language::vhdl, "1993"
    };
    expect_code(
        directory.path,
        "out-access-prefix-1993",
        { out_access_prefix_1993 },
        "FSIM-ELAB-VHACCESS-034");

    const Source inout_access_prefix_1993 {
        "inout_access_prefix_1993.vhd", "libb", R"(
entity inout_access_prefix_1993 is
end entity;
architecture rtl of inout_access_prefix_1993 is
begin
  testing: process
    type record_type is record
      y : integer;
    end record;
    type pointer_type is access record_type;
    procedure write_field(x : inout pointer_type) is
    begin
      x.y := 1;
    end procedure;
  begin
    wait;
  end process;
end architecture;
)", fsim::project::Language::vhdl, "1993"
    };
    const auto inout_access_prefix_result = check(
        directory.path, "inout-access-prefix-1993",
        { inout_access_prefix_1993 });
    assert(inout_access_prefix_result.accepted);
    assert(inout_access_prefix_result.codes.empty());

    const Source out_access_prefix_2008 {
        "out_access_prefix_2008.vhd", "libb", R"(
entity out_access_prefix_2008 is
end entity;
architecture rtl of out_access_prefix_2008 is
begin
  testing: process
    type record_type is record
      y : integer;
    end record;
    type pointer_type is access record_type;
    procedure write_field(x : out pointer_type) is
    begin
      x.y := 1;
    end procedure;
  begin
    wait;
  end process;
end architecture;
)", fsim::project::Language::vhdl, "2008"
    };
    const auto out_access_prefix_2008_result = check(
        directory.path, "out-access-prefix-2008",
        { out_access_prefix_2008 });
    assert(out_access_prefix_2008_result.accepted);
    assert(out_access_prefix_2008_result.codes.empty());

    const Source assign_out_access_1993 {
        "assign_out_access_1993.vhd", "libb", R"(
entity assign_out_access_1993 is
end entity;
architecture rtl of assign_out_access_1993 is
begin
  testing: process
    type record_type is record
      y : integer;
    end record;
    type pointer_type is access record_type;
    procedure clear_pointer(x : out pointer_type) is
    begin
      x := null;
    end procedure;
  begin
    wait;
  end process;
end architecture;
)", fsim::project::Language::vhdl, "1993"
    };
    const auto assign_out_access_1993_result = check(
        directory.path, "assign-out-access-1993",
        { assign_out_access_1993 });
    assert(assign_out_access_1993_result.accepted);
    assert(assign_out_access_1993_result.codes.empty());

    const Source out_record_field_1993 {
        "out_record_field_1993.vhd", "libb", R"(
entity out_record_field_1993 is
end entity;
architecture rtl of out_record_field_1993 is
begin
  testing: process
    type record_type is record
      y : integer;
    end record;
    procedure write_field(x : out record_type) is
    begin
      x.y := 1;
    end procedure;
  begin
    wait;
  end process;
end architecture;
)", fsim::project::Language::vhdl, "1993"
    };
    const auto out_record_field_1993_result = check(
        directory.path, "out-record-field-1993",
        { out_record_field_1993 });
    assert(out_record_field_1993_result.accepted);
    assert(out_record_field_1993_result.codes.empty());

    const auto extended_identity = check(
        directory.path,
        "case-sensitive-extended-identities",
        {
            { "upper_extended.vhd", "libb", R"(
entity \Leaf\ is end entity;
)" },
            { "lower_extended.vhd", "libb", R"(
entity \leaf\ is end entity;
)" },
        });
    assert(extended_identity.accepted);
    assert(
        std::ranges::find(extended_identity.units, "libb:Leaf")
            != extended_identity.units.end()
        && std::ranges::find(extended_identity.units, "libb:leaf")
            != extended_identity.units.end());

    test_structural_conformance(directory.path);

    return 0;
}

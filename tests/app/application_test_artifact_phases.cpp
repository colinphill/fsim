// SPDX-License-Identifier: Apache-2.0
#include "application_test_support.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/semantic/design_ir.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "application_workflow_test_support.hpp"
#include "governed_process_limits.hpp"
#include "../support/container_test_support.hpp"

#include "fsim/app/artifact_phase.hpp"
#include "fsim/app/artifact_schema.hpp"
#include "fsim/app/design_artifact.hpp"
#include "fsim/artifact/design.hpp"
#include "fsim/artifact/object.hpp"
#include "fsim/support/path.hpp"
#include "fsim/version.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace fsim::test {

void ApplicationTestFixture::test_artifact_phase_semantics()
{
    install_governed_process_address_space_ceiling();
    const ScopedCurrentDirectory source_root { directory / "work" };
    static_assert(app::kRuntimeStateSchema == 154);
    static_assert(app::kSemanticStateSchema == 10);
    static_assert(app::kDesignIrStateSchema == 31);
    static_assert(app::kCompiledHirBundleSchema == 16);
    static_assert(app::kSystemVerilogConstraintHirStateSchema == 65);
    static_assert(app::kSystemVerilogCoverageStateSchema == 11);
    static_assert(app::kSystemVerilogUvmStateSchema == 4);
    static_assert(app::kVhdlHirStateSchema == 43);
    static_assert(app::kSystemVerilogClassSpecializationStateSchema == 13);
    const auto copy_artifact_tree = [](
                                        const std::filesystem::path& source_root,
                                        const std::filesystem::path& destination) {
        // Objects and designs are single container files.
        if (std::filesystem::is_regular_file(source_root)) {
            std::filesystem::copy_file(source_root, destination);
            return;
        }
        std::filesystem::create_directories(destination);
        for (const auto& entry :
            std::filesystem::recursive_directory_iterator(source_root)) {
            const auto target = destination
                / entry.path().lexically_relative(source_root);
            if (entry.is_directory()) {
                std::filesystem::create_directories(target);
            } else if (entry.is_regular_file()) {
                std::filesystem::create_directories(target.parent_path());
                std::filesystem::copy_file(entry.path(), target);
            }
        }
    };
    const auto sv_source = directory / "artifact_phase.sv";
    const auto vhdl_source = directory / "artifact_phase.vhd";
    const auto sv_object = directory / "artifact-sv.fsimobj";
    const auto vhdl_object = directory / "artifact-vhdl.fsimobj";
    const auto vhdl_2019_object = directory / "artifact-vhdl-2019.fsimobj";
    const auto design = directory / "artifact-mixed.fsimdesign";
    const auto vhdl_2008_design
        = directory / "artifact-vhdl-2008.fsimdesign";
    const auto vhdl_2019_design
        = directory / "artifact-vhdl-2019.fsimdesign";
    const auto trace = directory / "artifact-mixed.vcd";
    {
        std::ofstream output(sv_source);
        output << R"(
package artifact_class_pkg;
  class process_box;
    process current;
    extern function bit same_process(process observed);
  endclass

  function bit process_box::same_process(process observed);
    return observed == current;
  endfunction
endpackage

module phase_child #(
  parameter logic [7:0] MASK = 8'hff
) (
  input logic clk,
  input logic [7:0] value,
  output logic [7:0] transformed
);
  reg notifier;
  specify
    (value => transformed) = 0;
    $setup(posedge value[0], posedge clk, 0, notifier);
  endspecify
  for (genvar bit_index = 0; bit_index < 8; ++bit_index) begin : bit_lanes
    assign transformed[bit_index] = value[bit_index] ^ MASK[bit_index];
  end
endmodule

module phase_tb;
  logic clk;
  logic reset;
  logic [7:0] counter_q;
  logic [7:0] transformed;
  logic [7:0] template_left_value;
  logic [7:0] template_right_value;
  logic [7:0] template_left_result;
  logic [7:0] template_right_result;
  phase_counter counter (
    .clk(clk), .reset(reset), .q(counter_q));
  phase_child #(.MASK(8'h0f)) child (
    .clk(clk), .value(counter_q), .transformed(transformed));
  phase_child #(.MASK(8'h0f)) template_left (
    .clk(clk), .value(template_left_value),
    .transformed(template_left_result));
  phase_child #(.MASK(8'h0f)) template_right (
    .clk(clk), .value(template_right_value),
    .transformed(template_right_result));
  initial begin
    template_left_value = 8'h12;
    template_right_value = 8'h34;
    clk = 1'b0;
    reset = 1'b1;
    #1 clk = 1'b1;
    #1 clk = 1'b0;
    #1 reset = 1'b0;
    #1 clk = 1'b1;
    #1 clk = 1'b0;
    #1 $finish;
  end
endmodule

module phase_watch;
  logic watched;
  initial begin
    watched = 1'b0;
    #2 watched = 1'b1;
  end
endmodule

module scalar_artifact;
  localparam bit [7:0] BIT2_COPY_SEED = 8'h5a;
  localparam logic signed [136:0] WIDE_SEED =
      {1'b1, 62'b0, 1'bx, 69'b0, 4'b10z0};
  typedef enum logic [136:0] {
    WIDE_ZERO = 137'b0,
    WIDE_ENUM = {1'b1, 62'b0, 1'b1, 69'b0, 4'b1000}
  } wide_enum_t;
  // Only unpacked structure members take defaults (IEEE 1800-2017 7.2.2).
  typedef struct {
    logic [72:0] high = {1'b1, 71'b0, 1'b1};
    logic [63:0] low = 64'h8;
  } initialized_wide_t;
  typedef union tagged packed {
    logic [135:0] wide;
    logic [7:0] narrow;
  } tagged_wide_t;
  real r;
  shortreal s;
  realtime rt;
  time ticks;
  chandle handle;
  logic signed [136:0] wide_value;
  logic signed [136:0] wide_shift;
  logic [7:0] bit2_copy_value;
  wide_enum_t wide_enum;
  initialized_wide_t initialized_wide;
  tagged_wide_t tagged_wide;
  logic [5:0] checks;
  integer distribution_seed;
  integer distribution_value;
  class ArtifactCoverageOwner;
    covergroup artifact_coverage with function sample(
      input logic [7:0] sample_value
    );
      option.goal = 75;
      type_option.merge_instances = 1;
      value_point: coverpoint sample_value {
        bins low[] = {[0:3]} with (item <= 3);
        bins path = (1 => 2);
        illegal_bins rejected = {8};
      }
    endgroup : artifact_coverage
  endclass : ArtifactCoverageOwner
  assign bit2_copy_value = BIT2_COPY_SEED;
  assign wide_value = WIDE_SEED;
  initial begin
    r = 1.25;
    s = -2.5;
    rt = 3.75;
    ticks = 64'd9007199254740993;
    handle = null;
    distribution_seed = 32'h13579bdf;
    distribution_value = $dist_uniform(distribution_seed, -10, 10);
    wide_shift = WIDE_SEED >>> 136;
    checks[0] = r == 1.25;
    checks[1] = s == -2.5;
    checks[2] = rt == 3.75;
    checks[3] = ticks == 64'd9007199254740993;
    checks[4] = handle == null;
    checks[5] = wide_shift == {137{1'b1}};
  end
endmodule

module container_alias_artifact;
  integer values [0:3];
  logic [31:0] observed;
  task automatic fill;
    integer index;
    begin
      for (index = 0; index < 4; index = index + 1)
        values[index] = index + 1;
      observed = values[0] + values[1] + values[2] + values[3];
    end
  endtask
  initial fill();
endmodule

interface artifact_if #(parameter int WIDTH = 4);
  logic clock;
  logic [WIDTH-1:0] data;
  initial begin
    clock = 1'b0;
    data = 4'ha;
    #1 clock = 1'b1;
  end
  clocking cb @(posedge clock);
    input #0 data;
  endclocking
  modport view(input data, clocking cb);
endinterface

module artifact_virtual_leaf(artifact_if.view bus);
  virtual artifact_if #(.WIDTH(4)).view selected = bus;
endmodule

// A program cannot instantiate interfaces or modules (IEEE 1800-2017 24.3).
module interface_artifact;
  artifact_if #(.WIDTH(4)) link();
  artifact_virtual_leaf leaf(link);
  virtual artifact_if #(.WIDTH(4)).view selected = link;
endmodule
)";
    }
    {
        std::ofstream output(vhdl_source);
        output << R"(
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.std_logic_unsigned.all;

package phase_values is
  constant reset_value : integer := 0;
end package;

context phase_context is
  library ieee;
  use ieee.std_logic_1164.all;
  use ieee.numeric_std.all;
  use ieee.std_logic_unsigned.all;
  use ieee.vital_timing.all;
  use ieee.vital_primitives.all;
end context;

-- A context declaration names no library as WORK (IEEE 1076-2008 13.3);
-- a design unit's own context clause may.
context work.phase_context;
use work.phase_values.all;
entity phase_counter is
  generic (step : natural := 1);
  port (
    clk : in std_logic;
    reset : in std_logic;
    q : out unsigned(7 downto 0));
end entity;

context work.phase_context;
use work.phase_values.all;
library ieee;
use ieee.std_logic_unsigned.all;
architecture rtl of phase_counter is
  signal attribute_source : std_logic;
  signal stable_probe : boolean;
  signal vital_probe : std_logic;
  signal wide_source : std_logic_vector(136 downto 0);
  signal wide_result : std_logic_vector(136 downto 0);
  -- psl default clock is rising_edge(clk);
begin
  -- psl ARTIFACT_CLOCK: cover clk = '1';
  vital_probe <= VitalMUX2('H', '1', 'X');
  wide_source <= (0 => '1', 136 => '1', others => '0');
  wide_result <= wide_source + 137;
  process (clk)
  begin
    if rising_edge(clk) then
      if reset = '1' then
        q <= "00000000";
      else
        q <= q + step;
      end if;
    end if;
  end process;
  attribute_stimulus: process
  begin
    attribute_source <= '0';
    wait for 1 fs;
    attribute_source <= '1';
    wait;
  end process;
  attribute_probe: process
  begin
    wait for 3 fs;
    wait for 0 ns;
    stable_probe <= attribute_source'stable(1 fs);
    wait;
  end process;
end architecture;

configuration phase_counter_configuration of phase_counter is
  for rtl
  end for;
end configuration;

entity phase_watch is
end entity;
architecture rtl of phase_watch is
begin
end architecture;
)";
    }

    const auto sv_source_text = support::path_to_utf8(sv_source);
    const auto vhdl_source_text = support::path_to_utf8(vhdl_source);
    const auto sv_object_text = support::path_to_utf8(sv_object);
    const auto vhdl_object_text = support::path_to_utf8(vhdl_object);
    const auto vhdl_2019_object_text
        = support::path_to_utf8(vhdl_2019_object);
    const auto design_text = support::path_to_utf8(design);
    const auto vhdl_2008_design_text
        = support::path_to_utf8(vhdl_2008_design);
    const auto vhdl_2019_design_text
        = support::path_to_utf8(vhdl_2019_design);
    const auto trace_text = support::path_to_utf8(trace);
    auto services = make_fixture_services();
    std::ostringstream output;
    std::ostringstream error;

    const std::vector<const char*> vhdl_compile {
        "fsim", "compile", "--lang", "vhdl", "--standard", "2008",
        "--library", "work", "--output", vhdl_object_text.c_str(),
        vhdl_source_text.c_str()
    };
    const auto vhdl_result = run_fixture_command(
        static_cast<int>(vhdl_compile.size()), vhdl_compile.data(), services,
        output, error);
    if (vhdl_result != 0) {
        std::cerr << error.str();
    }
    assert(vhdl_result == 0);
    assert(error.str().empty());
    diagnostic::Engine vhdl_inspection_diagnostics;
    const auto vhdl_inspection = app::inspect_artifact(
        vhdl_object, vhdl_inspection_diagnostics);
    assert(vhdl_inspection && !vhdl_inspection_diagnostics.has_error());
    assert(vhdl_inspection->phase == app::ArtifactPhaseKind::compilation);
    assert(vhdl_inspection->language == "vhdl");
    assert(vhdl_inspection->library == "work");
    assert(vhdl_inspection->units.size() >= 5);
    diagnostic::Engine vhdl_metadata_diagnostics;
    const auto vhdl_metadata = artifact::load_object_metadata(
        vhdl_object, vhdl_metadata_diagnostics);
    assert(vhdl_metadata && !vhdl_metadata_diagnostics.has_error());
    assert(vhdl_metadata->standard == "2008");
    assert(vhdl_metadata->compatibility_profile
        == "fsim-synopsys-ieee-compat-v2");
    // Every governed package (STD_LOGIC_1164, NUMERIC_STD, TEXTIO, the
    // Synopsys packages and VITAL) comes from the precompiled 2008 standard
    // library (gate BD2 E2).
    assert(vhdl_metadata->vhdl_package_dependencies.size() == 7U);
    const auto vhdl_dependency = [&](const std::string_view package) {
        const auto found = std::ranges::find(
            vhdl_metadata->vhdl_package_dependencies, package,
            &library::VhdlPackageDependency::package);
        assert(found != vhdl_metadata->vhdl_package_dependencies.end());
        return found;
    };
    assert(std::ranges::all_of(
        vhdl_metadata->vhdl_package_dependencies,
        [](const auto& dependency) {
            return dependency.standard == "2008"
                && dependency.predefined_environment
                    == "ieee-1076-standard:2008:fsim-v3"
                && dependency.source_digest.size() == 64U;
        }));
    for (const std::string_view precompiled :
         { "ieee.numeric_std", "ieee.std_logic_1164", "std.textio",
           "ieee.std_logic_arith", "ieee.std_logic_unsigned",
           "ieee.vital_timing", "ieee.vital_primitives" }) {
        assert(vhdl_dependency(precompiled)->revision.starts_with(
            "fsim-stdlib:vhdl-stdlib-artifacts-v1:2008:"));
    }
    const auto vhdl_compilation_digest = artifact::compute_object_compilation_digest(*vhdl_metadata);
    auto changed_vhdl_revision = *vhdl_metadata;
    changed_vhdl_revision.standard = "1993";
    assert(artifact::compute_object_compilation_digest(changed_vhdl_revision)
        != vhdl_compilation_digest);
    auto changed_vhdl_compatibility = *vhdl_metadata;
    changed_vhdl_compatibility.compatibility_profile += "-changed";
    assert(artifact::compute_object_compilation_digest(
               changed_vhdl_compatibility)
        != vhdl_compilation_digest);
    auto changed_vhdl_dependency = *vhdl_metadata;
    changed_vhdl_dependency.vhdl_package_dependencies.front().source_digest
        = std::string(64, '0');
    changed_vhdl_dependency.compilation_digest =
        artifact::compute_object_compilation_digest(changed_vhdl_dependency);
    assert(changed_vhdl_dependency.compilation_digest
        != vhdl_compilation_digest);
    const auto stale_vhdl_object =
        directory / "artifact-vhdl-stale.fsimobj";
    copy_artifact_tree(vhdl_object, stale_vhdl_object);
    test::rewrite_container_payloads(stale_vhdl_object,
        { { std::string { artifact::kObjectMetadataFilename },
            artifact::serialize_object_metadata(changed_vhdl_dependency) } });
    const std::array stale_vhdl_inputs { stale_vhdl_object };
    diagnostic::Engine stale_vhdl_diagnostics;
    assert(!app::load_objects(stale_vhdl_inputs, stale_vhdl_diagnostics));
    assert(std::ranges::any_of(
        stale_vhdl_diagnostics.diagnostics(), [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-VHDEP-001";
        }));
    auto future_vhdl_object = artifact::serialize_object_metadata(*vhdl_metadata);
    const auto future_object_format = artifact::kObjectFormatVersion + 1U;
    for (std::size_t byte = 0; byte < 4U; ++byte) {
        future_vhdl_object[8U + byte] = static_cast<char>(
            (future_object_format >> (byte * 8U)) & 0xffU);
    }
    diagnostic::Engine future_vhdl_object_diagnostics;
    assert(!artifact::deserialize_object_metadata(
        future_vhdl_object, "future-vhdl-object",
        future_vhdl_object_diagnostics));
    assert(std::ranges::any_of(
        future_vhdl_object_diagnostics.diagnostics(),
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0001"
                && diagnostic.message
                == "unsupported .fsimobj identity: found format 12, "
                   "portable-unit schema 16, and compiled-HIR schema 16; "
                   "required format 11, portable-unit schema 16, and "
                   "compiled-HIR schema 16; regenerate .fsimobj with this "
                   "fsim build";
        }));
    output.str({ });
    error.str({ });
    const std::vector<const char*> vhdl_2019_compile {
        "fsim", "compile", "--lang", "vhdl", "--standard", "19",
        "--library", "work", "--output", vhdl_2019_object_text.c_str(),
        vhdl_source_text.c_str()
    };
    const auto vhdl_2019_result = run_fixture_command(
        static_cast<int>(vhdl_2019_compile.size()),
        vhdl_2019_compile.data(), services, output, error);
    if (vhdl_2019_result != 0) {
        std::cerr << error.str();
    }
    assert(vhdl_2019_result == 0);
    assert(error.str().empty());
    diagnostic::Engine vhdl_2019_metadata_diagnostics;
    const auto vhdl_2019_metadata = artifact::load_object_metadata(
        vhdl_2019_object, vhdl_2019_metadata_diagnostics);
    assert(vhdl_2019_metadata
        && !vhdl_2019_metadata_diagnostics.has_error());
    assert(vhdl_2019_metadata->standard == "2019");
    assert(vhdl_2019_metadata->compilation_digest
        != vhdl_metadata->compilation_digest);
    assert(std::ranges::all_of(
        vhdl_2019_metadata->units, [](const auto& unit) {
            return unit.standard == "2019";
        }));
    output.str({ });
    error.str({ });
    const std::vector<const char*> sv_compile {
        "fsim", "compile", "--lang", "systemverilog", "--standard", "2009",
        "--compatibility", "sizing", "--compatibility", "implicit_net",
        "--library", "work", "--output", sv_object_text.c_str(),
        sv_source_text.c_str()
    };
    const auto sv_result = run_fixture_command(
        static_cast<int>(sv_compile.size()), sv_compile.data(), services,
        output, error);
    if (sv_result != 0) {
        std::cerr << error.str();
    }
    assert(sv_result == 0);
    assert(error.str().empty());
    diagnostic::Engine sv_metadata_diagnostics;
    const auto sv_metadata = artifact::load_object_metadata(
        sv_object, sv_metadata_diagnostics);
    assert(sv_metadata && !sv_metadata_diagnostics.has_error());
    assert(sv_metadata->standard == "2009");
    assert(sv_metadata->compatibility_profile == "implicit-net,sizing");
    assert(std::ranges::all_of(
        sv_metadata->units, [](const auto& unit) {
            return unit.standard == "2009"
                && unit.compatibility_profile == "implicit-net,sizing";
        }));
    const auto sv_compilation_digest =
        artifact::compute_object_compilation_digest(*sv_metadata);
    auto default_sv_revision = *sv_metadata;
    default_sv_revision.standard = "2017";
    default_sv_revision.compatibility_profile = "none";
    assert(artifact::compute_object_compilation_digest(default_sv_revision)
        != sv_compilation_digest);
    auto changed_sv_compatibility = *sv_metadata;
    changed_sv_compatibility.compatibility_profile = "sizing";
    assert(artifact::compute_object_compilation_digest(
               changed_sv_compatibility)
        != sv_compilation_digest);

    output.str({ });
    error.str({ });
    const std::vector<const char*> elaborate {
        "fsim", "elaborate", "--object", vhdl_2019_object_text.c_str(),
        "--object", sv_object_text.c_str(), "--top",
        "main=sv:work.phase_tb", "--top", "observer=sv:work.phase_watch",
        "--top", "scalar=sv:work.scalar_artifact",
        "--top", "container=sv:work.container_alias_artifact",
        "--top", "virtual=sv:work.interface_artifact",
        "--output", design_text.c_str(), "--seed", "23"
    };
    const auto elaborate_result = run_fixture_command(
        static_cast<int>(elaborate.size()), elaborate.data(), services,
        output, error);
    if (elaborate_result != 0) {
        std::cerr << error.str();
    }
    assert(elaborate_result == 0);
    assert(error.str().empty());
    diagnostic::Engine design_inspection_diagnostics;
    const auto design_inspection = app::inspect_artifact(
        design, design_inspection_diagnostics);
    assert(design_inspection && !design_inspection_diagnostics.has_error());
    assert(design_inspection->phase == app::ArtifactPhaseKind::elaboration);
    assert(design_inspection->compatible);
    assert(design_inspection->runtime_abi == runtime_abi_version);
    assert(design_inspection->roots
        == std::vector<std::string>(
            { "main", "observer", "scalar", "container", "virtual" }));
    assert(design_inspection->process_count != 0);
    diagnostic::Engine design_metadata_diagnostics;
    const auto design_metadata = artifact::load_design_metadata(
        design, design_metadata_diagnostics);
    assert(design_metadata && !design_metadata_diagnostics.has_error());
    const auto hierarchy_paths_payload = std::ranges::find(
        design_metadata->payloads, std::string { "hierarchy-paths" },
        &artifact::DesignPayload::kind);
    assert(hierarchy_paths_payload != design_metadata->payloads.end());
    assert(hierarchy_paths_payload->artifact == "state/hierarchy-paths.bin");
    const auto hierarchy_paths_bytes = fsim::test::read_container_payload(
        design, support::path_to_utf8(hierarchy_paths_payload->artifact));
    assert(hierarchy_paths_bytes.starts_with("FSIMHPT1"));
    const auto design_ir_payload = std::ranges::find(
        design_metadata->payloads, std::string { "design-ir" },
        &artifact::DesignPayload::kind);
    assert(design_ir_payload != design_metadata->payloads.end());
    const auto design_ir_bytes = fsim::test::read_container_payload(
        design, support::path_to_utf8(design_ir_payload->artifact));
    assert(design_ir_bytes.starts_with("FSIMDIR1"));
    auto stale_design_ir_bytes = design_ir_bytes;
    stale_design_ir_bytes[8] = static_cast<char>(
        app::kDesignIrStateSchema - 1U);
    diagnostic::Engine stale_design_ir_diagnostics;
    assert(!app::deserialize_design_ir_state(
        stale_design_ir_bytes, "stale-design-ir.bin",
        stale_design_ir_diagnostics));
    assert(std::ranges::any_of(
        stale_design_ir_diagnostics.diagnostics(),
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0013"
                && diagnostic.message.find(
                       "found schema 30; required schema 31")
                    != std::string::npos
                && diagnostic.message.find("regenerate .fsimdesign")
                    != std::string::npos;
        }));
    auto v2_design_ir_bytes = design_ir_bytes;
    v2_design_ir_bytes[8] = static_cast<char>(3U);
    diagnostic::Engine v2_design_ir_diagnostics;
    assert(!app::deserialize_design_ir_state(
        v2_design_ir_bytes, "v2-design-ir", v2_design_ir_diagnostics));
    assert(std::ranges::any_of(
        v2_design_ir_diagnostics.diagnostics(),
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0013"
                && diagnostic.message.find(
                       "found schema 3; required schema 31")
                    != std::string::npos
                && diagnostic.message.find("regenerate .fsimdesign")
                    != std::string::npos;
        }));
    const auto compiled_hir_payload = std::ranges::find(
        design_metadata->payloads, std::string { "compiled-hir" },
        &artifact::DesignPayload::kind);
    assert(compiled_hir_payload != design_metadata->payloads.end());
    assert(std::ranges::none_of(
        design_metadata->payloads, [](const auto& payload) {
            return payload.kind == "semantics"
                || payload.kind == "sv-constraint-hir"
                || payload.kind == "vhdl-hir";
        }));
    const auto compiled_hir_bytes = fsim::test::read_container_payload(
        design, support::path_to_utf8(compiled_hir_payload->artifact));
    assert(compiled_hir_bytes.starts_with("FSIMCHIR"));
    diagnostic::Engine compiled_hir_diagnostics;
    const auto compiled_hir = app::deserialize_compiled_hir_bundle(
        compiled_hir_bytes, "standalone-design-compiled-hir",
        compiled_hir_diagnostics);
    assert(compiled_hir && compiled_hir->valid()
        && !compiled_hir_diagnostics.has_error());
    const auto vhdl_design_input = std::ranges::find_if(
        design_metadata->objects,
        [](const auto& object) { return object.language == "vhdl"; });
    assert(vhdl_design_input != design_metadata->objects.end());
    assert(vhdl_design_input->standard == "2019");
    assert(vhdl_design_input->compatibility_profile
        == "fsim-synopsys-ieee-compat-v2");
    assert(vhdl_design_input->vhdl_package_dependencies
        == vhdl_2019_metadata->vhdl_package_dependencies);
    const auto sv_design_input = std::ranges::find_if(
        design_metadata->objects,
        [](const auto& object) { return object.language == "systemverilog"; });
    assert(sv_design_input != design_metadata->objects.end());
    assert(sv_design_input->standard == "2009");
    assert(sv_design_input->compatibility_profile == "implicit-net,sizing");
    assert(!design_metadata->verilog_unit_provenance.empty());
    assert(std::ranges::all_of(
        design_metadata->verilog_unit_provenance,
        [](const auto& provenance) {
            return provenance.language == "systemverilog"
                && provenance.standard == "2009"
                && provenance.compatibility_profile
                    == "implicit-net,sizing";
        }));
    assert(!design_metadata->vhdl_unit_provenance.empty());
    assert(std::ranges::all_of(
        design_metadata->vhdl_unit_provenance,
        [](const auto& provenance) {
            return provenance.standard == "2019"
                && provenance.predefined_environment
                    == "ieee-1076-standard:2019:fsim-v3"
                && provenance.compatibility_profile
                    == "fsim-synopsys-ieee-compat-v2";
        }));
    const auto package_unit = std::ranges::find_if(
        design_metadata->vhdl_unit_provenance,
        [](const auto& provenance) {
            return std::ranges::any_of(
                provenance.package_dependencies,
                [](const auto& dependency) {
                    return dependency.package
                        == "ieee.std_logic_unsigned";
                });
        });
    assert(package_unit != design_metadata->vhdl_unit_provenance.end());
    const auto design_digest = artifact::compute_design_digest(*design_metadata);
    auto changed_design_revision = *design_metadata;
    std::ranges::find_if(
        changed_design_revision.objects,
        [](const auto& object) { return object.language == "vhdl"; })
        ->standard = "1993";
    assert(artifact::compute_design_digest(changed_design_revision)
        != design_digest);
    auto changed_design_compatibility = *design_metadata;
    std::ranges::find_if(
        changed_design_compatibility.objects,
        [](const auto& object) { return object.language == "vhdl"; })
        ->compatibility_profile += "-changed";
    assert(artifact::compute_design_digest(changed_design_compatibility)
        != design_digest);
    auto changed_verilog_unit_profile = *design_metadata;
    changed_verilog_unit_profile.verilog_unit_provenance.front()
        .compatibility_profile = "sizing";
    assert(artifact::compute_design_digest(changed_verilog_unit_profile)
        != design_digest);
    auto changed_unit_revision = *design_metadata;
    std::ranges::find_if(
        changed_unit_revision.vhdl_unit_provenance,
        [](const auto& provenance) {
            return !provenance.package_dependencies.empty();
        })->package_dependencies.front().revision += "-changed";
    assert(artifact::compute_design_digest(changed_unit_revision)
        != design_digest);
    const auto elaborate_vhdl_identity = [&](const char* object_path,
                                              const char* output_path) {
        const std::array<const char*, 8> arguments {
            "fsim", "elaborate", "--object", object_path, "--top",
            "root=vhdl:work.phase_watch(rtl)", "--output", output_path
        };
        output.str({ });
        error.str({ });
        const auto result = run_fixture_command(
            static_cast<int>(arguments.size()), arguments.data(), services,
            output, error);
        if (result != 0) {
            std::cerr << error.str();
        }
        assert(result == 0);
        assert(error.str().empty());
    };
    elaborate_vhdl_identity(
        vhdl_object_text.c_str(), vhdl_2008_design_text.c_str());
    elaborate_vhdl_identity(
        vhdl_2019_object_text.c_str(), vhdl_2019_design_text.c_str());
    diagnostic::Engine vhdl_identity_diagnostics;
    const auto vhdl_2008_identity = artifact::load_design_metadata(
        vhdl_2008_design, vhdl_identity_diagnostics);
    const auto vhdl_2019_identity = artifact::load_design_metadata(
        vhdl_2019_design, vhdl_identity_diagnostics);
    assert(vhdl_2008_identity && vhdl_2019_identity
        && !vhdl_identity_diagnostics.has_error());
    assert(vhdl_2008_identity->objects.size() == 1U
        && vhdl_2019_identity->objects.size() == 1U);
    assert(vhdl_2008_identity->objects.front().standard == "2008"
        && vhdl_2019_identity->objects.front().standard == "2019");
    assert(vhdl_2008_identity->design_digest
        != vhdl_2019_identity->design_digest);
    assert(vhdl_2008_identity->cache_key != vhdl_2019_identity->cache_key);
    assert(vhdl_2008_identity->specialization_cache_keys
        != vhdl_2019_identity->specialization_cache_keys);
    auto changed_design_dependency = *design_metadata;
    auto& changed_object_dependencies = std::ranges::find_if(
        changed_design_dependency.objects,
        [](const auto& object) { return object.language == "vhdl"; })
        ->vhdl_package_dependencies;
    const auto stale_package = changed_object_dependencies.front().package;
    changed_object_dependencies.front().source_digest = std::string(64, '0');
    for (auto& provenance : changed_design_dependency.vhdl_unit_provenance) {
        const auto dependency = std::ranges::find(
            provenance.package_dependencies, stale_package,
            &library::VhdlPackageDependency::package);
        if (dependency != provenance.package_dependencies.end()) {
            dependency->source_digest = std::string(64, '0');
        }
    }
    changed_design_dependency.design_digest =
        artifact::compute_design_digest(changed_design_dependency);
    const auto stale_design =
        directory / "artifact-vhdl-stale.fsimdesign";
    copy_artifact_tree(design, stale_design);
    fsim::test::rewrite_container_payloads(stale_design, { { std::string { artifact::kDesignMetadataFilename },
        artifact::serialize_design_metadata(changed_design_dependency) } });
    diagnostic::Engine stale_design_diagnostics;
    assert(!app::load_design_artifact(stale_design, stale_design_diagnostics));
    assert(std::ranges::any_of(
        stale_design_diagnostics.diagnostics(), [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-VHDEP-001";
        }));
    auto missing_verilog_provenance = *design_metadata;
    missing_verilog_provenance.verilog_unit_provenance.clear();
    missing_verilog_provenance.design_digest =
        artifact::compute_design_digest(missing_verilog_provenance);
    const auto missing_verilog_design =
        directory / "artifact-verilog-provenance-missing.fsimdesign";
    copy_artifact_tree(design, missing_verilog_design);
    fsim::test::rewrite_container_payloads(missing_verilog_design, { { std::string { artifact::kDesignMetadataFilename },
        artifact::serialize_design_metadata(missing_verilog_provenance) } });
    diagnostic::Engine missing_verilog_diagnostics;
    assert(!app::load_design_artifact(
        missing_verilog_design, missing_verilog_diagnostics));
    assert(std::ranges::any_of(
        missing_verilog_diagnostics.diagnostics(),
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0014"
                && diagnostic.message.find("omits Verilog/SystemVerilog")
                    != std::string::npos;
        }));
    auto missing_hierarchy_paths = *design_metadata;
    std::erase_if(missing_hierarchy_paths.payloads, [](const auto& payload) {
        return payload.kind == "hierarchy-paths";
    });
    missing_hierarchy_paths.design_digest =
        artifact::compute_design_digest(missing_hierarchy_paths);
    const auto missing_hierarchy_paths_design =
        directory / "artifact-hierarchy-paths-missing.fsimdesign";
    copy_artifact_tree(design, missing_hierarchy_paths_design);
    fsim::test::rewrite_container_payloads(missing_hierarchy_paths_design, { { std::string { artifact::kDesignMetadataFilename },
        artifact::serialize_design_metadata(missing_hierarchy_paths) } });
    diagnostic::Engine missing_hierarchy_paths_diagnostics;
    assert(!app::load_design_artifact(
        missing_hierarchy_paths_design, missing_hierarchy_paths_diagnostics));
    assert(std::ranges::any_of(
        missing_hierarchy_paths_diagnostics.diagnostics(),
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0011"
                && diagnostic.message.find(
                       "missing required kind 'hierarchy-paths'")
                    != std::string::npos;
        }));
    auto future_design_metadata = artifact::serialize_design_metadata(*design_metadata);
    future_design_metadata[8] = static_cast<char>(artifact::kDesignFormatVersion + 1U);
    diagnostic::Engine future_design_metadata_diagnostics;
    assert(!artifact::deserialize_design_metadata(
        future_design_metadata, "future-vhdl-design",
        future_design_metadata_diagnostics));
    assert(std::ranges::any_of(
        future_design_metadata_diagnostics.diagnostics(),
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0010";
        }));
    auto active_design = design;

    diagnostic::Engine coverage_load_diagnostics;
    auto coverage_checkpoint = app::load_design_artifact(
        active_design, coverage_load_diagnostics);
    assert(coverage_checkpoint && !coverage_load_diagnostics.has_error());
    const auto& runtime_paths = coverage_checkpoint->design.hierarchy_paths();
    const auto& design_ir_paths =
        coverage_checkpoint->design_ir.hierarchy_paths();
    const auto& loaded_design_ir = coverage_checkpoint->design_ir;
    assert(runtime_paths.size() != 0U);
    assert(runtime_paths.size() == design_ir_paths.size());
    for (std::size_t index = 0U; index < runtime_paths.size(); ++index) {
        const auto id = semantic::HierarchyPathId::from_index(
            static_cast<std::uint32_t>(index));
        assert(runtime_paths.view(id) == design_ir_paths.view(id));
    }
    assert(runtime_paths.contains(loaded_design_ir.top()));
    assert(loaded_design_ir.roots().size() == design_metadata->roots.size());
    for (std::size_t index = 0U; index < loaded_design_ir.roots().size(); ++index) {
        const auto root = design_ir_paths.view(loaded_design_ir.roots()[index]);
        assert(root == design_metadata->roots[index].alias);
        assert(runtime_paths.contains(root));
    }
    std::size_t signal_path_count { };
    std::size_t container_path_count { };
    for (const auto& object : loaded_design_ir.objects()) {
        const auto path = design_ir_paths.view(object.path);
        assert(runtime_paths.contains(path));
        if (object.kind == semantic::design::ObjectKind::signal) {
            ++signal_path_count;
        } else if (object.kind == semantic::design::ObjectKind::container) {
            ++container_path_count;
        }
    }
    assert(signal_path_count != 0U);
    assert(container_path_count != 0U);

    project::Config live_path_config;
    live_path_config.base_directory = directory;
    live_path_config.project.name = "artifact-path-differential";
    live_path_config.project.tops = {
        { "sv:work.phase_tb", "main" },
        { "sv:work.phase_watch", "observer" },
        { "sv:work.scalar_artifact", "scalar" },
        { "sv:work.container_alias_artifact", "container" },
        { "sv:work.interface_artifact", "virtual" }
    };
    live_path_config.project.time_resolution
        = design_metadata->time_resolution;
    live_path_config.project.seed = 23U;
    live_path_config.build.cache_path
        = directory / "artifact-path-differential-cache";
    const std::array live_path_objects { vhdl_2019_object, sv_object };
    diagnostic::Engine live_path_diagnostics;
    auto live_paths = app::build_objects(
        live_path_config, live_path_objects, live_path_diagnostics);
    assert(live_paths && !live_path_diagnostics.has_error());
    diagnostic::Engine loaded_path_diagnostics;
    auto loaded_paths = app::load_design_artifact(
        active_design, loaded_path_diagnostics);
    assert(loaded_paths && !loaded_path_diagnostics.has_error());
    const auto path_spellings = [](const semantic::HierarchyPathTable& paths) {
        std::vector<std::string> spellings;
        spellings.reserve(paths.size());
        for (std::size_t index = 0U; index < paths.size(); ++index) {
            const auto id = semantic::HierarchyPathId::from_index(
                static_cast<std::uint32_t>(index));
            spellings.emplace_back(paths.view(id));
        }
        std::ranges::sort(spellings);
        return spellings;
    };
    assert(live_paths->design.roots() == loaded_paths->design.roots());
    assert(path_spellings(live_paths->design.hierarchy_paths())
        == path_spellings(loaded_paths->design.hierarchy_paths()));
    assert(path_spellings(live_paths->design_ir.hierarchy_paths())
        == path_spellings(loaded_paths->design_ir.hierarchy_paths()));
    assert(live_paths->design.signal_paths()
        == loaded_paths->design.signal_paths());
    assert(live_paths->design.container_paths()
        == loaded_paths->design.container_paths());
    const auto run_path_differential = [](app::BuiltProject&& project) {
        app::Simulation simulation {
            std::move(project), 1000, app::SimulationEngine::interpreter
        };
        const std::array names { "main.counter_q", "observer.watched",
            "container.observed", "scalar.checks",
            "main.template_left_result", "main.template_right_result" };
        std::array<std::string, 6U> values;
        const auto result = simulation.run();
        for (std::size_t index = 0U; index < names.size(); ++index) {
            const auto signal = simulation.find_signal(names[index]);
            assert(signal);
            values[index] = simulation.read_signal(*signal).to_msb_string();
        }
        return std::tuple { result.status, result.time, values };
    };
    const auto live_path_result = run_path_differential(
        std::move(*live_paths));
    const auto loaded_path_result = run_path_differential(
        std::move(*loaded_paths));
    assert(live_path_result == loaded_path_result);
    assert(std::get<0>(live_path_result) == runtime::RunStatus::stopped);

    assert(!coverage_checkpoint->verilog_unit_revisions.empty());
    assert(std::ranges::all_of(
        coverage_checkpoint->verilog_unit_revisions,
        [](const auto& entry) {
            return entry.second
                == frontend::StandardRevision::SystemVerilog2009;
        }));
    assert(!coverage_checkpoint->verilog_unit_compatibility_profiles.empty());
    assert(std::ranges::all_of(
        coverage_checkpoint->verilog_unit_compatibility_profiles,
        [](const auto& entry) {
            return entry.second == "implicit-net,sizing";
        }));
    assert(std::ranges::any_of(
        coverage_checkpoint->design.processes(),
        [](const auto& process) {
            return process.language_standard == "2019"
                && process.compatibility_profile
                == "fsim-synopsys-ieee-compat-v2";
        }));
    assert(!coverage_checkpoint->vhdl_hir.get().units().empty());
    assert(std::ranges::any_of(
        coverage_checkpoint->vhdl_hir.get().units(), [](const auto& unit) {
            return std::ranges::any_of(
                unit.psl_directives, [](const auto& directive) {
                    return directive.label == "artifact_clock";
                });
        }));
    diagnostic::Engine vhdl_hir_codec_diagnostics;
    const auto vhdl_hir_bytes = app::serialize_vhdl_hir_state(
        coverage_checkpoint->vhdl_hir.get(), coverage_checkpoint->semantics,
        vhdl_hir_codec_diagnostics);
    assert(vhdl_hir_bytes && !vhdl_hir_codec_diagnostics.has_error());
    auto restored_vhdl_hir = app::deserialize_vhdl_hir_state(
        *vhdl_hir_bytes, "vhdl-hir.bin", coverage_checkpoint->semantics,
        vhdl_hir_codec_diagnostics);
    assert(restored_vhdl_hir && !vhdl_hir_codec_diagnostics.has_error());
    assert(restored_vhdl_hir->units().size()
        == coverage_checkpoint->vhdl_hir.get().units().size());
    assert(restored_vhdl_hir->declarations().size()
        == coverage_checkpoint->vhdl_hir.get().declarations().size());
    assert(restored_vhdl_hir->processes().size()
        == coverage_checkpoint->vhdl_hir.get().processes().size());
    const auto repeated_vhdl_hir = app::serialize_vhdl_hir_state(
        *restored_vhdl_hir, coverage_checkpoint->semantics,
        vhdl_hir_codec_diagnostics);
    assert(repeated_vhdl_hir == vhdl_hir_bytes);

    // Exercise the schema-8 provenance fields independently of whatever the
    // frontend happens to infer for this broader artifact fixture.
    auto vhdl_hir_with_builtin_identities = coverage_checkpoint->vhdl_hir.get();
    assert(!vhdl_hir_with_builtin_identities.types().empty());
    assert(!vhdl_hir_with_builtin_identities.expressions().empty());
    constexpr auto builtin_type_identity
        = semantic::vhdl::BuiltinTypeIdentity::
            ieee_std_logic_1164_std_logic_vector;
    constexpr auto builtin_operator_identity
        = semantic::vhdl::BuiltinOperatorIdentity::
            ieee_std_logic_1164_not;
    vhdl_hir_with_builtin_identities.mutable_types().front().base.builtin_type
        = builtin_type_identity;
    vhdl_hir_with_builtin_identities.mutable_expressions().front()
        .builtin_operator = builtin_operator_identity;
    diagnostic::Engine vhdl_hir_identity_codec_diagnostics;
    const auto vhdl_hir_identity_bytes = app::serialize_vhdl_hir_state(
        vhdl_hir_with_builtin_identities, coverage_checkpoint->semantics,
        vhdl_hir_identity_codec_diagnostics);
    assert(vhdl_hir_identity_bytes
        && !vhdl_hir_identity_codec_diagnostics.has_error());
    const auto restored_vhdl_hir_with_builtin_identities
        = app::deserialize_vhdl_hir_state(
            *vhdl_hir_identity_bytes, "vhdl-hir-identities.bin",
            coverage_checkpoint->semantics,
            vhdl_hir_identity_codec_diagnostics);
    assert(restored_vhdl_hir_with_builtin_identities
        && !vhdl_hir_identity_codec_diagnostics.has_error());
    assert(restored_vhdl_hir_with_builtin_identities->types().front()
            .base.builtin_type
        == builtin_type_identity);
    assert(restored_vhdl_hir_with_builtin_identities->expressions().front()
            .builtin_operator
        == builtin_operator_identity);
    assert(app::serialize_vhdl_hir_state(
               *restored_vhdl_hir_with_builtin_identities,
               coverage_checkpoint->semantics,
               vhdl_hir_identity_codec_diagnostics)
        == vhdl_hir_identity_bytes);

    constexpr std::array standard_array_builtin_type_identities {
        semantic::vhdl::BuiltinTypeIdentity::std_standard_string,
        semantic::vhdl::BuiltinTypeIdentity::std_standard_bit_vector,
        semantic::vhdl::BuiltinTypeIdentity::std_standard_boolean_vector,
        semantic::vhdl::BuiltinTypeIdentity::std_standard_integer_vector,
        semantic::vhdl::BuiltinTypeIdentity::std_standard_real_vector,
        semantic::vhdl::BuiltinTypeIdentity::std_standard_time_vector
    };
    for (const auto identity : standard_array_builtin_type_identities) {
        auto candidate_hir = coverage_checkpoint->vhdl_hir.get();
        candidate_hir.mutable_types().front().base.builtin_type = identity;
        diagnostic::Engine identity_diagnostics;
        const auto identity_bytes = app::serialize_vhdl_hir_state(
            candidate_hir, coverage_checkpoint->semantics,
            identity_diagnostics);
        assert(identity_bytes && !identity_diagnostics.has_error());
        const auto restored_identity_hir = app::deserialize_vhdl_hir_state(
            *identity_bytes, "standard-array-identities.bin",
            coverage_checkpoint->semantics, identity_diagnostics);
        assert(restored_identity_hir && !identity_diagnostics.has_error());
        assert(restored_identity_hir->types().front().base.builtin_type
            == identity);
    }

    auto vhdl_2019_hir = *restored_vhdl_hir;
    assert(
        vhdl_2019_hir.declarations().size() >= 2U
        && !vhdl_2019_hir.types().empty()
        && !vhdl_2019_hir.expressions().empty()
        && !vhdl_2019_hir.statements().empty());
    auto& vhdl_2019_declaration
        = vhdl_2019_hir.mutable_declarations().front();
    vhdl_2019_declaration.form
        = semantic::vhdl::DeclarationForm::mode_view;
    vhdl_2019_declaration.alias_target = semantic::vhdl::Name {
        "observe", "observe", { }, std::nullopt, { } };
    vhdl_2019_declaration.mode_view.emplace();
    vhdl_2019_declaration.mode_view->record_subtype.integer_storage_width
        = 64U;
    vhdl_2019_declaration.mode_view->composition
        = semantic::vhdl::ModeViewCompositionState::complete;
    semantic::vhdl::ModeViewElement mode_view_element;
    mode_view_element.element.spelling = "request";
    mode_view_element.element.canonical = "request";
    mode_view_element.record_element = 0U;
    mode_view_element.form
        = semantic::vhdl::ModeViewElementForm::direction;
    mode_view_element.direction = semantic::vhdl::Direction::input;
    mode_view_element.subtype.emplace();
    mode_view_element.subtype->integer_storage_width = 64U;
    vhdl_2019_declaration.mode_view->elements.push_back(
        std::move(mode_view_element));
    vhdl_2019_declaration.interface_view.emplace();
    vhdl_2019_declaration.interface_view->view.spelling = "bus_view";
    vhdl_2019_declaration.interface_view->view.canonical = "bus_view";
    vhdl_2019_declaration.interface_view->explicit_subtype = true;
    vhdl_2019_declaration.interface_view->composition
        = semantic::vhdl::ModeViewCompositionState::complete;
    auto& vhdl_2019_callable
        = vhdl_2019_hir.mutable_declarations()[1];
    vhdl_2019_callable.form = semantic::vhdl::DeclarationForm::function;
    vhdl_2019_callable.callable.emplace();
    vhdl_2019_callable.callable->function = true;
    vhdl_2019_callable.callable->return_identifier
        = vhdl_2019_declaration.id;

    auto& vhdl_2019_type = vhdl_2019_hir.mutable_types().front();
    vhdl_2019_type.base.predefined_attribute
        = semantic::vhdl::PredefinedAttribute::index;
    vhdl_2019_type.base.predefined_attribute_dimension
        = vhdl_2019_hir.expressions().front().id;
    vhdl_2019_type.base.integer_storage_width = 64U;
    vhdl_2019_type.base.unspecified_class
        = semantic::vhdl::UnspecifiedTypeClass::array;
    // An anonymous index part of class integer and a named element part
    // (6.5.3): the parts are subtype indications of their own.
    semantic::vhdl::SubtypeIndication vhdl_2019_index_part;
    vhdl_2019_index_part.unspecified_class
        = semantic::vhdl::UnspecifiedTypeClass::integer;
    semantic::vhdl::SubtypeIndication vhdl_2019_element_part;
    semantic::vhdl::Name vhdl_2019_element_mark;
    vhdl_2019_element_mark.spelling = "integer";
    vhdl_2019_element_part.written_type_mark = vhdl_2019_element_mark;
    vhdl_2019_type.base.unspecified_components
        = { vhdl_2019_index_part, vhdl_2019_element_part };
    vhdl_2019_type.base.unspecified_array_index_count = 1U;
    vhdl_2019_type.base.unspecified_inference_identity
        = "vhdl-2019-round-trip:T";
    vhdl_2019_type.deallocate_releases_storage = false;
    vhdl_2019_type.reclaim_when_unreachable = true;
    vhdl_2019_type.attributes.push_back(
        semantic::vhdl::PredefinedAttribute::reflect);

    auto& vhdl_2019_expression
        = vhdl_2019_hir.mutable_expressions().front();
    vhdl_2019_expression.kind
        = semantic::vhdl::ExpressionKind::conditional;
    vhdl_2019_expression.inferred_type_identities = {
        "vhdl-2019-round-trip:T=integer" };
    vhdl_2019_expression.unspecified_type_inference_unique = true;
    // A typed STD.REFLECTION method call stores its method row (16.12).
    vhdl_2019_expression.served_method = std::uint16_t { 2U };

    auto& vhdl_2019_statement
        = vhdl_2019_hir.mutable_statements().front();
    vhdl_2019_statement.kind = semantic::vhdl::StatementKind::force;
    vhdl_2019_statement.force_driving_value = true;
    vhdl_2019_statement.declarations = {
        vhdl_2019_declaration.id };
    vhdl_2019_statement.nested_scope = vhdl_2019_declaration.scope;

    diagnostic::Engine vhdl_2019_hir_diagnostics;
    const auto vhdl_2019_hir_bytes = app::serialize_vhdl_hir_state(
        vhdl_2019_hir, coverage_checkpoint->semantics,
        vhdl_2019_hir_diagnostics);
    assert(vhdl_2019_hir_bytes && !vhdl_2019_hir_diagnostics.has_error());
    auto restored_vhdl_2019_hir = app::deserialize_vhdl_hir_state(
        *vhdl_2019_hir_bytes, "vhdl-2019-hir.bin",
        coverage_checkpoint->semantics, vhdl_2019_hir_diagnostics);
    assert(
        restored_vhdl_2019_hir
        && !vhdl_2019_hir_diagnostics.has_error()
        && restored_vhdl_2019_hir->declarations().front().mode_view
        && restored_vhdl_2019_hir->declarations().front()
                .mode_view->elements.front().direction
            == semantic::vhdl::Direction::input
        && restored_vhdl_2019_hir->declarations().front()
                .mode_view->elements.front().record_element
            == std::optional<std::uint32_t> { 0U }
        && restored_vhdl_2019_hir->declarations().front().interface_view
        && restored_vhdl_2019_hir->declarations()[1].callable
        && restored_vhdl_2019_hir->declarations()[1]
                .callable->return_identifier
            == restored_vhdl_2019_hir->declarations().front().id
        && restored_vhdl_2019_hir->types().front()
                .base.predefined_attribute
            == semantic::vhdl::PredefinedAttribute::index
        && restored_vhdl_2019_hir->types().front()
                .base.integer_storage_width
            == 64U
        && restored_vhdl_2019_hir->types().front()
                .base.unspecified_class
            == semantic::vhdl::UnspecifiedTypeClass::array
        && restored_vhdl_2019_hir->types().front()
                .reclaim_when_unreachable
        && restored_vhdl_2019_hir->expressions().front().kind
            == semantic::vhdl::ExpressionKind::conditional
        && restored_vhdl_2019_hir->expressions().front()
                .unspecified_type_inference_unique
        && restored_vhdl_2019_hir->expressions().front().served_method
            == std::optional<std::uint16_t> { 2U }
        && restored_vhdl_2019_hir->statements().front().kind
            == semantic::vhdl::StatementKind::force
        && restored_vhdl_2019_hir->statements().front()
            .force_driving_value);
    diagnostic::Engine repeated_vhdl_2019_hir_diagnostics;
    assert(app::serialize_vhdl_hir_state(
               *restored_vhdl_2019_hir, coverage_checkpoint->semantics,
               repeated_vhdl_2019_hir_diagnostics)
        == vhdl_2019_hir_bytes);
    auto invalid_vhdl_2019_hir = *restored_vhdl_2019_hir;
    invalid_vhdl_2019_hir.mutable_declarations().front()
        .mode_view->composition
        = static_cast<semantic::vhdl::ModeViewCompositionState>(255);
    diagnostic::Engine invalid_vhdl_2019_hir_diagnostics;
    assert(!app::serialize_vhdl_hir_state(
        invalid_vhdl_2019_hir, coverage_checkpoint->semantics,
        invalid_vhdl_2019_hir_diagnostics));
    // A served method row past the STD.REFLECTION method table is rejected.
    auto invalid_served_method_hir = *restored_vhdl_2019_hir;
    invalid_served_method_hir.mutable_expressions().front().served_method
        = std::uint16_t { 0xffffU };
    diagnostic::Engine invalid_served_method_diagnostics;
    assert(!app::serialize_vhdl_hir_state(
        invalid_served_method_hir, coverage_checkpoint->semantics,
        invalid_served_method_diagnostics));
    // A record element position (6.5.7.1) is kept in a group of the
    // individual associations of a record formal, and rejected elsewhere.
    auto grouped_hir = *restored_vhdl_2019_hir;
    {
        auto& group = grouped_hir.mutable_expressions().front();
        semantic::vhdl::AggregateAssociation element;
        element.value = group.id;
        element.record_element = 1U;
        group.associations.push_back(std::move(element));
        group.kind = semantic::vhdl::ExpressionKind::aggregate;
        group.marker = support::ExpressionMarker::vhdl_formal_subelements;
    }
    diagnostic::Engine grouped_diagnostics;
    const auto grouped_bytes = app::serialize_vhdl_hir_state(
        grouped_hir, coverage_checkpoint->semantics, grouped_diagnostics);
    assert(grouped_bytes && !grouped_diagnostics.has_error());
    const auto restored_grouped = app::deserialize_vhdl_hir_state(
        *grouped_bytes, "vhdl-2019-grouped-hir.bin",
        coverage_checkpoint->semantics, grouped_diagnostics);
    assert(restored_grouped
        && restored_grouped->expressions().front().associations.back()
                .record_element
            == std::optional<std::uint32_t> { 1U });
    auto ungrouped_hir = grouped_hir;
    ungrouped_hir.mutable_expressions().front().marker
        = support::ExpressionMarker::none;
    diagnostic::Engine ungrouped_diagnostics;
    assert(!app::serialize_vhdl_hir_state(
        ungrouped_hir, coverage_checkpoint->semantics,
        ungrouped_diagnostics));

    auto vhdl_2019_runtime_state = coverage_checkpoint->design.state();
    assert(!vhdl_2019_runtime_state.signal_info.empty());
    elaboration::VhdlModeViewBinding runtime_view;
    runtime_view.formal = "bus";
    runtime_view.view = "bus_view";
    runtime_view.kind = frontend::VhdlModeViewIndicationKind::record;
    runtime_view.elements.push_back({
        "request", "request", frontend::PortDirection::Input, { },
        runtime::simir::SignalId { 0U }, 0U, 1U });
    vhdl_2019_runtime_state.signal_info.front()
        .vhdl_mode_view_bindings.push_back(std::move(runtime_view));
    runtime::simir::Process scheduling_provenance;
    scheduling_provenance.id = static_cast<runtime::simir::ProcessId>(
        vhdl_2019_runtime_state.processes.size());
    scheduling_provenance.name = "scheduling_provenance";
    scheduling_provenance.language_standard = "1800-2017";
    scheduling_provenance.scheduling_domain
        = runtime::simir::ProcessSchedulingDomain::systemverilog;
    scheduling_provenance.static_sensitivity = {
        { 0U, runtime::simir::EdgeKind::any, 0U, 1U }
    };
    scheduling_provenance.register_count = 1U;
    scheduling_provenance.register_value_kinds = {
        vhdl_2019_runtime_state.signals.front().value_kind
    };
    scheduling_provenance.operations.emplace_back(
        runtime::simir::LoadConstant {
            0U, vhdl_2019_runtime_state.signals.front().initial_value
        });
    scheduling_provenance.operations.emplace_back(
        runtime::simir::WriteUpdate {
            runtime::simir::SignalRef::direct(0U), 0U,
            runtime::simir::SignalUpdateDomain::systemverilog_nba,
        });
    scheduling_provenance.operations.emplace_back(
        runtime::simir::Halt { });
    scheduling_provenance.driver_regions.push_back({
        0U, 0U,
        static_cast<std::uint32_t>(
            vhdl_2019_runtime_state.signals.front().initial_value.width()),
        true,
    });
    vhdl_2019_runtime_state.processes.push_back(
        std::move(scheduling_provenance));
    const auto vhdl_2019_runtime_design
        = elaboration::ElaboratedDesign::from_state(
            std::move(vhdl_2019_runtime_state));
    assert(vhdl_2019_runtime_design);
    diagnostic::Engine vhdl_2019_runtime_diagnostics;
    const auto vhdl_2019_runtime_bytes = app::serialize_runtime_state(
        *vhdl_2019_runtime_design, vhdl_2019_runtime_diagnostics);
    assert(
        vhdl_2019_runtime_bytes
        && !vhdl_2019_runtime_diagnostics.has_error());
    elaboration::ElaboratedDesignState codec_fixture;
    codec_fixture.top = "fixture";
    codec_fixture.roots = { "fixture" };
    const auto codec_fixture_design
        = elaboration::ElaboratedDesign::from_state(
            std::move(codec_fixture));
    assert(codec_fixture_design);
    std::ostringstream codec_fixture_output(std::ios::binary);
    diagnostic::Engine codec_fixture_diagnostics;
    assert(app::serialize_runtime_state(
        codec_fixture_design->state(), codec_fixture_output,
        codec_fixture_diagnostics));
    assert(!codec_fixture_diagnostics.has_error());
    const auto codec_fixture_bytes = codec_fixture_output.str();
    diagnostic::Engine codec_fixture_decode_diagnostics;
    const auto codec_fixture_restored = app::deserialize_runtime_state(
        codec_fixture_bytes, "codec-fixture", codec_fixture_decode_diagnostics);
    assert(codec_fixture_restored && !codec_fixture_decode_diagnostics.has_error());
    assert(codec_fixture_restored->top() == "fixture"
        && codec_fixture_restored->roots()
            == std::vector<std::string> { "fixture" });
    std::ostringstream repeated_codec_fixture_output(std::ios::binary);
    diagnostic::Engine repeated_codec_fixture_diagnostics;
    assert(app::serialize_runtime_state(
        codec_fixture_restored->state(), repeated_codec_fixture_output,
        repeated_codec_fixture_diagnostics));
    assert(!repeated_codec_fixture_diagnostics.has_error());
    assert(repeated_codec_fixture_output.str() == codec_fixture_bytes);
    for (std::size_t length = 0U; length < 20U; ++length) {
        diagnostic::Engine prefix_diagnostics;
        assert(!app::deserialize_runtime_state(
            std::string_view { codec_fixture_bytes }.substr(0U, length),
            "truncated-codec-fixture", prefix_diagnostics));
        assert(prefix_diagnostics.has_error());
    }
    for (const auto schema : std::array {
             48U,
             64U,
             app::kRuntimeStateSchema - 1U,
             app::kRuntimeStateSchema + 1U }) {
        auto incompatible_runtime = *vhdl_2019_runtime_bytes;
        incompatible_runtime[8] = static_cast<char>(schema);
        diagnostic::Engine incompatible_runtime_diagnostics;
        assert(!app::deserialize_runtime_state(
            incompatible_runtime,
            schema < app::kRuntimeStateSchema
                ? "stale-runtime.bin"
                : "future-runtime.bin",
            incompatible_runtime_diagnostics));
        assert(std::ranges::any_of(
            incompatible_runtime_diagnostics.diagnostics(),
            [schema](const auto& diagnostic) {
                return diagnostic.code == "FSIM-ART-0013"
                    && diagnostic.message.find(
                           "schema " + std::to_string(schema))
                        != std::string::npos
                    && diagnostic.message.find(
                           "schema "
                           + std::to_string(app::kRuntimeStateSchema))
                        != std::string::npos;
            }));
    }
    auto restored_vhdl_2019_runtime = app::deserialize_runtime_state(
        *vhdl_2019_runtime_bytes, "vhdl-2019-runtime.bin",
        vhdl_2019_runtime_diagnostics);
    assert(
        restored_vhdl_2019_runtime
        && !vhdl_2019_runtime_diagnostics.has_error()
        && restored_vhdl_2019_runtime->signals().front()
                .vhdl_mode_view_bindings.size()
            == 1U
        && restored_vhdl_2019_runtime->signals().front()
                .vhdl_mode_view_bindings.front().elements.front().direction
            == frontend::PortDirection::Input
        && restored_vhdl_2019_runtime->signals().front()
                .vhdl_mode_view_bindings.front().elements.front().signal
            == 0U
        && restored_vhdl_2019_runtime->signals().front()
                .vhdl_mode_view_bindings.front().elements.front().lsb_offset
            == 0U
        && restored_vhdl_2019_runtime->signals().front()
                .vhdl_mode_view_bindings.front().elements.front().width
            == 1U
        && restored_vhdl_2019_runtime->processes().back()
                .scheduling_domain
            == runtime::simir::ProcessSchedulingDomain::systemverilog
        && runtime::simir::operation_get_if<runtime::simir::WriteUpdate>(
               &restored_vhdl_2019_runtime->processes().back().operations[1])
                ->domain
            == runtime::simir::SignalUpdateDomain::systemverilog_nba);
    const auto& restored_sensitivity = restored_vhdl_2019_runtime
        ->processes().back().static_sensitivity;
    assert(restored_sensitivity.size() == 1U
        && restored_sensitivity.front().signal == 0U
        && restored_sensitivity.front().edge == runtime::simir::EdgeKind::any
        && restored_sensitivity.front().offset == 0U
        && restored_sensitivity.front().width == 1U);
    auto invalid_sensitivity_state = restored_vhdl_2019_runtime->state();
    invalid_sensitivity_state.processes.back().static_sensitivity.front().offset
        = std::numeric_limits<std::uint32_t>::max();
    assert(!elaboration::ElaboratedDesign::from_state(
        std::move(invalid_sensitivity_state)));
    auto invalid_vhdl_2019_endpoint_state
        = restored_vhdl_2019_runtime->state();
    invalid_vhdl_2019_endpoint_state.signal_info.front()
        .vhdl_mode_view_bindings.front().elements.front().width = 0U;
    assert(!elaboration::ElaboratedDesign::from_state(
        std::move(invalid_vhdl_2019_endpoint_state)));
    auto invalid_vhdl_2019_runtime_state
        = restored_vhdl_2019_runtime->state();
    invalid_vhdl_2019_runtime_state.signal_info.front()
        .vhdl_mode_view_bindings.front().kind
        = static_cast<frontend::VhdlModeViewIndicationKind>(255);
    const auto invalid_vhdl_2019_runtime_design
        = elaboration::ElaboratedDesign::from_state(
            std::move(invalid_vhdl_2019_runtime_state));
    assert(invalid_vhdl_2019_runtime_design);
    diagnostic::Engine invalid_vhdl_2019_runtime_diagnostics;
    assert(!app::serialize_runtime_state(
        *invalid_vhdl_2019_runtime_design,
        invalid_vhdl_2019_runtime_diagnostics));

    auto invalid_scheduling_domain_state
        = restored_vhdl_2019_runtime->state();
    auto* invalid_scheduling_update
        = runtime::simir::operation_get_if<runtime::simir::WriteUpdate>(
            &invalid_scheduling_domain_state.processes.back()
                 .operations[1]);
    assert(invalid_scheduling_update != nullptr);
    invalid_scheduling_update->domain
        = static_cast<runtime::simir::SignalUpdateDomain>(255U);
    const auto invalid_scheduling_domain_design
        = elaboration::ElaboratedDesign::from_state(
            std::move(invalid_scheduling_domain_state));
    assert(invalid_scheduling_domain_design);
    diagnostic::Engine invalid_scheduling_domain_diagnostics;
    assert(!app::serialize_runtime_state(
        *invalid_scheduling_domain_design,
        invalid_scheduling_domain_diagnostics));

    auto future_vhdl_hir = *vhdl_hir_bytes;
    future_vhdl_hir[8] = static_cast<char>(app::kVhdlHirStateSchema + 1U);
    diagnostic::Engine future_vhdl_hir_diagnostics;
    assert(!app::deserialize_vhdl_hir_state(
        future_vhdl_hir, "future-vhdl-hir.bin",
        coverage_checkpoint->semantics, future_vhdl_hir_diagnostics));
    auto previous_vhdl_hir = *vhdl_hir_bytes;
    previous_vhdl_hir[8] = static_cast<char>(app::kVhdlHirStateSchema - 1U);
    diagnostic::Engine previous_vhdl_hir_diagnostics;
    assert(!app::deserialize_vhdl_hir_state(
        previous_vhdl_hir, "previous-vhdl-hir.bin",
        coverage_checkpoint->semantics, previous_vhdl_hir_diagnostics));
    assert(std::ranges::any_of(
        previous_vhdl_hir_diagnostics.diagnostics(), [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0013"
                && diagnostic.message.find("schema "
                    + std::to_string(app::kVhdlHirStateSchema - 1U)) != std::string::npos
                && diagnostic.message.find("schema "
                    + std::to_string(app::kVhdlHirStateSchema)) != std::string::npos
                && diagnostic.message.find("regenerate") != std::string::npos;
        }));
    auto v2_vhdl_hir = *vhdl_hir_bytes;
    v2_vhdl_hir[8] = static_cast<char>(1U);
    diagnostic::Engine v2_vhdl_hir_diagnostics;
    assert(!app::deserialize_vhdl_hir_state(
        v2_vhdl_hir, "v2-vhdl-hir.bin", coverage_checkpoint->semantics,
        v2_vhdl_hir_diagnostics));
    diagnostic::Engine truncated_vhdl_hir_diagnostics;
    assert(!app::deserialize_vhdl_hir_state(
        vhdl_hir_bytes->substr(0, vhdl_hir_bytes->size() - 1U),
        "truncated-vhdl-hir.bin", coverage_checkpoint->semantics,
        truncated_vhdl_hir_diagnostics));
    auto invalid_vhdl_hir = *restored_vhdl_hir;
    invalid_vhdl_hir.mutable_units().front().id = semantic::UnitId::from_index(
        static_cast<std::uint32_t>(
            coverage_checkpoint->semantics.units().size()));
    diagnostic::Engine invalid_vhdl_hir_diagnostics;
    assert(!app::serialize_vhdl_hir_state(
        invalid_vhdl_hir, coverage_checkpoint->semantics,
        invalid_vhdl_hir_diagnostics));
    assert(coverage_checkpoint->systemverilog_uvm_checkpoint);
    const auto& uvm_checkpoint = *coverage_checkpoint->systemverilog_uvm_checkpoint;
    assert(
        uvm_checkpoint.schema
            == runtime::systemverilog_uvm_checkpoint_schema
        && uvm_checkpoint.foreign_abi == FSIM_UVM_FOREIGN_ABI_VERSION
        && uvm_checkpoint.provenance.roots
            == std::vector<std::string>(
                { "main", "observer", "scalar", "container", "virtual" })
        && uvm_checkpoint.records.size()
            == runtime::kSystemVerilogUvmStandardPhaseCount
        && uvm_checkpoint.external_state.phase_processes == 0
        && uvm_checkpoint.external_state.callbacks == 0);
    diagnostic::Engine uvm_codec_diagnostics;
    const auto uvm_bytes = app::serialize_systemverilog_uvm_state(
        uvm_checkpoint, uvm_codec_diagnostics);
    assert(uvm_bytes && !uvm_codec_diagnostics.has_error());
    const auto restored_uvm = app::deserialize_systemverilog_uvm_state(
        *uvm_bytes, "sv-uvm.bin", uvm_codec_diagnostics);
    assert(restored_uvm == uvm_checkpoint);
    const auto repeated_uvm_bytes = app::serialize_systemverilog_uvm_state(
        *restored_uvm, uvm_codec_diagnostics);
    assert(repeated_uvm_bytes == uvm_bytes);
    auto future_uvm = *uvm_bytes;
    future_uvm[8] = static_cast<char>(app::kSystemVerilogUvmStateSchema + 1U);
    diagnostic::Engine future_uvm_diagnostics;
    assert(!app::deserialize_systemverilog_uvm_state(
        future_uvm, "future-sv-uvm.bin", future_uvm_diagnostics));
    assert(std::ranges::any_of(
        future_uvm_diagnostics.diagnostics(), [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0013"
                && diagnostic.message
                == "unsupported design state FSIMUVM1 identity: found "
                   "schema 5; required schema 4; regenerate .fsimdesign "
                   "with this fsim build";
        }));
    auto v2_uvm = *uvm_bytes;
    v2_uvm[8] = static_cast<char>(2U);
    diagnostic::Engine v2_uvm_diagnostics;
    assert(!app::deserialize_systemverilog_uvm_state(
        v2_uvm, "v2-sv-uvm.bin", v2_uvm_diagnostics));
    const auto truncated_uvm = uvm_bytes->substr(0, uvm_bytes->size() - 1U);
    diagnostic::Engine truncated_uvm_diagnostics;
    assert(!app::deserialize_systemverilog_uvm_state(
        truncated_uvm, "truncated-sv-uvm.bin", truncated_uvm_diagnostics));
    {
        // FSIMSVCS keeps an HIR type reference's typedef marker, and a payload
        // of another schema is refused with the regenerate error.
        semantic::sv::ClassSpecialization specialization;
        specialization.declaration_identity = "work::p::C";
        specialization.name = "C";
        specialization.specialization_identity = "work::p::C#(W=6)";
        auto& property = specialization.properties.emplace_back();
        property.name = "v";
        property.type.class_identity = "work::p::C";
        property.type.through_typedef = true;
        diagnostic::Engine classes_diagnostics;
        const std::vector<semantic::sv::ClassSpecialization> classes { specialization };
        const auto classes_bytes = app::serialize_systemverilog_class_specializations(
            classes, classes_diagnostics);
        assert(classes_bytes && !classes_diagnostics.has_error());
        const auto restored_classes = app::deserialize_systemverilog_class_specializations(
            *classes_bytes, "sv-classes.bin", classes_diagnostics);
        assert(restored_classes && restored_classes->size() == 1U
            && restored_classes->front().properties.size() == 1U
            && restored_classes->front().properties.front().type.through_typedef
            && restored_classes->front().properties.front().type == property.type);
        for (const auto schema : { app::kSystemVerilogClassSpecializationStateSchema - 1U,
                 app::kSystemVerilogClassSpecializationStateSchema + 1U }) {
            auto other_classes = *classes_bytes;
            other_classes[8] = static_cast<char>(schema);
            diagnostic::Engine other_classes_diagnostics;
            assert(!app::deserialize_systemverilog_class_specializations(
                other_classes, "other-sv-classes.bin", other_classes_diagnostics));
            assert(std::ranges::any_of(
                other_classes_diagnostics.diagnostics(), [schema](const auto& diagnostic) {
                    return diagnostic.code == "FSIM-ART-0013"
                        && diagnostic.message
                        == "unsupported design state FSIMSVCS identity: found schema "
                            + std::to_string(schema) + "; required schema "
                            + std::to_string(app::kSystemVerilogClassSpecializationStateSchema)
                            + "; regenerate .fsimdesign with this fsim build";
                }));
        }
    }
    auto nonportable_uvm = uvm_checkpoint;
    nonportable_uvm.records.front().kind = FSIM_UVM_FOREIGN_PHASE_PROCESS;
    diagnostic::Engine nonportable_uvm_diagnostics;
    assert(!app::serialize_systemverilog_uvm_state(
        nonportable_uvm, nonportable_uvm_diagnostics));
    assert(std::ranges::any_of(
        nonportable_uvm_diagnostics.diagnostics(), [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-UVM-STATE-001";
        }));
    const auto corrupt_uvm_design = directory / "artifact-corrupt-uvm.fsimdesign";
    std::filesystem::copy_file(active_design, corrupt_uvm_design);
    fsim::test::append_container_payload(corrupt_uvm_design, "state/sv-uvm.bin", std::string(1U, '\0'));
    diagnostic::Engine corrupt_uvm_diagnostics;
    assert(!app::load_design_artifact(
        corrupt_uvm_design, corrupt_uvm_diagnostics));
    assert(corrupt_uvm_diagnostics.has_error());
    std::filesystem::remove_all(corrupt_uvm_design);
    const auto corrupt_compiled_hir_design
        = directory / "artifact-corrupt-compiled-hir.fsimdesign";
    std::filesystem::copy_file(active_design, corrupt_compiled_hir_design);
    fsim::test::append_container_payload(corrupt_compiled_hir_design, "state/compiled-design.fsimhir", std::string(1U, '\0'));
    diagnostic::Engine corrupt_compiled_hir_diagnostics;
    assert(!app::load_design_artifact(
        corrupt_compiled_hir_design, corrupt_compiled_hir_diagnostics));
    assert(corrupt_compiled_hir_diagnostics.has_error());
    std::filesystem::remove_all(corrupt_compiled_hir_design);
    assert(std::filesystem::remove(vhdl_source));
    auto coverage_state = coverage_checkpoint->systemverilog_coverage;
    assert(coverage_state.declarations.size() == 1);
    assert(coverage_state.instances.size() == 1);
    assert(coverage_state.reports.size() == 1);
    auto& coverage_instance = coverage_state.instances.front();
    semantic::sv::CoverageBinHit hit;
    hit.coverage_declaration_index = 0;
    hit.bin_declaration_index = 0;
    hit.identity = "runtime-hit";
    hit.hit_count = 3;
    hit.at_least = 1;
    hit.covered = true;
    coverage_instance.bin_hits.push_back(hit);
    frontend::SystemVerilogCoverageCallbackEvent callback;
    callback.sequence = 9;
    callback.kind = frontend::SystemVerilogCoverageCallbackKind::Hit;
    callback.runtime_identity = coverage_instance.runtime_identity;
    callback.bin_identity = hit.identity;
    coverage_state.callback_events.push_back(callback);
    coverage_state.reports.clear();
    diagnostic::Engine coverage_codec_diagnostics;
    const auto coverage_bytes = app::serialize_systemverilog_coverage_state(
        coverage_state, coverage_checkpoint->systemverilog_hir,
        coverage_checkpoint->semantics, coverage_codec_diagnostics);
    assert(coverage_bytes && !coverage_codec_diagnostics.has_error());
    auto restored_coverage = app::deserialize_systemverilog_coverage_state(
        *coverage_bytes, "coverage-state.bin",
        coverage_checkpoint->systemverilog_hir,
        coverage_checkpoint->semantics, coverage_codec_diagnostics);
    assert(restored_coverage && !coverage_codec_diagnostics.has_error());
    assert(restored_coverage->declarations.front().canonical_identity
        == coverage_state.declarations.front().canonical_identity);
    assert(restored_coverage->instances.front().bin_hits.back().hit_count
        == 3);
    assert(restored_coverage->callback_events.front().runtime_identity
        == coverage_instance.runtime_identity);
    assert(!restored_coverage->reports.empty());
    const auto restored_bytes = app::serialize_systemverilog_coverage_state(
        *restored_coverage, coverage_checkpoint->systemverilog_hir,
        coverage_checkpoint->semantics, coverage_codec_diagnostics);
    assert(restored_bytes == coverage_bytes);
    auto mismatched_coverage = coverage_state;
    mismatched_coverage.instances.front().owner_identity += "-mismatch";
    diagnostic::Engine mismatched_coverage_diagnostics;
    assert(!app::serialize_systemverilog_coverage_state(
        mismatched_coverage, coverage_checkpoint->systemverilog_hir,
        coverage_checkpoint->semantics, mismatched_coverage_diagnostics));
    assert(std::ranges::any_of(
        mismatched_coverage_diagnostics.diagnostics(),
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0013"
                && diagnostic.message.find(
                       "different instance model")
                    != std::string::npos;
        }));
    auto future_coverage = *coverage_bytes;
    future_coverage[8]
        = static_cast<char>(app::kSystemVerilogCoverageStateSchema + 1U);
    diagnostic::Engine future_coverage_diagnostics;
    assert(!app::deserialize_systemverilog_coverage_state(
        future_coverage, "future-coverage-state.bin",
        coverage_checkpoint->systemverilog_hir,
        coverage_checkpoint->semantics,
        future_coverage_diagnostics));
    auto v2_coverage = *coverage_bytes;
    v2_coverage[8] = static_cast<char>(4U);
    diagnostic::Engine v2_coverage_diagnostics;
    assert(!app::deserialize_systemverilog_coverage_state(
        v2_coverage, "v2-coverage-state.bin",
        coverage_checkpoint->systemverilog_hir,
        coverage_checkpoint->semantics, v2_coverage_diagnostics));
    diagnostic::Engine truncated_coverage_diagnostics;
    assert(!app::deserialize_systemverilog_coverage_state(
        coverage_bytes->substr(0, coverage_bytes->size() - 1U),
        "truncated-coverage-state.bin",
        coverage_checkpoint->systemverilog_hir,
        coverage_checkpoint->semantics, truncated_coverage_diagnostics));

    const auto missing_design = directory / "artifact-missing.fsimdesign";
    const auto missing_design_text = support::path_to_utf8(missing_design);
    const std::vector<const char*> missing_elaborate {
        "fsim", "elaborate", "--object", sv_object_text.c_str(), "--top",
        "missing=sv:work.absent", "--output", missing_design_text.c_str()
    };
    output.str({ });
    error.str({ });
    assert(run_fixture_command(
               static_cast<int>(missing_elaborate.size()), missing_elaborate.data(),
               services, output, error)
        != 0);
    assert(error.str().find("absent") != std::string::npos);
    assert(!std::filesystem::exists(missing_design));

    const auto ambiguous_design = directory / "artifact-ambiguous.fsimdesign";
    const auto ambiguous_design_text = support::path_to_utf8(ambiguous_design);
    const std::vector<const char*> ambiguous_elaborate {
        "fsim", "elaborate", "--object", vhdl_object_text.c_str(),
        "--object", sv_object_text.c_str(), "--top",
        "collision=phase_watch", "--output", ambiguous_design_text.c_str()
    };
    output.str({ });
    error.str({ });
    assert(run_fixture_command(
               static_cast<int>(ambiguous_elaborate.size()),
               ambiguous_elaborate.data(), services, output, error)
        != 0);
    assert(error.str().find("ambiguous") != std::string::npos);
    assert(!std::filesystem::exists(ambiguous_design));
    std::filesystem::rename(
        vhdl_2019_object,
        directory / "artifact-vhdl-2019.fsimobj.producer-hidden");
    assert(!std::filesystem::exists(vhdl_2019_object));

    std::vector<runtime::SystemVerilogUvmCheckpointArtifact>
        replay_checkpoints;
    const auto run_engine = [&](const app::SimulationEngine engine) {
        diagnostic::Engine diagnostics;
        auto built = app::load_design_artifact(active_design, diagnostics);
        assert(built && !diagnostics.has_error());
        assert(built->design.roots()
            == std::vector<std::string>(
                { "main", "observer", "scalar", "container", "virtual" }));
        const auto template_left_input
            = built->design.find_signal("main.template_left_value");
        const auto template_right_input
            = built->design.find_signal("main.template_right_value");
        const auto template_left_output
            = built->design.find_signal("main.template_left_result");
        const auto template_right_output
            = built->design.find_signal("main.template_right_result");
        assert(template_left_input && template_right_input
            && template_left_output && template_right_output);
        assert(*template_left_input != *template_right_input
            && *template_left_output != *template_right_output);
        constexpr auto systemverilog_domain
            = runtime::simir::ProcessSchedulingDomain::systemverilog;
        const auto process_has_range_binding = [&](const auto input,
                                                   const auto output,
                                                   const std::uint32_t offset) {
            return std::ranges::any_of(
                built->design.processes(), [&](const auto& process) {
                    bool reads_input { };
                    bool writes_output { };
                    bool sensitive_to_input { };
                    bool drives_output { };
                    for (std::size_t index = 0;
                         index < process.operations.size(); ++index) {
                        const auto operation
                            = process.operations.expanded(index);
                        if (const auto* read
                            = runtime::simir::operation_get_if<
                                runtime::simir::ReadSignal>(&operation)) {
                            reads_input
                                = reads_input || read->signal.id() == input;
                        }
                        if (const auto* write
                            = runtime::simir::operation_get_if<
                                runtime::simir::WriteUpdate>(&operation)) {
                            writes_output
                                = writes_output || write->signal.id() == output;
                        }
                        if (const auto* write
                            = runtime::simir::operation_get_if<
                                runtime::simir::WriteUpdateSlice>(
                                &operation)) {
                            writes_output
                                = writes_output || write->signal.id() == output;
                        }
                    }
                    for (const auto& sensitivity
                        : process.static_sensitivity) {
                        sensitive_to_input = sensitive_to_input
                            || (sensitivity.signal == input
                                && sensitivity.offset == offset
                                && sensitivity.width == 1U);
                    }
                    for (const auto& driver : process.driver_regions) {
                        drives_output = drives_output
                            || (driver.signal == output && !driver.whole
                                && driver.offset == offset
                                && driver.width == 1U);
                    }
                    return process.scheduling_domain == systemverilog_domain
                        && reads_input && writes_output
                        && sensitive_to_input && drives_output;
                });
        };
        for (std::uint32_t offset = 0U; offset < 8U; ++offset) {
            assert(process_has_range_binding(
                *template_left_input, *template_left_output, offset));
            assert(process_has_range_binding(
                *template_right_input, *template_right_output, offset));
        }
        assert(built->semantics.source_files().size() >= 2);
        // The phase_child fixture is instantiated for child and both
        // template-replay instances; each keeps its own specify metadata.
        assert(built->design.verilog_specify_paths().size() == 3U);
        assert(built->design.verilog_timing_checks().size() == 3U);
        const auto distribution_process = std::ranges::find_if(
            built->design.processes(), [](const auto& process) {
                return std::ranges::any_of(
                    process.operations, [](const auto& operation) {
                        const auto* distribution =
                            runtime::simir::operation_get_if<
                                runtime::simir::RandomDistribution>(
                                &operation);
                        return distribution != nullptr
                            && distribution->source.path.ends_with(
                                "artifact_phase.sv")
                            && distribution->source.line > 0U
                            && distribution->source.column > 0U;
                    });
            });
        assert(distribution_process != built->design.processes().end());
        assert(built->systemverilog_coverage.declarations.size() == 1);
        assert(built->systemverilog_coverage.instances.size() == 1);
        assert(built->systemverilog_coverage.reports.size() == 1);
        assert(built->vhdl_unit_provenance.size()
            == design_metadata->vhdl_unit_provenance.size());
        for (std::size_t index = 0;
            index < built->vhdl_unit_provenance.size(); ++index) {
            const auto& actual = built->vhdl_unit_provenance[index];
            const auto& expected =
                design_metadata->vhdl_unit_provenance[index];
            assert(actual.unit.value() == expected.unit);
            assert(actual.standard == expected.standard);
            assert(actual.predefined_environment
                == expected.predefined_environment);
            assert(actual.compatibility_profile
                == expected.compatibility_profile);
            assert(actual.package_dependencies
                == expected.package_dependencies);
        }
        assert(std::ranges::any_of(
            built->vhdl_hir.get().units(), [](const auto& unit) {
                return std::ranges::any_of(
                    unit.psl_directives, [](const auto& directive) {
                        return directive.label == "artifact_clock";
                    });
            }));
        for (const auto& file : built->semantics.source_files()) {
            assert(!std::filesystem::path(file.physical_name).is_absolute());
        }
        auto nonportable_records = built->semantics.records();
        assert(!nonportable_records.source_files.empty());
        // Rooted but on no drive or share: an unrelocated producer path on
        // every platform (a Windows drive or share path names a source
        // with no relative path).
        const std::string nonportable_source_path {
            "/producer/producer-source.sv" };
        nonportable_records.source_files.front().physical_name
            = nonportable_source_path;
        auto nonportable_semantics = semantic::Model::from_records(
            std::move(nonportable_records));
        assert(nonportable_semantics);
        diagnostic::Engine nonportable_diagnostics;
        assert(!app::serialize_semantic_state(
            *nonportable_semantics, nonportable_diagnostics));
        assert(nonportable_diagnostics.diagnostics().size() == 1U);
        assert(nonportable_diagnostics.diagnostics().front().code
            == "FSIM-ART-0013");
        assert(nonportable_diagnostics.diagnostics().front().message
            == "semantic state contains a producer-absolute source path: "
                + nonportable_source_path);
        semantic::CompiledDesign nonportable_compiled_design {
            *nonportable_semantics,
            built->systemverilog_hir,
            built->vhdl_hir.get() };
        assert(nonportable_compiled_design.valid());
        diagnostic::Engine nonportable_bundle_diagnostics;
        assert(!app::serialize_compiled_hir_bundle(
            nonportable_compiled_design, nonportable_bundle_diagnostics));
        assert(nonportable_bundle_diagnostics.diagnostics().size() == 1U);
        assert(nonportable_bundle_diagnostics.diagnostics().front().code
            == nonportable_diagnostics.diagnostics().front().code);
        assert(nonportable_bundle_diagnostics.diagnostics().front().message
            == nonportable_diagnostics.diagnostics().front().message);
        const auto verilog_provenance =
            app::verilog_scope_provenance(*built);
        assert(!verilog_provenance.empty());
        assert(std::ranges::all_of(
            verilog_provenance, [](const auto& provenance) {
                return provenance.language
                        == semantic::Language::system_verilog
                    && provenance.standard == "systemverilog-2009"
                    && provenance.compatibility_profile
                        == "implicit-net,sizing"
                    && !std::filesystem::path(provenance.source_path)
                            .is_absolute();
            }));
        built->cache_path = directory / "artifact-phase-cache";
        std::filesystem::create_directories(built->cache_path);
        app::Simulation simulation { std::move(*built), 1000, engine };
        const auto verilog_comments =
            simulation.verilog_provenance_comments();
        assert(verilog_comments.size() == verilog_provenance.size());
        assert(std::ranges::all_of(
            verilog_comments, [](const auto& comment) {
                return comment.find("standard=systemverilog-2009")
                        != std::string::npos
                    && comment.find("profile=implicit-net,sizing")
                        != std::string::npos;
            }));
        assert(simulation.vhdl_unit_provenance().size()
            == design_metadata->vhdl_unit_provenance.size());
        const auto provenance_comments =
            simulation.vhdl_provenance_comments();
        assert(std::ranges::any_of(
            provenance_comments, [](const auto& comment) {
                return comment.find("standard=2019") != std::string::npos
                    && comment.find(
                           "environment=ieee-1076-standard:2019:fsim-v3")
                        != std::string::npos
                    && comment.find(
                           "profile=fsim-synopsys-ieee-compat-v2")
                        != std::string::npos
                    && comment.find("package=ieee.std_logic_unsigned@")
                        != std::string::npos;
            }));
        const auto counter = simulation.find_signal("main.counter_q");
        const auto watch = simulation.find_signal("observer.watched");
        const auto stable_probe = simulation.find_signal("main.counter.stable_probe");
        const auto vital_probe = simulation.find_signal("main.counter.vital_probe");
        const auto scalar_checks = simulation.find_signal("scalar.checks");
        const auto scalar_real = simulation.find_signal("scalar.r");
        const auto scalar_short = simulation.find_signal("scalar.s");
        const auto scalar_realtime = simulation.find_signal("scalar.rt");
        const auto scalar_time = simulation.find_signal("scalar.ticks");
        const auto scalar_handle = simulation.find_signal("scalar.handle");
        const auto scalar_wide = simulation.find_signal("scalar.wide_value");
        const auto distribution_seed =
            simulation.find_signal("scalar.distribution_seed");
        const auto distribution_value =
            simulation.find_signal("scalar.distribution_value");
        const auto container_observed =
            simulation.find_signal("container.observed");
        const auto virtual_selected = simulation.find_signal("virtual.selected");
        const auto forwarded_selected = simulation.find_signal("virtual.leaf.selected");
        const auto clocking_sample = simulation.find_signal("virtual.leaf.bus.cb.data");
        assert(counter && watch && stable_probe && vital_probe && scalar_checks
            && scalar_real && scalar_short && scalar_realtime && scalar_time
            && scalar_handle && scalar_wide && distribution_seed
            && distribution_value && container_observed
            && virtual_selected
            && forwarded_selected && clocking_sample);
        std::size_t callbacks { };
        simulation.set_signal_change_hook(
            [&](runtime::simir::SignalId, const runtime::PackedLogic4&,
                runtime::SimulationTick, std::uint64_t) { ++callbacks; });
        const auto result = simulation.run();
        assert(result.status == runtime::RunStatus::stopped);
        assert(result.time == 6);
        const auto template_left_result
            = simulation.find_signal("main.template_left_result");
        const auto template_right_result
            = simulation.find_signal("main.template_right_result");
        assert(template_left_result && template_right_result);
        assert(simulation.read_signal(*template_left_result).to_msb_string()
            == "00011101");
        assert(simulation.read_signal(*template_right_result).to_msb_string()
            == "00111011");
        const auto replay_checkpoint = simulation.capture_uvm_checkpoint();
        assert(
            replay_checkpoint
            && replay_checkpoint.artifact.time == result.time
            && replay_checkpoint.artifact.delta == simulation.delta()
            && !replay_checkpoint.artifact.provenance.content_identity.empty()
            && !replay_checkpoint.artifact.provenance.cache_identity.empty()
            && !replay_checkpoint.artifact.provenance.artifact_identity.empty()
            && replay_checkpoint.artifact.external_state.phase_processes == 0);
        replay_checkpoints.push_back(replay_checkpoint.artifact);
        assert(callbacks != 0);
        assert(simulation.read_signal(*stable_probe).to_msb_string() == "1");
        assert(simulation.read_signal(*vital_probe).to_msb_string() == "1");
        const auto scalar_check_bits =
            simulation.read_signal(*scalar_checks).to_msb_string();
        assert(scalar_check_bits == "111111");
        auto expected_wide = runtime::PackedLogic4 {
            137, runtime::Logic4::zero
        };
        expected_wide.set(136, runtime::Logic4::one);
        expected_wide.set(73, runtime::Logic4::x);
        expected_wide.set(3, runtime::Logic4::one);
        expected_wide.set(1, runtime::Logic4::z);
        assert(simulation.read_signal(*scalar_wide) == expected_wide);
        assert(simulation.read_signal(*container_observed).to_msb_string()
            == "00000000000000000000000000001010");
        assert(simulation.read_scalar_signal(*scalar_real).as_real() == 1.25);
        assert(simulation.read_scalar_signal(*scalar_short).as_shortreal() == -2.5F);
        assert(simulation.read_scalar_signal(*scalar_realtime).as_real() == 3.75);
        assert(simulation.read_scalar_signal(*scalar_time).as_time()
            == UINT64_C(9007199254740993));
        assert(simulation.read_scalar_signal(*scalar_handle).as_chandle() == 0);
        const auto restored_distribution_seed =
            simulation.read_signal(*distribution_seed).low_word();
        const auto restored_distribution_value =
            simulation.read_signal(*distribution_value).low_word();
        assert(
            restored_distribution_seed.bval == 0U
            && restored_distribution_seed.aval != 0x13579bdfU
            && restored_distribution_value.bval == 0U);
        const auto signed_distribution_value = std::bit_cast<std::int32_t>(
            static_cast<std::uint32_t>(restored_distribution_value.aval));
        assert(
            signed_distribution_value >= -10
            && signed_distribution_value <= 10);
        const auto virtual_handle = simulation.read_signal(*virtual_selected).low_word();
        assert(virtual_handle.aval != 0 && virtual_handle.bval == 0);
        assert(simulation.read_signal(*forwarded_selected).low_word()
            == virtual_handle);
        assert(simulation.read_signal(*clocking_sample).to_msb_string()
            == "1010");
        std::ostringstream debugger_output;
        std::ostringstream debugger_error;
        app::DebuggerControl debugger {
            simulation, debugger_output, debugger_error
        };
        debugger.execute({ "show", "main.counter.attribute_source'stable(1)" });
        assert(debugger_error.str().empty());
        assert(debugger_output.str().find("1") != std::string::npos);
        assert(!simulation.vhdl_psl_attempts().empty());
        return std::tuple {
            simulation.read_signal(*counter).to_msb_string(),
            simulation.read_signal(*watch).to_msb_string(),
            simulation.vhdl_psl_attempts(), verilog_comments
        };
    };
    const auto interpreted = run_engine(app::SimulationEngine::interpreter);
    const auto compiled = run_engine(app::SimulationEngine::compiled);
    const auto compiled_warm = run_engine(app::SimulationEngine::compiled);
    const auto debug = run_engine(app::SimulationEngine::debug);
    assert(interpreted == compiled);
    assert(compiled == compiled_warm);
    assert(compiled_warm == debug);
    assert(
        replay_checkpoints.size() == 4
        && replay_checkpoints[0] == replay_checkpoints[1]
        && replay_checkpoints[1] == replay_checkpoints[2]
        && replay_checkpoints[2] == replay_checkpoints[3]);
    assert(std::get<0>(interpreted) == "00000001");
    assert(std::get<1>(interpreted) == "1");

    const auto relocated_design = directory / "relocated.fsimdesign";
    std::filesystem::rename(active_design, relocated_design);
    active_design = relocated_design;
    const auto relocated = run_engine(app::SimulationEngine::interpreter);
    assert(relocated == interpreted);
    assert(replay_checkpoints.back() == replay_checkpoints.front());

    output.str({ });
    error.str({ });
    const auto active_design_text = support::path_to_utf8(active_design);
    const std::vector<const char*> simulate {
        "fsim", "simulate", "--design", active_design_text.c_str(), "--engine",
        "compiled", "--trace", trace_text.c_str(), "--trace-filter",
        "main.*", "--trace-filter", "observer.*", "--trace-filter",
        "scalar.*", "--trace-filter", "virtual.*"
    };
    const auto simulate_result = run_fixture_command(
        static_cast<int>(simulate.size()), simulate.data(), services,
        output, error);
    if (simulate_result != 0) {
        std::cerr << output.str() << error.str();
    }
    assert(simulate_result == 0);
    assert(error.str().empty());
    const auto trace_bytes = [&] {
        std::ifstream input(trace, std::ios::binary);
        return std::string {
            std::istreambuf_iterator<char> { input },
            std::istreambuf_iterator<char> { }
        };
    }();
    assert(trace_bytes.find("main") != std::string::npos);
    assert(trace_bytes.find("observer") != std::string::npos);
    assert(trace_bytes.find("stable_probe") != std::string::npos);
    assert(trace_bytes.find("vital_probe") != std::string::npos);
    assert(trace_bytes.find("scalar") != std::string::npos);
    assert(trace_bytes.find("ticks") != std::string::npos);
    assert(trace_bytes.find("handle") != std::string::npos);
    assert(trace_bytes.find("virtual") != std::string::npos);
    assert(trace_bytes.find("selected") != std::string::npos);
    assert(
        trace_bytes.find("attribute_source'stable(1)")
        != std::string::npos);
    assert(trace_bytes.find("$comment fsim-vhdl-scope path=")
        != std::string::npos);
    assert(trace_bytes.find("standard=2019") != std::string::npos);
    assert(trace_bytes.find(
               "environment=ieee-1076-standard:2019:fsim-v3")
        != std::string::npos);
    assert(trace_bytes.find(
               "profile=fsim-synopsys-ieee-compat-v2")
        != std::string::npos);
    assert(trace_bytes.find("package=ieee.std_logic_unsigned@")
        != std::string::npos);

    const auto systemc_phase_source = directory / "artifact_phase.cpp";
    const auto systemc_phase_object = directory / "artifact-systemc.fsimobj";
    {
        std::ofstream systemc_output(systemc_phase_source);
        systemc_output << "SC_MODULE(ArtifactPhase) {};\n";
    }
    const auto systemc_source_text = support::path_to_utf8(systemc_phase_source);
    const std::vector<const char*> systemc_compile {
        "fsim", "compile", "--lang", "systemc", "--standard", "2023",
        "--library", "work",
        systemc_source_text.c_str()
    };
    output.str({ });
    error.str({ });
    assert(cli::run(
               static_cast<int>(systemc_compile.size()), systemc_compile.data(),
               services, output, error)
        != 0);
    assert(error.str().find("systemc compile") != std::string::npos);
    assert(!std::filesystem::exists(systemc_phase_object));

    project::Config api_compile_config;
    api_compile_config.base_directory = directory;
    api_compile_config.project.name = "artifact-api-compile";
    project::SourceSet api_sources;
    api_sources.language = project::Language::system_verilog;
    api_sources.standard = "2017";
    api_sources.library = "work";
    api_sources.compilation_unit = "source-set";
    api_sources.file_patterns = { sv_source };
    api_sources.files = { sv_source };
    api_compile_config.source_sets.push_back(std::move(api_sources));
    const auto api_object = directory / "artifact-api.fsimobj";
    diagnostic::Engine api_compile_diagnostics;
    assert(app::compile_artifact(
        api_compile_config, api_object, api_compile_diagnostics));
    assert(!api_compile_diagnostics.has_error());

    project::Config api_elaborate_config;
    api_elaborate_config.base_directory = directory;
    api_elaborate_config.project.name = "artifact-api-elaborate";
    api_elaborate_config.project.tops.push_back(
        { "sv:work.phase_watch", "api" });
    api_elaborate_config.project.time_resolution = "1ns";
    api_elaborate_config.build.cache_path = directory / "artifact-api-cache";
    const auto api_design = directory / "artifact-api.fsimdesign";
    const std::array api_objects { api_object };
    diagnostic::Engine api_elaborate_diagnostics;
    assert(app::elaborate_artifact(
        api_elaborate_config, api_objects, api_design,
        api_elaborate_diagnostics));
    assert(!api_elaborate_diagnostics.has_error());
    diagnostic::Engine api_load_diagnostics;
    auto api_loaded = app::load_design_artifact(
        api_design, api_load_diagnostics);
    assert(api_loaded && !api_load_diagnostics.has_error());
    assert(api_loaded->design.roots() == std::vector<std::string> { "api" });
    auto& malformed_scalar_signals = const_cast<std::vector<elaboration::SignalInfo>&>(
        api_loaded->design.signals());
    assert(!malformed_scalar_signals.empty());
    malformed_scalar_signals.front().systemverilog_scalar = static_cast<frontend::SystemVerilogScalarKind>(255);
    diagnostic::Engine malformed_scalar_artifact_diagnostics;
    assert(!app::serialize_runtime_state(
        api_loaded->design, malformed_scalar_artifact_diagnostics));
    assert(std::ranges::any_of(
        malformed_scalar_artifact_diagnostics.diagnostics(),
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0013"
                && diagnostic.message.find("invalid scalar enumeration")
                != std::string::npos;
        }));

    auto scalar_export_config = api_compile_config;
    scalar_export_config.project.name = "scalar-artifact-library";
    scalar_export_config.project.top = "sv:work.scalar_artifact";
    scalar_export_config.project.time_resolution = "1ns";
    scalar_export_config.build.cache_path = directory / "scalar-export-cache";
    scalar_export_config.run.trace_file = directory / "scalar-artifact.fst";
    scalar_export_config.run.trace_format = project::TraceFormat::fst;
    scalar_export_config.run.trace_compression
        = project::TraceCompression::none;
    scalar_export_config.run.trace_filters = { "scalar_artifact.*" };
    scalar_export_config.run.trace_enabled = true;
    auto scalar_library = directory / "scalar-artifact.fsimlib";
    diagnostic::Engine scalar_export_diagnostics;
    assert(app::export_library(
        scalar_export_config, "work", scalar_library,
        scalar_export_diagnostics));
    assert(!scalar_export_diagnostics.has_error());
    auto scalar_o0_export_config = scalar_export_config;
    scalar_o0_export_config.build.optimization = project::Optimization::o0;
    scalar_o0_export_config.build.cache_path
        = directory / "scalar-export-o0-cache";
    const auto scalar_o0_library
        = directory / "scalar-artifact-o0.fsimlib";
    diagnostic::Engine scalar_o0_export_diagnostics;
    assert(app::export_library(
        scalar_o0_export_config, "work", scalar_o0_library,
        scalar_o0_export_diagnostics));
    assert(!scalar_o0_export_diagnostics.has_error());
    struct ScalarLibraryCapture {
        std::string checks;
        std::string wide;
        std::string wide_shift;
        std::string bit2_copy_value;
        std::string bit2_copy_driver;
        runtime::simir::ProcessId bit2_copy_owner { };
        std::array<std::uint64_t, 5> payloads { };
        std::vector<std::tuple<runtime::SimulationTick,
            std::uint64_t, std::string>> bit2_copy_changes;
        std::vector<std::tuple<runtime::simir::ExecutionPointKind,
            runtime::simir::SourceLocation, std::string,
            runtime::simir::InstructionIndex>> bit2_copy_debug_points;
        std::vector<std::string> keys;
        app::NativeCacheStatistics cache;
        std::size_t compiled_processes { };
        std::string coverage_identity;
        std::string coverage_report;
    };
    ScalarLibraryCapture scalar_o2_reference;
    const auto run_scalar_library = [&](
                                        const project::Optimization optimization,
                                        const app::SimulationEngine engine) {
        project::Config mapped;
        mapped.base_directory = directory;
        mapped.project.name = "scalar-artifact-consumer";
        mapped.project.top = "sv:work.scalar_artifact";
        mapped.project.time_resolution = "1ns";
        mapped.build.optimization = optimization;
        mapped.build.cache_path = directory
            / (optimization == project::Optimization::o0
                    ? "scalar-mapped-o0"
                    : "scalar-mapped-o2");
        mapped.library_mappings.push_back({ "work", optimization == project::Optimization::o0 ? scalar_o0_library : scalar_library });
        diagnostic::Engine diagnostics;
        auto built = app::build_project(mapped, diagnostics);
        if (!built)
            diagnostic::print_text(std::cerr, diagnostics);
        assert(built && built->mapped_libraries.size() == 1);
        assert(built->trace_archive
            && built->trace_archive->effective_format
                == project::TraceFormat::fst
            && built->trace_archive->output_intent == "scalar-artifact.fst"
            && built->trace_archive->semantic_identity.find(
                   support::path_to_utf8(directory)) == std::string::npos);
        ScalarLibraryCapture capture;
        capture.keys = built->specialization_cache_keys;
        assert(built->systemverilog_coverage.declarations.size() == 1);
        assert(built->systemverilog_coverage.instances.size() == 1);
        capture.coverage_identity = built->systemverilog_coverage.instances.front().runtime_identity;
        capture.coverage_report = frontend::render_systemverilog_coverage_report(
            built->systemverilog_coverage.reports.front());
        const auto bit2_copy_signal
            = built->design.find_signal("scalar_artifact.bit2_copy_value");
        assert(bit2_copy_signal);
        const auto& design_processes = built->design.processes();
        const auto owner = std::ranges::find_if(
            design_processes, [&](const runtime::simir::Process& process) {
                return process.driver_regions.size() == 1U
                    && process.driver_regions.front().signal
                        == *bit2_copy_signal;
            });
        assert(owner != design_processes.end());
        const auto bit2_copy_owner = owner->id;
        capture.bit2_copy_owner = bit2_copy_owner;
        const auto check_copy_body = [bit2_copy_signal](
                                        const runtime::simir::Process& process) {
            using namespace runtime::simir;
            assert(process.scheduling_domain
                == ProcessSchedulingDomain::systemverilog);
            assert(process.register_count == 2U);
            assert(process.register_value_kinds.size() == 2U);
            assert(process.register_value_kinds[0] == ValueKind::logic4);
            assert(process.register_value_kinds[1] == ValueKind::logic4);
            const auto& operations = process.operations;
            assert(operations.size() == 5U || operations.size() == 6U);
            const auto entry_operation = operations.expanded(0U);
            const auto* const entry
                = operation_get_if<DebugPoint>(&entry_operation);
            assert(entry && entry->kind == DebugPointKind::process_entry);
            const auto maybe_statement = operations.expanded(1U);
            const auto* const statement
                = operation_get_if<DebugPoint>(&maybe_statement);
            const auto statement_offset
                = statement != nullptr
                    && statement->kind == DebugPointKind::statement
                ? 1U : 0U;
            assert(operations.size() == 5U + statement_offset);
            const auto load_operation
                = operations.expanded(1U + statement_offset);
            const auto* const load
                = operation_get_if<LoadConstant>(&load_operation);
            const auto copy_operation
                = operations.expanded(2U + statement_offset);
            const auto* const copy
                = operation_get_if<CopyRegister>(&copy_operation);
            const auto write_operation
                = operations.expanded(3U + statement_offset);
            const auto* const write
                = operation_get_if<WriteUpdate>(&write_operation);
            const auto halt_operation
                = operations.expanded(4U + statement_offset);
            const auto* const halt
                = operation_get_if<Halt>(&halt_operation);
            assert(load && load->destination == 0U);
            assert(load->value.width() == 8U);
            assert(load->value.to_msb_string() == "01011010");
            assert(copy && copy->destination == 1U && copy->source == 0U);
            assert(write && write->signal.id() == *bit2_copy_signal
                && write->source == 1U
                && write->domain
                    == SignalUpdateDomain::systemverilog_active);
            assert(halt && !halt->program_exit);
        };
        check_copy_body(*owner);
        app::Simulation simulation { std::move(*built), 1000, engine };
        capture.cache = simulation.native_cache_statistics();
        capture.compiled_processes = simulation.compiled_process_count();
        const auto checks = simulation.find_signal("scalar_artifact.checks");
        const auto wide = simulation.find_signal("scalar_artifact.wide_value");
        const auto bit2_copy_value
            = simulation.find_signal("scalar_artifact.bit2_copy_value");
        const auto wide_shift
            = simulation.find_signal("scalar_artifact.wide_shift");
        const std::array signals {
            simulation.find_signal("scalar_artifact.r"),
            simulation.find_signal("scalar_artifact.s"),
            simulation.find_signal("scalar_artifact.rt"),
            simulation.find_signal("scalar_artifact.ticks"),
            simulation.find_signal("scalar_artifact.handle")
        };
        assert(checks && wide && bit2_copy_value && wide_shift
            && std::ranges::all_of(signals, [](const auto& signal) {
                   return signal.has_value();
               }));
        assert(bit2_copy_value && *bit2_copy_value == *bit2_copy_signal);
        check_copy_body(simulation.process_program(bit2_copy_owner));
        simulation.set_signal_change_hook(
            [&](const runtime::simir::SignalId signal,
                const runtime::PackedLogic4& value,
                const runtime::SimulationTick time,
                const std::uint64_t delta) {
                if (signal == *bit2_copy_value) {
                    capture.bit2_copy_changes.emplace_back(
                        time, delta, value.to_msb_string());
                }
            });
        simulation.set_execution_point_hook(
            [&](runtime::Scheduler&,
                const runtime::simir::ExecutionPoint& point) {
                if (point.design_process == bit2_copy_owner) {
                    capture.bit2_copy_debug_points.emplace_back(
                        point.kind, point.source, point.scope,
                        point.instruction);
                }
            });
        assert(simulation.run().status == runtime::RunStatus::completed);
        capture.checks = simulation.read_signal(*checks).to_msb_string();
        capture.wide = simulation.read_signal(*wide).to_msb_string();
        capture.bit2_copy_value
            = simulation.read_signal(*bit2_copy_value).to_msb_string();
        capture.bit2_copy_driver
            = simulation.read_driver(bit2_copy_owner, *bit2_copy_value)
                  .to_msb_string();
        capture.wide_shift
            = simulation.read_signal(*wide_shift).to_msb_string();
        for (std::size_t index = 0; index < signals.size(); ++index) {
            capture.payloads[index] = simulation.read_scalar_signal(*signals[index]).bits;
        }
        return capture;
    };
    for (const auto optimization :
        { project::Optimization::o0, project::Optimization::o2 }) {
        const auto scalar_interpreted = run_scalar_library(
            optimization, app::SimulationEngine::interpreter);
        const auto scalar_cold = run_scalar_library(
            optimization, app::SimulationEngine::compiled);
        const auto scalar_warm = run_scalar_library(
            optimization, app::SimulationEngine::compiled);
        assert(scalar_interpreted.checks == "111111");
        assert(scalar_interpreted.wide
            == "1" + std::string(62, '0') + "X"
                + std::string(69, '0') + "10Z0");
        assert(
            scalar_interpreted.wide == scalar_cold.wide
            && scalar_cold.wide == scalar_warm.wide);
        assert(scalar_interpreted.wide_shift == std::string(137, '1'));
        assert(scalar_interpreted.wide_shift == scalar_cold.wide_shift
            && scalar_cold.wide_shift == scalar_warm.wide_shift);
        assert(scalar_interpreted.payloads == scalar_cold.payloads
            && scalar_cold.payloads == scalar_warm.payloads);
        assert(scalar_interpreted.bit2_copy_value == "01011010");
        assert(scalar_interpreted.bit2_copy_value
            == scalar_cold.bit2_copy_value
            && scalar_cold.bit2_copy_value == scalar_warm.bit2_copy_value);
        assert(scalar_interpreted.bit2_copy_driver == "01011010");
        assert(scalar_interpreted.bit2_copy_driver
            == scalar_cold.bit2_copy_driver
            && scalar_cold.bit2_copy_driver == scalar_warm.bit2_copy_driver);
        assert(scalar_interpreted.bit2_copy_owner
            == scalar_cold.bit2_copy_owner
            && scalar_cold.bit2_copy_owner == scalar_warm.bit2_copy_owner);
        // The constant-driven variable starts at its constant, so its
        // time-0 write changes nothing.
        assert(scalar_interpreted.bit2_copy_changes.empty());
        assert(scalar_interpreted.bit2_copy_changes
            == scalar_cold.bit2_copy_changes);
        assert(scalar_cold.bit2_copy_changes
            == scalar_warm.bit2_copy_changes);
        assert(scalar_interpreted.bit2_copy_debug_points.size() == 3U);
        assert(scalar_interpreted.bit2_copy_debug_points
            == scalar_cold.bit2_copy_debug_points);
        assert(scalar_cold.bit2_copy_debug_points
            == scalar_warm.bit2_copy_debug_points);
        assert(std::get<0>(scalar_interpreted.bit2_copy_debug_points[0])
            == runtime::simir::ExecutionPointKind::process_entry);
        assert(std::get<0>(scalar_interpreted.bit2_copy_debug_points[1])
            == runtime::simir::ExecutionPointKind::statement);
        assert(std::get<0>(scalar_interpreted.bit2_copy_debug_points[2])
            == runtime::simir::ExecutionPointKind::process_suspend);
        assert(scalar_interpreted.keys == scalar_cold.keys
            && scalar_cold.keys == scalar_warm.keys);
        assert(scalar_interpreted.coverage_identity
            == scalar_cold.coverage_identity);
        assert(scalar_cold.coverage_identity
            == scalar_warm.coverage_identity);
        assert(scalar_interpreted.coverage_report
            == scalar_cold.coverage_report);
        assert(scalar_cold.coverage_report == scalar_warm.coverage_report);
#if defined(FSIM_HAS_LLVM)
        // Both continuous constant assignments use startup banks; only the
        // initial block needs a JIT process executor.
#endif
        if (optimization == project::Optimization::o2) {
            scalar_o2_reference = scalar_warm;
        }
    }
    const auto scalar_relocation = directory / "relocated-scalar";
    std::filesystem::create_directories(scalar_relocation);
    const auto relocated_scalar_library
        = scalar_relocation / "scalar-artifact.fsimlib";
    copy_artifact_tree(scalar_library, relocated_scalar_library);
    std::filesystem::rename(scalar_library,
        directory / "scalar-artifact.fsimlib.unavailable");
    scalar_library = relocated_scalar_library;
    const auto relocated_scalar = run_scalar_library(
        project::Optimization::o2, app::SimulationEngine::compiled);
    assert(
        relocated_scalar.checks == "111111"
        && relocated_scalar.wide == scalar_o2_reference.wide
        && relocated_scalar.wide_shift == scalar_o2_reference.wide_shift
        && relocated_scalar.bit2_copy_value
            == scalar_o2_reference.bit2_copy_value
        && relocated_scalar.bit2_copy_driver
            == scalar_o2_reference.bit2_copy_driver
        && relocated_scalar.bit2_copy_owner
            == scalar_o2_reference.bit2_copy_owner
        && relocated_scalar.bit2_copy_changes
            == scalar_o2_reference.bit2_copy_changes
        && relocated_scalar.bit2_copy_debug_points
            == scalar_o2_reference.bit2_copy_debug_points
        && relocated_scalar.payloads == scalar_o2_reference.payloads
        && relocated_scalar.keys == scalar_o2_reference.keys
        && relocated_scalar.coverage_identity
            == scalar_o2_reference.coverage_identity
        && relocated_scalar.coverage_report
            == scalar_o2_reference.coverage_report);

    std::ifstream scalar_source_input(sv_source, std::ios::binary);
    std::string edited_scalar_source {
        std::istreambuf_iterator<char> { scalar_source_input }, { }
    };
    assert(scalar_source_input.good() || scalar_source_input.eof());
    const auto scalar_assignment = edited_scalar_source.find(
        "1'bx, 69'b0, 4'b10z0");
    assert(scalar_assignment != std::string::npos);
    edited_scalar_source.replace(
        scalar_assignment, std::string { "1'bx" }.size(), "1'bz");
    {
        std::ofstream scalar_source_output(
            sv_source, std::ios::binary | std::ios::trunc);
        scalar_source_output << edited_scalar_source;
        assert(scalar_source_output.good());
    }
    scalar_library = directory / "edited-scalar-artifact.fsimlib";
    diagnostic::Engine edited_scalar_export_diagnostics;
    assert(app::export_library(
        scalar_export_config, "work", scalar_library,
        edited_scalar_export_diagnostics));
    assert(!edited_scalar_export_diagnostics.has_error());
    const auto edited_scalar = run_scalar_library(
        project::Optimization::o2, app::SimulationEngine::compiled);
    assert(
        edited_scalar.checks == "111111"
        && edited_scalar.wide
            == "1" + std::string(62, '0') + "Z"
                + std::string(69, '0') + "10Z0"
        && edited_scalar.wide != scalar_o2_reference.wide
        && edited_scalar.wide_shift == scalar_o2_reference.wide_shift
        && edited_scalar.payloads == scalar_o2_reference.payloads
        && edited_scalar.keys != scalar_o2_reference.keys);
    const auto edited_scalar_warm = run_scalar_library(
        project::Optimization::o2, app::SimulationEngine::compiled);
    assert(edited_scalar_warm.wide == edited_scalar.wide);
    assert(edited_scalar_warm.wide_shift == edited_scalar.wide_shift);
    assert(edited_scalar_warm.keys == edited_scalar.keys);

    test_verilog_artifact_matrix(services);
}

} // namespace fsim::test

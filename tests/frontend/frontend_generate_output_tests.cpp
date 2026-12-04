// SPDX-License-Identifier: Apache-2.0

#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/token.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fsim::tests::frontend {

using namespace fsim::frontend;

namespace {

void require(bool condition, std::string_view message) {
  if (!condition) {
    throw std::runtime_error(std::string(message));
  }
}

bool has_code(const ParseResult& parsed, const std::string_view code) {
  return std::ranges::any_of(
      parsed.diagnostics,
      [&](const auto& diagnostic) {
        return diagnostic.code == code;
      });
}

[[maybe_unused]] std::filesystem::path make_test_directory(
    std::string_view name) {
  const auto suffix =
      std::chrono::steady_clock::now().time_since_epoch().count();
  const auto directory =
      std::filesystem::temp_directory_path()
      / ("fsim-" + std::string{name} + "-"
         + std::to_string(suffix));
  std::filesystem::create_directories(directory);
  return directory;
}

[[maybe_unused]] void write_text(
    const std::filesystem::path& path,
    const std::string_view text) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream output(path, std::ios::binary);
  output << text;
  require(
      output.good(),
      "frontend test fixture must be writable");
}

} // namespace

void test_conditional_generate_hierarchy() {
  const auto systemverilog = parse_text(
      "generate.sv",
      R"(
module leaf(input logic value, output logic result);
  assign result = value;
endmodule

module generated #(parameter ENABLED = 1) (
  input logic value,
  output logic result
);
  generate
    if (ENABLED) begin : selected
      leaf active(.value(value), .result(result));
      if (ENABLED) begin : nested_selected
        leaf nested_active(.value(value), .result(result));
      end else begin : nested_rejected
        leaf nested_inactive(.value(value), .result(result));
      end
    end else begin : rejected
      leaf inactive(.value(value), .result(result));
    end
  endgenerate
endmodule

module generated_loop #(parameter COUNT = 3) (
  input logic value,
  output logic result
);
  genvar i;
  generate
    for (i = 0; i < COUNT; i++) begin : lane
      logic [3:0] generated_value;
      assign generated_value = i;
      initial generated_value = i + 1;
      leaf child(.value(value), .result(result));
    end
  endgenerate
endmodule

module generated_case #(parameter MODE = 1) (
  input logic value,
  output logic result
);
  generate
    case (MODE)
      0: begin : zero
        leaf child(.value(value), .result(result));
      end
      1, 2: begin : selected
        leaf child(.value(value), .result(result));
      end
      default: begin : fallback
        leaf child(.value(value), .result(result));
      end
    endcase
  endgenerate
endmodule

module attributed_generated;
  generate
    (* ram_style = "distributed" *) logic direct_memory;
    if (1) begin : selected
      (* ram_style = "block" *) logic branch_memory;
    end
  endgenerate
endmodule

module implicit_generated #(parameter ENABLED = 1);
  if (ENABLED) begin : implicit_scope
    localparam int BASE = 5;
    parameter int NEXT_VALUE = BASE + 1;
    logic [3:0] generated_value;
    initial generated_value = NEXT_VALUE;
  end
endmodule

module implicit_loop_generated #(parameter COUNT = 2);
  for (genvar i = 0; i < COUNT; i += 1) begin : lane
    logic [3:0] generated_value;
    initial generated_value = i;
  end
endmodule

module descending_loop_generated;
  generate
    for (genvar j = 2; j >= 0; --j) begin : lane
      logic [3:0] generated_value;
      initial generated_value = j;
    end
  endgenerate
endmodule

module compound_subtract_loop_generated;
  for (genvar m = 2; m >= 0; m -= 1) begin : lane
    logic generated_value;
  end
endmodule

module late_genvar_generated;
  generate
    for (k = 0; k < 1; ++k) begin : lane
      logic generated_value;
    end
  endgenerate
  genvar k;
endmodule

module implicit_case_generated #(parameter MODE = 1);
  case (MODE)
    1: begin : selected
      logic generated_value;
    end
    default: begin : fallback
      logic generated_value;
    end
  endcase
endmodule

module direct_generated;
  generate
    localparam int DIRECT_BASE = 3;
    logic [3:0] direct_value;
    initial direct_value = 4'd2;
    begin : named_scope
      localparam int NESTED_VALUE = DIRECT_BASE;
      logic [3:0] nested_value;
      initial nested_value = NESTED_VALUE;
    end
  endgenerate
endmodule

module conditional_generate_shapes #(
  parameter COUNT = 2,
  parameter MODE = 0
) (
  input wire source,
  output wire result
);
  generate
    if (MODE == 0)
      assign result = source;
    else if (MODE == 1)
      assign result = ~source;
    else begin : generated_lanes
      genvar lane_index;
      wire [7:0] lane_values [0:COUNT-1];
      for (lane_index = 0;
           lane_index < COUNT;
           lane_index = lane_index + 1) begin : lane
        assign lane_values[lane_index] = {8{source}};
      end
      assign result = lane_values[0][0];
    end
  endgenerate
endmodule
)",
      Language::SystemVerilog2017);
  require(
      systemverilog.ok(),
      "SystemVerilog conditional instance generate must parse");
  const auto* sv_unit =
      systemverilog.design.find(UnitKind::VerilogModule, "generated");
  require(
      sv_unit != nullptr
          && sv_unit->generate_regions.size() == 1,
      "SystemVerilog generate HIR count");
  const auto& sv_generate =
      sv_unit->generate_regions.front();
  require(
      sv_generate.then_scope == "selected"
          && sv_generate.else_scope == "rejected"
          && sv_generate.condition.kind
              == ExpressionKind::Identifier
          && sv_generate.condition.text == "ENABLED"
          && sv_generate.then_body.instances.size() == 1
          && sv_generate.then_body.instances.front().name == "active"
          && sv_generate.else_body.instances.size() == 1
          && sv_generate.else_body.instances.front().name == "inactive"
          && sv_generate.then_body.generate_regions.size() == 1
          && sv_generate.then_body.generate_regions.front().then_scope
              == "nested_selected"
          && sv_generate.then_body.generate_regions.front()
                 .then_body.instances
                 .front()
                 .name
              == "nested_active",
      "SystemVerilog conditional generate branches and labels");
  const auto* sv_loop_unit =
      systemverilog.design.find(
          UnitKind::VerilogModule, "generated_loop");
  require(
      sv_loop_unit != nullptr
          && sv_loop_unit->generate_regions.size() == 1,
      "SystemVerilog loop-generate HIR count");
  const auto& sv_loop = sv_loop_unit->generate_regions.front();
  require(
      sv_loop.kind == GenerateKind::Iterative
          && sv_loop.then_scope == "lane"
          && sv_loop.variable == "i"
          && sv_loop.initial.kind == ExpressionKind::IntegerLiteral
          && sv_loop.condition.kind == ExpressionKind::Binary
          && sv_loop.condition.text == "<"
          && sv_loop.iteration.kind == ExpressionKind::Binary
          && sv_loop.iteration.text == "+"
          && sv_loop.then_body.signals.size() == 1
          && sv_loop.then_body.signals.front().name
              == "generated_value"
          && sv_loop.then_body.concurrent_statements.size() == 1
          && sv_loop.then_body.processes.size() == 1
          && sv_loop.then_body.instances.front().name == "child"
          && std::none_of(
              sv_loop_unit->signals.begin(),
              sv_loop_unit->signals.end(),
              [](const auto& signal) {
                return signal.name == "i";
              }),
      "SystemVerilog canonical genvar-for region");
  const auto* sv_descending_loop_unit =
      systemverilog.design.find(
          UnitKind::VerilogModule,
          "descending_loop_generated");
  const auto* sv_late_genvar_unit =
      systemverilog.design.find(
          UnitKind::VerilogModule,
          "late_genvar_generated");
  const auto* sv_compound_subtract_unit =
      systemverilog.design.find(
          UnitKind::VerilogModule,
          "compound_subtract_loop_generated");
  require(
      sv_descending_loop_unit != nullptr
          && sv_descending_loop_unit->generate_regions.size() == 1
          && sv_descending_loop_unit->generate_regions.front()
                 .iteration.text
              == "-"
          && sv_late_genvar_unit != nullptr
          && sv_late_genvar_unit->generate_regions.size() == 1
          && sv_late_genvar_unit->generate_regions.front()
                 .iteration.text
              == "+"
          && sv_compound_subtract_unit != nullptr
          && sv_compound_subtract_unit->generate_regions.size() == 1
          && sv_compound_subtract_unit->generate_regions.front()
                 .iteration.text
              == "-",
      "SystemVerilog prefix updates and late module genvar");
  const auto* sv_case_unit =
      systemverilog.design.find(
          UnitKind::VerilogModule, "generated_case");
  require(
      sv_case_unit != nullptr
          && sv_case_unit->generate_regions.size() == 1,
      "SystemVerilog case-generate HIR count");
  const auto& sv_case = sv_case_unit->generate_regions.front();
  require(
      sv_case.kind == GenerateKind::Selection
          && sv_case.condition.text == "MODE"
          && sv_case.alternatives.size() == 3
          && sv_case.alternatives[0].scope == "zero"
          && sv_case.alternatives[1].scope == "selected"
          && sv_case.alternatives[1].choices.size() == 2
          && sv_case.alternatives[2].scope == "fallback"
          && sv_case.alternatives[2].is_default,
      "SystemVerilog case-generate alternatives");
  const auto* sv_implicit_unit =
      systemverilog.design.find(
          UnitKind::VerilogModule, "implicit_generated");
  require(
      sv_implicit_unit != nullptr
          && sv_implicit_unit->generate_regions.size() == 1
          && sv_implicit_unit->generate_regions.front().kind
              == GenerateKind::Conditional
          && sv_implicit_unit->generate_regions.front()
                 .then_scope
              == "implicit_scope"
          && sv_implicit_unit->generate_regions.front()
                 .then_body.constants.size()
              == 2
          && sv_implicit_unit->generate_regions.front()
                 .then_body.signals.size()
              == 1,
      "implicit SystemVerilog generate-if body");
  const auto* sv_implicit_loop_unit =
      systemverilog.design.find(
          UnitKind::VerilogModule,
          "implicit_loop_generated");
  require(
      sv_implicit_loop_unit != nullptr
          && sv_implicit_loop_unit->generate_regions.size() == 1
          && sv_implicit_loop_unit->generate_regions.front().kind
              == GenerateKind::Iterative
          && sv_implicit_loop_unit->generate_regions.front()
                 .then_scope
              == "lane",
      "implicit SystemVerilog generate-for body");
  const auto* sv_implicit_case_unit =
      systemverilog.design.find(
          UnitKind::VerilogModule,
          "implicit_case_generated");
  require(
      sv_implicit_case_unit != nullptr
          && sv_implicit_case_unit->generate_regions.size() == 1
          && sv_implicit_case_unit->generate_regions.front().kind
              == GenerateKind::Selection
          && sv_implicit_case_unit->generate_regions.front()
                 .alternatives.size()
              == 2,
      "implicit SystemVerilog generate-case body");
  const auto* sv_direct_unit =
      systemverilog.design.find(
          UnitKind::VerilogModule, "direct_generated");
  require(
      sv_direct_unit != nullptr
          && sv_direct_unit->generate_regions.size() == 1
          && sv_direct_unit->generate_regions[0].kind
              == GenerateKind::StaticBlock
          && sv_direct_unit->generate_regions[0]
                 .then_body.constants.size()
              == 1
          && sv_direct_unit->generate_regions[0]
                 .then_body.signals.size()
              == 1
          && sv_direct_unit->generate_regions[0]
                 .then_body.generate_regions.size()
              == 1
          && sv_direct_unit->generate_regions[0]
                 .then_body.generate_regions[0].kind
              == GenerateKind::StaticBlock
          && sv_direct_unit->generate_regions[0]
                 .then_body.generate_regions[0].then_scope
              == "named_scope"
          && sv_direct_unit->generate_regions[0]
                 .then_body.generate_regions[0]
                 .then_body.constants.size()
              == 1,
      "direct and named SystemVerilog generate blocks");
  const auto* sv_conditional_shapes =
      systemverilog.design.find(
          UnitKind::VerilogModule,
          "conditional_generate_shapes");
  require(
      sv_conditional_shapes != nullptr
          && sv_conditional_shapes->generate_regions.size() == 1
          && sv_conditional_shapes->generate_regions.front()
                 .then_body.concurrent_statements.size()
              == 1
          && sv_conditional_shapes->generate_regions.front()
                 .else_body.generate_regions.size()
              == 1
          && sv_conditional_shapes->generate_regions.front()
                 .else_body.generate_regions.front()
                 .else_body.variables.size()
              == 1
          && sv_conditional_shapes->generate_regions.front()
                 .else_body.generate_regions.front()
                 .else_body.variables.front().name
              == "lane_values"
          && sv_conditional_shapes->generate_regions.front()
                 .else_body.generate_regions.front()
                 .else_body.generate_regions.size()
              == 1
          && sv_conditional_shapes->generate_regions.front()
                 .else_body.generate_regions.front()
                 .else_body.generate_regions.front().variable
              == "lane_index",
      "direct branches, else-if, local genvar, and generated net arrays parse");

  const auto vhdl = parse_text(
      "generate.vhd",
      R"(
package generated_math is
  generic (bias : natural := 0);
  constant selected_value : natural := bias + 1;
end package;

entity generated is
  generic (enabled : boolean := true);
  port (
    value : in std_logic;
    result : out std_logic
  );
end entity;

architecture rtl of generated is
  constant architecture_bias : natural := 1;
  subtype architecture_word_t is unsigned(3 downto 0);
  alias result_alias : std_logic is result;
  function architecture_adjust(value : architecture_word_t)
    return architecture_word_t is
    package local_math is new work.generated_math
      generic map (bias => 0);
    function bump(input_value : architecture_word_t)
      return architecture_word_t is
    begin
      return input_value + local_math.selected_value;
    end function bump;
  begin
    return bump(value);
  end function architecture_adjust;
begin
  selection: if enabled generate
    subtype branch_word_t is unsigned(3 downto 0);
    type branch_state_t is (idle, ready);
    constant branch_value : natural := architecture_bias;
    signal branch_signal : branch_word_t;
    alias branch_alias : branch_word_t is branch_signal;
    function adjust(value : branch_word_t)
      return branch_word_t;
    pure function adjust(value : branch_word_t)
      return branch_word_t is
      constant local_increment : natural := 1;
      subtype local_word_t is branch_word_t;
      package function_math is new work.generated_math
        generic map (bias => 0);
      function bump(input_value : local_word_t)
        return local_word_t is
      begin
        return input_value + function_math.selected_value;
      end function bump;
      variable adjusted : local_word_t;
      alias adjusted_alias : local_word_t is adjusted;
    begin
      adjusted_alias := bump(value) + local_increment - 1;
      return adjusted_alias;
    end function adjust;
    procedure drive(
      target : out branch_word_t;
      value : branch_word_t);
    procedure drive(
      target : out branch_word_t;
      value : branch_word_t) is
      constant local_offset : natural := 0;
      subtype local_word_t is branch_word_t;
      procedure copy_with_offset(
        variable inner_target : out local_word_t;
        inner_value : local_word_t) is
      begin
        inner_target := inner_value + local_offset;
      end procedure copy_with_offset;
      variable driven : local_word_t;
      alias driven_alias : local_word_t is driven;
    begin
      copy_with_offset(driven_alias, adjust(value));
      target := driven_alias;
    end procedure drive;
    generic (amount : natural := 0)
    function shifted(value : branch_word_t)
      return branch_word_t is
    begin
      return adjust(value) + amount;
    end function shifted;
    function mapped_shift is new shifted
      generic map (amount => 1);
    generic (amount : natural := 0)
    procedure shifted_drive(
      variable target : out branch_word_t;
      value : branch_word_t) is
    begin
      target := value + amount;
    end procedure shifted_drive;
    procedure mapped_drive is new shifted_drive
      generic map (amount => 1);
    package selected_math is new work.generated_math
      generic map (bias => branch_value);
  begin
    active: entity work.leaf(rtl)
      port map (value => value, result => result);
    nested: if enabled generate
      package nested_math is new work.generated_math
        generic map (bias => branch_value + 1);
    begin
      nested_active: entity work.leaf(rtl)
        port map (value => value, result => result);
    else generate
      nested_inactive: entity work.leaf(rtl)
        port map (value => value, result => result);
    end generate nested;
  else generate
    subtype branch_word_t is unsigned(3 downto 0);
    type branch_state_t is (idle, ready);
    constant branch_value : natural := 0;
    signal branch_signal : branch_word_t;
    pure function adjust(value : branch_word_t)
      return branch_word_t is
    begin
      return value + 2;
    end function adjust;
    procedure drive(
      target : out branch_word_t;
      value : branch_word_t) is
    begin
      target := adjust(value);
    end procedure drive;
  begin
    inactive: entity work.leaf(rtl)
      port map (value => value, result => result);
  end generate selection;
end architecture;

entity generated_loop is
  generic (count : natural := 3);
  port (
    value : in std_logic;
    result : out std_logic
  );
end entity;

architecture rtl of generated_loop is
begin
  lanes: for i in 2 downto 0 generate
    subtype lane_word_t is unsigned(i + 1 downto 0);
    signal generated_value : lane_word_t;
  begin
    generated_value <= i;
    worker: process(generated_value)
    begin
      result <= generated_value(0);
    end process;
    child: entity work.leaf(rtl)
      port map (value => value, result => result);
  end generate lanes;
end architecture;

entity generated_case is
  generic (mode : integer := 1);
  port (
    value : in std_logic;
    result : out std_logic
  );
end entity;

architecture rtl of generated_case is
begin
  selection: case mode generate
    when zero: 0 =>
      child: entity work.leaf(rtl)
        port map (value => value, result => result);
    when selected: 1 to 2 | 7 downto 5 =>
      type choice_bits_t is array (0 to 3) of bit;
      subtype choice_word_t is unsigned(3 downto 0);
      constant choice_value : natural := 9;
      signal choice_signal : choice_word_t;
    begin
      child: entity work.leaf(rtl)
        port map (value => value, result => result);
    when empty_choice: 3 to 1 =>
      child: entity work.leaf(rtl)
        port map (value => value, result => result);
    when fallback: others =>
      child: entity work.leaf(rtl)
        port map (value => value, result => result);
  end generate selection;
end architecture;

entity block_generated is
  port (
    observed : out unsigned(3 downto 0)
  );
end entity;

architecture rtl of block_generated is
begin
  static_scope: block is
    constant base_value : natural := 4;
    constant generated_constant : natural := base_value + 1;
    signal generated_value : unsigned(3 downto 0);
  begin
    generated_value <= generated_constant;
    worker: process(generated_value)
      constant local_offset : natural := 1;
      subtype local_word_t is unsigned(3 downto 0);
      package process_math is new work.generated_math
        generic map (bias => 0);
      function process_adjust(input_value : local_word_t)
        return local_word_t is
      begin
        return input_value + process_math.selected_value;
      end function process_adjust;
      procedure process_drive(
        variable target : out local_word_t;
        input_value : local_word_t) is
      begin
        target := process_adjust(input_value);
      end procedure process_drive;
      variable local_value : local_word_t;
      alias local_alias : local_word_t is local_value;
    begin
      process_drive(local_alias, generated_value);
      observed <= local_alias;
    end process;
  end block static_scope;
end architecture;
)",
      Language::Vhdl2008);
  require(
      vhdl.ok(),
      "VHDL conditional instance generate must parse");
  const auto* vhdl_unit =
      vhdl.design.find(UnitKind::VhdlArchitecture, "rtl");
  require(
      vhdl_unit != nullptr
          && vhdl_unit->parameters.size() == 1
          && vhdl_unit->parameters.front().name
              == "architecture_bias"
          && vhdl_unit->parameters.front().local
          && vhdl_unit->signal_aliases.size() == 1
          && vhdl_unit->functions.size() == 1
          && vhdl_unit->functions.front().package_instances.size() == 1
          && vhdl_unit->functions.front().functions.size() == 1
          && vhdl_unit->generate_regions.size() == 1,
      "VHDL generate HIR count");
  const auto& vhdl_generate =
      vhdl_unit->generate_regions.front();
  require(
      vhdl_generate.then_scope == "selection"
          && vhdl_generate.else_scope == "selection"
          && vhdl_generate.condition.text == "enabled"
          && vhdl_generate.then_body.type_aliases.size() == 2
          && vhdl_generate.then_body.type_aliases[0].name
              == "branch_word_t"
          && vhdl_generate.then_body.type_aliases[0].declaration_kind
              == TypeDeclarationKind::VhdlSubtype
          && vhdl_generate.then_body.type_aliases[1].declaration_kind
              == TypeDeclarationKind::VhdlEnumeration
          && vhdl_generate.then_body.constants.size() == 1
          && vhdl_generate.then_body.signals.size() == 1
          && vhdl_generate.then_body.signal_aliases.size() == 1
          && vhdl_generate.then_body.functions.size() == 2
          && vhdl_generate.then_body.functions.front().name
              == "adjust"
          && !vhdl_generate.then_body.functions.front().defined
          && vhdl_generate.then_body.functions[1].defined
          && vhdl_generate.then_body.functions[1].constants.size() == 1
          && vhdl_generate.then_body.functions[1].type_aliases.size() == 1
          && vhdl_generate.then_body.functions[1].package_instances.size()
              == 1
          && vhdl_generate.then_body.functions[1].functions.size() == 1
          && vhdl_generate.then_body.functions[1].variables.size() == 1
          && vhdl_generate.then_body.functions[1].signal_aliases.size() == 1
          && vhdl_generate.then_body.functions.front()
                 .return_type.named_type
              == "branch_word_t"
          && vhdl_generate.then_body.procedures.size() == 2
          && vhdl_generate.then_body.procedures.front().name
              == "drive"
          && !vhdl_generate.then_body.procedures.front().defined
          && vhdl_generate.then_body.procedures[1].defined
          && vhdl_generate.then_body.procedures[1].constants.size() == 1
          && vhdl_generate.then_body.procedures[1].type_aliases.size() == 1
          && vhdl_generate.then_body.procedures[1].procedures.size() == 1
          && vhdl_generate.then_body.procedures[1].variables.size() == 1
          && vhdl_generate.then_body.procedures[1].signal_aliases.size() == 1
          && vhdl_generate.then_body.generic_function_templates.size()
              == 1
          && vhdl_generate.then_body.generic_function_instances.size()
              == 1
          && vhdl_generate.then_body.generic_procedure_templates.size()
              == 1
          && vhdl_generate.then_body.generic_procedure_instances.size()
              == 1
          && vhdl_generate.then_body.package_instances.size() == 1
          && vhdl_generate.then_body.package_instances.front().name
              == "selected_math"
          && vhdl_generate.else_body.type_aliases.size() == 2
          && vhdl_generate.else_body.constants.size() == 1
          && vhdl_generate.else_body.signals.size() == 1
          && vhdl_generate.else_body.functions.size() == 1
          && vhdl_generate.else_body.procedures.size() == 1
          && vhdl_generate.then_body.instances.front().name == "active"
          && vhdl_generate.else_body.instances.front().name == "inactive"
          && vhdl_generate.then_body.generate_regions.size() == 1
          && vhdl_generate.then_body.generate_regions.front().then_scope
              == "nested"
          && vhdl_generate.then_body.generate_regions.front()
                 .then_body.package_instances.size()
              == 1
          && vhdl_generate.then_body.generate_regions.front()
                 .then_body.instances
                 .front()
                 .name
              == "nested_active",
      "VHDL conditional generate branches and canonical label");
  const auto vhdl_loop_unit = std::find_if(
      vhdl.design.units.begin(),
      vhdl.design.units.end(),
      [](const auto& unit) {
        return unit.kind == UnitKind::VhdlArchitecture
            && unit.primary_name == "generated_loop";
      });
  require(
      vhdl_loop_unit != vhdl.design.units.end()
          && vhdl_loop_unit->generate_regions.size() == 1,
      "VHDL loop-generate HIR count");
  const auto& vhdl_loop =
      vhdl_loop_unit->generate_regions.front();
  require(
      vhdl_loop.kind == GenerateKind::Iterative
          && vhdl_loop.then_scope == "lanes"
          && vhdl_loop.variable == "i"
          && vhdl_loop.condition.text == ">="
          && vhdl_loop.iteration.text == "-"
          && vhdl_loop.then_body.type_aliases.size() == 1
          && vhdl_loop.then_body.type_aliases.front().name
              == "lane_word_t"
          && vhdl_loop.then_body.type_aliases.front()
                 .type.packed_range_expression
          && vhdl_loop.then_body.signals.size() == 1
          && vhdl_loop.then_body.concurrent_statements.size() == 1
          && vhdl_loop.then_body.processes.size() == 1
          && vhdl_loop.then_body.instances.front().name == "child",
      "VHDL descending for-generate region");
  const auto vhdl_case_unit = std::find_if(
      vhdl.design.units.begin(),
      vhdl.design.units.end(),
      [](const auto& unit) {
        return unit.kind == UnitKind::VhdlArchitecture
            && unit.primary_name == "generated_case";
      });
  require(
      vhdl_case_unit != vhdl.design.units.end()
          && vhdl_case_unit->generate_regions.size() == 1,
      "VHDL case-generate HIR count");
  const auto& vhdl_case =
      vhdl_case_unit->generate_regions.front();
  require(
      vhdl_case.kind == GenerateKind::Selection
          && vhdl_case.condition.text == "mode"
          && vhdl_case.alternatives.size() == 4
          && vhdl_case.alternatives[0].scope == "zero"
          && vhdl_case.alternatives[1].scope == "selected"
          && vhdl_case.alternatives[1].choices.size() == 2
          && vhdl_case.alternatives[1].choices[0].right
          && !vhdl_case.alternatives[1].choices[0].descending
          && vhdl_case.alternatives[1].choices[1].right
          && vhdl_case.alternatives[1].choices[1].descending
          && vhdl_case.alternatives[1].body.type_aliases.size() == 2
          && vhdl_case.alternatives[1].body.type_aliases[0]
                 .declaration_kind
              == TypeDeclarationKind::VhdlArray
          && vhdl_case.alternatives[1].body.constants.size() == 1
          && vhdl_case.alternatives[1].body.signals.size() == 1
          && vhdl_case.alternatives[2].scope == "empty_choice"
          && vhdl_case.alternatives[2].choices.front().right
          && !vhdl_case.alternatives[2].choices.front().descending
          && vhdl_case.alternatives[3].scope == "fallback"
          && vhdl_case.alternatives[3].is_default,
      "VHDL case-generate alternatives");
  const auto vhdl_block_unit = std::find_if(
      vhdl.design.units.begin(),
      vhdl.design.units.end(),
      [](const auto& unit) {
        return unit.kind == UnitKind::VhdlArchitecture
            && unit.primary_name == "block_generated";
      });
  require(
      vhdl_block_unit != vhdl.design.units.end()
          && vhdl_block_unit->generate_regions.size() == 1
          && vhdl_block_unit->generate_regions.front().kind
              == GenerateKind::StaticBlock
          && vhdl_block_unit->generate_regions.front().then_scope
              == "static_scope"
          && vhdl_block_unit->generate_regions.front()
                 .then_body.constants.size()
              == 2
          && vhdl_block_unit->generate_regions.front()
                 .then_body.signals.size()
              == 1
          && vhdl_block_unit->generate_regions.front()
                 .then_body.processes.size()
              == 1
          && vhdl_block_unit->generate_regions.front()
                 .then_body.processes.front().constants.size()
              == 1
          && vhdl_block_unit->generate_regions.front()
                 .then_body.processes.front().type_aliases.size()
              == 1
          && vhdl_block_unit->generate_regions.front()
                 .then_body.processes.front().package_instances.size()
              == 1
          && vhdl_block_unit->generate_regions.front()
                 .then_body.processes.front().functions.size()
              == 1
          && vhdl_block_unit->generate_regions.front()
                 .then_body.processes.front().procedures.size()
              == 1
          && vhdl_block_unit->generate_regions.front()
                 .then_body.processes.front().signal_aliases.size()
              == 1,
      "VHDL unguarded static block body");

  const auto unlabeled_systemverilog = parse_text(
      "unlabeled_generate.sv",
      R"(
module invalid #(parameter ENABLED = 1);
  generate
    if (ENABLED) begin
    end
    for (genvar i = 0; i < 1; i++) begin
      localparam int WIDTH = i + 2;
      typedef logic [WIDTH-1:0] word_t;
      word_t value;
      function automatic word_t make(input word_t input_value);
        return input_value;
      endfunction
    end
  endgenerate
endmodule
)",
      Language::SystemVerilog2017);
  require(
      unlabeled_systemverilog.ok()
          && unlabeled_systemverilog.design.units.size() == 1
          && unlabeled_systemverilog.design.units.front()
                 .generate_regions.size()
              == 2
          && unlabeled_systemverilog.design.units.front()
                 .generate_regions.front().then_scope
              == "genblk1"
          && unlabeled_systemverilog.design.units.front()
                 .generate_regions[1].then_scope
              == "genblk2"
          && unlabeled_systemverilog.design.units.front()
                 .generate_regions[1].then_body.type_aliases.size()
              == 1
          && unlabeled_systemverilog.design.units.front()
                 .generate_regions[1].then_body.functions.front()
                 .return_type.named_type
              == "word_t",
      "unlabeled generate names and local typedef/callable HIR are stable");

  const auto generated_type_conflict = parse_text(
      "generated_type_conflict.sv",
      R"(module invalid;
  generate
    if (1) begin : selected
      typedef logic word_t;
      logic word_t;
    end
  endgenerate
endmodule
)",
      Language::SystemVerilog2017);
  require(
      !generated_type_conflict.ok()
          && std::ranges::any_of(
              generated_type_conflict.diagnostics,
              [](const Diagnostic& diagnostic) {
                return diagnostic.code == "FSIM-SV-SEM-124";
              }),
      "generated type/object declaration conflicts are diagnosed");

  const auto unsupported_vhdl_body = parse_text(
      "unsupported_generate.vhd",
      R"(
architecture rtl of generated is
  signal q : std_logic;
begin
  selection: if true generate
    report "unsupported";
  end generate selection;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !unsupported_vhdl_body.ok()
          && std::any_of(
              unsupported_vhdl_body.diagnostics.begin(),
              unsupported_vhdl_body.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code
                    == "FSIM-VHDL-UNSUPPORTED-020";
              }),
      "unsupported VHDL generate body is targeted");

  const auto invalid_systemverilog_loop = parse_text(
      "invalid_loop_generate.sv",
      R"(
module invalid_loop;
  generate
    for (i = 0; i < 2; i = i + 1) begin : lane
    end
  endgenerate
endmodule
)",
      Language::SystemVerilog2017);
  require(
      !invalid_systemverilog_loop.ok()
          && std::any_of(
              invalid_systemverilog_loop.diagnostics.begin(),
              invalid_systemverilog_loop.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-SV-PARSE-066";
              }),
      "non-inline-genvar loop generate is targeted");

  const auto duplicate_systemverilog_genvar = parse_text(
      "duplicate_genvar.sv",
      R"(
module duplicate_genvar;
  genvar i, i;
endmodule
)",
      Language::SystemVerilog2017);
  require(
      !duplicate_systemverilog_genvar.ok()
          && std::any_of(
              duplicate_systemverilog_genvar.diagnostics.begin(),
              duplicate_systemverilog_genvar.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-SV-SEM-022";
              }),
      "duplicate module-scope genvar is targeted");

  const auto generated_port_direction = parse_text(
      "generated_port_direction.sv",
      R"(
module invalid_generated_port;
  generate
    if (1) begin : selected
      output logic invalid_port;
    end
  endgenerate
endmodule
)",
      Language::SystemVerilog2017);
  require(
      !generated_port_direction.ok()
          && std::any_of(
              generated_port_direction.diagnostics.begin(),
              generated_port_direction.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code
                    == "FSIM-SV-UNSUPPORTED-022";
              }),
      "generated port direction is targeted");

  const auto invalid_vhdl_loop = parse_text(
      "invalid_loop_generate.vhd",
      R"(
architecture rtl of invalid_loop is
begin
  lanes: for i in 0 generate
  end generate lanes;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !invalid_vhdl_loop.ok()
          && std::any_of(
              invalid_vhdl_loop.diagnostics.begin(),
              invalid_vhdl_loop.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-PARSE-063";
              }),
      "missing VHDL generate range direction is targeted");

  const auto duplicate_systemverilog_default = parse_text(
      "duplicate_case_generate.sv",
      R"(
module duplicate_case_generate #(parameter MODE = 0);
  generate
    case (MODE)
      default: begin : first
      end
      default: begin : second
      end
    endcase
  endgenerate
endmodule
)",
      Language::SystemVerilog2017);
  require(
      !duplicate_systemverilog_default.ok()
          && std::any_of(
              duplicate_systemverilog_default.diagnostics.begin(),
              duplicate_systemverilog_default.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-SV-SEM-021";
              }),
      "duplicate SystemVerilog generate default is targeted");

  const auto unlabeled_vhdl_alternative = parse_text(
      "unlabeled_case_generate.vhd",
      R"(
architecture rtl of invalid_case is
begin
  selection: case 0 generate
    when 0 =>
  end generate selection;
end architecture;
)",
      Language::Vhdl2008);
  // A case-generate alternative label is optional (IEEE 1076-2008 11.8).
  require(unlabeled_vhdl_alternative.ok(),
      "unlabeled VHDL case-generate alternative is accepted");

  const auto nonfinal_vhdl_others = parse_text(
      "nonfinal_case_generate_others.vhd",
      R"(
architecture rtl of invalid_case is
begin
  selection: case 0 generate
    when fallback: others =>
    when late: 0 =>
  end generate selection;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !nonfinal_vhdl_others.ok()
          && std::any_of(
              nonfinal_vhdl_others.diagnostics.begin(),
              nonfinal_vhdl_others.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-SEM-018";
              }),
      "nonfinal VHDL case-generate others is targeted");

  // The alternative label follows `when` (IEEE 1076-2008 11.8); a label
  // before `when` is no VHDL syntax.
  const auto label_before_when = parse_text(
      "case_generate_label_before_when.vhd",
      R"(
architecture rtl of invalid_case is
begin
  selection: case 0 generate
    zero: when 0 =>
  end generate selection;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !label_before_when.ok()
          && std::any_of(
              label_before_when.diagnostics.begin(),
              label_before_when.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-PARSE-070";
              }),
      "a VHDL case-generate alternative label before when is rejected");

  const auto guarded_vhdl_block = parse_text(
      "guarded_block.vhd",
      R"(
architecture rtl of guarded_design is
  signal enabled : boolean;
  signal source_value : bit;
  signal result_value : bit;
begin
  guarded_scope: block (enabled and true) is
    generic (
      width : natural := 4;
      offset : natural := 1
    );
    generic map (width => 8, offset => open);
    port (
      input_value : in bit;
      output_value : out bit
    );
    port map (
      input_value => source_value,
      output_value => result_value
    );
  begin
  end block guarded_scope;
end architecture;
)",
      Language::Vhdl2008);
  const auto& guarded_region =
      guarded_vhdl_block.design.units.front().generate_regions.front();
  require(
      guarded_vhdl_block.ok()
          && guarded_region.kind == GenerateKind::StaticBlock
          && guarded_region.then_scope == "guarded_scope"
          && guarded_region.condition.kind == ExpressionKind::Binary
          && guarded_region.condition.text == "and"
          && guarded_region.condition.operands.size() == 2
          && guarded_region.condition.operands.front().text == "enabled"
          && guarded_region.block_generics.size() == 2
          && guarded_region.block_generics.front().name == "width"
          && guarded_region.block_generic_map.size() == 2
          && guarded_region.block_generic_map.front().name
              == std::optional<std::string>{"width"}
          && guarded_region.block_generic_map.back().default_box
          && guarded_region.block_ports.size() == 2
          && guarded_region.block_ports.front().name == "input_value"
          && guarded_region.block_port_map.size() == 2
          && guarded_region.block_port_map.back().port
              == std::optional<std::string>{"output_value"},
      "guarded VHDL block retains its expression, interface, and maps");

  const auto nonvalue_vhdl_block = parse_text(
      "nonvalue_block.vhd",
      R"(
package template is
  generic (bias : integer := 1);
end package;
architecture rtl of nonvalue_block is
  function increment(value : integer) return integer is
  begin
    return value + 1;
  end function;
  procedure observe(value : integer) is
  begin
    null;
  end procedure;
  package selected is new work.template generic map (bias => 2);
begin
  selected_scope: block is
    generic (
      type item_t;
      function transform(value : item_t) return item_t;
      procedure publish(value : item_t) is observe;
      package api is new work.template generic map (<>));
    generic map (
      item_t => integer,
      transform => increment,
      publish => open,
      api => selected);
  begin
  end block selected_scope;
end architecture;
)",
      Language::Vhdl2008);
  const auto& nonvalue_region =
      nonvalue_vhdl_block.design.units.back().generate_regions.front();
  require(
      nonvalue_vhdl_block.ok()
          && nonvalue_region.block_generics.size() == 4
          && nonvalue_region.block_generics[0].kind
              == ParameterKind::Type
          && nonvalue_region.block_generics[1].kind
              == ParameterKind::Function
          && nonvalue_region.block_generics[2].kind
              == ParameterKind::Procedure
          && nonvalue_region.block_generics[3].kind
              == ParameterKind::Package
          && nonvalue_region.block_generic_map.size() == 4
          && nonvalue_region.block_generic_map[2].default_box,
      "VHDL block retains type, function, procedure, and package generics");

  const auto missing_block_generic_map_semicolon = parse_text(
      "missing_block_generic_map_semicolon.vhd",
      R"(
architecture rtl of malformed is
begin
  malformed_scope: block is
    generic (width : natural := 4);
    generic map (width => open)
  begin
  end block malformed_scope;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !missing_block_generic_map_semicolon.ok()
          && std::ranges::any_of(
              missing_block_generic_map_semicolon.diagnostics,
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-PARSE-232";
              }),
      "VHDL block generic map requires a trailing semicolon");

  const auto missing_block_port_map_semicolon = parse_text(
      "missing_block_port_map_semicolon.vhd",
      R"(
architecture rtl of malformed is
  signal source_value : bit;
begin
  malformed_scope: block is
    port (input_value : in bit);
    port map (input_value => source_value)
  begin
  end block malformed_scope;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !missing_block_port_map_semicolon.ok()
          && std::ranges::any_of(
              missing_block_port_map_semicolon.diagnostics,
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-PARSE-233";
              }),
      "VHDL block port map requires a trailing semicolon");

  const auto malformed_vhdl_guard = parse_text(
      "malformed_guarded_block.vhd",
      R"(
architecture rtl of guarded_design is
  signal enabled : boolean;
begin
  guarded_scope: block (enabled
  begin
  end block guarded_scope;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !malformed_vhdl_guard.ok()
          && std::any_of(
              malformed_vhdl_guard.diagnostics.begin(),
              malformed_vhdl_guard.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-PARSE-231";
              }),
      "guarded VHDL block requires a closing parenthesis");

  const auto missing_generate_begin = parse_text(
      "missing_generate_begin.vhd",
      R"(
architecture rtl of missing_begin is
begin
  selected: if true generate
    constant value : natural := 1;
    observed <= value;
  end generate selected;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !missing_generate_begin.ok()
          && std::ranges::any_of(
              missing_generate_begin.diagnostics,
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-PARSE-234";
              }),
      "a generated declarative part requires begin before statements");

  const auto mismatched_vhdl_block = parse_text(
      "mismatched_block.vhd",
      R"(
architecture rtl of mismatched is
begin
  opening_name: block
  begin
  end block closing_name;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !mismatched_vhdl_block.ok()
          && std::any_of(
              mismatched_vhdl_block.diagnostics.begin(),
              mismatched_vhdl_block.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code
                    == "FSIM-VHDL-PARSE-081";
              }),
      "VHDL block end-label mismatch is targeted");

  const auto invalid_generated_constants = parse_text(
      "invalid_generated_constants.vhd",
      R"(
architecture rtl of invalid_constants is
begin
  invalid_scope: block
    constant missing_value : natural;
    constant duplicate_name : natural := 1;
    signal duplicate_name : bit;
  begin
  end block invalid_scope;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !invalid_generated_constants.ok()
          && std::any_of(
              invalid_generated_constants.diagnostics.begin(),
              invalid_generated_constants.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code
                    == "FSIM-VHDL-PARSE-084";
              })
          && std::any_of(
              invalid_generated_constants.diagnostics.begin(),
              invalid_generated_constants.diagnostics.end(),
              [](const auto& diagnostic) {
                return diagnostic.code
                    == "FSIM-VHDL-SEM-019";
              }),
      "invalid VHDL generated constants are targeted");

  const auto generated_declaration_collisions = parse_text(
      "generated_declaration_collisions.vhd",
      R"(
architecture rtl of generated_declaration_collisions is
begin
  selected: if true generate
    type shared_name is (first, second);
    signal shared_name : bit;
  begin
  end generate selected;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !generated_declaration_collisions.ok()
          && std::ranges::any_of(
              generated_declaration_collisions.diagnostics,
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-SEM-081";
              }),
      "cross-family generated declaration collisions are targeted");

  const auto invalid_local_region = parse_text(
      "invalid_local_region.vhd",
      R"(
architecture rtl of invalid_local_region is
begin
  worker: process
    constant shared_name : natural := 1;
    variable shared_name : natural;
    alias unsupported_alias is shared_name;
  begin
  end process worker;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !invalid_local_region.ok()
          && has_code(invalid_local_region, "FSIM-VHDL-SEM-082"),
      "local collisions are targeted; an alias may omit its subtype");

  // A variable of a generate declarative part must be shared (IEEE
  // 1076-2008 3.3.2, 11.8).
  const auto unsupported_generated_declaration = parse_text(
      "unsupported_generated_declaration.vhd",
      R"(
architecture rtl of unsupported_generated_declaration is
begin
  selected: if true generate
    variable unshared : natural;
  begin
  end generate selected;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !unsupported_generated_declaration.ok()
          && std::ranges::any_of(
              unsupported_generated_declaration.diagnostics,
              [](const auto& diagnostic) {
                return diagnostic.code
                    == "FSIM-VHDL-UNSUPPORTED-053";
              }),
      "unsupported generated declarations use a stable diagnostic");

  // A package declaration and its body are declarative items of a generate
  // statement (IEEE 1076-2008 4.7, 4.8, 11.8), with or without a generic
  // clause: the generate region holds them, no library unit is made.
  const auto generated_package = parse_text(
      "generated_package.vhd",
      R"(
entity generated_package is
end entity;
architecture rtl of generated_package is
begin
  selected: if true generate
    package local_pkg is
      constant width : natural := 4;
      function twice(x : natural) return natural;
    end package local_pkg;
    package body local_pkg is
      function twice(x : natural) return natural is
      begin
        return 2 * x;
      end function;
    end package body local_pkg;
  begin
  end generate selected;
end architecture;
)",
      Language::Vhdl2008);
  require(generated_package.ok(), "generated package declarations parse");
  const auto generated_architecture = std::ranges::find_if(
      generated_package.design.units, [](const auto& unit) {
        return unit.kind == UnitKind::VhdlArchitecture;
      });
  require(
      generated_architecture != generated_package.design.units.end()
          && generated_architecture->generate_regions.size() == 1U
          && generated_architecture->generate_regions.front()
                  .then_body.vhdl_local_packages.size()
              == 2U
          && generated_architecture->generate_regions.front()
                  .then_body.vhdl_local_packages.front()
                  .primary_name.empty()
          && generated_architecture->generate_regions.front()
                  .then_body.vhdl_local_packages.back()
                  .primary_name
              == "local_pkg"
          && std::ranges::none_of(
              generated_package.design.units, [](const auto& unit) {
                return unit.kind == UnitKind::VhdlPackage;
              }),
      "generated package declarations stay declarative items of the generate");

  const auto duplicate_generated_type = parse_text(
      "duplicate_generated_type.vhd",
      R"(
architecture rtl of duplicate_generated_type is
begin
  selected: if true generate
    type local_t is (first, second);
    subtype local_t is bit;
  begin
  end generate selected;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !duplicate_generated_type.ok()
          && std::ranges::any_of(
              duplicate_generated_type.diagnostics,
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-SEM-036";
              }),
      "duplicate types in one generated declarative region are rejected");

  const auto malformed_generated_purity = parse_text(
      "malformed_generated_purity.vhd",
      R"(
architecture rtl of malformed_generated_purity is
begin
  selected: if true generate
    pure procedure invalid is
    begin
    end procedure invalid;
  begin
  end generate selected;
end architecture;
)",
      Language::Vhdl2008);
  require(
      !malformed_generated_purity.ok()
          && std::ranges::any_of(
              malformed_generated_purity.diagnostics,
              [](const auto& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-PARSE-235";
              }),
      "a generated purity prefix requires a function");
}

} // namespace fsim::tests::frontend

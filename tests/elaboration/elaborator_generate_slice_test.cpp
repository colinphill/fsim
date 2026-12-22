// SPDX-License-Identifier: Apache-2.0
#include "elaborator_test_support.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/class_resolution.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <algorithm>
#include <cassert>
#include <optional>
#include <vector>

namespace fsim::tests::elaboration {

void test_generate_slice_and_case_closure(
    const fsim::frontend::ParsedDesign& generated_design)
{
    const auto assert_systemverilog_slice_processes = [](
        const auto& design,
        const std::size_t expected_count) {
        std::size_t slice_processes { };
        for (const auto& process : design.processes()) {
            std::size_t process_slices { };
            for (const auto& operation : process.operations) {
                if (const auto* write
                    = fsim::runtime::simir::operation_get_if<
                        fsim::runtime::simir::WriteUpdateSlice>(
                        &operation)) {
                    ++process_slices;
                    assert(write->domain
                        == fsim::runtime::simir::SignalUpdateDomain::
                            systemverilog_active);
                }
            }
            if (process_slices == 0U) {
                continue;
            }
            assert(process_slices == 1U);
            assert(process.scheduling_domain
                == fsim::runtime::simir::ProcessSchedulingDomain::
                    systemverilog);
            assert(std::ranges::none_of(
                process.operations,
                [](const auto& operation) {
                    return fsim::runtime::simir::operation_holds<
                        fsim::runtime::simir::Insert>(operation);
                }));
            ++slice_processes;
        }
        assert(slice_processes == expected_count);
    };

    const auto generated_sv_full_slice_bank =
        compile_and_elaborate(
            generated_design,
            "sv:work.generated_sv_full_slice_bank");
    assert(generated_sv_full_slice_bank.ok());
    assert_systemverilog_slice_processes(
        *generated_sv_full_slice_bank.design, 8U);
    const auto full_slice_observed =
        generated_sv_full_slice_bank.design->find_signal("observed");
    assert(full_slice_observed);
    auto full_slice_interpreter =
        generated_sv_full_slice_bank.design->create_interpreter();
    assert(
        full_slice_interpreter->run().status
        == fsim::runtime::RunStatus::completed);
    assert(
        full_slice_interpreter->signal_value(*full_slice_observed)
            .to_msb_string()
        == "00001111");

    const auto generated_sv_partial_slice_bank =
        compile_and_elaborate(
            generated_design,
            "sv:work.generated_sv_partial_slice_bank");
    assert(generated_sv_partial_slice_bank.ok());
    assert_systemverilog_slice_processes(
        *generated_sv_partial_slice_bank.design, 8U);

    const auto generated_sv_wide_slice_bank =
        compile_and_elaborate(
            generated_design,
            "sv:work.generated_sv_wide_slice_bank");
    assert(generated_sv_wide_slice_bank.ok());
    if (std::getenv("FSIM_TRACE_WIDE_FUSION") != nullptr) {
        const auto& all_processes
            = generated_sv_wide_slice_bank.design->processes();
        std::cerr << "[fsim-test] wide-fusion process-count="
                  << all_processes.size() << '\n';
        const auto operation_name = [](const auto& operation) {
            using fsim::runtime::simir::operation_holds;
            if (operation_holds<fsim::runtime::simir::LoadConstant>(
                    operation)) {
                return "LoadConstant";
            }
            if (operation_holds<fsim::runtime::simir::CopyRegister>(
                    operation)) {
                return "CopyRegister";
            }
            if (operation_holds<fsim::runtime::simir::WriteUpdateSlice>(
                    operation)) {
                return "WriteUpdateSlice";
            }
            if (operation_holds<fsim::runtime::simir::Insert>(operation)) {
                return "Insert";
            }
            if (operation_holds<fsim::runtime::simir::ReadSignal>(operation)) {
                return "ReadSignal";
            }
            if (operation_holds<fsim::runtime::simir::Halt>(operation)) {
                return "Halt";
            }
            return "other";
        };
        for (const auto& process : all_processes) {
            std::cerr << "[fsim-test] wide-fusion candidate name="
                      << process.name << " operations="
                      << process.operations.size() << '\n';
            for (std::size_t index { }; index < process.operations.size();
                ++index) {
                std::cerr << "[fsim-test] wide-fusion op=" << index
                          << " kind=" << operation_name(
                                 process.operations[index]) << '\n';
            }
            break;
        }
    }
    assert_systemverilog_slice_processes(
        *generated_sv_wide_slice_bank.design, 128U);
    auto wide_slice_interpreter =
        generated_sv_wide_slice_bank.design->create_interpreter();
    assert(
        wide_slice_interpreter->run().status
        == fsim::runtime::RunStatus::completed);

    const auto generated_vhdl_bad_constant =
        compile_and_elaborate(
            generated_design,
            "vhdl:work.generated_vhdl_bad_constant(rtl)");
    assert(!generated_vhdl_bad_constant.ok());
    assert(std::any_of(
        generated_vhdl_bad_constant.diagnostics.begin(),
        generated_vhdl_bad_constant.diagnostics.end(),
        [](const auto& diagnostic) {
          return diagnostic.code == "FSIM-ELAB-GEN-012";
        }));

    // Generate-region declarations follow the analysis rules (IEEE
    // 1076-2019 12.2, 12.3): a type or subprogram named before its
    // declaration is not visible (NAME-001), and calls of two homograph
    // subprograms of one region are ambiguous (12.5, TYPE-002). Each unit is
    // its own design: analysis rejects the design that holds it.
    const auto analyzed_alone = [](const std::string_view source_name,
                                   const std::string_view text,
                                   const std::string_view top) {
        auto parsed = fsim::frontend::parse_text(
            source_name, text, fsim::frontend::Language::Vhdl2008);
        assert(parsed.ok());
        return compile_and_elaborate(parsed.design, top);
    };
    const auto has_analysis_error = [](const auto& result,
                                       const std::string_view code,
                                       const std::string_view name) {
        return std::any_of(
            result.diagnostics.begin(), result.diagnostics.end(),
            [&](const auto& diagnostic) {
                return diagnostic.code == code
                    && diagnostic.message.find(name) != std::string::npos;
            });
    };

    const auto forward_generated_type = analyzed_alone(
        "generated-forward-type.vhd",
        R"(
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity generated_vhdl_forward_generated_type is
end entity;
architecture rtl of generated_vhdl_forward_generated_type is
begin
  selected: if true generate
    signal early_value : later_t;
    subtype later_t is bit;
  begin
  end generate selected;
end architecture;
)",
        "vhdl:work.generated_vhdl_forward_generated_type(rtl)");
    assert(!forward_generated_type.ok());
    assert(has_analysis_error(
        forward_generated_type, "FSIM-VHDL-NAME-001", "'later_t'"));

    const auto duplicate_generated_callable = analyzed_alone(
        "generated-duplicate-callable.vhd",
        R"(
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity generated_vhdl_duplicate_callable is
  port (observed : out integer);
end entity;
architecture rtl of generated_vhdl_duplicate_callable is
begin
  selected: if true generate
    function adjust(value : integer) return integer is
    begin
      return value + 1;
    end function adjust;
    function adjust(value : integer) return integer is
    begin
      return value + 2;
    end function adjust;
    procedure drive(variable value : out integer) is
    begin
      value := 1;
    end procedure drive;
    procedure drive(variable value : out integer) is
    begin
      value := 2;
    end procedure drive;
  begin
    worker: process
    begin
      observed <= adjust(0);
      drive(observed);
      wait;
    end process;
  end generate selected;
end architecture;
)",
        "vhdl:work.generated_vhdl_duplicate_callable(rtl)");
    // IEEE 1076-2019 12.3, 4.5.1: the second ADJUST and DRIVE are
    // homographs of the first in the generate's declarative region.
    assert(!duplicate_generated_callable.ok());
    assert(has_analysis_error(
        duplicate_generated_callable, "FSIM-VHDL-NAME-004", "'adjust'"));
    assert(has_analysis_error(
        duplicate_generated_callable, "FSIM-VHDL-NAME-004", "'drive'"));

    const auto forward_generated_callable = analyzed_alone(
        "generated-forward-callable.vhd",
        R"(
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity generated_vhdl_forward_callable is
  port (observed : out integer);
end entity;
architecture rtl of generated_vhdl_forward_callable is
begin
  selected: if true generate
    function early(value : integer) return integer is
    begin
      return later(value);
    end function early;
    function later(value : integer) return integer is
    begin
      return value + 1;
    end function later;
  begin
    observed <= early(1);
  end generate selected;
end architecture;
)",
        "vhdl:work.generated_vhdl_forward_callable(rtl)");
    assert(!forward_generated_callable.ok());
    assert(has_analysis_error(
        forward_generated_callable, "FSIM-VHDL-NAME-001", "'later'"));

    const auto forward_generated_generic_callable = analyzed_alone(
        "generated-forward-generic-callable.vhd",
        R"(
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity generated_vhdl_forward_generic_callable is
  port (observed : out integer);
end entity;
architecture rtl of generated_vhdl_forward_generic_callable is
begin
  selected: if true generate
    function mapped is new later
      generic map (amount => 1);
    generic (amount : natural := 0)
    function later(value : integer) return integer is
    begin
      return value + amount;
    end function later;
  begin
    observed <= mapped(1);
  end generate selected;
end architecture;
)",
        "vhdl:work.generated_vhdl_forward_generic_callable(rtl)");
    assert(!forward_generated_generic_callable.ok());
    assert(has_analysis_error(
        forward_generated_generic_callable, "FSIM-VHDL-NAME-001", "'later'"));

    auto unevaluable_generate_design = generated_design;
    const auto unevaluable_unit = std::find_if(
        unevaluable_generate_design.units.begin(),
        unevaluable_generate_design.units.end(),
        [](const auto& unit) {
          return unit.name == "generated_sv_true";
        });
    assert(unevaluable_unit != unevaluable_generate_design.units.end());
    assert(!unevaluable_unit->generate_regions.empty());
    unevaluable_unit->generate_regions.front().condition.text =
        "MISSING_GENERATE_CONSTANT";
    const auto unevaluable_generate =
        compile_and_elaborate(
            unevaluable_generate_design,
            "sv:work.generated_sv_true");
    assert(!unevaluable_generate.ok());
    assert(has_diagnostic(
        unevaluable_generate, "FSIM-ELAB-GEN-001"));

    const auto generated_loop_unit =
        [](fsim::frontend::ParsedDesign& design)
        -> fsim::frontend::DesignUnit& {
          const auto found = std::find_if(
              design.units.begin(),
              design.units.end(),
              [](const auto& unit) {
                return unit.name == "generated_sv_loop";
              });
          assert(found != design.units.end());
          assert(!found->generate_regions.empty());
          return *found;
        };
    auto invalid_loop_initial_design = generated_design;
    auto& invalid_loop_initial =
        generated_loop_unit(invalid_loop_initial_design)
            .generate_regions.front()
            .initial;
    invalid_loop_initial.kind =
        fsim::frontend::ExpressionKind::Identifier;
    invalid_loop_initial.text = "MISSING_LOOP_INITIAL";
    invalid_loop_initial.operands.clear();
    const auto invalid_loop_initial_result =
        compile_and_elaborate(
            invalid_loop_initial_design,
            "sv:work.generated_sv_loop");
    assert(!invalid_loop_initial_result.ok());
    assert(has_diagnostic(
        invalid_loop_initial_result, "FSIM-ELAB-GEN-002"));

    auto invalid_loop_condition_design = generated_design;
    auto& invalid_loop_condition =
        generated_loop_unit(invalid_loop_condition_design)
            .generate_regions.front()
            .condition;
    invalid_loop_condition.kind =
        fsim::frontend::ExpressionKind::Identifier;
    invalid_loop_condition.text = "MISSING_LOOP_CONDITION";
    invalid_loop_condition.operands.clear();
    const auto invalid_loop_condition_result =
        compile_and_elaborate(
            invalid_loop_condition_design,
            "sv:work.generated_sv_loop");
    assert(!invalid_loop_condition_result.ok());
    assert(has_diagnostic(
        invalid_loop_condition_result, "FSIM-ELAB-GEN-003"));

    const std::vector<fsim::elaboration::Binding>
        first_generated_loop_binding{
            {"generated_sv_loop.lanes[0].child",
             "vhdl:work.generated_vhdl_internal_leaf(rtl)",
             std::nullopt},
        };
    auto stalled_loop_design = generated_design;
    auto& stalled_iteration =
        generated_loop_unit(stalled_loop_design)
            .generate_regions.front()
            .iteration;
    stalled_iteration.kind =
        fsim::frontend::ExpressionKind::Identifier;
    stalled_iteration.text = "i";
    stalled_iteration.operands.clear();
    const auto stalled_loop =
        compile_and_elaborate(
            stalled_loop_design,
            "sv:work.generated_sv_loop",
            first_generated_loop_binding);
    assert(!stalled_loop.ok());
    assert(has_diagnostic(stalled_loop, "FSIM-ELAB-GEN-006"));

    const auto cycling_loop_design = fsim::frontend::parse_text(
        "cycling-generate.sv",
        R"(
module cycling_generate;
  for (genvar i = 0; i < 2; i = 1 - i) begin : lane
    logic selected;
  end
endmodule
)",
        fsim::frontend::Language::SystemVerilog2017);
    assert(cycling_loop_design.ok());
    const auto cycling_loop = compile_and_elaborate(
        cycling_loop_design.design, "cycling_generate");
    assert(!cycling_loop.ok());
    assert(has_diagnostic(cycling_loop, "FSIM-ELAB-GEN-014"));

    auto invalid_loop_iteration_design = generated_design;
    auto& invalid_loop_iteration =
        generated_loop_unit(invalid_loop_iteration_design)
            .generate_regions.front()
            .iteration;
    invalid_loop_iteration.kind =
        fsim::frontend::ExpressionKind::Identifier;
    invalid_loop_iteration.text = "MISSING_LOOP_ITERATION";
    invalid_loop_iteration.operands.clear();
    const auto invalid_loop_iteration_result =
        compile_and_elaborate(
            invalid_loop_iteration_design,
            "sv:work.generated_sv_loop",
            first_generated_loop_binding);
    assert(!invalid_loop_iteration_result.ok());
    assert(has_diagnostic(
        invalid_loop_iteration_result, "FSIM-ELAB-GEN-005"));

    const auto shadowed_loop =
        compile_and_elaborate(
            generated_design,
            "sv:work.generated_shadow_loop");
    assert(!shadowed_loop.ok());
    assert(has_diagnostic(
        shadowed_loop, "FSIM-ELAB-GEN-007"));

    const auto generated_case_unit =
        [](fsim::frontend::ParsedDesign& design)
        -> fsim::frontend::DesignUnit& {
          const auto found = std::find_if(
              design.units.begin(),
              design.units.end(),
              [](const auto& unit) {
                return unit.name
                    == "generated_sv_case_selected";
              });
          assert(found != design.units.end());
          assert(!found->generate_regions.empty());
          return *found;
        };
    auto invalid_case_selector_design = generated_design;
    auto& invalid_case_selector =
        generated_case_unit(invalid_case_selector_design)
            .generate_regions.front()
            .condition;
    invalid_case_selector.kind =
        fsim::frontend::ExpressionKind::Identifier;
    invalid_case_selector.text = "MISSING_CASE_SELECTOR";
    invalid_case_selector.operands.clear();
    const auto invalid_case_selector_result =
        compile_and_elaborate(
            invalid_case_selector_design,
            "sv:work.generated_sv_case_selected");
    assert(!invalid_case_selector_result.ok());
    assert(has_diagnostic(
        invalid_case_selector_result, "FSIM-ELAB-GEN-008"));

    auto invalid_case_choice_design = generated_design;
    auto& invalid_case_choice =
        generated_case_unit(invalid_case_choice_design)
            .generate_regions.front()
            .alternatives.front()
            .choices.front();
    invalid_case_choice.left.kind =
        fsim::frontend::ExpressionKind::Identifier;
    invalid_case_choice.left.text = "MISSING_CASE_CHOICE";
    invalid_case_choice.left.operands.clear();
    const auto invalid_case_choice_result =
        compile_and_elaborate(
            invalid_case_choice_design,
            "sv:work.generated_sv_case_selected");
    assert(!invalid_case_choice_result.ok());
    assert(has_diagnostic(
        invalid_case_choice_result, "FSIM-ELAB-GEN-009"));

    auto overlapping_case_design = generated_design;
    auto& overlapping_choice =
        generated_case_unit(overlapping_case_design)
            .generate_regions.front()
            .alternatives.front()
            .choices.front();
    overlapping_choice.left.text = "2";
    const auto overlapping_case =
        compile_and_elaborate(
            overlapping_case_design,
            "sv:work.generated_sv_case_selected");
    // Two items may match: the first one's block is generated (IEEE
    // 1800-2023 27.5), here `zero` of the choices 2 and 1, 2.
    assert(overlapping_case.ok());
    assert(!has_diagnostic(
        overlapping_case, "FSIM-ELAB-GEN-010"));
    assert(overlapping_case.design->find_signal(
        "generated_sv_case_selected.zero.child.q"));
    assert(!overlapping_case.design->find_signal(
        "generated_sv_case_selected.selected.child.q"));

    auto unmatched_case_design = generated_design;
    const auto unmatched_case_unit = std::find_if(
        unmatched_case_design.units.begin(),
        unmatched_case_design.units.end(),
        [](const auto& unit) {
          return unit.name == "generated_sv_case_default";
        });
    assert(unmatched_case_unit != unmatched_case_design.units.end());
    auto& unmatched_alternatives =
        unmatched_case_unit->generate_regions.front().alternatives;
    unmatched_alternatives.erase(
        std::remove_if(
            unmatched_alternatives.begin(),
            unmatched_alternatives.end(),
            [](const auto& alternative) {
              return alternative.is_default;
            }),
        unmatched_alternatives.end());
    const auto unmatched_case =
        compile_and_elaborate(
            unmatched_case_design,
            "sv:work.generated_sv_case_default");
    assert(unmatched_case.ok());
    assert(unmatched_case.design->specializations().size() == 1);

    auto generated_class_design = fsim::frontend::parse_verilog(
        fsim::frontend::SourceText{
            "generated-class.sv",
            R"(
module generated_class_revision;
  logic [7:0] observed;
  if (1) begin
    interface class Contract;
      pure virtual function int value();
    endclass
    class Worker implements Contract;
      virtual function int value();
        return 13;
      endfunction
    endclass
    Worker worker;
    initial begin
      worker = new;
      observed = worker.value();
    end
  end else begin
    class Inactive extends Missing;
    endclass
  end
endmodule
)",},
        fsim::frontend::StandardRevision::SystemVerilog2023);
    assert(generated_class_design.ok());
    std::vector<fsim::frontend::Diagnostic> class_diagnostics;
    assert(fsim::frontend::resolve_systemverilog_classes(
        generated_class_design.design, class_diagnostics));
    const auto generated_class = compile_and_elaborate(
        generated_class_design.design, "generated_class_revision");
    if (!generated_class.ok()) {
        for (const auto& diagnostic : generated_class.diagnostics) {
            std::cerr << diagnostic.code << ": "
                      << diagnostic.message << '\n';
        }
    }
    assert(generated_class.ok());
    const auto observed = generated_class.design->find_signal("observed");
    assert(observed);
    assert(std::ranges::any_of(
        generated_class.design->processes(),
        [](const auto& process) {
          return std::ranges::any_of(
                     process.operations,
                     [](const auto& operation) {
                       return fsim::runtime::simir::operation_holds<
                           fsim::runtime::simir::ClassAllocate>(operation);
                     })
              && std::ranges::any_of(
                  process.operations,
                  [](const auto& operation) {
                    // A method whose target is statically known lowers to
                    // a direct SimIR call (class function lowering).
                    return fsim::runtime::simir::operation_holds<
                               fsim::runtime::simir::ClassMethodCall>(
                               operation)
                        || fsim::runtime::simir::operation_holds<
                            fsim::runtime::simir::Call>(operation);
                  });
        }));
}

} // namespace fsim::tests::elaboration

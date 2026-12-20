-- fsim-expect: FSIM-ELAB-VHPROC-018 std=1993 lines=10-25
-- fsim-expect: FSIM-ELAB-VHPROC-018 std=1993 lines=28-43
-- fsim-expect: FSIM-ELAB-VHPROC-018 std=1993 lines=46-61
-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 std=1993 lines=64-69
-- fsim-expect: FSIM-ELAB-VHSUBTYPE-002 std=1993 lines=72-86
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 5 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== vhdl_mode_in_variable_expression_actual_rejected_batch58 ====
-- An explicit expression equal to the default is still not a variable actual.
entity vhdl_mode_in_variable_expression_actual_rejected_batch58 is
end entity;

architecture sim of vhdl_mode_in_variable_expression_actual_rejected_batch58 is
begin
  process
    procedure consume(variable value : in integer := 7) is
    begin
      null;
    end procedure;
  begin
    consume(7);
    wait;
  end process;
end architecture;

-- ==== vhdl_mode_inout_expression_actual_rejected_batch58 ====
-- INOUT variable formals still require writable actuals.
entity vhdl_mode_inout_expression_actual_rejected_batch58 is
end entity;

architecture sim of vhdl_mode_inout_expression_actual_rejected_batch58 is
begin
  process
    procedure update(variable value : inout integer) is
    begin
      value := value + 1;
    end procedure;
  begin
    update(12);
    wait;
  end process;
end architecture;

-- ==== vhdl_mode_out_expression_actual_rejected_batch58 ====
-- OUT variable formals still require writable actuals.
entity vhdl_mode_out_expression_actual_rejected_batch58 is
end entity;

architecture sim of vhdl_mode_out_expression_actual_rejected_batch58 is
begin
  process
    procedure produce(variable value : out integer) is
    begin
      value := 1;
    end procedure;
  begin
    produce(12);
    wait;
  end process;
end architecture;

-- ==== vhdl_object_range_package_constant ====
-- IEEE 1076-1993 3.1, 4.3.1.1 (2019 5.2.1, 6.4.2.2): the locally static
-- range constraint 0 to 7 of a package constant is not compatible with
-- POSITIVE (1 to INTEGER'HIGH): 0 does not belong to it.
package vhdl_object_range_package_constant is
  constant k : positive range 0 to 7 := 1;
end package;

-- ==== vhdl_object_range_process_variable ====
-- IEEE 1076-1993 3.1, 4.2 (2019 5.2.1, 6.3): the locally static range
-- constraint 0 to 7 of a process variable is not compatible with POSITIVE
-- (1 to INTEGER'HIGH): 0 does not belong to it.
entity vhdl_object_range_process_variable is
end entity;

architecture sim of vhdl_object_range_process_variable is
begin
  p : process is
    variable v : positive range 0 to 7;
  begin
    v := 2;
    wait;
  end process;
end architecture;

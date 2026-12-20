-- fsim-expect: FSIM-VHDL-NAME-004 std=1993 lines=11-23
-- fsim-expect: FSIM-VHDL-NAME-001 std=1993 lines=26-41
-- fsim-expect: FSIM-VHDL-NAME-001 std=1993 lines=44-57
-- fsim-expect: FSIM-VHDL-NAME-001 std=1993 lines=60-71
-- fsim-expect: FSIM-VHDL-NAME-003 std=1993 lines=74-91
-- fsim-expect: FSIM-VHDL-NAME-002 std=1993 lines=94-123
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 6 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== d7_duplicate_variable ====
-- IEEE 1076-2019 12.3: two variables of one declarative region are not homographs.
entity d7_duplicate_variable is
end entity;

architecture a of d7_duplicate_variable is
begin
  process
    variable v : integer := 0;
    variable v : integer := 1;
  begin
    wait;
  end process;
end architecture;

-- ==== loop_parameter_scope ====
-- IEEE 1076-2008 12.2: a loop parameter is visible only within its loop.
entity loop_parameter_scope is
end entity;

architecture a of loop_parameter_scope is
begin
  process
    variable q : integer;
  begin
    for i in 1 to 3 loop
      q := i;
    end loop;
    q := i;
    wait;
  end process;
end architecture;

-- ==== undeclared_choice ====
-- IEEE 1076-2008 10.9: a case choice is a value of the selector's type.
entity undeclared_choice is
end entity;

architecture a of undeclared_choice is
  type day is (sun, mon);
  signal s_day : day := sun;
  signal j : integer;
begin
  with s_day select
    j <= 1 when sun,
         0 when element,
         3 when others;
end architecture;

-- ==== undeclared_procedure ====
-- IEEE 1076-2008 10.7: a procedure call names a visible procedure.
entity undeclared_procedure is
end entity;

architecture a of undeclared_procedure is
begin
  process
  begin
    missing_procedure;
    wait;
  end process;
end architecture;

-- ==== vb3_entity_prefix_architecture_declaration_1993 ====
-- IEEE 1076-1993 6.3: an expanded name whose prefix denotes an entity
-- interface selects only a declaration that occurs immediately within that
-- entity interface; the architecture body's declarations are selectable
-- through the entity name only from VHDL-2008 on (1076-2008 8.3, 12.3).
-- Vivado xsim 2025.2.1 (xvhdl, VHDL-93): VRFC 10-2990 "'outer' is not
-- declared in 'vb3_entity_prefix_architecture_declaration_1993'".
entity vb3_entity_prefix_architecture_declaration_1993 is
end entity;

architecture t of vb3_entity_prefix_architecture_declaration_1993 is
    signal outer : bit := '1';
begin
    process
    begin
        assert vb3_entity_prefix_architecture_declaration_1993.outer = '1' severity failure;
        wait;
    end process;
end architecture;

-- ==== vhdl_use_visible_type_function_ambiguity_batch59 ====
-- IEEE 1076-1993 12.3: a type mark is ambiguous when same-named type and
-- function declarations are potentially visible from separate packages.
package enum_type_pkg is
  type mc is (low, high);
end package;

package function_pkg is
  function mc return boolean;
end package;

package body function_pkg is
  function mc return boolean is
  begin
    return false;
  end function;
end package body;

use work.enum_type_pkg.all;
use work.function_pkg.all;
entity vhdl_use_visible_type_function_ambiguity_batch59 is
end entity;

architecture test of vhdl_use_visible_type_function_ambiguity_batch59 is
begin
  check : process
    variable value : mc;
  begin
    wait;
  end process;
end architecture;

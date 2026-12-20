-- fsim-expect: FSIM-VHDL-SEM-130 std=1993 lines=15-25
-- fsim-expect: FSIM-VHDL-SEM-127 std=1993 lines=28-40
-- fsim-expect: FSIM-VHDL-SEM-128 std=1993 lines=43-52
-- fsim-expect: FSIM-VHDL-LEX-002 std=1993 lines=55-57
-- fsim-expect: FSIM-VHDL-PARSE-297 std=1993 lines=60-72
-- fsim-expect: FSIM-FE-VHCONFIG-002 std=1993 lines=75-115
-- fsim-expect: FSIM-VHDL-SEM-129 std=1993 lines=118-138
-- fsim-expect: FSIM-FE-VHCONFIG-002 std=1993 lines=141-186
-- fsim-expect: FSIM-VHDL-SEM-123 std=1993 lines=189-192
-- fsim-expect: FSIM-VHDL-SEM-123 std=1993 lines=195-204
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 10 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== deferred_constant_early ====
-- IEEE 1076-2008 4.8: a deferred constant is not named in a constant
-- declaration before its full declaration.
package deferred_constant_early is
  constant first : integer;
  constant second : integer;
end package;

package body deferred_constant_early is
  constant first : integer := second;
  constant second : integer := 1;
end package body;

-- ==== guard_assignment ====
-- IEEE 1076-1993 9.1: the implicit GUARD signal of a guarded block has no
-- sources.
entity guard_assignment is
end entity;

architecture a of guard_assignment is
  signal p : boolean := true;
begin
  b : block (p)
  begin
    guard <= p;
  end block;
end architecture;

-- ==== integer_guard ====
-- IEEE 1076-1993 9.1: a block guard expression is BOOLEAN.
entity integer_guard is
end entity;

architecture a of integer_guard is
begin
  b : block (1 + 2)
  begin
  end block;
end architecture;

-- ==== reserved_unit_name ====
-- IEEE 1076-1993 13.9: the reserved word ALL cannot name a design unit.
entity all is
end all;

-- ==== signed_factor ====
-- IEEE 1076-2008 9.1: a sign may only begin a simple expression.
entity signed_factor is
end entity;

architecture a of signed_factor is
begin
  process
    variable n : integer := 6;
  begin
    n := n / -2;
    wait;
  end process;
end architecture;

-- ==== tc847_nested_component_block_architecture_mismatch_batch59 ====
-- IEEE 1076-1993 1.3.1: a nested block configuration under a component
-- configuration must name the architecture selected by the binding.
entity and2g is
end and2g;

architecture behavior of and2g is
begin
end behavior;

entity full_adder is
end full_adder;

architecture structural of full_adder is
  component and2
  end component;
begin
  C1: and2;
end structural;

entity c01s03b01x00p08n01i00847ent is
end c01s03b01x00p08n01i00847ent;

architecture c01s03b01x00p08n01i00847arch
    of c01s03b01x00p08n01i00847ent is
  component adder
  end component;
begin
  A1: adder;
end c01s03b01x00p08n01i00847arch;

configuration c01s03b01x00p08n01i00847cfg
    of c01s03b01x00p08n01i00847ent is
  for c01s03b01x00p08n01i00847arch
    for A1: adder use entity work.full_adder(structural);
      for bad_block_spec
        for C1: and2 use entity work.and2g(behavior);
        end for;
      end for;
    end for;
  end for;
end c01s03b01x00p08n01i00847cfg;

-- ==== unguarded_guarded_target ====
-- IEEE 1076-2008 11.6: a guarded signal is the target only of a guarded
-- concurrent signal assignment.
entity unguarded_guarded_target is
end entity;

architecture a of unguarded_guarded_target is
  type bits is array (natural range <>) of bit;
  function any_one (drivers : bits) return bit is
  begin
    for i in drivers'range loop
      if drivers(i) = '1' then
        return '1';
      end if;
    end loop;
    return '0';
  end function;
  signal shared_line : any_one bit bus;
  signal source : bit;
begin
  shared_line <= source;
end architecture;

-- ==== vhdl_component_configuration_different_existing_architecture_batch59 ====
-- The block specification denotes an existing architecture, but not the
-- architecture selected by this component binding.
entity and2g_c9 is
end and2g_c9;

architecture behavior of and2g_c9 is
begin
end behavior;

entity full_adder_c9 is
end full_adder_c9;

architecture structural of full_adder_c9 is
  component and2
  end component;
begin
  C1: and2;
end structural;

architecture alternate of full_adder_c9 is
  component and2
  end component;
begin
  C1: and2;
end alternate;

entity configuration_subject is
end configuration_subject;

architecture top of configuration_subject is
  component adder
  end component;
begin
  A1: adder;
end top;

configuration configuration_subject_cfg of configuration_subject is
  for top
    for A1: adder use entity work.full_adder_c9(structural);
      for alternate
        for C1: and2 use entity work.and2g_c9(behavior);
        end for;
      end for;
    end for;
  end for;
end configuration_subject_cfg;

-- ==== vhdl_entity_end_name ====
-- IEEE 1076-1993 1.1: if a simple name appears at the end of an entity
-- declaration, it repeats the identifier of the entity declaration.
entity vhdl_entity_end_name is
end vhdl_entity_end_other;

-- ==== vhdl_package_end_name ====
-- IEEE 1076-1993 2.5: if a simple name appears at the end of a package
-- declaration, it repeats the package's simple name. `package bodyp is`
-- (vests tc3006) declares a package BODYP, whose end name P differs.
package p is
  constant x : real;
end p;

package bodyp is
  constant x1 : real := 1.0;
end p;

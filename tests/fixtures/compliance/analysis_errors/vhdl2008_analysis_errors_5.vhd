-- fsim-expect: FSIM-FE-VHSTD-003 std=2008 lines=16-24
-- fsim-expect: FSIM-VHDL-SEM-035 std=2008 lines=27-40
-- fsim-expect: FSIM-VHDL-SEM-002 std=2008 lines=43-56
-- fsim-expect: FSIM-VHDL-PSL-014 std=2008 once lines=59-73
-- fsim-expect: FSIM-VHDL-PSL-002 std=2008 once lines=76-90
-- fsim-expect: FSIM-VHDL-PSL-005 std=2008 once lines=93-109
-- fsim-expect: FSIM-VHDL-PSL-014 std=2008 once lines=112-126
-- fsim-expect: FSIM-VHDL-PSL-020 std=2008 once lines=129-143
-- fsim-expect: FSIM-VHDL-SEM-113 std=2008 lines=146-155
-- fsim-expect: FSIM-VHDL-SEM-131 std=2008 lines=158-175
-- fsim-expect: FSIM-VHDL-PARSE-029 std=2008 lines=178-195
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 11 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== t42_range_direction_2008 ====
-- IEEE 1076-2008 16.3 (p. 265-267) has no RANGE_DIRECTION (added by IEEE 1076-2019 16.3, p. 288).
-- Expected: FSIM-FE-VHSTD-003 (the front end rejects the predefined RANGE_DIRECTION type before 2019).
-- fsim-standard: 2008
entity t42 is
end entity;
architecture a of t42 is
  constant a : range_direction := ascending;
begin
end architecture;

-- ==== t62_record_element_duplicate_case ====
-- IEEE 1076-2019 15.4.2, 5.3.3: basic identifiers differing only in case
-- are the same identifier, so the elements f and F of one record type are
-- a duplicate declaration. Vivado xsim 2025.2.1 rejects it too.
-- Expected: FSIM-VHDL-SEM-035.
-- fsim-standard: 2008
entity t62 is
end entity;
architecture rtl of t62 is
  type rec is record
    f : integer;
    F : integer;
  end record;
begin
end architecture;

-- ==== k3_duplicate_port ====
-- IEEE 1076-2019 12.3: two ports of one entity are homographs; a reference to
-- the name cannot select either (moved from the direct-HIR lowering test's
-- ambiguous variant, which resolved names by spelling at elaboration).
entity k3_duplicate_port is
  port (a : in bit; q : out bit; q : out bit);
end entity;

architecture rtl of k3_duplicate_port is
begin
  drive : process (a)
  begin
    q <= a;
  end process;
end architecture;

-- ==== m45_psl_colon_range_vhdl_flavor ====
-- RANGE_SYM of the VHDL flavor is `to` (IEEE 1850-2010 4.3.2.7: `:` is the
-- Verilog and SystemVerilog flavors' RANGE_SYM), so `[*1:3]` in a VHDL PSL
-- repetition is not a range (F-K-V173, owner 11-28).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_colon_range_vhdl_flavor is
end entity;

architecture test of m45_psl_colon_range_vhdl_flavor is
  signal clk, req : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl sequence colon_range is {req = '1'[*1:3]};
begin
end architecture;

-- ==== m45_psl_def_sym_vhdl_flavor ====
-- DEF_SYM of the VHDL flavor is `is` (IEEE 1850-2010 4.3.2.9, Syntax 4-10:
-- SystemVerilog and Verilog `=`, GDL `:=`), so a VHDL PSL declaration
-- written with `=` lacks its DEF_SYM (F-K-V170).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_def_sym_vhdl_flavor is
end entity;

architecture test of m45_psl_def_sym_vhdl_flavor is
  signal clk, req : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl boolean requested = req = '1';
begin
end architecture;

-- ==== m45_psl_formal_name_first ====
-- A PSL formal parameter is a parameter kind followed by its identifiers,
-- and formals are separated by ';' (IEEE 1850-2010 6.5, Syntax 6-57:
-- Formal_Parameter ::= Param_Spec PSL_Identifier { , PSL_Identifier }). A
-- name-first formal with a VHDL subtype and a default (`count : natural :=
-- 2`) is not PSL (F-K-V168).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_formal_name_first is
end entity;

architecture test of m45_psl_formal_name_first is
  signal clk, req : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl sequence old_form(count : natural := 2) is {req = '1'};
begin
end architecture;

-- ==== m45_psl_ranged_eventually ====
-- eventually! takes no range (IEEE 1850-2010 6.2.1.3.3); the bounded
-- forms are next_e and next_a (6.2.1.4), so `eventually[1 to 3]` is not a
-- PSL property (F-K-V173, owner 11-28).
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_ranged_eventually is
end entity;

architecture test of m45_psl_ranged_eventually is
  signal clk, ack : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl property ranged is eventually[1 to 3] ack = '1';
begin
end architecture;

-- ==== m45_psl_vunit_instance_binding ====
-- A verification unit bound to a design module instance (a hierarchical HDL
-- name with a path separator, IEEE 1850-2010 7.2 Syntax 7-9) is not
-- supported; one bound to an entity or an entity and architecture is.
entity m45_psl_vunit_instance_binding is
end entity;

architecture test of m45_psl_vunit_instance_binding is
  signal clk : bit := '0';
begin
end architecture;

-- psl vunit by_instance (m45_psl_vunit_instance_binding.u1) {
-- psl   default clock is rising_edge(clk);
-- psl   never : assert always (clk = '0');
-- psl }

-- ==== vhdl_base_attribute_type_mark ====
-- IEEE 1076-2019 16.2.2: the attribute 'BASE "is allowed only as the
-- prefix of the name of another attribute"; it is no type mark of a
-- subtype indication (6.3).
entity vhdl_base_attribute_type_mark is
end entity;

architecture a of vhdl_base_attribute_type_mark is
  signal s : natural'base;
begin
end architecture;

-- ==== vhdl_local_package_process_signal ====
-- IEEE 1076-2008 4.7: "For a package declaration that appears in a
-- subprogram body, a process statement, or a protected type body, ... it is
-- an error if a signal declaration, a disconnection specification, or a PSL
-- declaration appears as a package declarative item of such a package
-- declaration."
entity vhdl_local_package_process_signal is
end entity;

architecture a of vhdl_local_package_process_signal is
begin
  process
    package proc_pkg is
      signal s : bit;
    end package;
  begin
    wait;
  end process;
end architecture;

-- ==== vhdl_qualified_allocator_constraint ====
-- IEEE 1076-2019 9.3.5, 9.3.7: the allocator `new qualified_expression`
-- writes a type mark before the apostrophe (type_mark ' ( expression )),
-- never a subtype indication with an index constraint; `new
-- bit_vector(1 to 3)` is the allocator `new subtype_indication`, which the
-- apostrophe cannot follow.
entity vhdl_qualified_allocator_constraint is
end entity;

architecture a of vhdl_qualified_allocator_constraint is
begin
  process
    type ptr is access bit_vector;
    variable p : ptr;
  begin
    p := new bit_vector(1 to 3)'("101");
    wait;
  end process;
end architecture;

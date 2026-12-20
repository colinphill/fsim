-- fsim-expect: FSIM-VHDL-TYPE-005 std=2008 lines=25-35
-- fsim-expect: FSIM-VHDL-NAME-004 std=2008 lines=38-51
-- fsim-expect: FSIM-VHDL-NAME-004 std=2008 lines=54-72
-- fsim-expect: FSIM-VHDL-NAME-004 std=2008 lines=75-95
-- fsim-expect: FSIM-VHDL-NAME-004 std=2008 lines=98-117
-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008 lines=120-125
-- fsim-expect: FSIM-VHDL-NAME-006 std=2008 lines=128-137
-- fsim-expect: FSIM-VHDL-NAME-006 std=2008 lines=140-159
-- fsim-expect: FSIM-VHDL-NAME-006 std=2008 lines=162-174
-- fsim-expect: FSIM-VHDL-NAME-005 std=2008 lines=177-192
-- fsim-expect: FSIM-VHDL-NAME-005 std=2008 lines=195-210
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 once lines=213-228
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 once lines=231-247
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 once lines=250-265
-- fsim-expect: FSIM-VHDL-NAME-011 std=2008 lines=268-281
-- fsim-expect: FSIM-VHDL-NAME-011 std=2008 lines=284-298
-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008 lines=301-312
-- fsim-expect: FSIM-VHDL-TYPE-006 std=2008 lines=315-330
-- fsim-expect: FSIM-VHDL-NAME-004 std=2008 lines=333-343
-- fsim-expect: FSIM-VHDL-NAME-001 std=2008 lines=346-371
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== k5_array_range_constraint ====
-- IEEE 1076-2019 5.2.1, 6.3: the bounds of a range constraint in a subtype
-- indication are of the base type of the type mark, and a range is a
-- range of a scalar type. BIT_VECTOR is an array type: it is constrained
-- by an index constraint, BIT_VECTOR(0 TO 3), not by RANGE 0 TO 3.
entity k5_array_range_constraint is
end entity;

architecture a of k5_array_range_constraint is
  subtype s is bit_vector range 0 to 3;
begin
end architecture;

-- ==== k5_enumeration_literal_function_homograph ====
-- IEEE 1076-2019 12.3, 5.2.2.1: an enumeration literal is a parameterless
-- function returning its type; a parameterless function X returning that
-- type in the same declarative region is its homograph.
entity k5_enumeration_literal_function_homograph is
end entity;

architecture a of k5_enumeration_literal_function_homograph is
  type e is (x, y);
  function x return e is
  begin
    return y;
  end function;
begin
end architecture;

-- ==== k5_overloadable_homograph_block ====
-- IEEE 1076-2019 12.3, 4.5.1: two subprograms immediately within the
-- declarative region of a block with the same designator and the same
-- parameter and result type profile are homographs (formal names are no
-- part of the profile).
entity k5_overloadable_homograph_block is
end entity;

architecture a of k5_overloadable_homograph_block is
begin
  b : block
    procedure p (x : integer) is
    begin
    end procedure;
    procedure p (y : integer) is
    begin
    end procedure;
  begin
  end block;
end architecture;

-- ==== k5_overloadable_homograph_generate ====
-- IEEE 1076-2019 12.3, 4.5.1: two functions immediately within the
-- declarative region of a generate statement whose parameter types have
-- the same base type (NATURAL is a subtype of INTEGER) and the same result
-- type are homographs.
entity k5_overloadable_homograph_generate is
end entity;

architecture a of k5_overloadable_homograph_generate is
begin
  g : for i in 0 to 1 generate
    function f (x : integer) return integer is
    begin
      return x;
    end function;
    function f (x : natural) return integer is
    begin
      return x + 1;
    end function;
  begin
  end generate;
end architecture;

-- ==== k5_overloadable_homograph_process ====
-- IEEE 1076-2019 12.3, 4.5.1: two functions with one profile immediately
-- within the declarative region of a process are homographs.
entity k5_overloadable_homograph_process is
end entity;

architecture a of k5_overloadable_homograph_process is
begin
  process
    function f (x : integer) return integer is
    begin
      return x;
    end function;
    function f (y : integer) return integer is
    begin
      return y;
    end function;
  begin
    wait;
  end process;
end architecture;

-- ==== k5_package_subtype_reconstrained ====
-- IEEE 1076-2019 5.3.2.2: an index constraint applies only to an
-- unconstrained array type; VEC_T is already constrained.
package k5_package_vector_types is
  subtype vec_t is bit_vector(3 downto 0);
  subtype re_t is vec_t(1 downto 0);
end package;

-- ==== k5_type_mark_enumeration_literal ====
-- IEEE 1076-2019 6.3: a type mark denotes a type or a subtype. The type
-- mark of the subtype declaration S denotes the enumeration literal RED.
entity k5_type_mark_enumeration_literal is
end entity;

architecture a of k5_type_mark_enumeration_literal is
  type color is (red, green);
  subtype s is red;
begin
end architecture;

-- ==== k5_type_mark_expanded_function ====
-- IEEE 1076-2019 6.3, 8.3: the expanded name used as the type mark of the
-- signal X denotes a function of package P, not a type or subtype.
package k5_type_mark_expanded_function_p is
  function f return integer;
end package;

package body k5_type_mark_expanded_function_p is
  function f return integer is
  begin
    return 1;
  end function;
end package body;

entity k5_type_mark_expanded_function is
end entity;

architecture a of k5_type_mark_expanded_function is
  signal x : work.k5_type_mark_expanded_function_p.f;
begin
end architecture;

-- ==== k5_type_mark_function ====
-- IEEE 1076-2019 6.3: a type mark denotes a type or a subtype; the type
-- mark of S denotes the function F.
entity k5_type_mark_function is
end entity;

architecture a of k5_type_mark_function is
  function f return integer is
  begin
    return 1;
  end function;
  subtype s is f;
begin
end architecture;

-- ==== k5_use_prefix_not_package ====
-- IEEE 1076-2019 12.4: a use clause's selected name identifies
-- declarations contained within the package or library its prefix
-- denotes. The prefix WORK.P.C denotes a constant, neither a library nor a
-- package.
package k5_use_prefix_not_package_p is
  constant c : integer := 1;
end package;

use work.k5_use_prefix_not_package_p.c.all;

entity k5_use_prefix_not_package is
end entity;

architecture a of k5_use_prefix_not_package is
begin
end architecture;

-- ==== k5_use_prefix_uninstantiated ====
-- IEEE 1076-2019 12.4: it is an error if the prefix of a selected name in
-- a use clause denotes an uninstantiated package (4.7: a package with a
-- generic clause).
package k5_use_prefix_uninstantiated_g is
  generic (n : integer);
  constant k : integer := n;
end package;

use work.k5_use_prefix_uninstantiated_g.all;

entity k5_use_prefix_uninstantiated is
end entity;

architecture a of k5_use_prefix_uninstantiated is
begin
end architecture;

-- ==== m44_psl_declaration_unresolved_name ====
-- A name in a PSL declaration's HDL Boolean denotes a declaration visible in
-- the declaring region (IEEE 1850-2010 5.1.2, IEEE 1076-2019 12.3): the
-- declaration is checked where it is declared, though no directive uses it
-- (gate BD2 wave m44 F-K-V123; formerly FSIM-VHDL-PSL-017).
library ieee;
use ieee.std_logic_1164.all;

entity m44_psl_declaration_unresolved_name is
end entity;

architecture test of m44_psl_declaration_unresolved_name is
  signal clk : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl property unresolved is always missing_name;
begin
end architecture;

-- ==== m45_psl_formal_call_unresolved_name ====
-- A name a PSL declaration's body applies to a formal (`missing_fn(a)`)
-- denotes a declaration visible in the declaring region (IEEE 1850-2010
-- 6.5, 5.1.2; IEEE 1076-2019 12.3): it is checked where the declaration is
-- written, though no directive instantiates it (F-K-V167). The formal itself
-- is no name of the region.
library ieee;
use ieee.std_logic_1164.all;

entity m45_psl_formal_call_unresolved_name is
end entity;

architecture test of m45_psl_formal_call_unresolved_name is
  signal clk : std_logic;
  -- psl default clock is rising_edge(clk);
  -- psl property unresolved_call(boolean a) is always missing_fn(a);
begin
end architecture;

-- ==== m45_psl_vunit_entity_binding_architecture_name ====
-- A verification unit bound to an entity (`vunit v (e)`) references the
-- names visible in the entity (IEEE 1850-2010 7.2, 7.2.1, 9.2): a signal
-- declared in an architecture of the entity is not one of them (F-K-V153).
entity m45_psl_vunit_entity_binding_architecture_name is
  port (clk : in bit);
end entity;

architecture test of m45_psl_vunit_entity_binding_architecture_name is
  signal inner : bit := '0';
begin
end architecture;

-- psl vunit entity_only (m45_psl_vunit_entity_binding_architecture_name) {
-- psl   default clock is rising_edge(clk);
-- psl   never : assert always (inner = '0');
-- psl }

-- ==== object_as_type_mark ====
-- IEEE 1076-2008 6.3, 8.3: a type mark denotes a type or a subtype; the
-- expanded name used as the type mark of subtype S denotes the constant C of
-- package P, an object. Its subtype is written C'SUBTYPE (16.2.2).
package object_as_type_mark_p is
  constant c : integer := 1;
end package;

entity object_as_type_mark is
end entity;

architecture a of object_as_type_mark is
  subtype s is work.object_as_type_mark_p.c;
begin
end architecture;

-- ==== signal_as_type_mark ====
-- IEEE 1076-2008 6.3: a type mark denotes a type or a subtype; the type mark
-- of the variable V denotes the signal S, an object (6.4.2.3). Its subtype
-- is written S'SUBTYPE (16.2.2).
entity signal_as_type_mark is
end entity;

architecture a of signal_as_type_mark is
  signal s : bit_vector(3 downto 0);
begin
  process
    variable v : s;
  begin
    wait;
  end process;
end architecture;

-- ==== vhdl_access_index_constraint_constrained ====
-- IEEE 1076-2008 5.3.2.2, 5.4.1, 6.3: an index constraint after the type mark
-- of an access type applies to its designated subtype, which must then be an
-- unconstrained array subtype; the designated subtype of ptr is already
-- BIT_VECTOR(3 downto 0).
entity vhdl_access_index_constraint_constrained is
end entity;

architecture a of vhdl_access_index_constraint_constrained is
    type ptr is access bit_vector(3 downto 0);
    subtype p8 is ptr(7 downto 0);
begin
end architecture;

-- ==== vhdl_access_subtype_index_constraint_again ====
-- IEEE 1076-2008 5.3.2.2, 5.4.1, 6.3: the access subtype p4 already
-- constrains its designated subtype, so a further index constraint after
-- its type mark is an error.
entity vhdl_access_subtype_index_constraint_again is
end entity;

architecture a of vhdl_access_subtype_index_constraint_again is
    type ptr is access bit_vector;
    subtype p4 is ptr(3 downto 0);
begin
    process
        variable p : p4(7 downto 0);
    begin
        wait;
    end process;
end architecture;

-- ==== vhdl_attribute_declaration_homograph ====
-- IEEE 1076-2019 12.3: two attribute declarations of one identifier
-- (basic identifiers ignore letter case, 15.4.2) immediately within the
-- same declarative region are homographs, which is an error.
entity vhdl_attribute_declaration_homograph is
end entity;

architecture a of vhdl_attribute_declaration_homograph is
  attribute weight : integer;
  attribute WEIGHT : bit;
begin
end architecture;

-- ==== vhdl_attribute_prefix_unit_not_visible ====
-- IEEE 1076-2019 8.6, 12.3, 12.4 (1076-1993 10.3, 10.4): the prefix of an
-- attribute name is a name resolved by visibility where it is written. The
-- use clause `use work.vhdl_apunv_pkg.all` makes the declarations of the
-- package potentially visible, not the package's own simple name; only
-- `use work.vhdl_apunv_pkg;` or the expanded name `work.vhdl_apunv_pkg`
-- would make the prefix denote the package. The bare prefix is not
-- visible, as `vhdl_apunv_pkg.c` would not be.
-- Expected outcome from the LRM; not verified on a commercial simulator.
package vhdl_apunv_pkg is
  constant c : integer := 3;
  attribute r : integer;
  attribute r of vhdl_apunv_pkg : package is 7;
end package;

use work.vhdl_apunv_pkg.all;
entity vhdl_attribute_prefix_unit_not_visible is
end entity;

architecture a of vhdl_attribute_prefix_unit_not_visible is
begin
  process
  begin
    assert vhdl_apunv_pkg'r = 7 report "r /= 7" severity failure;
    wait;
  end process;
end architecture;

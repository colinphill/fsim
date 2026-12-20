-- fsim-expect: FSIM-ELAB-VHALIAS-005 std=2008 lines=9-26
-- fsim-expect: FSIM-ELAB-VHALIAS-005 std=2008 lines=29-58
-- fsim-expect: FSIM-ELAB-VHALIAS-005 std=2008 lines=61-82
-- fsim-expect: FSIM-ELAB-VHALIAS-003 std=2008 lines=85-102
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 4 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== bf_vhdl_alias_name_dereference ====
-- IEEE 1076-2008 6.6.2 c), 8.1: the name an object alias aliases is a static
-- name; a name that dereferences an access value (PTR.ALL, 8.3) is none.
-- nvc 1.16 "aliased name is not static"; Vivado xsim 2025.2.1 VRFC 10-8737
-- "alias object must be a static name".
entity bf_vhdl_alias_name_dereference is
end entity;

architecture test of bf_vhdl_alias_name_dereference is
  type ptr_t is access string;
begin
  process
    variable ptr : ptr_t := new string'("abcd");
    alias x : string is ptr.all;
  begin
    report "x " & x;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_alias_name_formal_attribute_constant ====
-- IEEE 1076-2008 6.6.2 c), 8.1: the name an object alias aliases is a static
-- name. A constant declared in a subprogram is elaborated with each call
-- (14.6), so it is no globally static primary (9.4.3), and it is locally
-- static only when its initial value is (9.4.2 b)): V'HIGH of an
-- unconstrained formal is not, its subtype being the actual's (9.4.2 l),
-- 4.2.2.2). (Audit r44 F5: accepted.) nvc 1.16 "aliased name is not
-- static"; Vivado xsim 2025.2.1 VRFC 10-8737 "alias object must be a static
-- name".
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_alias_name_formal_attribute_constant is
end entity;

architecture test of bf_vhdl_alias_name_formal_attribute_constant is
  function high_element(v : std_logic_vector) return std_logic is
    constant hi : integer := v'high;
    alias x : std_logic is v(hi);
  begin
    return x;
  end function;
  signal s : std_logic_vector(7 downto 0) := x"A5";
begin
  process
  begin
    wait for 1 ns;
    report std_logic'image(high_element(s));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_alias_name_formal_index ====
-- IEEE 1076-2008 6.6.2 c), 8.1, 9.4.3, 14.6: the name an object alias
-- aliases is a static name, each index in it a static expression. A formal
-- of a subprogram is dynamically elaborated: no globally static primary, nor
-- a locally static one, so V(K) is no static name. (Audit r43: accepted,
-- the element chosen at each use.) nvc 1.16 "aliased name is not static";
-- Vivado xsim 2025.2.1 VRFC 10-8737 "alias object must be a static name".
entity bf_vhdl_alias_name_formal_index is
end entity;

architecture test of bf_vhdl_alias_name_formal_index is
  procedure p(constant v : in string; constant k : in integer) is
    alias e : character is v(k);
  begin
    report "e " & e;
  end procedure;
begin
  process
  begin
    p("abcd", 2);
    wait;
  end process;
end architecture;

-- ==== vb3b_alias_object_element_mismatch ====
-- IEEE 1076-2008 6.6.2 c) 2), 14.4.2.6: the view an object alias's subtype
-- indication specifies includes a matching element for each element of the
-- object; bit_vector(1 to 3) has three elements for the two of S.
-- Vivado xsim 2025.2.1: VRFC 10-8738 "alias target name does not have the
-- same number of elements as the alias subtype".
entity vb3b_alias_object_element_mismatch is
end entity;

architecture test of vb3b_alias_object_element_mismatch is
  signal s : bit_vector(1 to 2) := "01";
  alias a : bit_vector(1 to 3) is s;
begin
  process
  begin
    report "elaborated";
    wait;
  end process;
end architecture;

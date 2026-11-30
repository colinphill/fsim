-- fsim: top=vhdl_generic_elaborated_composite(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.6.2, 11.8, 14.4.2.1: the value of a generic constant is
-- the value of its actual, whatever its composite type: BIT_VECTOR,
-- STD_LOGIC_VECTOR, a record of INTEGER and BIT elements, an array of
-- BOOLEAN. An element of such a generic is globally static, so it selects an
-- if-generate branch of the instance and sizes an array there; a process
-- reads the same values, and those of BOOLEAN_VECTOR and STRING generics.
-- Values verified on Vivado xsim 2025.2.1.
package vhdl_generic_elaborated_composite_pkg is
  type rec is record
    a : integer;
    b : bit;
  end record;
  type bool_array is array (natural range <>) of boolean;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_generic_elaborated_composite_pkg.all;

entity vhdl_generic_elaborated_composite_cell is
  generic (bv : bit_vector(0 to 3) := "0000";
           sl : std_logic_vector(3 downto 0) := "0000";
           r  : rec := (0, '0');
           bo : boolean_vector(1 to 2) := (false, false);
           st : string(1 to 3) := "aaa";
           ba : bool_array(0 to 2) := (false, false, false));
end entity;

architecture sim of vhdl_generic_elaborated_composite_cell is
  constant n : integer := r.a + 1;
  signal v : bit_vector(1 to n);
begin
  g1 : if bv(1) = '1' and bv(0) = '0' and bv(3) = '1' generate
    process begin report "bv ok"; wait; end process;
  end generate;
  g2 : if sl(2) = '1' and sl(0) = '0' and sl(3) = '0' generate
    process begin report "sl ok"; wait; end process;
  end generate;
  g3 : if r.a = 7 and r.b = '1' generate
    process begin report "r ok"; wait; end process;
  end generate;
  g4 : if ba(1) and not ba(0) and ba(2) generate
    process begin report "ba ok"; wait; end process;
  end generate;
  process
  begin
    report "bv=" & to_string(bv) & " sl=" & to_string(sl)
      & " r.a=" & integer'image(r.a) & " r.b=" & bit'image(r.b)
      & " bo=" & boolean'image(bo(1)) & boolean'image(bo(2))
      & " st=" & st & " ba=" & boolean'image(ba(0)) & boolean'image(ba(1))
      & boolean'image(ba(2)) & " vlen=" & integer'image(v'length);
    assert bv = "0101" and sl = "0100" and r.a = 7 and r.b = '1'
      and bo = (false, true) and st = "xyz" and ba = (false, true, true)
      and v'length = 8
      report "FAIL generic values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_generic_elaborated_composite_pkg.all;

entity vhdl_generic_elaborated_composite is
end entity;

architecture sim of vhdl_generic_elaborated_composite is
begin
  u : entity work.vhdl_generic_elaborated_composite_cell
    generic map (bv => (0 => '0', 1 => '1', 2 => '0', 3 => '1'),
                 sl => ('0', '1', '0', '0'),
                 r => (a => 7, b => '1'),
                 bo => (false, true),
                 st => ('x', 'y', 'z'),
                 ba => (false, true, true));
end architecture;

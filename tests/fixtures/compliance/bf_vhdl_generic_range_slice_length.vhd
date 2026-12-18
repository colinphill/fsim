-- fsim: top=bf_vhdl_generic_range_slice_length(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice by a generic's range attribute (`c(g'RANGE)`, IEEE 1076-2008
-- 8.5) has the length of that range (16.2.3). Folded where the generic is
-- known, it was taken for an indexed name, so its 'LENGTH was its element
-- type's: 9 for a STD_LOGIC_VECTOR prefix (STD_ULOGIC has nine values).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_generic_range_slice_length is
  generic (
    g24 : std_logic_vector(2 to 4) := "0Z1";
    gd : std_logic_vector(5 downto 3) := "01Z";
    gb : bit_vector(6 to 7) := "01");
end entity;

architecture sim of bf_vhdl_generic_range_slice_length is
  constant c8 : std_logic_vector(1 to 8) := "10XZ01UH";
  constant u8 : std_ulogic_vector(1 to 8) := "10XZ01UH";
  constant k : integer := c8(g24'range)'length;
  signal s8 : std_logic_vector(1 to 8) := "10XZ01UH";
begin
  process
    variable errors : natural := 0;
    variable v8 : std_logic_vector(1 to 8) := "10XZ01UH";
    variable n : integer;

    procedure check(what : string; got, want : integer) is
    begin
      if got /= want then
        report what & ": got " & integer'image(got) & ", expected "
          & integer'image(want) severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    n := c8(g24'range)'length;
    check("constant slice length", n, 3);
    check("constant declaration", k, 3);
    check("variable slice length", v8(g24'range)'length, 3);
    check("signal slice length", s8(g24'range)'length, 3);
    check("std_ulogic_vector slice length", u8(g24'range)'length, 3);
    check("reverse range length", c8(gd'reverse_range)'length, 3);
    check("other generic's range length", c8(gb'range)'length, 2);
    check("slice left", c8(g24'range)'left, 2);
    check("slice right", c8(g24'range)'right, 4);
    check("length plus one", c8(g24'range)'length + 1, 4);
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

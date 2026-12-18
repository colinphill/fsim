-- fsim: top=bf_vhdl_static_length_logical_runtime_slice_value(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A logical operator with one operand of static length and the other a slice
-- whose bounds only run time gives has that length (9.2.2): its value is an
-- operand of TO_STRING, of a concatenation and a case expression.
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_static_length_logical_runtime_slice_value is end;
architecture sim of bf_vhdl_static_length_logical_runtime_slice_value is
  constant c3 : bit_vector(1 to 3) := "101"; constant cl3 : std_logic_vector(1 to 3) := "10X";
begin
  process
    variable vb : bit_vector(1 to 8) := "10110100"; variable vl : std_logic_vector(1 to 8) := "UX01ZWLH";
    variable p : integer := 5; variable q : integer := 7;
  begin
    assert to_string("101" or vb(p to q)) = "111" report "to_string" severity failure;
    assert to_string(cl3 or vl(p to q)) = "1XX" report "to_string std_logic" severity failure;
    assert to_string((c3 or vb(p to q)) & '1') = "1111" report "concatenation" severity failure;
    case c3 or vb(p to q) is
      when "111" => null;
      when others => report "case" severity failure;
    end case;
    report "PASS";
    wait;
  end process;
end architecture;

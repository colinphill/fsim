-- fsim: top=bf_vhdl_numeric_scalar_logical_runtime_slice_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- NUMERIC_STD's logical operators with a STD_ULOGIC operand return
-- UNSIGNED(L and STD_ULOGIC_VECTOR(R)), the STD_LOGIC_1164 result 1 to
-- L'LENGTH; NUMERIC_BIT's return UNSIGNED(L and BIT_VECTOR(R)), the
-- predefined operator's array operand range (9.2.2, 16.8.5). Operands are
-- slices whose bounds only run time gives.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_numeric_scalar_logical_runtime_slice_bounds is
end entity;
architecture sim of bf_vhdl_numeric_scalar_logical_runtime_slice_bounds is
  function rg(x : ieee.numeric_std.unsigned) return string is
  begin
    return integer'image(x'left) & ":" & integer'image(x'right) & "=" & to_string(x);
  end function;
  function rb(x : ieee.numeric_bit.unsigned) return string is
  begin
    return integer'image(x'left) & ":" & integer'image(x'right);
  end function;
  signal p : integer := 2;
  signal q : integer := 4;
begin
  process
    variable u : ieee.numeric_std.unsigned(7 downto 0) := "01010010";
    variable b : ieee.numeric_bit.unsigned(7 downto 0) := "01010010";
    variable failures : natural := 0;
    procedure check(got, want, tag : string) is
    begin
      if got /= want then
        report tag & ": got " & got & ", expected " & want severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    wait for 1 ns;
    check(rg(u(q downto p) or '1'), "1:3=111", "numeric_std array or scalar");
    check(rg('0' and u(q downto p)), "1:3=000", "numeric_std scalar and array");
    check(rg(u(q downto p) xor '1'), "1:3=011", "numeric_std xor scalar");
    check(rg(u(q downto p) and u(q - 1 downto p - 1)), "2:0=000", "numeric_std array and array");
    check(rb(ieee.numeric_bit."or"(b(q downto p), '1')), "4:2", "numeric_bit array or scalar");
    check(rb(ieee.numeric_bit."and"('1', b(q downto p))), "4:2", "numeric_bit scalar and array");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=bf_vhdl_std_logic_logical_runtime_slice_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The STD_LOGIC_1164 logical functions of STD_ULOGIC_VECTOR return
-- 1 to L'LENGTH (16.7) also for operands sliced with run-time bounds;
-- the predefined BIT_VECTOR operators keep the left operand's range (9.2.2).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_std_logic_logical_runtime_slice_bounds is
end entity;

architecture sim of bf_vhdl_std_logic_logical_runtime_slice_bounds is
  function lft(v : std_logic_vector) return integer is
  begin
    return v'left;
  end function;
  function lfb(v : bit_vector) return integer is
  begin
    return v'left;
  end function;
begin
  process
    variable sv : std_logic_vector(1 to 8) := "10111010";
    variable bv : bit_vector(1 to 8) := "10111010";
    variable p : integer := 5;
    variable q : integer := 7;
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check(lft(not sv(p to q)) = 1, "not left");
    check(lft(sv(p to q) and sv(1 to 3)) = 1, "and left");
    check((not sv(p to q)) = "010", "not value");
    check(lfb(not bv(p to q)) = 5, "bit not left");
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;

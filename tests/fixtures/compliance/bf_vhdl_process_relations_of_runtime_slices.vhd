-- fsim: top=bf_vhdl_process_relations_of_runtime_slices(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Relations and logical operations of slices with run-time bounds in a
-- process body and in a procedure without array formals: arrays of other
-- lengths are unequal (9.2.3), logical operations have their operands'
-- length (9.2.2), orderings compare element by element.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_process_relations_of_runtime_slices is
end entity;

architecture sim of bf_vhdl_process_relations_of_runtime_slices is
  constant l2 : bit_vector(1 to 2) := "10";
begin
  process
    variable v : bit_vector(1 to 8) := "10111010";
    variable sv : std_logic_vector(1 to 8) := "10111010";
    variable k : integer := 1;
    variable m : integer := 3;
    variable p : integer := 4;
    variable q : integer := 6;
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
    procedure u is
    begin
      check(not (v(k to m) = l2), "u = shorter");
      check(v(k to m) /= "1011", "u /= longer");
      check((v(k to m) or v(p to q)) = "111", "u or");
      check(not ((not v(k to m)) = v(k to m)), "u not");
    end procedure;
  begin
    check(not (v(k to m) = l2), "p = shorter");
    check(v(k to m) /= "1011", "p /= longer");
    check(v(k to m) = "101", "p = same length");
    check((v(k to m) or v(p to q)) = "111", "p or");
    check((v(k to m) and v(p to q)) = (v(p to q) and v(k to m)), "p and commutes");
    check((not v(k to m)) = "010", "p not");
    check(v(k to m) < v(p to q), "p <");
    check(not (v(p to q) <= v(k to m)), "p <=");
    check(sv(k to m) < sv(p to q), "slv <");
    check((sv(k to m) xor sv(p to q)) = "011", "slv xor");
    u;
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;

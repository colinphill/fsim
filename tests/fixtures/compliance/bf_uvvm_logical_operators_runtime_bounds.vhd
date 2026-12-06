-- fsim: top=bf_uvvm_logical_operators_runtime_bounds(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.2: the binary logical operators and NOT of
-- one-dimensional arrays whose lengths are known only when the subprogram
-- runs (bounds from variables): elements match by position from the left,
-- whatever the directions; the result has the left operand's index range;
-- an operand of static length mixes with one of run-time length. STD_ULOGIC
-- elements follow the STD_LOGIC_1164 tables, BIT and BOOLEAN 9.2.2. NOT of
-- an inout formal whose actual has run-time bounds writes the actual.
-- nvc 1.23.1 PASS; Vivado xsim 2025.2.1 PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_logical_operators_runtime_bounds is
end entity;

architecture t of bf_uvvm_logical_operators_runtime_bounds is
  type t_bools is array (natural range <>) of boolean;

  procedure flip(variable d : inout std_logic_vector) is
  begin
    d := not d;
  end procedure;

  procedure run(constant n : in natural; variable r : out string) is
    variable nn : natural := n;
    variable a : std_logic_vector(nn - 1 downto 0) := (others => '0');
    variable b : std_logic_vector(0 to nn - 1) := (others => '0');
    variable c : std_logic_vector(nn - 1 downto 0);
    variable x : bit_vector(nn - 1 downto 0) := (others => '0');
    variable y : bit_vector(nn - 1 downto 0);
    variable p, q : t_bools(1 to nn) := (others => false);
  begin
    a(nn - 1) := '1';
    a(0) := 'H';
    b(0) := '1';
    b(nn - 1) := 'X';
    c := a and b;
    r(1 to nn) := to_string(c);
    c := a or b;
    r(nn + 1 to 2 * nn) := to_string(c);
    c := a xor "1010";
    r(2 * nn + 1 to 3 * nn) := to_string(c);
    c := not (a nand b) nor a;
    r(3 * nn + 1 to 4 * nn) := to_string(c);
    c := a xnor b;
    r(4 * nn + 1 to 5 * nn) := to_string(c);
    flip(c);
    r(5 * nn + 1 to 6 * nn) := to_string(c);
    x(1) := '1';
    y := not x;
    y := y xor x;
    r(6 * nn + 1 to 7 * nn) := to_string(y);
    p(2) := true;
    q := p or not p;
    r(7 * nn + 1 to 8 * nn) := "FFFF";
    for i in q'range loop
      if q(i) then
        r(7 * nn + i) := 'T';
      end if;
    end loop;
  end procedure;
begin
  process
    variable r : string(1 to 32);
  begin
    run(4, r);
    assert r = "100X" & "1001" & "0011" & "0110" & "111X" & "000X" & "1111"
               & "TTTT"
      report "FAIL: " & r severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

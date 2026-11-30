-- fsim: top=m43_null_target_rhs_evaluated(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 9.3.4: the value of an assignment to a
-- null target, and a null actual, is still evaluated, so every function it
-- calls runs, including a parameterless call, TO_01, TO_X01, a reduction of
-- a null operand and the operands of a concatenation of null arrays. A
-- value whose result its null length decides is evaluated too: a relation
-- (9.2.3), TO_STRING (5.7), an array attribute of a function call (16.2.3),
-- fixed_pkg FIND_LEFTMOST and STD_MATCH (G.4), and NUMERIC_STD TO_INTEGER
-- (16.8.5) (F-K-V125). Confirmed on Vivado xsim 2025.2.1.
-- The warnings follow the IEEE package bodies: fixed_pkg TO_01 of a null
-- operand warns (fixed_generic_pkg-body :3242-3247), and NUMERIC_STD TO_01
-- warns "NUMERIC_STD.TO_01: null detected, returning NAU", TO_INTEGER
-- "NUMERIC_STD.TO_INTEGER: null detected, returning 0" (:3030) and STD_MATCH of
-- null vectors (through fixed_pkg STD_MATCH, fixed_generic_pkg-body :2026)
-- "NUMERIC_STD.STD_MATCH: null detected, returning FALSE" (numeric_std-body
-- :3676-3728), which xsim's own NUMERIC_STD does not print.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_pkg.all;

entity m43_null_target_rhs_evaluated is
end entity m43_null_target_rhs_evaluated;

architecture t of m43_null_target_rhs_evaluated is
  signal sn : std_logic_vector(1 to 0);
begin
  process
    variable cnt : integer := 0;
    variable nv : std_logic_vector(1 to 0);
    variable nu : unsigned(1 to 0);
    variable nf : ufixed(-1 downto 0);
    variable r : std_ulogic;
    variable v1 : std_logic_vector(0 to 0);
    variable b : boolean;
    variable s1 : string(1 to 1);
    variable i : integer;
    impure function sidev(k : integer) return std_logic_vector is
      variable e : std_logic_vector(1 to 0);
    begin
      cnt := cnt + k;
      return e;
    end function;
    impure function sideu(k : integer) return unsigned is
      variable e : unsigned(1 to 0);
    begin
      cnt := cnt + k;
      return e;
    end function;
    impure function sidef(k : integer) return ufixed is
      variable e : ufixed(-1 downto 0);
    begin
      cnt := cnt + k;
      return e;
    end function;
    impure function side0 return std_logic_vector is
      variable e : std_logic_vector(1 to 0);
    begin
      cnt := cnt + 64;
      return e;
    end function;
    procedure p(x : std_logic_vector) is
    begin
      cnt := cnt + 100 * x'length;
    end procedure;
  begin
    nv := sidev(1);
    assert cnt = 1 report "variable target: " & integer'image(cnt) severity error;
    sn <= sidev(2);
    assert cnt = 3 report "signal target: " & integer'image(cnt) severity error;
    nf := to_01(sidef(4));
    assert cnt = 7 report "fixed TO_01: " & integer'image(cnt) severity error;
    nu := to_01(sideu(8));
    assert cnt = 15 report "numeric_std TO_01: " & integer'image(cnt) severity error;
    p(sidev(16));
    assert cnt = 31 report "null actual: " & integer'image(cnt) severity error;
    r := and sidev(32);
    assert cnt = 63 and r = '1' report "reduction: " & integer'image(cnt) severity error;
    nv := side0;
    assert cnt = 127 report "parameterless call: " & integer'image(cnt) severity error;
    nv := to_x01(sidev(128));
    assert cnt = 255 report "TO_X01: " & integer'image(cnt) severity error;
    nv := sidev(256) & sidev(512);
    assert cnt = 1023 report "concatenation: " & integer'image(cnt) severity error;
    v1 := side0 & '1';
    assert cnt = 1087 and v1 = "1" report "parameterless call in a concatenation: " & integer'image(cnt) severity error;
    b := sidev(2048) = "";
    assert cnt = 3135 and b report "relation: " & integer'image(cnt) severity error;
    s1 := "x" & to_string(sidev(4096));
    assert cnt = 7231 and s1 = "x" report "TO_STRING: " & integer'image(cnt) severity error;
    i := sidev(8192)'length;
    assert cnt = 15423 and i = 0 report "attribute: " & integer'image(cnt) severity error;
    i := find_leftmost(sidef(16384), '1');
    assert cnt = 31807 and i = -1 report "fixed FIND_LEFTMOST: " & integer'image(cnt) severity error;
    b := std_match(sidef(32768), nf);
    assert cnt = 64575 and not b report "fixed STD_MATCH: " & integer'image(cnt) severity error;
    i := to_integer(sideu(65536));
    assert cnt = 130111 and i = 0 report "TO_INTEGER: " & integer'image(cnt) severity error;
    wait for 1 ns;
    assert sn'length = 0 severity error;
    if cnt = 130111 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;

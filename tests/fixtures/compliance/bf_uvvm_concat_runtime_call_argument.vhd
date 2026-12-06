-- fsim: top=bf_uvvm_concat_runtime_call_argument(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.2.5, 4.2.2.2: a concatenation of a value of static length
-- and a value whose length is known only at run time (a function result,
-- a slice with run-time bounds, an object an access value designates) is
-- an actual of a function call; the formal takes the concatenation's
-- length. UVVM: `to_hstring(x"A" & mk(vv))` style log arguments.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS. bd2-gate-release: HIR-001.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_concat_runtime_call_argument is
end entity;

architecture test of bf_uvvm_concat_runtime_call_argument is
  type t_ptr is access std_logic_vector;

  function mk(s : std_logic_vector) return std_logic_vector is
    variable r : std_logic_vector(s'length - 1 downto 0) := s;
  begin
    return r;
  end function;

  function mkn(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '1');
  begin
    return r;
  end function;

  impure function mkp(s : std_logic_vector) return std_logic_vector is
    variable p : t_ptr := new std_logic_vector'(s);
  begin
    return p.all;
  end function;

  function hx(s : std_logic_vector) return string is
  begin
    return to_hstring(s);
  end function;

  function hx2(constant s : in std_logic_vector) return string is
    variable v : std_logic_vector(s'length - 1 downto 0) := s;
  begin
    return to_hstring(v);
  end function;
begin
  process
    variable n : natural := 8;
    variable vv : std_logic_vector(7 downto 0) := x"5C";
    variable p : t_ptr := new std_logic_vector'(x"3B");
  begin
    assert hx(x"A" & mk(vv)) = "A5C" report "FAIL function result" severity failure;
    assert hx(x"A" & mk(vv(n - 1 downto 4))) = "A5" report "FAIL run-time slice" severity failure;
    assert to_hstring(x"A" & mk(vv)) = "A5C" report "FAIL direct to_hstring" severity failure;
    assert hx(x"A" & mkn(n)) = "AFF" report "FAIL run-time length" severity failure;
    assert hx2(x"A" & mkn(n)) = "AFF" report "FAIL constant formal" severity failure;
    assert hx(x"A" & mkp(vv)) = "A5C" report "FAIL through an access value" severity failure;
    assert hx(x"A" & p.all) = "A3B" report "FAIL designated object" severity failure;
    assert hx2(x"A" & mkp(vv) & x"F") = "A5CF" report "FAIL three operands" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

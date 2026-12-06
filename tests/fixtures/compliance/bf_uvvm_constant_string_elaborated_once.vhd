-- fsim: top=bf_uvvm_constant_string_elaborated_once(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The value of a constant is the value of its initializer when the
-- declaration is elaborated (IEEE 1076-2008 6.4.2.2, 14.4.2.5); later changes
-- to the objects the initializer read do not change it. UVVM string_methods_pkg
-- wrap_lines: constant C_TEXT_LINES_STR : string(1 to text_lines'length) :=
-- text_lines.all; then deallocate(text_lines) and reads of C_TEXT_LINES_STR.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
use std.textio.all;
entity bf_uvvm_constant_string_elaborated_once is
end entity;
architecture t of bf_uvvm_constant_string_elaborated_once is
  procedure p(variable l : inout line; variable n : inout integer) is
    constant C_STR : string(1 to l'length) := l.all;
    constant C_ALL : string := l.all;
    constant C_N   : integer := n;
  begin
    l := new string'("zz");
    n := 7;
    assert C_STR = "abc" report "FAIL C_STR " & C_STR severity failure;
    assert C_ALL = "abc" report "FAIL C_ALL " & C_ALL severity failure;
    assert C_N = 3 report "FAIL C_N" severity failure;
  end procedure;
begin
  process
    variable l : line;
    variable n : integer := 3;
  begin
    l := new string'("abc");
    p(l, n);
    report "PASS";
    wait;
  end process;
end architecture;

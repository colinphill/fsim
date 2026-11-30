-- fsim: top=vhdl_declared_true_false_literals_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.2.2.1, 12.3, 12.5: TRUE and FALSE are enumeration
-- literals, not reserved words. The type my_bool declares literals of the
-- same designators, which overload BOOLEAN's; the context type selects one.
-- my_bool's TRUE has position 0 and its FALSE position 1, so s starts at
-- position 0 and s2 at 1, the comparisons and the assignments use my_bool's
-- literals, and BOOLEAN's literals keep their own values (signals used to
-- start at BOOLEAN's positions, 1 and 0, and the comparisons and
-- assignments were rejected). Vivado xsim 2025.2.1 passes every check.
entity vhdl_declared_true_false_literals_20261127 is
end entity;

architecture sim of vhdl_declared_true_false_literals_20261127 is
  type my_bool is (true, false);
  signal s : my_bool := true;
  signal s2 : my_bool := false;
  constant c : my_bool := true;
  signal b : boolean := true;
begin
  process
    variable v : my_bool := false;
  begin
    assert my_bool'pos(s) = 0 and my_bool'pos(s2) = 1
      report "FAIL: signal initial positions " & integer'image(my_bool'pos(s))
        & integer'image(my_bool'pos(s2)) severity failure;
    assert my_bool'pos(c) = 0 and my_bool'pos(v) = 1
      report "FAIL: constant/variable positions " & integer'image(my_bool'pos(c))
        & integer'image(my_bool'pos(v)) severity failure;
    assert b report "FAIL: BOOLEAN initial value" severity failure;
    assert s = true report "FAIL: s = true" severity failure;
    assert not (s2 = true) report "FAIL: s2 = true" severity failure;
    v := true;
    assert my_bool'pos(v) = 0
      report "FAIL: variable assignment " & integer'image(my_bool'pos(v))
      severity failure;
    s2 <= true;
    b <= false;
    wait for 1 ns;
    assert my_bool'pos(s2) = 0
      report "FAIL: signal assignment " & integer'image(my_bool'pos(s2))
      severity failure;
    assert not b report "FAIL: BOOLEAN assignment" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

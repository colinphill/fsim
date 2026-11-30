-- fsim: top=vhdl_aggregate_range_choice_bounds_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.3.3: the bounds of an array aggregate with named
-- associations and no others choice are its smallest and largest choices.
-- Its direction is the context's when the aggregate is the operand of a
-- qualified expression whose type mark denotes a constrained subtype
-- (w4'(0 to 3 => '1') takes w4's 3 downto 0); otherwise, when the
-- association's expression is of the aggregate's type, the direction of
-- its range choice; otherwise the direction of the index subtype of the
-- base type (NATURAL, ascending: (3 downto 0 => '1') is 0 to 3). An
-- allocator of an unconstrained qualified aggregate (9.3.7) takes those
-- bounds. Forms: an architecture constant, a process constant, a qualified
-- constrained-subtype operand and two allocators. Vivado xsim 2025.2.1
-- passes every check.
entity vhdl_aggregate_range_choice_bounds_20261128 is
end entity;

architecture sim of vhdl_aggregate_range_choice_bounds_20261128 is
  subtype w4 is bit_vector(3 downto 0);
  type bvp is access bit_vector;
  constant c : bit_vector := (3 downto 0 => '1');
  constant k4 : bit_vector := w4'(0 to 3 => '1');
begin
  process
    constant c2 : bit_vector := (3 downto 0 => '1');
    variable p : bvp;
    variable q : bvp;
  begin
    p := new bit_vector'(3 downto 0 => '1');
    q := new bit_vector'(6 downto 4 => '0');
    assert c'left = 0 and c'right = 3 report "FAIL: c bounds" severity failure;
    assert c2'left = 0 and c2'right = 3 report "FAIL: c2 bounds" severity failure;
    assert k4'left = 3 and k4'right = 0 report "FAIL: k4 bounds" severity failure;
    assert c = "1111" and c2 = "1111" and k4 = "1111"
      report "FAIL: values" severity failure;
    assert p'length = 4 and p.all = "1111" report "FAIL: p" severity failure;
    assert p'left = 0 and p'right = 3 report "FAIL: p bounds" severity failure;
    assert q'length = 3 and q.all = "000" report "FAIL: q" severity failure;
    assert q'left = 4 and q'right = 6 report "FAIL: q bounds" severity failure;
    report "c " & integer'image(c'left) & " " & integer'image(c'right)
      & " c2 " & integer'image(c2'left) & " " & integer'image(c2'right)
      & " k4 " & integer'image(k4'left) & " " & integer'image(k4'right)
      & " p " & integer'image(p'left) & " " & integer'image(p'right) & " "
      & to_string(p.all) & " q " & integer'image(q'left) & " "
      & integer'image(q'right) & " " & to_string(q.all);
    report "PASS";
    wait;
  end process;
end architecture;

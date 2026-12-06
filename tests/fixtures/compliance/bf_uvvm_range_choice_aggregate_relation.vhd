-- fsim: top=bf_uvvm_range_choice_aggregate_relation(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3, 9.2.3, 10.6.2.1: an aggregate whose one choice
-- is a range known only when the subprogram runs, `(1 to nn => true)`, has
-- that index range; it is compared with, and assigned to, a variable of
-- run-time bounds. Equality compares the elements by position when the
-- lengths match, and is FALSE when they do not. nvc 1.23.1 PASS; Vivado
-- xsim 2025.2.1 stops with an internal kernel exception.
entity bf_uvvm_range_choice_aggregate_relation is
end entity;

architecture t of bf_uvvm_range_choice_aggregate_relation is
  procedure p(constant n : in natural) is
    variable nn : natural := n;
    variable q : boolean_vector(1 to nn) := (others => true);
    variable s : bit_vector(nn downto 1) := (others => '1');
  begin
    assert q = (1 to nn => true) report "FAIL q" severity failure;
    assert s = (nn downto 1 => '1') report "FAIL s" severity failure;
    assert (1 to nn => true) = q report "FAIL reversed operands" severity failure;
    assert q /= (1 to nn - 1 => true) report "FAIL shorter" severity failure;
    assert s /= (nn - 1 downto 0 => '0') report "FAIL elements" severity failure;
    q := (1 to nn => false);
    assert not q(1) and not q(nn) report "FAIL assigned" severity failure;
    s := (nn + 2 downto 3 => '0');
    assert s = (1 to nn => '0') report "FAIL assigned descending" severity failure;
  end procedure;
begin
  process
  begin
    p(4);
    report "PASS";
    wait;
  end process;
end architecture;

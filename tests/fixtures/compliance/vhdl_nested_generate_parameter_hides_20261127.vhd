-- fsim: top=vhdl_nested_generate_parameter_hides_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 11.8, 12.3: a for-generate nested in another may declare a
-- generate parameter with the name of the enclosing one; inside the inner
-- generate the simple name denotes the inner parameter (it hides the outer
-- one), outside it the outer. Outer i in 1 to 2, inner i in 10 to 11: the
-- inner bodies drive cells 10*o + i - 10 ... with the inner value, and an
-- if-generate in the inner body tests the inner value.
-- Verified on Vivado xsim 2025.2.1 (PASS).
entity vhdl_nested_generate_parameter_hides_20261127 is
end entity;

architecture sim of vhdl_nested_generate_parameter_hides_20261127 is
  type iv is array (0 to 7) of integer;
  signal cells : iv := (others => 0);
  signal outer_seen : iv := (others => 0);
begin
  outer : for i in 1 to 2 generate
    constant o : integer := i;
  begin
    outer_seen(i) <= i;
    inner : for i in 10 to 11 generate
    begin
      cells(2 * (o - 1) + (i - 10)) <= i;
      gi : if i = 11 generate
        cells(4 + 2 * (o - 1) + (i - 10)) <= o * 100 + i;
      end generate;
    end generate;
  end generate;

  check : process
  begin
    wait for 1 ns;
    assert cells(0) = 10 and cells(1) = 11 and cells(2) = 10 and cells(3) = 11
      report "FAIL: inner parameter values" severity failure;
    assert cells(4) = 0 and cells(5) = 111 and cells(6) = 0 and cells(7) = 211
      report "FAIL: inner if-generate" severity failure;
    assert outer_seen(1) = 1 and outer_seen(2) = 2
      report "FAIL: outer parameter values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

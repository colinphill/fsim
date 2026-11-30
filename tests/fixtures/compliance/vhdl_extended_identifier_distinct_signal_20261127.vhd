-- fsim: top=vhdl_extended_identifier_distinct_signal_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3: an extended identifier is distinct from every basic
-- identifier, so the signals s and \S\ are two declarations (the second
-- one used to be rejected as a duplicate signal declaration). A block and
-- a generate statement each declare their own s, which hides the outer one
-- (12.3). Vivado xsim 2025.2.1 passes every check.
entity vhdl_extended_identifier_distinct_signal_20261127 is
end entity;

architecture sim of vhdl_extended_identifier_distinct_signal_20261127 is
  signal s : integer := 1;
  signal \S\ : integer := 5;
begin
  b : block
    signal s : integer := 2;
  begin
    process
    begin
      assert s = 2 report "FAIL: block s" severity failure;
      assert \S\ = 5 report "FAIL: extended S" severity failure;
      wait;
    end process;
  end block;
  g : for i in 0 to 0 generate
    signal s : integer := 3;
  begin
    process
    begin
      assert s = 3 report "FAIL: generate s" severity failure;
      wait;
    end process;
  end generate;
  process
  begin
    assert s = 1 report "FAIL: outer s" severity failure;
    assert \S\ = 5 report "FAIL: outer extended S" severity failure;
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;

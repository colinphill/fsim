-- fsim: top=bf_vhdl_2019_out_formal_range_names_formal_attribute(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- From VHDL-2019 a formal's range may name an earlier formal (IEEE
-- 1076-2019 6.5.6.1); that range is the call's: 'LOW and 'SUBTYPE'LOW of
-- such a formal are its bounds for the call (16.2.2), and an unassigned
-- out formal whose range names them starts at its left bound (6.4.2.3,
-- 14.6 b) 5)).
entity bf_vhdl_2019_out_formal_range_names_formal_attribute is
end entity;

architecture sim of bf_vhdl_2019_out_formal_range_names_formal_attribute is
  procedure k(n : integer; o : out integer range n to 100;
              p : out integer range o'subtype'low to 100;
              q : out integer range o'low + 1 to 100; assign : boolean) is
  begin
    if assign then
      o := 50;
      p := 60;
      q := 70;
    end if;
  end procedure;
begin
  process
    variable x, y, z : integer := 0;
  begin
    k(10, x, y, z, true);
    assert x = 50 and y = 60 and z = 70 report "assigned" severity failure;
    k(10, x, y, z, false);
    assert x = 10 and y = 10 and z = 11
      report "unassigned: " & to_string(x) & " " & to_string(y) & " " & to_string(z)
      severity failure;
    k(-3, x, y, z, false);
    assert x = -3 and y = -3 and z = -2 report "second call" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

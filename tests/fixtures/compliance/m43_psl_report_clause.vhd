-- fsim: top=m43_psl_report_clause(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1850-2010 7.1.1, 7.1.4 (IEEE 1076-2019 11.5 NOTE 4): a PSL assert
-- directive is `assert Property [ report String ] ;` and a cover directive
-- `cover Sequence [ report String ] ;`. The report clause is no part of
-- the property: an assertion holds or fails by its property alone, with or
-- without a report clause. Here every property holds, so no assertion
-- fails (STD.ENV.PslAssertFailed stays FALSE, 16.6) and the covers are
-- covered. Vivado xsim has no native VHDL PSL: values from the LRM.
-- The report String is parsed and checked; displaying it as the failure
-- message is pending (typed PSL, BD2 m44).
use std.env.all;

entity m43_psl_report_clause is
end entity;

architecture a of m43_psl_report_clause is
  signal clk, x, y : bit := '0';
  -- psl default clock is rising_edge(clk);
begin
  -- psl chk1 : assert always (x = y) report "chk1 x /= y";
  -- psl chk2 : assert always (x = y);
  -- psl chk3 : assert always (x = y) report "chk3 " & "message";
  -- psl cov1 : cover {x = '1'} report "cov1 covered";
  process
  begin
    for i in 1 to 4 loop
      if i = 3 then
        x <= '1';
        y <= '1';
      end if;
      wait for 1 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
      wait for 4 ns;
    end loop;
    assert not PslAssertFailed report "FAIL an assertion failed" severity failure;
    assert PslIsCovered report "FAIL cov1 not covered" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

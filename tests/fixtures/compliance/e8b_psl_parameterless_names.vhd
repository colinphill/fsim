-- fsim: top=e8b_psl_parameterless_names(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.4, 16.6: a call of a function without actuals is
-- written as the function's name. STD.ENV's PSL queries PslAssertFailed,
-- PslIsCovered and PslIsAssertCovered, made visible by a use clause or
-- written as expanded names, are such calls; before any PSL directive has
-- run each returns FALSE. Values verified on Vivado xsim 2025.2.1.
use std.env.all;

entity e8b_psl_parameterless_names is
end entity;

architecture a of e8b_psl_parameterless_names is
begin
  process
    variable b : boolean;
  begin
    assert boolean'image(PslAssertFailed) = "false"
      report "unqualified PslAssertFailed" severity failure;
    assert not PslIsCovered report "unqualified PslIsCovered" severity failure;
    assert not PslIsAssertCovered
      report "unqualified PslIsAssertCovered" severity failure;
    assert boolean'image(std.env.PslAssertFailed) = "false"
      report "qualified PslAssertFailed" severity failure;
    assert not std.env.PslIsCovered
      report "qualified PslIsCovered" severity failure;
    assert not std.env.PslIsAssertCovered
      report "qualified PslIsAssertCovered" severity failure;
    b := PslAssertFailed or std.env.PslIsCovered;
    assert not b report "expression of both forms" severity failure;
    if PslAssertFailed then
      report "if condition" severity failure;
    end if;
    report "PASS";
    wait;
  end process;
end architecture;

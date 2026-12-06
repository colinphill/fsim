-- fsim: top=bf_uvvm_unit_name_other_compile(t) std=2008 before=bf_uvvm_unit_name_other_compile_pkg.vhd.in
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.2.4.1: a physical literal's abstract literal is optional;
-- a unit name alone (`tock`) is the literal 1 tock (9.3.2). Here the physical
-- type is declared in a package compiled before, in another compile.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
use work.bf_uvvm_unit_name_types.all;
entity bf_uvvm_unit_name_other_compile is
end entity;

architecture t of bf_uvvm_unit_name_other_compile is
  constant C_STEP : t_span := tack;
begin
  process
    variable span : t_span := 30 tick;
  begin
    assert span > tock report "FAIL: unit name as a value" severity failure;
    assert span = 3 * tock report "FAIL: unit name in an expression" severity failure;
    assert C_STEP = 10 tock and C_STEP / tock = 10
      report "FAIL: unit name in a constant" severity failure;
    span := tack;
    assert span = 100 tick report "FAIL: unit name assigned" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

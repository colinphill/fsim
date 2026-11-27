-- fsim: top=vhdl_shadowed_standard_scalar_types(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 12.3, 5.2.3.1: an architecture's own `type integer is
-- range 0 to 200` and `type time is range 0 to 100` are integer types that
-- hide STD.STANDARD.INTEGER and TIME inside the architecture; each is a new
-- type of its own range, not the predefined one, and the expanded names
-- std.standard.integer and std.standard.time still denote the predefined
-- types. The signals take their initial values and the assigned values.
-- Verified on Vivado xsim 2025.2.1: PASS.
entity vhdl_shadowed_standard_scalar_types is
end entity;

architecture test of vhdl_shadowed_standard_scalar_types is
  type time is range 0 to 100;
  type integer is range 0 to 200;
  signal ut : time := 1;
  signal ui : integer := 2;
  signal st : std.standard.time := 1 ns;
  signal si : std.standard.integer := 3;
begin
  process
  begin
    assert ut = 1 and ui = 2 and st = 1 ns and si = 3
      report "initial values" severity failure;
    assert integer'high = 200 and time'high = 100
      report "shadowing ranges" severity failure;
    ut <= 5;
    ui <= 6;
    st <= 2 ns;
    si <= 4;
    wait for 1 ns;
    assert ut = 5 and ui = 6 and st = 2 ns and si = 4
      report "assigned values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=vhdl_user_integer_physical_signed_20261126(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.2.3, 5.2.4, 16.2.2: the values of a declared integer
-- type and of a physical type are integers, negative ones included; T'LOW,
-- T'LEFT and a physical literal compare by their signed value. Values
-- verified on Vivado xsim 2025.2.1.
entity vhdl_user_integer_physical_signed_20261126 is
end entity;

architecture test of vhdl_user_integer_physical_signed_20261126 is
  type small is range -5 to 5;
  subtype small2 is small range -3 to 3;
  type dist is range -100 to 100
    units
      um;
      mm = 10 um;
    end units;
begin
  process
    variable d : dist := -7 um;
  begin
    report "A " & boolean'image(small'low < 0);
    assert small'low < 0 report "small'low < 0" severity failure;
    report "B " & boolean'image(small2'low < 0);
    assert small2'low < 0 report "small2'low < 0" severity failure;
    report "C " & boolean'image(dist'low < 0 um);
    assert dist'low < 0 um report "dist'low < 0 um" severity failure;
    report "E " & boolean'image(d < 0 um);
    assert d < 0 um report "d < 0 um" severity failure;
    report "F " & boolean'image(small'left < small'right);
    assert small'left < small'right report "small'left < small'right"
      severity failure;
    assert -2 mm < 1 um report "-2 mm < 1 um" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

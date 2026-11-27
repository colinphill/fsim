-- fsim: top=vhdl_null_range_low_high_static(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.2: T'LOW is T'LEFT for an ascending range and T'RIGHT
-- for a descending one, T'HIGH the other bound; for the null range 5 to 2
-- 'LOW is 5 and 'HIGH is 2, never the bounds' minimum and maximum. The
-- values elaboration folds: constants, a package constant, a generic actual
-- and a signal's index bound. Values confirmed on Vivado xsim 2025.2.1.
package vhdl_null_range_low_high_static_p is
  subtype nsub is integer range 5 to 2;
  constant pk : integer := nsub'low;
  constant ph : integer := nsub'high;
end package;

use work.vhdl_null_range_low_high_static_p.all;
entity vhdl_null_range_low_high_static_g is
  generic (g : integer := 0);
end entity;

architecture t of vhdl_null_range_low_high_static_g is
begin
  process
  begin
    assert g = 5 report "G g: " & integer'image(g) severity failure;
    wait;
  end process;
end architecture;

use work.vhdl_null_range_low_high_static_p.all;
entity vhdl_null_range_low_high_static is
end entity;

architecture t of vhdl_null_range_low_high_static is
  constant c1 : integer := nsub'low;
  constant c2 : integer := nsub'high;
  signal sv : bit_vector(nsub'low to nsub'low);
begin
  u : entity work.vhdl_null_range_low_high_static_g generic map (g => nsub'low);

  process
  begin
    assert c1 = 5 and c2 = 2
      report "C c1 c2: " & integer'image(c1) & " " & integer'image(c2)
      severity failure;
    assert pk = 5 and ph = 2
      report "P pk ph: " & integer'image(pk) & " " & integer'image(ph)
      severity failure;
    assert sv'left = 5 report "B sv: " & integer'image(sv'left)
      severity failure;
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=vhdl_time_delay_length_ranges_20261126(rtl) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- TIME includes negative values and DELAY_LENGTH is the non-negative
-- subtype of TIME (IEEE 1076-2008 16.3); the range of TIME itself is
-- implementation defined (5.2.4.2), so only its sign and order are checked.
-- A design type named TIME keeps its own range (12.3).
package user_time_pkg is
  type time is range 1 to 10;
end package;

use work.user_time_pkg;

entity vhdl_time_delay_length_ranges_20261126 is
end entity;

architecture rtl of vhdl_time_delay_length_ranges_20261126 is
  constant user_low : user_time_pkg.time := user_time_pkg.time'low;
begin
  process
  begin
    -- Compared with -1 fs: comparing TIME'LOW with 0 fs is F-K-V74
    -- (the fold overflows).
    assert time'low < -1 fs
      report "TIME'LOW is not negative" severity failure;
    assert time'high > 1 hr
      report "TIME'HIGH is too small" severity failure;
    assert delay_length'low = 0 fs
      report "DELAY_LENGTH'LOW is not 0 fs" severity failure;
    assert delay_length'high = time'high
      report "DELAY_LENGTH'HIGH differs from TIME'HIGH" severity failure;
    assert integer(user_low) = 1 and integer(user_time_pkg.time'high) = 10
      report "design TIME range wrong" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=d8_operator_alias_library(a) top=reanalysis(sim) std=1993 before=vhdl1993_before_operator_prerequisite.vhd.in
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 2 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== d8_operator_alias_library ====
-- IEEE 1076-2019 6.6.3, 12.4: an operator alias with a signature, declared
-- in a package analyzed in an earlier compile, is visible through a use
-- clause and denotes its target function.
use work.d8_oal_utils.all;
entity d8_operator_alias_library is
end entity;
architecture a of d8_operator_alias_library is
begin
  process
    variable v : bit_vector(3 downto 0) := "0000";
  begin
    v := v + "0001";
    assert v = "0001" severity failure;
    v := v + v;
    assert v = "0000" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_reanalysis ====
-- IEEE 1076-1993 11.4: analyzing a library unit again replaces the unit of
-- the same name, even when another design file defined it; the secondary
-- units of a replaced primary unit become obsolete.
package limits is
  constant maximum : natural := 7;
end package;

entity counter is
  port (value : out natural);
end entity;

architecture first of counter is
begin
  value <= 10;
end architecture;

use work.limits.all;

entity reanalysis is
end entity;

architecture sim of reanalysis is
  signal value : natural;
begin
  dut : entity work.counter port map (value => value);

  process
  begin
    wait for 1 ns;
    if maximum = 7 and value = 10 then
      report "PASS";
    else
      report "FAIL maximum=" & integer'image(maximum)
        & " value=" & integer'image(value) severity error;
    end if;
    wait;
  end process;
end architecture;

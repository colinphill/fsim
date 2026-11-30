-- fsim: top=vhdl_std_logic_port_driver_initial_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 14.7.2, 6.5.2, 14.7.3.2, 14.7.5.2: a driver starts at the
-- default value of its own signal. A std_logic actual's own driver starts at
-- the actual's default and the drivers inside an instance whose out or inout
-- formal shares the actual start at the formal's default; the actual starts
-- at the resolution of all of them.
-- s_inout ('L', an inout formal without default whose instance drives 'Z')
-- and s_out (the same through an out formal) start at RESOLVED('L','U') =
-- 'U', become 'L' in the first delta when the formal's driver takes 'Z', and
-- '1' at 1 ns from the actual's own driver. s_nest (no driver of its own) has
-- one source, a nested instance's out formal with default '0' inside an out
-- formal with default '1' that nothing else drives: it starts at '0' and
-- takes '1' at 1 ns. Inside u_inout, the inout formal p reads the value of
-- its actual (14.7.3.2): 'U', then 'L' at 0 ns, then '1' at 1 ns.
-- Vivado xsim 2025.2.1 agrees; fsim started every driver
-- at the actual's resolved initial value, so s_inout and s_out stayed 'U'
-- until 1 ns, and resolved s_nest's two defaults to 'X'.
library ieee;
use ieee.std_logic_1164.all;
entity vhdl_slpdi_inout is
  port (p : inout std_logic; ok : out boolean := false);
end entity;
architecture a of vhdl_slpdi_inout is
begin
  p <= 'Z';

  process
  begin
    assert p = 'U'
      report "FAIL: formal p starts at " & std_logic'image(p) severity failure;
    wait on p;
    assert now = 0 ns and p = 'L'
      report "FAIL: formal p first event " & std_logic'image(p) & " at "
        & time'image(now) severity failure;
    wait on p;
    assert now = 1 ns and p = '1'
      report "FAIL: formal p second event " & std_logic'image(p) & " at "
        & time'image(now) severity failure;
    ok <= true;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_slpdi_out is
  port (p : out std_logic);
end entity;
architecture a of vhdl_slpdi_out is
begin
  process begin p <= 'Z'; wait; end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_slpdi_inner is
  port (q : out std_logic := '0');
end entity;
architecture a of vhdl_slpdi_inner is
begin
  process begin wait for 1 ns; q <= '1'; wait; end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_slpdi_mid is
  port (p : out std_logic := '1');
end entity;
architecture a of vhdl_slpdi_mid is
begin
  inner : entity work.vhdl_slpdi_inner port map (q => p);
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_std_logic_port_driver_initial_20261127 is
end entity;

architecture sim of vhdl_std_logic_port_driver_initial_20261127 is
  signal s_inout : std_logic := 'L';
  signal s_out : std_logic := 'L';
  signal s_nest : std_logic := 'Z';
  signal done : boolean_vector(0 to 2) := (others => false);
  signal formal_ok : boolean := false;
begin
  u_inout : entity work.vhdl_slpdi_inout port map (p => s_inout, ok => formal_ok);
  u_out : entity work.vhdl_slpdi_out port map (p => s_out);
  u_nest : entity work.vhdl_slpdi_mid port map (p => s_nest);
  s_inout <= '1' after 1 ns;
  s_out <= '1' after 1 ns;

  process
  begin
    assert s_inout = 'U'
      report "FAIL: s_inout starts at " & std_logic'image(s_inout) severity failure;
    wait on s_inout;
    assert now = 0 ns and s_inout = 'L'
      report "FAIL: s_inout first event " & std_logic'image(s_inout) & " at "
        & time'image(now) severity failure;
    wait on s_inout;
    assert now = 1 ns and s_inout = '1'
      report "FAIL: s_inout second event " & std_logic'image(s_inout) & " at "
        & time'image(now) severity failure;
    done(0) <= true;
    wait;
  end process;

  process
  begin
    assert s_out = 'U'
      report "FAIL: s_out starts at " & std_logic'image(s_out) severity failure;
    wait on s_out;
    assert now = 0 ns and s_out = 'L'
      report "FAIL: s_out first event " & std_logic'image(s_out) & " at "
        & time'image(now) severity failure;
    wait on s_out;
    assert now = 1 ns and s_out = '1'
      report "FAIL: s_out second event " & std_logic'image(s_out) & " at "
        & time'image(now) severity failure;
    done(1) <= true;
    wait;
  end process;

  process
  begin
    assert s_nest = '0'
      report "FAIL: s_nest starts at " & std_logic'image(s_nest) severity failure;
    wait on s_nest;
    assert now = 1 ns and s_nest = '1'
      report "FAIL: s_nest event " & std_logic'image(s_nest) & " at "
        & time'image(now) severity failure;
    done(2) <= true;
    wait;
  end process;

  process
  begin
    wait until done = (done'range => true) and formal_ok for 2 ns;
    assert done = (done'range => true) report "FAIL: not every actual changed"
      severity failure;
    assert formal_ok report "FAIL: the inout formal did not change"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

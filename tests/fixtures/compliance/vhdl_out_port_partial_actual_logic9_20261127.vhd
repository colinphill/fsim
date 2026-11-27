-- fsim: top=vhdl_out_port_partial_actual_logic9_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.7.1, 14.7.3.2, 14.7.5.2, 16.7: an out port associated
-- with a slice or an element of an unresolved STD_ULOGIC_VECTOR, or with an
-- element of an INTEGER array, is the one source of that subelement. The
-- subelement takes the port's driving value at initialization and in the
-- same simulation cycle as the port changes, with all nine STD_ULOGIC values
-- ('H', 'W', 'L', 'Z' are not mapped to '0', '1' or 'X').
-- Verified on Vivado xsim 2025.2.1 (same values).
library ieee;
use ieee.std_logic_1164.all;
entity vopapl9_vec is
  port (o : out std_ulogic_vector(1 downto 0) := "1H");
end entity;

architecture a of vopapl9_vec is
begin
  process
  begin
    wait for 5 ns;
    o <= "Z0";
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vopapl9_bit is
  port (o : out std_ulogic := 'W');
end entity;

architecture a of vopapl9_bit is
begin
  process
  begin
    wait for 5 ns;
    o <= 'L';
    wait;
  end process;
end architecture;

entity vopapl9_int is
  port (o : out integer := 7);
end entity;

architecture a of vopapl9_int is
begin
  process
  begin
    wait for 5 ns;
    o <= 9;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_out_port_partial_actual_logic9_20261127 is
end entity;

architecture sim of vhdl_out_port_partial_actual_logic9_20261127 is
  type ia is array (0 to 2) of integer;
  signal s9 : std_ulogic_vector(3 downto 0) := "0000";
  signal s10 : std_ulogic_vector(3 downto 0) := "0000";
  signal s11 : ia := (1, 2, 3);
begin
  u9 : entity work.vopapl9_vec port map (o => s9(2 downto 1));
  u10 : entity work.vopapl9_bit port map (o => s10(3));
  u11 : entity work.vopapl9_int port map (o => s11(1));

  check : process
  begin
    assert s9 = "01H0" and s10 = "W000" and s11 = (1, 7, 3)
      report "FAIL: at initialization s9=" & to_string(s9) & " s10="
        & to_string(s10) & " s11(1)=" & integer'image(s11(1))
      severity failure;
    wait on s9;
    assert now = 5 ns and s9 = "0Z00" and s10 = "L000" and s11 = (1, 9, 3)
      report "FAIL: at " & time'image(now) & " s9=" & to_string(s9)
        & " s10=" & to_string(s10) & " s11(1)=" & integer'image(s11(1))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

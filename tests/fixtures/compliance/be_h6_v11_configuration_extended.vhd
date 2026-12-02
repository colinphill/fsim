-- fsim: top=v11_configuration_extended std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 7.3: extended entity, component, generic and port
-- names through binding and configuration (gate BE H6 LRM-risk probe
-- v11_configuration_extended; found E1, the linker split extended names at '.'). Vivado xsim
-- 2025.2.1 passes.
-- configuration declaration with extended labels and entity names (3.4)
entity v11_e is port (o : out integer); end entity;
architecture one of v11_e is begin o <= 1; end architecture;
architecture \Two.x\ of v11_e is begin o <= 2; end architecture;
entity v11_top is end entity;
architecture t of v11_top is
  component v11_e is port (o : out integer); end component;
  signal s : integer;
begin
  \U.1\ : v11_e port map (o => s);
  process begin
    wait for 1 ns;
    if s = 2 then report "PASS"; else report "FAIL" severity error; end if;
    wait;
  end process;
end architecture;
configuration v11_configuration_extended of v11_top is
  for t
    for \U.1\ : v11_e use entity work.v11_e(\Two.x\); end for;
  end for;
end configuration;

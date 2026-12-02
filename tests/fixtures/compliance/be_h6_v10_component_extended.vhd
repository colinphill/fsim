-- fsim: top=v10_component_extended(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 7.3: extended entity, component, generic and port
-- names through binding and configuration (gate BE H6 LRM-risk probe
-- v10_component_extended; found E1, the linker split extended names at '.'). Vivado xsim
-- 2025.2.1 passes.
-- component with an extended name bound by default to the entity of the same name (7.3.3); extended formals (6.5.7)
entity \Ext.C\ is generic (\g.1\ : integer := 0); port (\p.o\ : out integer); end entity;
architecture a of \Ext.C\ is begin \p.o\ <= \g.1\ + 1; end architecture;
entity v10_component_extended is end entity;
architecture t of v10_component_extended is
  component \Ext.C\ is generic (\g.1\ : integer := 0); port (\p.o\ : out integer); end component;
  signal s : integer;
begin
  u : \Ext.C\ generic map (\g.1\ => 4) port map (\p.o\ => s);
  process begin
    wait for 1 ns;
    if s = 5 then report "PASS"; else report "FAIL" severity error; end if;
    wait;
  end process;
end architecture;

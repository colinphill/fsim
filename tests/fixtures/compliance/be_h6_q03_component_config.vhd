-- fsim: top=q03_cfg std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 3.4.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a component configuration naming an extended component. Gate BE H6 LRM-risk probe q03_component_config. Vivado xsim 2025.2.1 passes.
entity q03_leaf is port (o : out integer); end entity;
architecture a of q03_leaf is begin o <= 4; end architecture;
entity q03_component_config is end entity;
architecture t of q03_component_config is
  component \C.x\ is port (o : out integer); end component;
  signal s : integer := 0;
begin
  U1 : \C.x\ port map (o => s);
  process begin wait for 1 ns; if s = 4 then report "PASS"; else report "FAIL s=" & integer'image(s); end if; wait; end process;
end architecture;
configuration q03_cfg of q03_component_config is
  for t
    for U1 : \C.x\ use entity work.q03_leaf(a); end for;
  end for;
end configuration;

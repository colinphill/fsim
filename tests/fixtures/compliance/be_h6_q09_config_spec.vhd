-- fsim: top=q09_config_spec(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 7.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a configuration specification for an extended component. Gate BE H6 LRM-risk probe q09_config_spec. Vivado xsim 2025.2.1 passes.
entity q09_leaf is port (o : out integer); end entity;
architecture a of q09_leaf is begin o <= 6; end architecture;
entity q09_config_spec is end entity;
architecture t of q09_config_spec is
  component \C.y\ is port (o : out integer); end component;
  for \U.1\ : \C.y\ use entity work.q09_leaf(a);
  signal s : integer := 0;
begin
  \U.1\ : \C.y\ port map (o => s);
  process begin wait for 1 ns; if s = 6 then report "PASS"; else report "FAIL s=" & integer'image(s); end if; wait; end process;
end architecture;

-- fsim: top=q10_cfg std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 3.4.2: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a block configuration through extended labels. Gate BE H6 LRM-risk probe q10_block_config. Vivado xsim 2025.2.1 passes.
entity q10_leaf is generic (g : integer := 0); port (o : out integer); end entity;
architecture a of q10_leaf is begin o <= g; end architecture;
entity q10_block_config is end entity;
architecture t of q10_block_config is
  component c is generic (g : integer := 0); port (o : out integer); end component;
  signal s : integer := 0;
begin
  \G.1\ : for i in 1 to 1 generate
    U : c port map (o => s);
  end generate;
  process begin wait for 1 ns; if s = 8 then report "PASS"; else report "FAIL s=" & integer'image(s); end if; wait; end process;
end architecture;
configuration q10_cfg of q10_block_config is
  for t
    for \G.1\(1)
      for U : c use entity work.q10_leaf(a) generic map (g => 8); end for;
    end for;
  end for;
end configuration;

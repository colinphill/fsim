-- fsim: top=be_r5_vhdl_block_element_formal_inout_chain(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.7.3.2, 14.7.3.4, 6.5.7.1: a block OUT formal associated
-- element by element (`dout(1) => q1`) with inout ports whose actuals are
-- elements of a resolved vector: the drivers of dout are sources of q1, and
-- so of dq(1), in the same simulation cycle as those of the scalar formal
-- `rout => r`; at time 0 the driving value of q1 is the initial value of
-- dout's driver ('Z'), not q1's default ('U') (FMF s27kl0641 Behavior block,
-- gate BE R5). nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_block_chain_cell is
  port (q1, q0 : inout std_logic := 'U'; r : inout std_logic := 'U');
end entity;
architecture a of be_r5_block_chain_cell is
begin
  b : block
    port (dout : out std_ulogic_vector(1 downto 0) := (others => 'Z');
          rout : out std_ulogic := 'Z');
    port map (dout(1) => q1, dout(0) => q0, rout => r);
  begin
    process
    begin
      wait for 1 ns;
      dout <= "10"; rout <= '1';
      wait for 1 ns;
      dout <= "01"; rout <= '0';
      wait;
    end process;
  end block;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_block_element_formal_inout_chain is
end entity;
architecture a of be_r5_vhdl_block_element_formal_inout_chain is
  signal dq : std_logic_vector(1 downto 0) := (others => 'Z');
  signal rw : std_logic := 'Z';
  signal wakes : natural := 0;
begin
  u : entity work.be_r5_block_chain_cell
    port map (q1 => dq(1), q0 => dq(0), r => rw);
  monitor : process (dq, rw)
    variable count : natural := 0;
  begin
    count := count + 1;
    wakes <= count;
    assert (dq = "ZZ" and rw = 'Z') or (dq = "10" and rw = '1')
      or (dq = "01" and rw = '0')
      report "FAIL dq=" & to_string(dq) & " rw=" & to_string(rw)
        & " at " & to_string(now) severity failure;
  end process;
  check : process
  begin
    wait for 3 ns;
    assert wakes = 3 report "FAIL wakes " & integer'image(wakes) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

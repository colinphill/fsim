-- fsim: top=be_r5_vhdl_instance_formal_conversions(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.7.1, 14.7.3: a formal part `f(s)` of a port map converts
-- the out, buffer or inout port `s` for its actual; an inout port also takes
-- its effective value from the actual, through the actual part's conversion
-- `g(d)`. The port keeps its own signal. Entity and component instances and
-- a block port map alike, an extended-identifier port included (gate BE R5:
-- the front end no longer rewrites the map by text). Vivado xsim 2025.2.1
-- and nvc 1.23.1 print PASS.
package be_r5_ifc_pkg is
  subtype nibble is bit_vector(3 downto 0);
  function inv(b : nibble) return nibble;
end package;

package body be_r5_ifc_pkg is
  function inv(b : nibble) return nibble is
  begin
    return not b;
  end function;
end package body;

entity be_r5_ifc_src is
  port (Data : out bit_vector(3 downto 0);
        \Ext\ : out bit_vector(3 downto 0);
        echo : inout bit_vector(3 downto 0));
end entity;

architecture a of be_r5_ifc_src is
begin
  Data <= "1010";
  \Ext\ <= "0110";
  process
  begin
    echo <= "0000";
    wait for 2 ns;
    -- The effective value of `echo` is the actual's, converted (g(d)).
    echo <= not echo;
    wait;
  end process;
end architecture;

use work.be_r5_ifc_pkg.all;

entity be_r5_vhdl_instance_formal_conversions is
end entity;

architecture sim of be_r5_vhdl_instance_formal_conversions is
  component be_r5_ifc_src is
    port (Data : out bit_vector(3 downto 0);
          \Ext\ : out bit_vector(3 downto 0);
          echo : inout bit_vector(3 downto 0));
  end component;
  signal n, m, cn, cm, bn, bm : nibble;
  signal io : nibble := "1001";
begin
  u : entity work.be_r5_ifc_src
    port map (inv(DATA) => n, inv(\Ext\) => m, inv(echo) => inv(io));
  c : be_r5_ifc_src
    port map (inv(Data) => cn, inv(\Ext\) => cm, echo => open);

  blk : block
    port (Data : out bit_vector(3 downto 0);
          \Ext\ : out bit_vector(3 downto 0));
    port map (inv(DATA) => bn, inv(\Ext\) => bm);
  begin
    Data <= "0011";
    \Ext\ <= "1100";
  end block;

  check : process
  begin
    wait for 1 ns;
    assert n = "0101" and m = "1001" and cn = "0101" and cm = "1001"
      and bn = "1100" and bm = "0011"
      report "FAIL out " & to_string(n) & " " & to_string(m) & " "
        & to_string(cn) & " " & to_string(cm) & " " & to_string(bn) & " "
        & to_string(bm) severity failure;
    -- io is driven only by the conversion of echo's driving value.
    assert io = "1111"
      report "FAIL inout driving " & to_string(io) severity failure;
    wait for 2 ns;
    -- echo read its effective value inv(io) = "0000" and drove "1111".
    assert io = "0000"
      report "FAIL inout effective " & to_string(io) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=bf_vhdl_null_named_range_slice_direction(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An object or alias constrained by a range attribute or a subtype name of
-- a null range has that range's direction, which its bounds do not tell
-- (`3 to 2` is ascending, 5.2.1): its null slices in that direction are
-- legal (8.5). Includes a zero-width port of a generic width.
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_null_named_range_slice_direction_sub is
  generic (W : natural := 0);
  port (d : in std_logic_vector(W downto 1); length : out integer);
end entity;
architecture sim of bf_vhdl_null_named_range_slice_direction_sub is
  function len(v : std_logic_vector) return integer is
  begin
    return v'length;
  end function;
begin
  process
    variable v : std_logic_vector(d'range);
    variable n : integer := W;
  begin
    wait for 1 ns;
    v := d;
    length <= len(v(n downto 1));
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_null_named_range_slice_direction is
end entity;
architecture sim of bf_vhdl_null_named_range_slice_direction is
  function len(v : bit_vector) return integer is
  begin
    return v'length;
  end function;
  subtype nup is integer range 3 to 2;
  signal snu : bit_vector(3 to 2);
  signal snd : bit_vector(2 downto 3);
  signal w5 : bit_vector(snu'range);
  alias a10 : bit_vector(snd'range) is snu;
  signal z0 : std_logic_vector(0 downto 1);
  signal z4 : std_logic_vector(4 downto 1) := "1010";
  signal l0, l4 : integer := -1;
begin
  u0 : entity work.bf_vhdl_null_named_range_slice_direction_sub
    generic map (W => 0) port map (d => z0, length => l0);
  u4 : entity work.bf_vhdl_null_named_range_slice_direction_sub
    generic map (W => 4) port map (d => z4, length => l4);
  process
    variable p : integer := 2;
    variable q : integer := 4;
    variable vnu : bit_vector(3 to 2);
    variable w3 : bit_vector(nup);
    variable w7 : bit_vector(vnu'reverse_range);
  begin
    wait for 2 ns;
    assert len(w3(3 to 2)) = 0 report "static null slice of a subtype-name range" severity failure;
    assert len(w3(q to p)) = 0 report "run-time null slice of a subtype-name range" severity failure;
    assert len(w5(q to p)) = 0 report "null slice of a range-attribute signal" severity failure;
    assert len(w7(p downto q)) = 0 report "null slice of a reverse-range variable" severity failure;
    assert len(a10(p downto q)) = 0 report "null slice of a range-attribute alias" severity failure;
    assert l0 = 0 and l4 = 4 report "zero-width port: " & integer'image(l0) & " " & integer'image(l4) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

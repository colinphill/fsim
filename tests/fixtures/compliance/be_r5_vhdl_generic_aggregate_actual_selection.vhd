-- fsim: top=be_r5_vhdl_generic_aggregate_actual_selection(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BE R5 (F-BE-R5-GENERIC-AGG-SELECT): a generic constant has the value of its
-- actual, fixed when the generic is elaborated (IEEE 1076-2008 6.5.6.2,
-- 14.3.2). Elements of a generic whose actual or default is an aggregate are
-- selected by static and dynamic indices (8.4), element by element down to a
-- scalar, in descending and ascending index ranges, for a default and for an
-- actual of an instance. X_DSP48A1 names elements of 2304-element delay
-- generics this way some 2000 times. An element of a constant, or of a
-- generic's default, chosen by a discrete range choice (`8 to 9 => '1'`,
-- 9.3.3.3) and named by a static index has that choice's value, not the
-- `others` value (wrong '0' in 782f5494 and later for constants).
-- Verified: nvc 1.23.1 PASS, Vivado xsim 2025.2.1 PASS.
package be_r5_generic_agg_pkg is
  type time_pair is array (0 to 1) of time;
  type time_vector_pair_down is array (natural range <>) of time_pair;
  subtype time_pairs is time_vector_pair_down(2303 downto 0);
  type integer_up is array (1 to 300) of integer;
end package;

use work.be_r5_generic_agg_pkg.all;
entity be_r5_generic_agg_cell is
  generic (
    g_down : time_pairs := (0 => (1 ps, 2 ps), 5 => (3 ps, 4 ps),
                                       2303 => (11 ps, 12 ps),
                                       others => (7 ps, 8 ps));
    g_up : integer_up := (1 => 10, 2 => 20, others => -1);
    g_bits : bit_vector(0 to 1199) := (17 => '1', 1100 to 1103 => '1',
                                       others => '0'));
  port (done : out boolean);
end entity;

architecture a of be_r5_generic_agg_cell is
  constant c_up : bit_vector(0 to 15) := (3 => '1', 8 to 9 => '1',
                                          others => '0');
  constant c_down : bit_vector(15 downto 0) := (12 downto 10 => '1',
                                                1 => '1', others => '0');
  constant c_int : integer_up := (1 => 10, 100 to 102 => 7, others => -1);
begin
  process
    variable bad : natural := 0;
    variable s : time := 0 ps;
    variable n : integer := 0;
  begin
    -- Static selections.
    if g_down(0)(0) /= 1 ps or g_down(0)(1) /= 2 ps then bad := bad + 1; end if;
    if g_down(5)(1) /= 4 ps then bad := bad + 1; end if;
    if g_down(2303)(0) /= 11 ps then bad := bad + 1; end if;
    if g_down((2303 - 0) - 48 * 2)(1) /= 8 ps then bad := bad + 1; end if;
    if g_up(1) /= 10 or g_up(2) /= 20 or g_up(7) /= -1 then bad := bad + 1; end if;
    if g_bits(17) /= '1' or g_bits(18) /= '0' or g_bits(1102) /= '1' then
      bad := bad + 1;
    end if;
    if c_up(3) /= '1' or c_up(8) /= '1' or c_up(9) /= '1' or c_up(10) /= '0'
       or c_up(7) /= '0' then
      bad := bad + 1;
    end if;
    if c_down(12) /= '1' or c_down(11) /= '1' or c_down(10) /= '1'
       or c_down(9) /= '0' or c_down(13) /= '0' or c_down(1) /= '1' then
      bad := bad + 1;
    end if;
    if c_int(100) /= 7 or c_int(102) /= 7 or c_int(103) /= -1 or c_int(1) /= 10
    then
      bad := bad + 1;
    end if;
    -- Dynamic selections.
    for i in g_down'range loop
      s := s + g_down(i)(1);
    end loop;
    -- 2301 others (8 ps) + 2 ps + 4 ps + 12 ps.
    if s /= 2301 * 8 ps + 18 ps then bad := bad + 1; end if;
    for i in g_up'range loop
      n := n + g_up(i);
    end loop;
    if n /= 10 + 20 - 298 then bad := bad + 1; end if;
    n := 0;
    for i in g_bits'range loop
      if g_bits(i) = '1' then n := n + i; end if;
    end loop;
    if n /= 17 + 1100 + 1101 + 1102 + 1103 then bad := bad + 1; end if;
    -- A slice of a selection, and the whole generic.
    if g_bits(1100 to 1103) /= "1111" or g_down(5) /= (3 ps, 4 ps) then
      bad := bad + 1;
    end if;
    assert bad = 0 report "FAIL cell " & integer'image(bad) severity failure;
    done <= bad = 0;
    wait;
  end process;
end architecture;

entity be_r5_vhdl_generic_aggregate_actual_selection is
end entity;

architecture a of be_r5_vhdl_generic_aggregate_actual_selection is
  signal d0, d1 : boolean := false;
begin
  dflt : entity work.be_r5_generic_agg_cell port map (done => d0);
  actual : entity work.be_r5_generic_agg_cell
    generic map (
      g_down => (0 => (1 ps, 2 ps), 5 => (3 ps, 4 ps), 2303 => (11 ps, 12 ps),
                 others => (7 ps, 8 ps)),
      g_up => (1 => 10, 2 => 20, others => -1),
      g_bits => (17 => '1', 1100 to 1103 => '1', others => '0'))
    port map (done => d1);
  process
  begin
    wait for 1 ns;
    assert d0 report "FAIL default" severity failure;
    assert d1 report "FAIL actual" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

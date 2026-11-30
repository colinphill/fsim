-- fsim: top=m43b_block_output_port_subelement_association(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.7.1, 11.2: the port map of a block statement may
-- associate a formal port of mode out or buffer individually, one
-- association per subelement (`bo.a => ya, bo.v => yv`, nested `bo.n.x`).
-- Each part of the port drives the actual it is associated with, one
-- source of it (14.7.3.1); a buffer port reads back its value (6.5.2).
-- fsim used to reject such a port map with FSIM-ELAB-VHBLOCK-002
-- ("requires a writable signal actual").
-- Values verified on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity m43b_block_output_port_subelement_association is
end entity;

architecture sim of m43b_block_output_port_subelement_association is
  type inner_t is record
    x : integer;
    y : std_logic;
  end record;
  type rec_t is record
    a : integer;
    v : std_logic_vector(0 to 3);
    n : inner_t;
  end record;
  signal xa : integer := 5;
  signal ya : integer := 0;
  signal yv : std_logic_vector(0 to 3) := "0000";
  signal yx : integer := 0;
  signal yy : std_logic := '0';
  signal ba, bb : integer := 0;
  signal byy : std_logic := 'U';
begin
  -- out: every part associated individually, nested record included.
  blk_out : block
    port (bi : in integer; bo : out rec_t);
    port map (bi => xa, bo.v => yv, bo.a => ya, bo.n.y => yy, bo.n.x => yx);
  begin
    bo.a <= bi * 3;
    bo.v <= "1011";
    bo.n.x <= bi + 100;
    bo.n.y <= '1';
  end block;
  -- buffer: the block reads back the value it drives.
  blk_buf : block
    port (bb_port : buffer inner_t);
    port map (bb_port.x => ba, bb_port.y => byy);
  begin
    bb_port.x <= 41;
    bb_port.y <= '0';
    bb <= bb_port.x + 1;
  end block;
  process
  begin
    wait for 1 ns;
    assert ya = 15 report "FAIL: out part bo.a" severity failure;
    assert yv = "1011" report "FAIL: out part bo.v" severity failure;
    assert yx = 105 report "FAIL: nested out part bo.n.x" severity failure;
    assert yy = '1' report "FAIL: nested out part bo.n.y" severity failure;
    assert ba = 41 report "FAIL: buffer part bb_port.x" severity failure;
    assert bb = 42 report "FAIL: buffer read back" severity failure;
    assert byy = '0' report "FAIL: buffer part bb_port.y" severity failure;
    report "ya=" & integer'image(ya) & " yv=" & to_string(yv)
      & " yx=" & integer'image(yx) & " yy=" & std_logic'image(yy)
      & " ba=" & integer'image(ba) & " bb=" & integer'image(bb);
    report "PASS";
    wait;
  end process;
end architecture;

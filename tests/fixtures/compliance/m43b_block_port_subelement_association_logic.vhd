-- fsim: top=m43b_block_port_subelement_association_logic(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.7.1, 11.2: the port map of a block statement may
-- associate a formal port of mode out, buffer or inout individually, one
-- association per subelement (`bo.v => yv, bo.b => yb`, nested `bo.n.y`).
-- Each part of the port drives the actual it is associated with, one
-- source of it (14.7.3.1); a buffer port reads back its value (6.5.2). An
-- inout port's part reads the effective value of its actual, and only the
-- port's own drivers give its driving value, one per scalar subelement
-- (14.7.3.2-3): io.p's driver 'Z' resolves with the actual's '0', io.q's
-- 'H' is the only source of its actual.
-- fsim used to reject such a port map with FSIM-ELAB-VHBLOCK-002
-- ("requires a writable signal actual").
-- Records of STD_LOGIC and STD_LOGIC_VECTOR elements. Values verified on
-- Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity m43b_block_port_subelement_association_logic is
end entity;

architecture sim of m43b_block_port_subelement_association_logic is
  type inner_t is record
    y : std_logic;
    z : std_logic_vector(1 downto 0);
  end record;
  type rec_t is record
    v : std_logic_vector(0 to 3);
    b : std_logic;
    n : inner_t;
  end record;
  signal xv : std_logic_vector(0 to 3) := "0110";
  signal yv : std_logic_vector(0 to 3) := "0000";
  signal yb, yy : std_logic := '0';
  signal yz : std_logic_vector(1 downto 0) := "00";
  signal bv : std_logic_vector(0 to 3) := "0000";
  signal bb : std_logic := 'U';
  signal br : std_logic_vector(0 to 3) := "0000";
  signal open_y : std_logic := 'U';
  signal open_z : std_logic_vector(1 downto 0) := "UU";
  type io_t is record
    p : std_logic;
    q : std_logic;
  end record;
  signal wp, wq : std_logic := 'Z';
  signal seen_p, seen_q : std_logic := 'U';
begin
  -- out: every part associated individually, nested record included.
  blk_out : block
    port (bi : in std_logic_vector(0 to 3); bo : out rec_t);
    port map (bi => xv, bo.b => yb, bo.v => yv, bo.n.z => yz, bo.n.y => yy);
  begin
    bo.v <= not bi;
    bo.b <= '1';
    bo.n.y <= 'H';
    bo.n.z <= "10";
  end block;
  -- buffer: the block reads back the value it drives.
  blk_buf : block
    port (bp : buffer rec_t);
    port map (bp.v => bv, bp.b => bb, bp.n.y => open_y, bp.n.z => open_z);
  begin
    bp.v <= "1100";
    bp.b <= 'L';
    bp.n <= ('0', "01");
    br <= bp.v(2 to 3) & bp.v(0 to 1);
  end block;
  -- inout: each part's driver is one source of its resolved actual and
  -- the part reads the actual's effective value.
  wp <= '0';
  blk_io : block
    port (io : inout io_t; sp, sq : out std_logic);
    port map (io.p => wp, io.q => wq, sp => seen_p, sq => seen_q);
  begin
    io.p <= 'Z';
    io.q <= 'H';
    sp <= io.p;
    sq <= io.q;
  end block;
  process
  begin
    wait for 1 ns;
    assert yv = "1001" report "FAIL: out part bo.v" severity failure;
    assert yb = '1' report "FAIL: out part bo.b" severity failure;
    assert yy = 'H' report "FAIL: nested out part bo.n.y" severity failure;
    assert yz = "10" report "FAIL: nested out part bo.n.z" severity failure;
    assert bv = "1100" report "FAIL: buffer part bp.v" severity failure;
    assert bb = 'L' report "FAIL: buffer part bp.b" severity failure;
    assert br = "0011" report "FAIL: buffer read back" severity failure;
    assert open_y = '0' and open_z = "01" report "FAIL: buffer nested parts" severity failure;
    assert wp = '0' and wq = 'H' report "FAIL: inout part actuals" severity failure;
    assert seen_p = '0' and seen_q = 'H' report "FAIL: inout part reads" severity failure;
    report "yv=" & to_string(yv) & " yb=" & std_logic'image(yb)
      & " yy=" & std_logic'image(yy) & " yz=" & to_string(yz)
      & " bv=" & to_string(bv) & " bb=" & std_logic'image(bb)
      & " br=" & to_string(br) & " wp=" & std_logic'image(wp)
      & " wq=" & std_logic'image(wq) & " seen_p=" & std_logic'image(seen_p)
      & " seen_q=" & std_logic'image(seen_q);
    report "PASS";
    wait;
  end process;
end architecture;

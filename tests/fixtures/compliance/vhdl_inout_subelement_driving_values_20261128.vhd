-- fsim: top=vhdl_inout_subelement_driving_values_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.7.1, 14.7.3.2, 14.7.3.3: an inout formal of a record
-- type associated subelement by subelement (io.p => wp, io.q => wq,
-- io.v => wv) has one driving value per scalar subelement, which only the
-- drivers of that subelement give. The leaf drives io.p with 'Z', io.q
-- with 'H' and io.v with "Z1"; each actual's effective value resolves the
-- formal's driving value with the actual's other sources. A driver of
-- io.p is no source of io.q (so its 'U' does not resolve into io.q).
-- Vivado xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;
package vhdl_inout_subelement_driving_values_pkg is
  type io_t is record
    p : std_logic;
    q : std_logic;
    v : std_logic_vector(1 downto 0);
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_inout_subelement_driving_values_pkg.all;
entity vhdl_inout_subelement_driving_values_leaf is
  port (io : inout io_t; sp, sq : out std_logic; sv : out std_logic_vector(1 downto 0));
end entity;
architecture a of vhdl_inout_subelement_driving_values_leaf is
begin
  io.p <= 'Z';
  io.q <= 'H';
  io.v <= "Z1";
  sp <= io.p;
  sq <= io.q;
  sv <= io.v;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_inout_subelement_driving_values_pkg.all;
entity vhdl_inout_subelement_driving_values_20261128 is
end entity;
architecture sim of vhdl_inout_subelement_driving_values_20261128 is
  signal wp, wq : std_logic := 'Z';
  signal wv : std_logic_vector(1 downto 0) := "ZZ";
  signal sp, sq : std_logic := 'U';
  signal sv : std_logic_vector(1 downto 0);
  signal w : io_t;
  signal s2p, s2q : std_logic;
  signal s2v : std_logic_vector(1 downto 0);
begin
  wp <= '0';
  wv <= "0L";
  w.p <= '0';
  w.v <= "0L";
  u : entity work.vhdl_inout_subelement_driving_values_leaf
    port map (io.p => wp, io.q => wq, io.v => wv, sp => sp, sq => sq, sv => sv);
  u2 : entity work.vhdl_inout_subelement_driving_values_leaf
    port map (io => w, sp => s2p, sq => s2q, sv => s2v);
  process
  begin
    wait for 1 ns;
    assert wp = '0' and wq = 'H' and wv = "01"
      report "FAIL: subelement actuals " & std_logic'image(wp)
        & std_logic'image(wq) & " " & to_string(wv) severity failure;
    assert sp = '0' and sq = 'H' and sv = "01"
      report "FAIL: subelement formal reads " & std_logic'image(sp)
        & std_logic'image(sq) & " " & to_string(sv) severity failure;
    assert w.p = '0' and w.q = 'H' and w.v = "01"
      report "FAIL: whole actual" severity failure;
    assert s2p = '0' and s2q = 'H' and s2v = "01"
      report "FAIL: whole formal reads" severity failure;
    report "wp=" & std_logic'image(wp) & " wq=" & std_logic'image(wq)
      & " wv=" & to_string(wv) & " sp=" & std_logic'image(sp)
      & " sq=" & std_logic'image(sq) & " sv=" & to_string(sv);
    report "PASS";
    wait;
  end process;
end architecture;

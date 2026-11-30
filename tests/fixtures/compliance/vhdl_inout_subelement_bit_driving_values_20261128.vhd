-- fsim: top=vhdl_inout_subelement_bit_driving_values_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.7.1, 14.7.2, 14.7.3.2: an inout formal of a record of
-- unresolved elements (BIT, BIT_VECTOR, INTEGER) associated subelement by
-- subelement with parts of one signal (io.p => w.q, io.q => w.p, ...) has
-- one driver per scalar subelement in the leaf; each element's driving
-- value is its own driver's, which drives the actual part it is associated
-- with. A driver of io.p is no source of io.q. The leaf reads back each
-- part (the formal's effective value, the actual's). Vivado xsim 2025.2.1
-- passes every check.
package vhdl_inout_subelement_bit_driving_values_pkg is
  type io_t is record
    p : bit;
    q : bit;
    v : bit_vector(1 downto 0);
    n : integer range 0 to 15;
  end record;
end package;

use work.vhdl_inout_subelement_bit_driving_values_pkg.all;
entity vhdl_inout_subelement_bit_driving_values_leaf is
  port (io : inout io_t; sp, sq : out bit; sv : out bit_vector(1 downto 0);
    sn : out integer);
end entity;
architecture a of vhdl_inout_subelement_bit_driving_values_leaf is
begin
  io.p <= '1';
  io.q <= '0', '1' after 2 ns;
  io.v <= "10";
  io.n <= 9, 6 after 2 ns;
  sp <= io.p;
  sq <= io.q;
  sv <= io.v;
  sn <= io.n;
end architecture;

use work.vhdl_inout_subelement_bit_driving_values_pkg.all;
entity vhdl_inout_subelement_bit_driving_values_20261128 is
end entity;
architecture sim of vhdl_inout_subelement_bit_driving_values_20261128 is
  signal w : io_t;
  signal x : bit_vector(0 to 3);
  signal k : integer range 0 to 15;
  signal sp, sq, xp, xq : bit;
  signal sv, xv : bit_vector(1 downto 0);
  signal sn, xn : integer;
begin
  -- Parts of one record signal, crossed (io.p drives w.q, io.q drives w.p).
  ur : entity work.vhdl_inout_subelement_bit_driving_values_leaf
    port map (io.p => w.q, io.q => w.p, io.v => w.v, io.n => w.n,
      sp => sp, sq => sq, sv => sv, sn => sn);
  -- Elements and a slice of one vector signal.
  ux : entity work.vhdl_inout_subelement_bit_driving_values_leaf
    port map (io.p => x(0), io.q => x(3), io.v => x(1 to 2), io.n => k,
      sp => xp, sq => xq, sv => xv, sn => xn);
  process
  begin
    wait for 1 ns;
    report "t1 w=" & bit'image(w.p) & bit'image(w.q) & to_string(w.v)
      & integer'image(w.n) & " s=" & bit'image(sp) & bit'image(sq)
      & to_string(sv) & integer'image(sn) & " x=" & to_string(x)
      & integer'image(k) & " xs=" & bit'image(xp) & bit'image(xq)
      & to_string(xv) & integer'image(xn);
    assert w.p = '0' and w.q = '1' and w.v = "10" and w.n = 9
      report "FAIL: record actual parts at 1 ns" severity failure;
    assert sp = '1' and sq = '0' and sv = "10" and sn = 9
      report "FAIL: record formal reads at 1 ns" severity failure;
    assert x = "1100" and k = 9
      report "FAIL: vector actual parts at 1 ns" severity failure;
    assert xp = '1' and xq = '0' and xv = "10" and xn = 9
      report "FAIL: vector formal reads at 1 ns" severity failure;
    wait for 2 ns;
    report "t3 w=" & bit'image(w.p) & bit'image(w.q) & to_string(w.v)
      & integer'image(w.n) & " s=" & bit'image(sp) & bit'image(sq)
      & to_string(sv) & integer'image(sn) & " x=" & to_string(x)
      & integer'image(k) & " xs=" & bit'image(xp) & bit'image(xq)
      & to_string(xv) & integer'image(xn);
    assert w.p = '1' and w.q = '1' and w.v = "10" and w.n = 6
      report "FAIL: record actual parts at 3 ns" severity failure;
    assert sp = '1' and sq = '1' and sv = "10" and sn = 6
      report "FAIL: record formal reads at 3 ns" severity failure;
    assert x = "1101" and k = 6
      report "FAIL: vector actual parts at 3 ns" severity failure;
    assert xp = '1' and xq = '1' and xv = "10" and xn = 6
      report "FAIL: vector formal reads at 3 ns" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

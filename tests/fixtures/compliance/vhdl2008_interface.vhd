-- fsim: top=be_r5_vhdl_inout_slice_alias_formal(a) top=vhdl_inout_subelement_bit_driving_values_20261128(sim) top=vhdl_inout_subelement_driving_values_20261128(sim) top=be_r5_vhdl_instance_formal_conversions(sim) top=vhdl_integer_physical_attribute_relations_20261126(rtl) top=e3_interface_array_types(test) top=e3_interface_package_nested(test) top=e3_interface_package_objects(test) top=e8_interface_predefined_operations(test) top=k3_interface_package_generic_map(rtl) top=bf_vhdl_justify_repeated(sim) top=bf_r5_vhdl_kernel_body_copies_20261208(sim) top=s07_label_expanded(t) top=v11_label_paths(t) top=be_r5_vhdl_large_array_whole_value(a) top=bf_vhdl_last_event_time_values top=bf_vhdl_last_value_driven_parts top=bf_lean_wide_copies(sim) top=be_r5_vhdl_line_allocator_aggregate_bounds(a) top=bf_vhdl_line_actual_inout_string_formal(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== be_r5_vhdl_inout_slice_alias_formal ====
-- IEEE 1076-2008 4.2.2.2, 6.6.2, 10.6.2.1: an inout formal takes the index
-- range of its slice actual `mem(p)((w * AW) + AW - 1 downto w * AW)`, known
-- only at run time; an alias of all of it with its own subtype
-- `std_logic_vector(mem_proc'length - 1 downto 0)` is written and read whole,
-- elements by position (Xilinx simprim X_RAMB* prcd_write_ram, gate BE R5).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 print PASS.
library ieee;
use ieee.std_logic_1164.all;
entity be_r5_vhdl_inout_slice_alias_formal is
  generic (W : integer := 8; AW : integer := 2);
end entity;
architecture a of be_r5_vhdl_inout_slice_alias_formal is
  type mem_t is array (3 downto 0) of std_logic_vector(W - 1 downto 0);
  procedure prcd_write_ram (
    constant we : in std_logic;
    constant di : in std_logic_vector;
    variable mem_proc : inout std_logic_vector;
    variable old : out std_logic_vector) is
    alias di_tmp : std_logic_vector(di'length - 1 downto 0) is di;
    alias mem_proc_tmp : std_logic_vector(mem_proc'length - 1 downto 0) is mem_proc;
  begin
    old := mem_proc_tmp;
    if we = '1' then
      mem_proc_tmp := di_tmp;
    end if;
  end procedure;
begin
  process
    variable mem : mem_t := (others => "00001100");
    variable p, w : integer;
    variable old : std_logic_vector(AW - 1 downto 0);
  begin
    p := 2; w := 1;
    prcd_write_ram('1', "01", mem(p)((w * AW) + AW - 1 downto (w * AW)), old);
    assert mem(2) = "00000100" report "FAIL mem " & to_string(mem(2)) severity failure;
    assert old = "11" report "FAIL old " & to_string(old) severity failure;
    assert mem(1) = "00001100" report "FAIL other" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_inout_subelement_bit_driving_values_20261128 ====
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


-- ==== vhdl_inout_subelement_driving_values_20261128 ====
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


-- ==== be_r5_vhdl_instance_formal_conversions ====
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


-- ==== vhdl_integer_physical_attribute_relations_20261126 ====
-- The value of a scalar attribute of an integer or physical type (T'LOW,
-- T'PRED(X), IEEE 1076-2008 16.2.2) is a value of that type, ordered by the
-- predefined relational operators as integers are (9.2.3): INTEGER'LOW and
-- TIME'LOW are negative (5.2.3.1, 5.2.4.2, 16.3), so they are less than
-- zero, and so are the values computed from them.
entity vhdl_integer_physical_attribute_relations_20261126 is
end entity;

architecture rtl of vhdl_integer_physical_attribute_relations_20261126 is
begin
  process
  begin
    assert time'low < 0 fs report "time'low < 0 fs" severity failure;
    assert time'low <= 0 fs report "time'low <= 0 fs" severity failure;
    assert 0 fs > time'low report "0 fs > time'low" severity failure;
    assert integer'low < 0 report "integer'low < 0" severity failure;
    assert integer'low < 5 report "integer'low < 5" severity failure;
    assert integer'low < integer'high report "integer'low < integer'high" severity failure;
    assert not (integer'low > 0) report "not integer'low > 0" severity failure;
    assert integer'pred(0) < 0 report "integer'pred(0) < 0" severity failure;
    assert integer'low / 2 < 0 report "integer'low / 2 < 0" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e3_interface_array_types ====
-- IEEE 1076-2019 6.5.5, 6.5.7.2, 4.9: a port of type `p.arr_t` of an interface
-- package has, in each instance, the array type of the package instance the
-- generic map associates with p; signals of the associated instance's type are
-- legal actuals, for either instance, by name or by position. The types'
-- implicit operations are declared in the instance regions (5.3.2.4, 9.2):
-- use clauses make them visible (12.4).
package e3_iat_template is
  generic (n : integer);
  type arr_t is array (0 to n - 1) of bit;
end package;

entity e3_iat_leaf is
  generic (package p is new work.e3_iat_template generic map (<>));
  port (v : in p.arr_t; w : out p.arr_t);
end entity;
architecture rtl of e3_iat_leaf is
  use p.all;
begin
  w <= not v;
end architecture;

entity e3_interface_array_types is
end entity;
architecture test of e3_interface_array_types is
  package a is new work.e3_iat_template generic map (n => 4);
  package b is new work.e3_iat_template generic map (n => 2);
  signal s, s_out : a.arr_t;
  signal t, t_out : b.arr_t;
  use a.all;
  use b.all;
begin
  u : entity work.e3_iat_leaf generic map (p => a) port map (v => s, w => s_out);
  x : entity work.e3_iat_leaf generic map (b) port map (v => t, w => t_out);
  process
  begin
    s <= "1010";
    t <= "01";
    wait for 1 ns;
    assert s_out = "0101" severity failure;
    assert t_out = "10" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e3_interface_package_nested ====
-- IEEE 1076-2019 6.5.5, 6.5.7.2: an interface package whose template has its
-- own generic package: `c.parent.t` and `c.parent.parent_k` denote the members
-- of the instance associated with the nested package generic of the instance
-- c is bound to (nvc issue1528). Two bindings of the same entity use
-- different parent instances (k = 42 and k = 7) and different conversions.
package e3_ip_parent is
    generic (type t; k : t);
    constant parent_k : t := k;
end package;

package e3_ip_child is
    generic (type t;
             package parent is new work.e3_ip_parent generic map (<>);
             function conv (x : t) return integer);
    function child_val (x : t) return integer;
end package;

package body e3_ip_child is
    function child_val (x : t) return integer is
    begin
        return conv(x) + 1;
    end function;
end package body;

entity e3_ip_dummy is
    generic (package c is new work.e3_ip_child generic map (<>));
    port (a : in c.t; r : out integer; pk : out c.parent.t);
end entity;

architecture rtl of e3_ip_dummy is
begin
    r <= c.child_val(a);
    pk <= c.parent.parent_k;
end architecture;

entity e3_interface_package_nested is
end entity;

architecture test of e3_interface_package_nested is
    function twice (x : integer) return integer is
    begin
        return x * 2;
    end function;
    function negate (x : integer) return integer is
    begin
        return -x;
    end function;
    package par1 is new work.e3_ip_parent generic map (t => integer, k => 42);
    package par2 is new work.e3_ip_parent generic map (t => integer, k => 7);
    package ch1 is new work.e3_ip_child
        generic map (t => par1.t, parent => par1, conv => twice);
    package ch2 is new work.e3_ip_child
        generic map (t => par2.t, parent => par2, conv => negate);
    signal a, r1, r2, pk1, pk2 : integer := 0;
begin
    d1 : entity work.e3_ip_dummy generic map (c => ch1) port map (a, r1, pk1);
    d2 : entity work.e3_ip_dummy generic map (c => ch2) port map (a, r2, pk2);

    check : process
    begin
        a <= 5;
        wait for 1 ns;
        assert r1 = 11 and pk1 = 42 severity failure;
        assert r2 = -4 and pk2 = 7 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e3_interface_package_objects ====
-- IEEE 1076-2019 6.5.5, 6.5.7.2, 4.9: names p.m of an interface package of an
-- entity denote the members of the package instance the generic map
-- associates with p. Two interface packages of the SAME template (p1, p2) are
-- bound to different local instances (different actuals and types), and the
-- same entity is instantiated again with other instances in other positions:
-- the constant, the function, and the subtype p.elem used as a port type each
-- follow the association, not a name or the template.
package e3_ip_template is
    generic (type t; init : t; step : integer;
             function nxt (x : t; s : integer) return t);
    subtype elem is t;
    constant start : t := init;
    function advance (x : t) return t;
end package;

package body e3_ip_template is
    function advance (x : t) return t is
    begin
        return nxt(x, step);
    end function;
end package body;

entity e3_ip_leaf is
    generic (package p1 is new work.e3_ip_template generic map (<>);
             package p2 is new work.e3_ip_template generic map (<>));
    port (i1 : in p1.elem; o1 : out p1.elem; st1 : out p1.elem;
          i2 : in p2.elem; o2 : out p2.elem; st2 : out p2.elem);
end entity;

architecture rtl of e3_ip_leaf is
begin
    o1 <= p1.advance(i1);
    o2 <= p2.advance(i2);
    st1 <= p1.start;
    st2 <= p2.start;
end architecture;

entity e3_interface_package_objects is
end entity;

architecture test of e3_interface_package_objects is
    function rplus (x : real; s : integer) return real is
    begin
        return x + real(s);
    end function;
    package ia is new work.e3_ip_template
        generic map (t => integer, init => 10, step => 3, nxt => "+");
    package ib is new work.e3_ip_template
        generic map (t => integer, init => 100, step => 7, nxt => "+");
    package rc is new work.e3_ip_template
        generic map (t => real, init => 1.5, step => 2, nxt => rplus);

    signal a_i1, a_o1, a_st1, a_i2, a_o2, a_st2 : integer := 0;
    signal b_i1, b_o1, b_st1 : real := 0.0;
    signal b_i2, b_o2, b_st2 : integer := 0;
begin
    -- p1 -> ia (init 10, step 3), p2 -> ib (init 100, step 7)
    u1 : entity work.e3_ip_leaf
        generic map (p1 => ia, p2 => ib)
        port map (a_i1, a_o1, a_st1, a_i2, a_o2, a_st2);
    -- p1 -> rc (real, init 1.5, step 2), p2 -> ia
    u2 : entity work.e3_ip_leaf
        generic map (p1 => rc, p2 => ia)
        port map (b_i1, b_o1, b_st1, b_i2, b_o2, b_st2);

    check : process
    begin
        wait for 1 ns;
        assert a_st1 = 10 and a_st2 = 100 severity failure;
        assert a_o1 = 3 and a_o2 = 7 severity failure;
        assert b_st1 = 1.5 and b_st2 = 10 severity failure;
        assert b_o1 = 2.0 and b_o2 = 3 severity failure;
        a_i1 <= 5;
        a_i2 <= 5;
        b_i1 <= 2.5;
        b_i2 <= 1;
        wait for 1 ns;
        assert a_o1 = 8 and a_o2 = 12 severity failure;
        assert b_o1 = 4.5 and b_o2 = 4 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e8_interface_predefined_operations ====
-- IEEE 1076-2019 6.5.6.2, 6.5.7.1, 9.2.3, 16.3: the actual of a formal
-- generic function may be a predefined operation, which has no
-- declaration: STD.STANDARD's RISING_EDGE and FALLING_EDGE of BIT and
-- BOOLEAN, the relational operators of INTEGER, and the implicitly
-- declared "=" and "<" of an enumeration type the design declares. A call
-- of the formal applies that operation, and its BOOLEAN result is a value
-- like any other (an operand of BOOLEAN'IMAGE). The operation is the one
-- the generic map analysis bound, never re-read from the actual's
-- spelling. Values verified on Vivado xsim 2025.2.1.
package e8_iface_types is
    type color is (red, green, blue);
end package;

use work.e8_iface_types.all;

entity e8_iface_det is
    generic (function edge (signal s : bit) return boolean;
             function bedge (signal s : boolean) return boolean;
             function eq (a, b : integer) return boolean;
             function lt (a, b : integer) return boolean;
             function ceq (a, b : color) return boolean;
             function clt (a, b : color) return boolean);
    port (clk : in bit; b : in boolean; cnt : out integer; bcnt : out integer;
          rel : out bit_vector(1 to 4); ilen : out integer);
end entity;

architecture rtl of e8_iface_det is
begin
    process (clk)
        variable n : integer := 0;
    begin
        if edge(clk) then
            n := n + 1;
        end if;
        cnt <= n;
    end process;

    process (b)
        variable n : integer := 0;
    begin
        if bedge(b) then
            n := n + 1;
        end if;
        bcnt <= n;
    end process;

    process
        function to_bit (v : boolean) return bit is
        begin
            if v then
                return '1';
            end if;
            return '0';
        end function;
    begin
        rel <= to_bit(eq(3, 3)) & to_bit(lt(4, 3)) & to_bit(ceq(green, green))
            & to_bit(clt(blue, red));
        -- "true" has 4 characters, "false" 5.
        ilen <= boolean'image(eq(3, 3))'length;
        wait;
    end process;
end architecture;

use work.e8_iface_types.all;

entity e8_interface_predefined_operations is
end entity;

architecture test of e8_interface_predefined_operations is
    signal clk : bit := '0';
    signal b : boolean := false;
    signal r1, f1, r2, f2 : integer;
    signal rel1, rel2 : bit_vector(1 to 4);
    signal ilen1, ilen2 : integer;
begin
    u1 : entity work.e8_iface_det
        generic map (edge => rising_edge, bedge => falling_edge, eq => "=",
                     lt => "<", ceq => "=", clt => "<")
        port map (clk, b, r1, f2, rel1, ilen1);
    u2 : entity work.e8_iface_det
        generic map (edge => falling_edge, bedge => rising_edge, eq => "/=",
                     lt => ">", ceq => "/=", clt => ">")
        port map (clk, b, f1, r2, rel2, ilen2);

    clk <= '1' after 1 ns, '0' after 2 ns, '1' after 3 ns, '0' after 4 ns,
           '1' after 5 ns;
    b <= true after 1 ns, false after 2 ns;

    process
    begin
        wait for 10 ns;
        report "rise=" & integer'image(r1) & " fall=" & integer'image(f1)
            & " brise=" & integer'image(r2) & " bfall=" & integer'image(f2)
            & " rel1=" & to_string(rel1) & " rel2=" & to_string(rel2)
            & " ilen1=" & integer'image(ilen1) & " ilen2=" & integer'image(ilen2);
        assert r1 = 3 report "RISING_EDGE of BIT" severity failure;
        assert f1 = 2 report "FALLING_EDGE of BIT" severity failure;
        assert r2 = 1 report "RISING_EDGE of BOOLEAN" severity failure;
        assert f2 = 1 report "FALLING_EDGE of BOOLEAN" severity failure;
        assert rel1 = "1010" report "relations of u1" severity failure;
        assert rel2 = "0101" report "relations of u2" severity failure;
        assert ilen1 = 4 and ilen2 = 5
            report "BOOLEAN'IMAGE of an interface relation" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== k3_interface_package_generic_map ====
-- IEEE 1076-2008 6.5.5, 6.5.7.2: an interface package declared with a
-- generic map that associates actuals (`generic map (bias => 3)`) accepts
-- only an instance of its uninstantiated package whose generics have those
-- actuals. Two instances of one template with different generics: p3
-- (bias 3) conforms and is passed; its members are the leaf's api members,
-- so api.apply(2) = 2 + 3 = 5. p5 (bias 5) is another instance of the same
-- template that is not passed here (the elaboration-error fixture
-- k3_interface_package_generic_map_mismatch passes it and is rejected).
package k3_ipgm_math is
  generic (bias : integer := 1);
  constant offset : integer := bias;
  function apply(value : integer) return integer;
end package;

package body k3_ipgm_math is
  function apply(value : integer) return integer is
  begin
    return value + offset;
  end function;
end package body;

entity k3_ipgm_leaf is
  generic (package api is new work.k3_ipgm_math generic map (bias => 3));
  port (o : out integer);
end entity;

architecture rtl of k3_ipgm_leaf is
begin
  process
  begin
    o <= api.apply(2) + api.bias * 0;
    wait;
  end process;
end architecture;

entity k3_interface_package_generic_map is
end entity;

architecture rtl of k3_interface_package_generic_map is
  package p3 is new work.k3_ipgm_math generic map (bias => 3);
  package p5 is new work.k3_ipgm_math generic map (bias => 5);
  signal r3 : integer := 0;
begin
  u3: entity work.k3_ipgm_leaf generic map (api => p3) port map (o => r3);

  process
  begin
    wait for 1 ns;
    if r3 = 5 and p5.apply(2) = 7 then
      report "PASS";
    else
      report "r3=" & integer'image(r3) & " p5.apply(2)="
        & integer'image(p5.apply(2)) severity failure;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_justify_repeated ====
-- STD.TEXTIO's JUSTIFY (IEEE 1076-2008 16.4) returns VALUE padded to FIELD
-- characters each time it is evaluated: evaluated again, in a procedure
-- called again or in a loop, it does not keep the text of the evaluation
-- before.
library std;
use std.textio.all;

entity bf_vhdl_justify_repeated is
end entity;

architecture sim of bf_vhdl_justify_repeated is
  function id(s : string) return string is
  begin
    return s;
  end function;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got '" & got & "', expected '" & want & "'"
          severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure right6(tag : string; s : string) is
    begin
      expect(tag & " right", justify(id(s), right, 6), " " & s);
    end procedure;
    procedure left6(tag : string; s : string) is
    begin
      expect(tag & " left", justify(id(s), left, 6), s & " ");
    end procedure;
    procedure into(tag : string; s : string) is
      variable t : string(1 to 6);
    begin
      t := justify(id(s), right, 6);
      expect(tag & " variable", t, " " & s);
    end procedure;
  begin
    for i in 1 to 3 loop
      right6("call " & integer'image(i), "abcde");
      left6("call " & integer'image(i), "vwxyz");
      into("call " & integer'image(i), "fghij");
      expect("loop " & integer'image(i),
        justify(id("klmno"), right, 6), " klmno");
      expect("loop field " & integer'image(i),
        justify(id("pq"), left, 4), "pq  ");
    end loop;
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_r5_vhdl_kernel_body_copies_20261208 ====
-- IEEE 1076-2019 16.2.4, 8.7, 14.7.5: instances of one entity whose processes
-- read their own signals' 'EVENT and 'LAST_VALUE, and one absolute external
-- name (instance 0's own signal, read by every instance), keep each
-- instance's values (the kernel compiles a shared body once and gives each
-- instance a copy bound to its own signals: REPLAN R5 E4). Expected values
-- from Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity kbc_leaf is
  generic (K : natural := 1);
  port (clk : in std_logic; d : in unsigned(7 downto 0); q : out unsigned(7 downto 0));
end entity;

architecture rtl of kbc_leaf is
  signal acc : unsigned(7 downto 0) := (others => '0');
  signal prev : unsigned(7 downto 0) := (others => '0');
  signal events : natural := 0;
  signal peer : unsigned(7 downto 0) := (others => '0');
begin
  process (clk)
  begin
    if rising_edge(clk) then
      acc <= acc + d + to_unsigned(K, 8);
    end if;
  end process;

  process (acc)
  begin
    if acc'event then
      prev <= acc'last_value;
      events <= events + 1;
    end if;
  end process;

  process (clk)
    alias first_acc is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(0).u.acc : unsigned(7 downto 0) >>;
  begin
    if rising_edge(clk) then
      peer <= first_acc;
    end if;
  end process;

  q <= acc xor prev xor peer;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_r5_vhdl_kernel_body_copies_20261208 is
end entity;

architecture sim of bf_r5_vhdl_kernel_body_copies_20261208 is
  type bytes is array (0 to 3) of unsigned(7 downto 0);
  signal clk : std_logic := '0';
  signal d : bytes := (x"01", x"02", x"03", x"04");
  signal q : bytes;
begin
  g : for i in 0 to 3 generate
    u : entity work.kbc_leaf generic map (K => 1) port map (clk => clk, d => d(i), q => q(i));
  end generate;

  process
    alias acc0 is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(0).u.acc : unsigned(7 downto 0) >>;
    alias acc3 is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(3).u.acc : unsigned(7 downto 0) >>;
    alias prev3 is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(3).u.prev : unsigned(7 downto 0) >>;
    alias peer3 is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(3).u.peer : unsigned(7 downto 0) >>;
    alias events2 is << signal .bf_r5_vhdl_kernel_body_copies_20261208.g(2).u.events : natural >>;
  begin
    for n in 1 to 3 loop
      wait for 5 ns;
      clk <= '1';
      wait for 5 ns;
      clk <= '0';
    end loop;
    wait for 1 ns;
    report "acc0=" & integer'image(to_integer(acc0)) & " acc3=" & integer'image(to_integer(acc3))
      & " prev3=" & integer'image(to_integer(prev3)) & " peer3=" & integer'image(to_integer(peer3))
      & " events2=" & integer'image(events2) & " q1=" & integer'image(to_integer(q(1)));
    if acc0 = 6 and acc3 = 15 and prev3 = 10 and peer3 = 4 and events2 = 3 then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== be_h6_s07_label_expanded ====
-- IEEE 1076-2008 8.3, 15.4.3: an expanded name through an extended block,
-- process or generate label, and through the enclosing entity, selects the
-- declaration in that construct. Gate BE H6 LRM-risk probe s07 (found E6).
-- Vivado xsim 2025.2.1 passes the label forms.
entity s07_label_expanded is end entity;
architecture t of s07_label_expanded is
  signal \u\ : integer := 1;
begin
  \B.k\ : block is
    signal x : integer := 5;
  begin
    \P.q\ : process
      variable v : integer := 3;
    begin
      wait for 1 ns;
      if \B.k\.x = 5 and \P.q\.v = 3 and s07_label_expanded.\u\ = 1 then report "PASS"; else report "FAIL: expanded names" severity failure; end if;
      wait;
    end process;
  end block;
  \G.1\ : if true generate
    constant c : integer := 2;
  begin
    process begin
      if \G.1\.c = 2 then null; else report "FAIL: generate expanded name" severity failure; end if; wait;
    end process;
  end generate;
end architecture;


-- ==== be_h6_v11_label_paths ====
-- IEEE 1076-2008 16.2.5, 15.4.3: 'PATH_NAME and 'INSTANCE_NAME through
-- extended block, generate and instance labels keep each label as written;
-- a generate parameter value follows its label in parentheses; a basic
-- label is lower case. Gate BE H6 LRM-risk probe v11 (found E3). Vivado
-- xsim 2025.2.1 deviates (it leaves out blocks and wraps `\g(2)\`); the LRM
-- values are asserted.
entity v11_leaf is
end entity;

architecture a of v11_leaf is
  signal s : bit;
begin
  process
  begin
    assert s'path_name = ":v11_label_paths:\G.1\(1):\U.v\:s"
      report "FAIL: leaf path_name " & s'path_name severity failure;
    assert s'instance_name = ":v11_label_paths(t):\G.1\(1):\U.v\@v11_leaf(a):s"
      report "FAIL: leaf instance_name " & s'instance_name severity failure;
    wait;
  end process;
end architecture;

entity v11_label_paths is
end entity;

architecture t of v11_label_paths is
begin
  \B.k\ : block is
    signal x : bit;
  begin
    \P.q\ : process
    begin
      assert x'path_name = ":v11_label_paths:\B.k\:x"
        report "FAIL: block path_name " & x'path_name severity failure;
      assert x'instance_name = ":v11_label_paths(t):\B.k\:x"
        report "FAIL: block instance_name " & x'instance_name severity failure;
      wait;
    end process;
  end block;
  \G.1\ : for i in 1 to 1 generate
    \U.v\ : entity work.v11_leaf;
  end generate;
  Gm : if true generate
    signal y : bit;
  begin
    process
    begin
      assert y'path_name = ":v11_label_paths:gm:y"
        report "FAIL: generate path_name " & y'path_name severity failure;
      wait;
    end process;
  end generate;
  process
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_large_array_whole_value ====
-- BE R5 (F-BE-R5-WORD-SCRATCH-STACK): whole values of an array of 1M
-- INTEGER elements (an aggregate with others, 9.3.3.3; an assignment of the
-- whole array, 10.6.2.1; elements copied from two halves) are built and
-- copied like those of a small array. FMF s27kl0641 initializes a memory of
-- 8M elements this way; fsim placed the value's scratch words on the stack
-- (128 MiB frame, SIGSEGV), and lowered an `others` value that is a
-- predefined operation or attribute (`-1`, INTEGER'LEFT) once per element.
-- Verified: nvc 1.23.1 PASS, Vivado xsim 2025.2.1 PASS.
entity be_r5_vhdl_large_array_whole_value is
end entity;

architecture a of be_r5_vhdl_large_array_whole_value is
  type mem_t is array (0 to 1048575) of integer;
  type half_t is array (0 to 524287) of integer;
begin
  process
    variable mem : mem_t := (others => -1);
    variable copy : mem_t;
    variable lo, hi : half_t;
    variable lft : half_t := (others => integer'left);
    variable bad : natural := 0;
  begin
    if mem(0) /= -1 or mem(1048575) /= -1 then bad := bad + 1; end if;
    mem := (others => 7);
    mem(1000) := 3;
    copy := mem;
    if copy(0) /= 7 or copy(1000) /= 3 or copy(1048575) /= 7 then
      bad := bad + 1;
    end if;
    lo := (others => 1);
    hi := (others => 2);
    lo(5) := 9;
    for i in mem_t'range loop
      if i < 524288 then mem(i) := lo(i); else mem(i) := hi(i - 524288); end if;
    end loop;
    if mem(5) /= 9 or mem(524287) /= 1 or mem(524288) /= 2 then
      bad := bad + 1;
    end if;
    mem := (others => -1);
    if mem(5) /= -1 or mem(1048575) /= -1 or copy(1000) /= 3 then
      bad := bad + 1;
    end if;
    if lft(0) /= integer'left or lft(524287) /= integer'left then
      bad := bad + 1;
    end if;
    assert bad = 0 report "FAIL " & integer'image(bad) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_last_event_time_values ====
-- IEEE 1076-2008 16.2.4, 5.2.4.2: S'LAST_EVENT and S'LAST_ACTIVE are of type TIME; the quotient of two TIME
-- values is of type universal_integer, which converts to INTEGER and REAL.
entity bf_vhdl_last_event_time_values is
end entity;

architecture sim of bf_vhdl_last_event_time_values is
  signal s : bit;
  signal v : bit_vector(0 to 1);
begin
  s <= '1' after 1 ns;
  v(1) <= '1' after 2 ns;
  process
    variable i : integer;
    variable r : real;
    variable t : time := 5 ns;
  begin
    wait for 3 ns;
    i := integer(s'last_event / 100 ps);
    assert i = 20 report "integer " & integer'image(i) severity failure;
    i := s'last_event / 1 ps;
    assert i = 2000 report "quotient" severity failure;
    r := real(s'last_event / 1 ps);
    assert r = 2000.0 report "real " & real'image(r) severity failure;
    i := integer(v(1)'last_event / 1 ps) + integer(s'last_active / 1 ns);
    assert i = 1002 report "element" severity failure;
    assert integer'image(s'last_event / 100 ps) = "20" report "image" severity failure;
    assert time'image(s'last_event) = time'image(2 ns) report "time image" severity failure;
    assert s'last_event - t = -3 ns and s'last_event - t < 0 ns and -s'last_event < t
      report "signed" severity failure;
    assert s'last_event * 2 = 4 ns and (s'last_event / 2) * 3 = 3 ns report "product" severity failure;
    assert s'last_event >= 2 ns and not (s'last_event > 2 ns) report "relations" severity failure;
    t := s'last_event;
    assert t = 2 ns report "variable" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_last_value_driven_parts ====
-- 'LAST_VALUE of a signal whose parts several instances drive: the parts change in one simulation
-- cycle and are one event, so the last value is the one before that cycle, and before any event it
-- is the current value (IEEE 1076-2008 16.2.4).
library ieee;
use ieee.std_logic_1164.all;

entity bf_last_value_driver is
  generic (offset : natural := 0);
  port (step : in integer; bits : out std_logic_vector(1 downto 0); number : out integer);
end entity;

architecture rtl of bf_last_value_driver is
begin
  bits   <= "01" when step mod 2 = 1 else "10";
  number <= step + offset;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_last_value_driven_parts is
end entity;

architecture test of bf_vhdl_last_value_driven_parts is
  type integers is array (0 to 1) of integer;
  type item is record
    a : integer;
    b : std_logic_vector(1 downto 0);
    c : integer;
    d : std_logic_vector(1 downto 0);
  end record;
  signal step    : integer := 0;
  signal vector  : std_logic_vector(3 downto 0) := "0000";
  signal numbers : integers := (others => 5);
  signal whole   : item := (7, "00", 8, "11");
  signal checked : natural := 0;
begin
  u0 : entity work.bf_last_value_driver generic map (0)
    port map (step, vector(1 downto 0), numbers(0));
  u1 : entity work.bf_last_value_driver generic map (1)
    port map (step, vector(3 downto 2), numbers(1));
  u2 : entity work.bf_last_value_driver generic map (0) port map (step, whole.b, whole.a);
  u3 : entity work.bf_last_value_driver generic map (1) port map (step, whole.d, whole.c);

  process
    variable old_vector  : std_logic_vector(3 downto 0);
    variable old_numbers : integers;
    variable old_whole   : item;
  begin
    -- The drivers' initial values are no event.
    assert vector'last_value = std_logic_vector'("UUUU") and vector(0)'last_value = 'U'
      report "last value before any event " & to_string(vector'last_value) severity failure;
    assert numbers'last_value = integers'(integer'low, integer'low)
      report "last value of an integer array before any event" severity failure;
    assert whole'last_value.a = integer'low and whole'last_value.b = std_logic_vector'("UU")
      report "last value of a record before any event" severity failure;
    wait for 1 ns;
    for i in 1 to 4 loop
      old_vector := vector;
      old_numbers := numbers;
      old_whole := whole;
      step <= i;
      wait on vector;
      assert vector'last_value = old_vector
        report "vector " & to_string(vector'last_value) severity failure;
      assert vector(1 downto 0)'last_value = old_vector(1 downto 0)
        and vector(3)'last_value = old_vector(3)
        report "parts of the vector" severity failure;
      assert numbers'last_value = old_numbers and numbers(1)'last_value = old_numbers(1)
        report "integer array " & integer'image(numbers'last_value(1)) severity failure;
      assert whole'last_value = old_whole and whole.c'last_value = old_whole.c
        report "record " & integer'image(whole'last_value.c) severity failure;
      checked <= checked + 1;
      wait for 1 ns;
    end loop;
    assert checked = 4 report "a loop was skipped" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_lean_wide_copies ====
-- Subprogram programs with wide formals and results (IEEE 1076-2008
-- 4.2.2.1, 4.2.2.2): 100-element std_logic_vector values (with 'U', 'X',
-- 'Z' and weak elements) and 200-element bit_vector values copied in and out
-- of every call, many calls.
library ieee;
use ieee.std_logic_1164.all;

package bf_lean_wide_copies_pkg is
  function mix(x : bit_vector(199 downto 0); k : natural) return bit_vector;
  procedure blend(a : in std_logic_vector(99 downto 0);
                  b : inout std_logic_vector(99 downto 0); k : natural);
end package;

package body bf_lean_wide_copies_pkg is
  function mix(x : bit_vector(199 downto 0); k : natural) return bit_vector is
    variable r : bit_vector(199 downto 0);
  begin
    r := x(198 downto 0) & x(199);
    r((k * 3) mod 197) := not r((k * 3) mod 197);
    return r;
  end function;

  procedure blend(a : in std_logic_vector(99 downto 0);
                  b : inout std_logic_vector(99 downto 0); k : natural) is
  begin
    b(k mod 100) := a((k * 7) mod 100);
    b((k + 50) mod 100) := 'W';
  end procedure;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_lean_wide_copies_pkg.all;

entity bf_lean_wide_copies is
end entity;

architecture sim of bf_lean_wide_copies is
  signal start : bit := '0';
begin
  start <= '1' after 1 ns;
  process
    variable x : bit_vector(199 downto 0) := (others => '0');
    variable a : std_logic_vector(99 downto 0);
    variable b : std_logic_vector(99 downto 0) := (others => '0');
    variable ones, us, ws : natural := 0;
  begin
    wait until start = '1';
    for i in 0 to 99 loop
      case i mod 5 is
        when 0 => a(i) := 'U';
        when 1 => a(i) := '1';
        when 2 => a(i) := 'X';
        when 3 => a(i) := 'Z';
        when others => a(i) := 'L';
      end case;
    end loop;
    for k in 0 to 2999 loop
      x := mix(x, k);
      blend(a, b, k);
    end loop;
    for i in 0 to 199 loop
      if x(i) = '1' then
        ones := ones + 1;
      end if;
    end loop;
    for i in 0 to 99 loop
      if b(i) = 'U' then
        us := us + 1;
      elsif b(i) = 'W' then
        ws := ws + 1;
      end if;
    end loop;
    report "ones=" & integer'image(ones) & " us=" & integer'image(us)
      & " ws=" & integer'image(ws) & " b0=" & std_logic'image(b(0))
      & " b17=" & std_logic'image(b(17));
    -- (nvc and xsim: ones=158 us=10 ws=50 b0='W' b17='W'.)
    assert ones = 158 and us = 10 and ws = 50 and b(0) = 'W' and b(17) = 'W'
      report "wrong wide copies" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_line_allocator_aggregate_bounds ====
-- IEEE 1076-2008 9.3.3.3, 9.3.7: the object an allocator `new
-- string'(5 to 7 => 'q')` creates has the index range of the aggregate's
-- choices, 5 to 7, also for a LINE; a STRING formal given such an aggregate
-- has the same range (gate BE R5, C12). nvc 1.23.1 and Vivado xsim 2025.2.1
-- print PASS.
use std.textio.all;
entity be_r5_vhdl_line_allocator_aggregate_bounds is end entity;
architecture a of be_r5_vhdl_line_allocator_aggregate_bounds is
  function left_of(s : string) return integer is
  begin
    return s'left;
  end function;
begin
  process
    variable l : line;
  begin
    l := new string'(5 to 7 => 'q');
    assert l'left = 5 and l'right = 7 and l.all = "qqq"
      report "line bounds " & integer'image(l'left) severity failure;
    deallocate(l);
    l := new string'(2 => 'a', 3 => 'b');
    assert l'left = 2 and l'right = 3 and l.all = "ab"
      report "positional named bounds" severity failure;
    assert left_of((4 to 6 => 'z')) = 4 report "formal bounds" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_line_actual_inout_string_formal ====
-- An out or inout STRING formal whose actual is a LINE's designated object
-- (`l.all`, or a slice of it) gives that object its value on return (IEEE
-- 1076-2008 4.2.2.1, 8.3): every access value designating it sees it. With
-- a scalar parameter as well the value was lost (the LINE was reloaded
-- from the unchanged object after the copy back).
library std;
use std.textio.all;

entity bf_vhdl_line_actual_inout_string_formal is
end entity;

architecture sim of bf_vhdl_line_actual_inout_string_formal is
  procedure set_slice(s : inout string; k : integer) is
  begin
    s(2 to 3) := "XY";
  end procedure;

  procedure set_slice_after(k : integer; s : inout string) is
  begin
    s(k to k + 1) := "PQ";
  end procedure;

  procedure set_whole(s : inout string; k : integer) is
  begin
    s := "12345";
  end procedure;

  procedure set_out(s : out string; k : integer) is
  begin
    s := "vwxyz";
  end procedure;

  procedure set_one(s : inout string) is
  begin
    s(1) := '#';
  end procedure;
begin
  process
    variable errors : natural := 0;
    variable l, m : line;

    procedure check(what, got, want : string) is
    begin
      if got /= want then
        report what & ": got '" & got & "', expected '" & want & "'"
          severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    l := new string'("abcde");
    set_slice(l.all, 1);
    check("slice through l.all", l.all, "aXYde");
    set_slice_after(4, l.all);
    check("scalar parameter first", l.all, "aXYPQ");
    set_whole(l.all, 1);
    check("whole value", l.all, "12345");
    set_out(l.all, 1);
    check("out formal", l.all, "vwxyz");
    set_slice(l(1 to 5), 1);
    check("slice actual", l.all, "vXYyz");
    m := l;
    set_one(l.all);
    check("other access value", m.all, "#XYyz");
    set_slice(m.all, 0);
    check("through the other access value", l.all, "#XYyz");
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

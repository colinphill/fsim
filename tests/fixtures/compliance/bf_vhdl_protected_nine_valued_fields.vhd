-- fsim: top=bf_vhdl_protected_nine_valued_fields(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.6, 6.4.2.4, 10.6.2, 16.7: private variables of a
-- protected object with STD_ULOGIC subelements (a scalar, vectors narrower
-- and wider than a word, an array of vectors and a record) keep all nine
-- values through whole, element and slice assignments and reads, and through
-- in and inout actuals (closure item I6-2-B3).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_vhdl_protected_nine_valued_fields is
end entity;

architecture sim of bf_vhdl_protected_nine_valued_fields is
  type store is protected
    procedure put(i : natural; v : std_ulogic);
    procedure rotate(variable carry : inout std_ulogic);
    procedure fill(v : std_ulogic);
    impure function bit_at(i : natural) return std_ulogic;
    impure function narrow return std_ulogic_vector;
    impure function wide return std_ulogic_vector;
    impure function row(i : natural) return std_ulogic_vector;
    impure function tail return std_ulogic_vector;
    impure function count return unsigned;
    impure function last return std_ulogic;
  end protected;

  type store is protected body
    type rec is record
      flag : std_ulogic;
      data : std_ulogic_vector(8 downto 0);
      n : natural;
    end record;
    type rows is array (0 to 3) of std_ulogic_vector(0 to 8);
    variable one : std_ulogic;
    variable n9 : std_ulogic_vector(8 downto 0);
    variable w99 : std_ulogic_vector(98 downto 0);
    variable m : rows := (others => "UX01ZWLH-");
    variable r : rec := ('-', (others => 'W'), 0);
    variable k : unsigned(11 downto 0) := (others => '0');

    procedure put(i : natural; v : std_ulogic) is
    begin
      one := v;
      n9(i mod 9) := v;
      w99((i * 37) mod 99) := v;
      m(i mod 4)(i mod 9) := v;
      r.flag := v;
      r.data(8 downto 1) := r.data(7 downto 0);
      r.data(0) := v;
      r.n := r.n + 1;
      k := k + 1;
    end procedure;

    procedure rotate(variable carry : inout std_ulogic) is
      variable out_bit : std_ulogic;
    begin
      out_bit := w99(98);
      w99 := w99(97 downto 0) & carry;
      carry := out_bit;
    end procedure;

    procedure fill(v : std_ulogic) is
    begin
      n9 := (others => v);
      w99(70 downto 60) := (others => v);
    end procedure;

    impure function bit_at(i : natural) return std_ulogic is
    begin
      return w99(i);
    end function;

    impure function narrow return std_ulogic_vector is
    begin
      return n9;
    end function;

    impure function wide return std_ulogic_vector is
    begin
      return w99;
    end function;

    impure function row(i : natural) return std_ulogic_vector is
    begin
      return m(i);
    end function;

    impure function tail return std_ulogic_vector is
    begin
      return r.data & r.flag;
    end function;

    impure function count return unsigned is
    begin
      return k;
    end function;

    impure function last return std_ulogic is
    begin
      return one;
    end function;
  end protected body;

  shared variable s : store;
  signal clk : std_ulogic := '0';
begin
  process
    type rows is array (0 to 3) of std_ulogic_vector(0 to 8);
    constant nine : std_ulogic_vector(0 to 8) := "UX01ZWLH-";
    variable n9 : std_ulogic_vector(8 downto 0);
    variable w99 : std_ulogic_vector(98 downto 0);
    variable m : rows := (others => "UX01ZWLH-");
    variable data : std_ulogic_vector(8 downto 0) := (others => 'W');
    variable c, d, v : std_ulogic;
  begin
    assert s.last = 'U' and s.narrow = n9 and s.wide = w99 and s.tail = "WWWWWWWWW-"
      report "initial values" severity failure;
    for i in 0 to 2999 loop
      v := nine((i * 5 + i / 9) mod 9);
      s.put(i, v);
      n9(i mod 9) := v;
      w99((i * 37) mod 99) := v;
      m(i mod 4)(i mod 9) := v;
      data := data(7 downto 0) & v;
      if i mod 7 = 3 then
        c := nine(i mod 9);
        d := w99(98);
        w99 := w99(97 downto 0) & c;
        s.rotate(c);
        assert c = d report "carry at " & integer'image(i) severity failure;
      end if;
      if i mod 50 = 49 then
        s.fill(v);
        n9 := (others => v);
        w99(70 downto 60) := (others => v);
      end if;
      assert s.last = v report "scalar at " & integer'image(i) severity failure;
      assert s.narrow = n9 report "narrow at " & integer'image(i) severity failure;
      assert s.wide = w99 report "wide at " & integer'image(i) severity failure;
      assert s.bit_at(i mod 99) = w99(i mod 99) report "bit at " & integer'image(i)
        severity failure;
      assert s.row(i mod 4) = m(i mod 4) report "row at " & integer'image(i)
        severity failure;
      assert s.tail = data & v report "record at " & integer'image(i) severity failure;
      clk <= not clk;
      wait for 1 ns;
    end loop;
    assert s.count = to_unsigned(3000, 12) severity failure;
    report to_string(s.narrow) & " " & to_string(s.tail) & " " & to_string(s.wide);
    report "PASS";
    wait;
  end process;
end architecture;

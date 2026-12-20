-- fsim: top=bf_vhdl_concurrent_call_sensitivity std=2008
-- SPDX-License-Identifier: Apache-2.0
-- What a concurrent statement waits on: the signals its own expressions name, and the actuals a call associates with
-- formals of mode in and inout (IEEE 1076-2008 10.2, 11.3, 11.4, 11.6), whether or not the body reads them. Signals
-- that only the bodies of called subprograms read count for a process (all) alone.
entity bf_vhdl_concurrent_call_sensitivity is end entity;
architecture sim of bf_vhdl_concurrent_call_sensitivity is
  type counts is protected
    impure function hit(i : integer; b : boolean) return bit;
    impure function runs(i : integer) return natural;
  end protected;
  type counts is protected body
    type list is array (0 to 15) of natural;
    variable n : list;
    impure function hit(i : integer; b : boolean) return bit is
    begin
      n(i) := n(i) + 1;
      if b then return '1'; end if;
      return '0';
    end function;
    impure function runs(i : integer) return natural is begin return n(i); end function;
  end protected body;
  shared variable c : counts;
  type pair is record a, b : bit; end record;
  signal clk, d : bit := '0';
  signal r : pair;
  signal v : bit_vector(3 downto 0);
  signal o : bit_vector(0 to 15);
  signal u0, u1 : bit;
  impure function body_value return boolean is begin return d = '1'; end function;
  impure function body_event return boolean is begin return d'event; end function;
  impure function nested return boolean is begin return body_value; end function;
  function formal_only(signal s : in bit) return boolean is begin return true; end function;
  procedure none(signal s : in bit; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, true); end procedure;
  procedure other(signal s : in bit; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, d = '1'); end procedure;
  procedure drives(signal s : out bit; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, true); s <= x; end procedure;
  procedure both(signal s : inout bit; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, true); s <= '1'; end procedure;
  procedure value(b : in bit; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, true); end procedure;
  procedure whole(signal s : in pair; i : in integer) is
    variable x : bit;
  begin x := c.hit(i, true); end procedure;
begin
  clk <= '1' after 5 ns, '0' after 10 ns;
  d <= '1' after 2 ns, '0' after 7 ns, '1' after 12 ns;
  r.a <= '1' after 3 ns;
  r.b <= '1' after 4 ns, '0' after 6 ns;
  v <= "0001" after 3 ns, "0011" after 6 ns, "0111" after 9 ns;
  o(0) <= c.hit(0, body_value);
  o(1) <= c.hit(1, body_event);
  o(2) <= c.hit(2, nested);
  o(3) <= c.hit(3, formal_only(clk));
  o(4) <= c.hit(4, body_value and d = '1');
  none(clk, 5);
  other(clk, 6);
  drives(u0, 7);
  both(u1, 8);
  value(clk, 9);
  none(r.b, 10);
  one_bit : none(v(1), 11);
  whole(s.a => r.a, s.b => clk, i => 12);
  process (all) begin o(13) <= c.hit(13, nested); end process;
  process (clk) begin o(14) <= c.hit(14, nested); end process;
  process (all) begin none(clk, 15); end process;
  process
    type list is array (0 to 15) of natural;
    constant expected : list := (1, 1, 1, 3, 4, 3, 3, 1, 2, 3, 3, 2, 4, 4, 3, 3);
  begin
    wait for 14 ns;
    for i in expected'range loop
      assert c.runs(i) = expected(i)
        report "statement " & integer'image(i) & " ran " & integer'image(c.runs(i)) & " times, expected "
          & integer'image(expected(i)) severity error;
    end loop;
    report "ACCEPTED";
    wait;
  end process;
end architecture;

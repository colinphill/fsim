-- fsim: top=bf_vhdl_element_event_sensitivity std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.2, 16.2.4: a statement that reads 'EVENT of an element or a slice of a signal waits on that element
-- or slice, not on the whole signal.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_element_event_sensitivity is
end entity;

architecture sim of bf_vhdl_element_event_sensitivity is
  type pair is record
    clk  : std_ulogic;
    data : bit_vector(1 downto 0);
  end record;
  type words is array (0 to 1) of bit_vector(1 downto 0);
  signal v : bit_vector(3 downto 0) := "0000";
  signal w : words := ("00", "00");
  signal p : pair := ('0', "00");
  signal quiet0, quiet1, slice, nested, edge, listed : natural := 0;

  procedure check(name : string; got, want : natural) is
  begin
    assert got = want report name & " ran " & integer'image(got) & " times, expected " & integer'image(want)
      severity failure;
  end procedure;
begin
  v <= "0001" after 3 ns, "0011" after 8 ns, "0111" after 9 ns, "0110" after 14 ns;
  w <= ("00", "10") after 3 ns, ("01", "10") after 8 ns, ("01", "11") after 9 ns;
  p <= ('0', "01") after 3 ns, ('1', "01") after 8 ns, ('1', "11") after 9 ns, ('0', "11") after 14 ns;

  process (all)
    variable n : natural := 0;
  begin
    if now > 0 ns then
      assert v(0)'event severity failure;
      n := n + 1;
    end if;
    quiet0 <= n;
    if v(0)'event then
      null;
    end if;
  end process;

  process (all)
    variable n : natural := 0;
  begin
    if not v(1)'event then
      n := n + 100;
    else
      n := n + 1;
    end if;
    quiet1 <= n;
  end process;

  process (all)
    variable n : natural := 0;
  begin
    if v(3 downto 2)'event then
      n := n + 1;
    else
      n := n + 100;
    end if;
    slice <= n;
  end process;

  process (all)
    variable n : natural := 0;
  begin
    if w(1)(0)'event then
      n := n + 1;
    else
      n := n + 100;
    end if;
    nested <= n;
  end process;

  process (all)
    variable n : natural := 0;
  begin
    if rising_edge(p.clk) then
      n := n + 1;
    else
      n := n + 100;
    end if;
    edge <= n;
  end process;

  process (v)
    variable n : natural := 0;
  begin
    if v(1)'event then
      n := n + 1;
    end if;
    listed <= n;
  end process;

  process
  begin
    wait for 20 ns;
    check("v(0)'event", quiet0, 2);
    check("v(1)'event", quiet1, 101);
    check("v(3 downto 2)'event", slice, 101);
    check("w(1)(0)'event", nested, 101);
    check("rising_edge(p.clk)", edge, 201);
    check("listed", listed, 1);
    report "ACCEPTED";
    wait;
  end process;
end architecture;

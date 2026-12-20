-- fsim: top=bf_vhdl_element_stable_quiet std=2008
-- SPDX-License-Identifier: Apache-2.0
-- 'STABLE and 'QUIET of an element or slice of a signal follow the events and transactions of that part alone (IEEE
-- 1076-2008 16.2.4), in an expression, a sensitivity list and a wait statement.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_element_stable_quiet is end entity;
architecture sim of bf_vhdl_element_stable_quiet is
  type pair is record a : std_logic_vector(7 downto 0); n : integer; end record;
  type list is array (0 to 15) of natural;
  signal v : std_logic_vector(7 downto 0) := (others => '0');
  signal q : pair := ((others => '0'), 0);
  signal clk : bit;
  signal seen, woken : list := (others => 0);
begin
  clk <= not clk after 1 ns when now < 20 ns else '0';
  stimulus : process
  begin
    wait for 3500 ps;
    v(3) <= '1'; q.a(3) <= '1';
    wait for 2 ns;
    v(5) <= '1'; q.a(5) <= '1';
    wait for 2 ns;
    q.n <= 4; v(3) <= '1';
    wait for 2 ns;
    v(3) <= '0'; q.a(3) <= '0';
    wait;
  end process;
  sample : process (clk)
    procedure count(i : natural; b : boolean) is
    begin
      if b then seen(i) <= seen(i) + 1; end if;
    end procedure;
  begin
    count(0, v(3)'stable(2 ns));
    count(1, v(3 downto 2)'stable(2 ns));
    count(2, q.a(3)'stable(2 ns));
    count(3, q.a'stable(2 ns));
    count(4, q.n'stable(3 ns));
    count(5, v(3)'quiet(2 ns));
    count(6, q.n'quiet(3 ns));
    count(7, v'stable(2 ns));
    count(8, v(3)'stable);
  end process;
  process (v(3)'stable) begin woken(0) <= woken(0) + 1; end process;
  process (q.a(3)'stable(2 ns)) begin woken(1) <= woken(1) + 1; end process;
  process (v(3)'quiet) begin woken(2) <= woken(2) + 1; end process;
  process (q.n'quiet(1 ns)) begin woken(3) <= woken(3) + 1; end process;
  process begin wait on q.a(3)'stable; woken(4) <= woken(4) + 1; end process;
  process begin wait on v(5)'quiet(1 ns); woken(5) <= woken(5) + 1; end process;
  process
    procedure check(what : string; got, want : list) is
    begin
      for i in got'range loop
        assert got(i) = want(i)
          report what & " " & integer'image(i) & " is " & integer'image(got(i)) & ", expected " & integer'image(want(i))
          severity failure;
      end loop;
    end procedure;
  begin
    wait for 30 ns;
    check("sample", seen, (17, 17, 17, 15, 18, 15, 18, 15, 21, others => 0));
    check("wakeup", woken, (5, 5, 7, 3, 4, 2, others => 0));
    report "PASS";
    wait;
  end process;
end architecture;

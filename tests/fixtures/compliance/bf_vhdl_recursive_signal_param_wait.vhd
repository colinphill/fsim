-- fsim: top=bf_vhdl_recursive_signal_param_wait(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.3, 10.2: a recursive procedure passes its signal
-- parameter on to its own recursive call, which waits on it: each
-- activation's signal parameter denotes the same actual signal.
entity bf_vhdl_recursive_signal_param_wait is
end entity;

architecture sim of bf_vhdl_recursive_signal_param_wait is
  signal clk : bit := '0';
  signal done : boolean := false;
  procedure recw(signal c : in bit; variable l : inout integer; n : integer) is
    variable t : integer := 0;
  begin
    l := l * 10 + n;
    if n > 0 then
      wait until c = '1';
      recw(c, t, n - 1);
      l := l * 100 + t;
    end if;
  end procedure;
begin
  clk <= not clk after 5 ns when not done;
  process
    variable q : integer := 0;
    variable total : integer := 0;
  begin
    for i in 1 to 6 loop
      recw(clk, q, i mod 3);
      wait until clk = '1';
      total := total + q;
      q := 0;
    end loop;
    if total = 800 and now = 115 ns then
      report "PASS";
    else
      report "FAIL total=" & integer'image(total) & " now=" & time'image(now);
    end if;
    done <= true;
    wait;
  end process;
end architecture;

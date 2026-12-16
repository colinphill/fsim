-- fsim: top=bf_stop_line_inout(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.5.6, 16.4: std.env.STOP inside a procedure whose LINE
-- formal is inout, resumed from Tcl four times: after each resume the
-- process goes on with the LINE the procedure left (its writes before and
-- after the STOP), across activations of generated code, of the reference
-- evaluator after the STOP, and of the per-operation tier.
use std.textio.all;
use std.env.all;

entity bf_stop_line_inout is
end entity;

architecture sim of bf_stop_line_inout is
  signal clk : bit := '0';
  signal done : boolean := false;
  procedure add(variable l : inout line; n : integer) is
  begin
    write(l, n);
    if n mod 50 = 49 then
      stop;
    end if;
    write(l, string'(","));
  end procedure;
begin
  clk <= not clk after 5 ns when not done;
  process
    variable l : line;
    variable tot : integer := 0;
  begin
    for i in 1 to 200 loop
      add(l, i);
      wait until clk = '1';
      if i mod 10 = 0 then
        tot := tot + l.all'length;
        deallocate(l);
      end if;
    end loop;
    if tot = 692 then
      report "PASS";
    else
      report "FAIL tot=" & integer'image(tot);
    end if;
    done <= true;
    wait;
  end process;
end architecture;

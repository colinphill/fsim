-- fsim: top=loop_entry(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Long loops in one activation of a process (IEEE 1076-2008 10.10,
-- 11.3): a loop inside a called procedure, a list built and walked through
-- an access type, and element assignments that leave some elements 'U'.
-- The values do not depend on how the run is executed; run_loop_entry.cmake
-- runs it where the kernel's code for the process is compiled during the
-- first loop, so the run goes on in that code at a loop header.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity loop_entry is
end entity;

architecture sim of loop_entry is
  type node;
  type node_ptr is access node;
  type node is record
    v : integer;
    nxt : node_ptr;
  end record;

  procedure churn(variable acc : inout integer; n : in integer) is
    variable u : unsigned(15 downto 0) := x"0001";
  begin
    for i in 1 to n loop
      acc := (acc * 3 + i) mod 1000003;
      u := u rol 1;
      if u(0) = '1' then
        acc := acc + to_integer(u(7 downto 0));
      end if;
    end loop;
  end procedure;
begin
  process
    variable s : integer := 7;
    variable head, p : node_ptr;
    variable x : std_logic_vector(7 downto 0) := (others => 'U');
    variable count : natural := 0;
  begin
    for i in 1 to 3 loop
      churn(s, 60000);
      report "after churn " & integer'image(i) & " s=" & integer'image(s);
      wait for 1 ns;
    end loop;
    for i in 1 to 50000 loop
      p := new node'(i mod 97, head);
      head := p;
    end loop;
    p := head;
    while p /= null loop
      count := count + p.v;
      p := p.nxt;
    end loop;
    report "list sum " & integer'image(count);
    for i in 0 to 70000 loop
      if i mod 3 = 0 then
        x(i mod 4) := '1';
      else
        x(i mod 4) := '0';
      end if;
    end loop;
    report "x " & to_string(x);
    wait;
  end process;
end architecture;

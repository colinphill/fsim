-- SPDX-License-Identifier: Apache-2.0
-- Two protected queues' heaps (IEEE 1076-2008 5.4.1, 5.6.2) reached through
-- a package procedure with a signal parameter: one program binds either
-- object per activation (not a fixed kernel tuple member).
library ieee; use ieee.std_logic_1164.all;
package heap_shared_pkg is
  type node; type node_ptr is access node;
  type node is record value : integer; next_node : node_ptr; end record;
  type queue_t is protected
    procedure push(v : integer);
    impure function count return natural;
    impure function total return integer;
  end protected;
  procedure feed(variable q : inout queue_t; signal clk : in std_logic; v : integer);
end package;
package body heap_shared_pkg is
  type queue_t is protected body
    variable head : node_ptr := null;
    variable n : natural := 0;
    procedure push(v : integer) is
    begin
      head := new node'(v, head); n := n + 1;
    end procedure;
    impure function count return natural is begin return n; end function;
    impure function total return integer is
      variable p : node_ptr := head; variable s : integer := 0;
    begin
      while p /= null loop s := s + p.value; p := p.next_node; end loop;
      return s;
    end function;
  end protected body;
  procedure feed(variable q : inout queue_t; signal clk : in std_logic; v : integer) is
  begin
    if clk = '1' then q.push(v + 1); else q.push(v); end if;
  end procedure;
end package body;
library ieee; use ieee.std_logic_1164.all; use work.heap_shared_pkg.all;
entity heap_shared is end entity;
architecture sim of heap_shared is
  shared variable q1, q2 : queue_t;
  signal clk, step : std_logic := '0';
begin
  -- A second process: the feeding one is not the kernel's host, so the
  -- kernel records an image a second run restores.
  clk <= step;
  process
  begin
    for i in 1 to 3000 loop
      feed(q1, clk, i);
      feed(q2, clk, 2 * i);
      if i mod 500 = 0 then step <= not step; wait for 1 ns; end if;
    end loop;
    report "c1=" & integer'image(q1.count) & " t1=" & integer'image(q1.total)
      & " c2=" & integer'image(q2.count) & " t2=" & integer'image(q2.total);
    wait;
  end process;
end architecture;

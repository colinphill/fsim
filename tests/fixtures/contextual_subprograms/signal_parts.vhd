-- SPDX-License-Identifier: Apache-2.0
--
-- Signal formals bound to parts of signals (record elements and array
-- elements, IEEE 1076-2008 6.5.7.1): the contextual program binds the root
-- signal and keeps the constant selection in its key (REPLAN R3 slice C).
-- xfer reads and drives fields of b1 and of b2 (one root shape; the
-- constant actual keys them apart until R4), pulse drives elements of clks,
-- strobe passes a field of its own record formal on to pulse (one program
-- for b1 and b2 each way). xfer uses addr'RANGE, not a signal attribute.
-- Reports verified on nvc 1.23.1.
library ieee;
use ieee.std_logic_1164.all;
package pp is
  type bus_t is record
    cs   : std_logic;
    addr : std_logic_vector(3 downto 0);
    rdy  : std_logic;
  end record;
  procedure pulse(signal s : inout std_logic; constant t : time);
  procedure xfer(signal cs : out std_logic; signal addr : out std_logic_vector;
                 signal rdy : in std_logic; constant a : natural; variable seen : out std_logic);
  procedure strobe(signal b : inout bus_t);
  function enc(v : std_logic_vector) return string;
end package;
package body pp is
  procedure pulse(signal s : inout std_logic; constant t : time) is
  begin
    s <= not s;
    wait for t;
    s <= not s;
    wait for t;
  end procedure;
  procedure xfer(signal cs : out std_logic; signal addr : out std_logic_vector;
                 signal rdy : in std_logic; constant a : natural; variable seen : out std_logic) is
    variable v : std_logic_vector(addr'range);
  begin
    for i in addr'range loop
      if (a / 2**(i - addr'right)) mod 2 = 1 then v(i) := '1'; else v(i) := '0'; end if;
    end loop;
    cs <= '1';
    addr <= v;
    wait for 1 ns;
    seen := rdy;
    cs <= '0';
  end procedure;
  -- A field of its own record formal passed on (a part of a slot).
  procedure strobe(signal b : inout bus_t) is
  begin
    pulse(b.rdy, 1 ns);
  end procedure;
  function enc(v : std_logic_vector) return string is
    variable r : string(1 to v'length);
    variable k : positive := 1;
  begin
    for i in v'range loop
      r(k) := character'val(character'pos('0') + std_ulogic'pos(v(i)));
      k := k + 1;
    end loop;
    return r;
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.pp.all;
entity tb is end entity;
architecture a of tb is
  signal b1 : bus_t := ('0', "0000", '1');
  signal b2 : bus_t := ('0', "0000", '0');
  signal clks : std_logic_vector(0 to 3) := "0101";
begin
  p1 : process
    variable seen : std_logic;
  begin
    xfer(b1.cs, b1.addr, b1.rdy, 5, seen);
    report "ctx s1=" & enc((0 => seen));
    pulse(clks(1), 2 ns);
    strobe(b1);
    report "ctx a1=" & enc(b1.addr) & enc((b1.cs, b1.rdy));
    report "ctx c=" & enc(clks);
    wait;
  end process;
  p2 : process
    variable seen : std_logic;
  begin
    xfer(b2.cs, b2.addr, b2.rdy, 10, seen);
    report "ctx s2=" & enc((0 => seen));
    pulse(clks(2), 1 ns);
    strobe(b2);
    report "ctx a2=" & enc(b2.addr) & enc((b2.cs, b2.rdy));
    wait;
  end process;
end architecture;

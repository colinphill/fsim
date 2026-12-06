-- SPDX-License-Identifier: Apache-2.0
--
-- Package procedures driving their signal formals (IEEE 1076-2008 4.2.2.3,
-- 10.5.2.1): each call's driver is the calling process's on the actual. Two
-- processes drive the resolved bus4 through drivez (one contextual program
-- for both) and setbit, whose target selected by a run-time index drives the
-- whole actual (longest static prefix, 14.7.2); toggle reads and drives its
-- inout formal (a and b share one program). Reports verified on nvc 1.23.1.
library ieee;
use ieee.std_logic_1164.all;
package bp is
  procedure toggle(signal s : inout std_logic_vector);
  procedure setbit(signal s : out std_logic_vector; i : natural; v : std_logic);
  procedure drivez(signal s : out std_logic_vector);
  function enc(v : std_logic_vector) return string;
end package;
package body bp is
  procedure toggle(signal s : inout std_logic_vector) is
  begin
    s <= not s;
  end procedure;
  procedure setbit(signal s : out std_logic_vector; i : natural; v : std_logic) is
  begin
    s(i) <= v;
  end procedure;
  procedure drivez(signal s : out std_logic_vector) is
  begin
    s <= (s'range => 'Z');
  end procedure;
  -- Each element as its position in STD_ULOGIC (U=0 X=1 0=2 1=3 Z=4 ...).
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
use work.bp.all;
entity tb is end entity;
architecture a of tb is
  signal a : std_logic_vector(3 downto 0) := "0101";
  signal b : std_logic_vector(3 downto 0) := "0011";
  signal bus4 : std_logic_vector(3 downto 0);
begin
  p1 : process
  begin
    drivez(bus4);
    wait for 1 ns;
    setbit(bus4, 0, '1');
    toggle(a);
    toggle(b);
    wait for 2 ns;
    report "ctx bus=" & enc(bus4);
    report "ctx a=" & enc(a);
    report "ctx b=" & enc(b);
    wait;
  end process;
  p2 : process
  begin
    drivez(bus4);
    wait for 2 ns;
    setbit(bus4, 3, '0');
    wait;
  end process;
end architecture;

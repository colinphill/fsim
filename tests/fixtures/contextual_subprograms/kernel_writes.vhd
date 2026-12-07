-- SPDX-License-Identifier: Apache-2.0
--
-- Package procedures driving their signal formals in the kernel (REPLAN R3
-- step 4d; IEEE 1076-2008 4.2.2.3, 10.5.2.1): each write is the calling
-- process's driver of the actual. Two processes share put (one program
-- member per process), bump reads and drives its inout formal, clk_gen
-- drives its formal across waits, drive writes a resolved bus from two
-- processes and setpart a part actual. Reports verified on nvc 1.23.1 and
-- Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
package kp is
  procedure put(signal s : out integer; v : integer);
  procedure bump(signal s : inout integer);
  procedure clk_gen(signal c : out bit; n : natural);
  procedure drive(signal s : out std_logic_vector; v : std_logic_vector);
  procedure setpart(signal s : out bit_vector; v : bit);
  function enc(v : std_logic_vector) return string;
  function num(v : bit_vector) return natural;
end package;
package body kp is
  procedure put(signal s : out integer; v : integer) is
  begin
    s <= v;
  end procedure;
  procedure bump(signal s : inout integer) is
  begin
    s <= s + 1;
  end procedure;
  procedure clk_gen(signal c : out bit; n : natural) is
  begin
    for k in 1 to n loop
      c <= '1';
      wait for 5 ns;
      c <= '0';
      wait for 5 ns;
    end loop;
  end procedure;
  procedure drive(signal s : out std_logic_vector; v : std_logic_vector) is
  begin
    s <= v;
  end procedure;
  procedure setpart(signal s : out bit_vector; v : bit) is
  begin
    s <= (s'range => v);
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
  function num(v : bit_vector) return natural is
    variable r : natural := 0;
  begin
    for i in v'range loop
      r := 2 * r + bit'pos(v(i));
    end loop;
    return r;
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.kp.all;
entity tb is end entity;
architecture a of tb is
  signal x, y, z : integer := 0;
  signal clk : bit;
  signal edges : integer := 0;
  signal bus4 : std_logic_vector(3 downto 0);
  signal bv : bit_vector(7 downto 0) := x"00";
begin
  p1 : process
  begin
    for k in 1 to 5 loop
      put(x, k * 10);
      bump(z);
      wait for 1 ns;
    end loop;
    drive(bus4, "1Z0Z");
    setpart(bv(7 downto 4), '1');
    wait for 1 ns;
    report "ctx x=" & integer'image(x);
    report "ctx z=" & integer'image(z);
    report "ctx bus=" & enc(bus4);
    report "ctx bv=" & integer'image(num(bv));
    wait;
  end process;
  p2 : process
  begin
    for k in 1 to 5 loop
      put(y, k * 3);
      wait for 1 ns;
    end loop;
    drive(bus4, "ZZZ1");
    setpart(bv(3 downto 0), '1');
    wait for 1 ns;
    report "ctx y=" & integer'image(y);
    wait;
  end process;
  pc : process
  begin
    clk_gen(clk, 4);
    report "ctx edges=" & integer'image(edges);
    wait;
  end process;
  pe : process (clk)
  begin
    if clk'event and clk = '1' then
      edges <= edges + 1;
    end if;
  end process;
end architecture;

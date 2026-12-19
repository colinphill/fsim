-- SPDX-License-Identifier: Apache-2.0
-- A protected type declared in a package, as testbench libraries declare
-- theirs (IEEE 1076-2008 5.6.2), with a STRING field, a long STRING field,
-- a LINE field and an access-to-STRING heap, which a clocked process
-- updates on every rising edge and a second process reads after zero-delay
-- handshakes: the values, the order and the times are as the interpreter
-- (and nvc) give them while the kernel, which owns the fields, runs the
-- delta cycles and time steps itself (I6-2-P1).
library ieee;
use ieee.std_logic_1164.all;
use std.textio.all;

package delta_warp_protected_pkg is
  type string_ptr is access string;
  type log_t is protected
    procedure note(c : character);
    procedure append(s : string);
    procedure name(s : string);
    impure function marks return string;
    impure function tail return string;
    impure function count return natural;
    impure function named return string;
  end protected;
end package;

package body delta_warp_protected_pkg is
  type log_t is protected body
    variable order : string(1 to 8) := (others => '.');
    variable pos : natural := 0;
    variable long : string(1 to 300) := (others => ' ');
    variable used : natural := 0;
    variable text : line;
    variable tag : string_ptr := new string'("none");

    procedure note(c : character) is
    begin
      pos := pos mod 8 + 1;
      order(pos) := c;
    end procedure;

    procedure append(s : string) is
    begin
      for i in s'range loop
        used := used mod 300 + 1;
        long(used) := s(i);
      end loop;
      if text = null then
        write(text, s);
      elsif text'length < 40 then
        write(text, s);
      else
        deallocate(text);
        write(text, s);
      end if;
    end procedure;

    procedure name(s : string) is
    begin
      deallocate(tag);
      tag := new string'(s);
    end procedure;

    impure function marks return string is
    begin
      return order;
    end function;

    impure function tail return string is
    begin
      if text = null then
        return "";
      end if;
      return text.all;
    end function;

    impure function count return natural is
    begin
      return used;
    end function;

    impure function named return string is
    begin
      return tag.all;
    end function;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.delta_warp_protected_pkg.all;

entity top is
end entity;

architecture a of top is
  shared variable log : log_t;
  signal clk : std_logic := '0';
  signal req, ack : natural := 0;
begin
  clk <= not clk after 5 ns;

  driver : process (clk)
    variable n : natural := 0;
  begin
    if rising_edge(clk) then
      n := n + 1;
      log.note(character'val(character'pos('a') + n mod 26));
      log.append(integer'image(n mod 10));
      if n mod 100 = 0 then
        log.name("cycle" & integer'image(n));
      end if;
      req <= n;
    end if;
  end process;

  -- A zero-delay handshake on every request.
  answer : process (req)
  begin
    ack <= req;
  end process;

  watch : process
  begin
    wait until ack = 3;
    report "warp three " & time'image(now) & " " & log.marks & " [" & log.tail & "]";
    wait until ack = 250;
    report "warp mid " & time'image(now) & " " & log.marks & " " & integer'image(log.count)
      & " " & log.named;
    wait until ack = 2000;
    report "warp end " & time'image(now) & " " & log.marks & " " & integer'image(log.count)
      & " " & log.named & " [" & log.tail & "]";
    std.env.finish;
    wait;
  end process;
end architecture;

-- SPDX-License-Identifier: Apache-2.0
--
-- Signal attributes of signal formals in contextual programs (REPLAN R3 step
-- 4b, IEEE 1076-2008 16.2.4): 'EVENT, 'ACTIVE, 'LAST_VALUE (whole and
-- element), 'LAST_EVENT and 'LAST_ACTIVE each read the history of the
-- actual the invocation binds. Reports verified on nvc 1.23.1; Vivado xsim
-- 2025.2.1 agrees on all but the 'ACTIVE forms, which its elaborator cannot
-- compile for a signal parameter.
library ieee;
use ieee.std_logic_1164.all;
package ka is
  function evt(signal s : in std_logic_vector) return natural;
  function lastv(signal s : in std_logic_vector) return std_logic_vector;
  subtype byte is std_logic_vector(7 downto 0);
  function elast(signal s : in byte) return std_logic;
  function since(signal s : in std_logic_vector) return time;
  function act(signal s : in std_logic) return natural;
  function tsince(signal s : in std_logic) return time;
end package;
package body ka is
  function evt(signal s : in std_logic_vector) return natural is
  begin
    if s'event then return 1; end if;
    return 0;
  end function;
  function lastv(signal s : in std_logic_vector) return std_logic_vector is
  begin
    return s'last_value;
  end function;
  function elast(signal s : in byte) return std_logic is
  begin
    return s(0)'last_value;
  end function;
  function since(signal s : in std_logic_vector) return time is
  begin
    return s'last_event;
  end function;
  function act(signal s : in std_logic) return natural is
  begin
    if s'active then return 1; end if;
    return 0;
  end function;
  function tsince(signal s : in std_logic) return time is
  begin
    return s'last_active;
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.ka.all;
entity tb is end entity;
architecture a of tb is
  signal a : std_logic_vector(7 downto 0) := x"00";
  signal b : std_logic_vector(7 downto 0) := x"00";
  signal c : std_logic := '0';
  signal d : std_logic := '0';
begin
  stim : process
  begin
    wait for 3 ns; a <= x"11";
    wait for 4 ns; b <= x"22"; c <= '1';
    wait for 5 ns; a <= x"13"; d <= '0';
    wait for 2 ns; b <= x"23"; c <= '1';
    wait for 6 ns; a <= x"12"; b <= x"22";
    wait;
  end process;
  obs : process (a, b, c, d)
    variable ea, eb, ac, ad : natural := 0;
    variable xa, xb : std_logic_vector(7 downto 0) := x"00";
    variable la, lb : std_logic := '0';
    variable ta, tb : time := 0 ns;
  begin
    ea := ea + evt(a); eb := eb + evt(b);
    ac := ac + act(c); ad := ad + act(d);
    if now > 0 ns then
      xa := xa xor lastv(a); xb := xb xor lastv(b);
      if elast(a) = '1' then la := not la; end if;
      if elast(b) = '1' then lb := not lb; end if;
      if since(a) < 1 us then ta := ta + since(a); end if;
      if since(b) < 1 us then tb := tb + since(b); end if;
    end if;
    if now = 20 ns then
      report "ctx ea=" & integer'image(ea);
      report "ctx eb=" & integer'image(eb);
      report "ctx ac=" & integer'image(ac);
      report "ctx ad=" & integer'image(ad);
      report "ctx xa=" & to_hstring(xa);
      report "ctx xb=" & to_hstring(xb);
      report "ctx la=" & std_logic'image(la)(2);
      report "ctx lb=" & std_logic'image(lb)(2);
      report "ctx ta=" & integer'image(ta / 1 ns);
      report "ctx tb=" & integer'image(tb / 1 ns);
      report "ctx tc=" & integer'image(tsince(c) / 1 ns);
      report "ctx td=" & integer'image(tsince(d) / 1 ns);
    end if;
  end process;
end architecture;

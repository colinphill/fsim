-- SPDX-License-Identifier: Apache-2.0
--
-- 'LAST_VALUE of an indexed or sliced signal name (IEEE 1076-2008 16.2.4),
-- of a signal and of a signal formal (F-BF-ELEMENT-LAST-VALUE). A scalar
-- element counts only its own events (a1=0, as nvc 1.23.1); a slice is taken
-- element by element as the whole signal's elements are, an assigned element
-- taking its prior value in a cycle with an event on the signal (al=10,
-- fl=10, as Vivado xsim 2025.2.1; nvc prints 00). The other reports agree on
-- both.
library ieee;
use ieee.std_logic_1164.all;
package elv is
  subtype nibble is std_logic_vector(3 downto 0);
  function bit0_last(signal s : in nibble) return std_logic;
  function low_last(signal s : in nibble) return std_logic_vector;
end package;
package body elv is
  function bit0_last(signal s : in nibble) return std_logic is
  begin
    return s(0)'last_value;
  end function;
  function low_last(signal s : in nibble) return std_logic_vector is
  begin
    return s(1 downto 0)'last_value;
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use work.elv.all;
entity tb is end entity;
architecture a of tb is
  signal a : nibble := "0000";
  signal b : nibble := "0000";
begin
  stim : process
  begin
    wait for 1 ns; a(1) <= '1'; b(0) <= '1';
    wait for 1 ns; a <= "1010"; b(0) <= '0';
    wait for 1 ns;
    report "ctx a0=" & to_string(a(0)'last_value);
    report "ctx a1=" & to_string(a(1)'last_value);
    report "ctx al=" & to_string(a(1 downto 0)'last_value);
    report "ctx b0=" & to_string(bit0_last(b));
    report "ctx bl=" & to_string(low_last(b));
    report "ctx fl=" & to_string(low_last(a));
    wait;
  end process;
end architecture;

-- fsim: top=bf_vhdl_signal_alias_other_direction_runtime_slice(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An alias declared with a subtype has that subtype's index range (6.6.2):
-- a slice of it runs in the alias's direction, not in the aliased signal's
-- (8.5). Slices whose bounds only run time gives, null ones included, of
-- an alias of a signal and of a signal parameter.
library ieee;
use ieee.std_logic_1164.all;
entity bf_vhdl_signal_alias_other_direction_runtime_slice is
end entity;
architecture sim of bf_vhdl_signal_alias_other_direction_runtime_slice is
  signal sd : std_logic_vector(15 downto 0) := x"A5C3";
  alias sda : std_logic_vector(1 to 16) is sd;
  signal p : integer := 2;
  signal q : integer := 4;
  function ln(x : std_logic_vector) return string is
  begin
    return integer'image(x'length) & "[" & to_string(x) & "]";
  end function;
  procedure via(signal x : in std_logic_vector; lo, hi : integer; result : out integer) is
    alias xa : std_logic_vector(1 to x'length) is x;
  begin
    result := ln(xa(lo to hi))'length;
  end procedure;
begin
  process
    variable failures : natural := 0;
    variable n : integer;
  begin
    wait for 1 ns;
    if ln(sda(p to q)) /= "3[010]" then
      report "alias run-time slice: " & ln(sda(p to q)) severity error;
      failures := failures + 1;
    end if;
    if ln(sda(q to p)) /= "0[]" then
      report "alias null slice: " & ln(sda(q to p)) severity error;
      failures := failures + 1;
    end if;
    via(sd, p, q, n);
    if n /= 6 then
      report "signal parameter alias: " & integer'image(n) severity error;
      failures := failures + 1;
    end if;
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

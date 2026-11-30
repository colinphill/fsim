-- fsim: top=vhdl_subprogram_instance_signature(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.4, 4.5.3: the signature of a subprogram instantiation
-- selects one of several overloaded uninstantiated subprograms the name
-- denotes: the one whose parameter and result base types are those the
-- signature's type marks denote, in order. Values from the LRM (not verified
-- on a commercial simulator: Vivado xsim 2025.2.1 analyzes this source, but
-- its xelab does not simulate generic subprograms, XSIM 43-4187).
library ieee;
use ieee.numeric_std.all;

package templates is
  function scaled generic (factor : integer := 2) parameter (x : integer) return integer;
  function scaled generic (factor : integer := 2) parameter (x : signed) return signed;
  subtype small is integer range 0 to 100;
  function widened generic (extra : integer := 1) parameter (x : integer; y : boolean) return integer;
  function widened generic (extra : integer := 1) parameter (x : integer; y : bit) return integer;
end package;

package body templates is
  function scaled generic (factor : integer := 2) parameter (x : integer) return integer is
  begin
    return x * factor;
  end function;

  function scaled generic (factor : integer := 2) parameter (x : signed) return signed is
  begin
    return resize(x * to_signed(factor, x'length), x'length);
  end function;

  function widened generic (extra : integer := 1) parameter (x : integer; y : boolean) return integer is
  begin
    if y then
      return x + extra;
    end if;
    return x;
  end function;

  function widened generic (extra : integer := 1) parameter (x : integer; y : bit) return integer is
  begin
    return x + 10 * extra;
  end function;
end package body;

library ieee;
use ieee.numeric_std.all;
use work.templates.scaled;
use work.templates.widened;
use work.templates.small;

entity vhdl_subprogram_instance_signature is
end entity;

architecture sim of vhdl_subprogram_instance_signature is
  -- A subtype mark denotes its base type (4.5.3): SMALL selects the
  -- INTEGER profile.
  function scaled_q is new scaled [small return integer] generic map (factor => 4);
  function scaled_s is new scaled [signed return signed] generic map (factor => 3);
  function widened_b is new widened [integer, bit return integer] generic map (extra => 2);
begin
  process
    variable failures : natural := 0;
  begin
    if scaled_q(10) /= 40 then
      report "scaled_q(10) = " & integer'image(scaled_q(10)) severity error;
      failures := failures + 1;
    end if;
    if scaled_s(to_signed(1, 4)) /= to_signed(3, 4) then
      report "scaled_s wrong" severity error;
      failures := failures + 1;
    end if;
    if widened_b(1, '0') /= 21 then
      report "widened_b(1, '0') = " & integer'image(widened_b(1, '0')) severity error;
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;

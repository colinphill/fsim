-- fsim: top=e2_audit_fixed_misc_27(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.6: a type conversion to an unconstrained array subtype
-- (UFIXED is a subtype of UNRESOLVED_ufixed, G.4; and a design's own
-- subtype of an unconstrained array type) takes its operand's index range:
-- SFIXED and UFIXED are closely related (same element type, INTEGER index).
-- Read in an assignment, as an actual of an unconstrained formal, and as the
-- operand of TO_STRING. Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_27 is
end entity e2_audit_fixed_misc_27;

architecture t of e2_audit_fixed_misc_27 is
  type word is array (integer range <>) of std_ulogic;
  subtype plain_word is word;
  type other is array (integer range <>) of std_ulogic;
  function len (x : ufixed) return integer is
  begin
    return x'length;
  end function;
  function high (x : ufixed) return integer is
  begin
    return x'high;
  end function;
begin
  process
    variable ok : boolean := true;
    variable s : sfixed(3 downto -3) := "1101100";
    variable u : ufixed(3 downto -3);
    variable b : other(3 downto -3) := "1101100";
    variable w : word(3 downto -3);
  begin
    u := ufixed(s);
    if to_string(u) /= "1101.100" then
      report "case 1: " & to_string(u) severity error;
      ok := false;
    end if;
    if to_string(ufixed(s)) /= "1101.100" then
      report "case 2: " & to_string(ufixed(s)) severity error;
      ok := false;
    end if;
    if len(ufixed(s)) /= 7 or high(ufixed(s)) /= 3 then
      report "case 3: " & integer'image(len(ufixed(s))) severity error;
      ok := false;
    end if;
    w := plain_word(b);
    if w(3) /= '1' or w(1) /= '0' or w(-1) /= '1' or w(-3) /= '0' then
      report "case 4" severity error;
      ok := false;
    end if;
    assert ok report "fixed_misc_27: FAIL" severity error;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture t;

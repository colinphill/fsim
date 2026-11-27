-- fsim: top=vhdl_user_function_standard_type_name_20261126(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 12.3, 12.4: a function declared in an architecture with
-- the designator of a STD.STANDARD type (NATURAL, BIT) hides that type
-- inside the architecture (the declarative region of the architecture is
-- nested in the one of the context clause's STD.STANDARD), so `natural(i)`
-- and `bit(true)` are calls of those functions (4.2, 9.3.4), not type
-- conversions (9.3.6): 5 + 100 = 105 and 7. Expected values verified on
-- Vivado xsim 2025.2.1.
entity vhdl_user_function_standard_type_name_20261126 is
end entity;

architecture sim of vhdl_user_function_standard_type_name_20261126 is
  function natural(x : integer) return integer is
  begin
    return x + 100;
  end function;
  function bit(x : boolean) return integer is
  begin
    if x then
      return 7;
    end if;
    return 8;
  end function;
begin
  process is
    variable i : integer := 5;
    variable ok : boolean := true;
  begin
    if natural(i) /= 105 then
      report "natural(i) = " & integer'image(natural(i)) severity error;
      ok := false;
    end if;
    if bit(true) /= 7 then
      report "bit(true) = " & integer'image(bit(true)) severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

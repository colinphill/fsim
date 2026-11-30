-- fsim: top=m45_standard_array_subtype_conversion(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.6: a one-dimensional declared array converts to a
-- constrained subtype of a STD.STANDARD array type (16.3) whose element
-- type is its own, and back; the result has the subtype's bounds.
-- F-K-V180: fsim reported such a conversion "not closely related"
-- (FSIM-ELAB-VHCONV-003) because the STANDARD type has no array
-- declaration to compare with. Confirmed on Vivado xsim 2025.2.1.
entity m45_standard_array_subtype_conversion is
end entity;
architecture a of m45_standard_array_subtype_conversion is
  type bits is array (natural range <>) of bit;
  type ints is array (natural range <>) of integer;
  type bools is array (natural range <>) of boolean;
  subtype b4 is bit_vector(1 to 4);
  subtype iv2 is integer_vector(1 to 2);
  subtype bv2 is boolean_vector(0 to 1);
begin
  p : process
    variable u : bits(7 downto 4) := "1001";
    variable i : ints(5 to 6) := (7, 9);
    variable b : bools(3 to 4) := (true, false);
    variable v : bit_vector(1 to 4);
    variable vi : integer_vector(1 to 2);
    variable vb : boolean_vector(0 to 1);
    variable back : ints(0 to 1);
    variable ok : boolean := true;
  begin
    v := b4(u);
    vi := iv2(i);
    vb := bv2(b);
    back := ints(vi);
    if v /= "1001" then
      report "BIT_VECTOR subtype " & to_string(v) severity error;
      ok := false;
    end if;
    if vi(1) /= 7 or vi(2) /= 9 or back(1) /= 9 then
      report "INTEGER_VECTOR subtype" severity error;
      ok := false;
    end if;
    if not vb(0) or vb(1) then
      report "BOOLEAN_VECTOR subtype" severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;

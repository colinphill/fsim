-- fsim: top=be_r5_vhdl_value_attribute_strings(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.2.2, 5.7: T'VALUE of STRING is its parameter without
-- leading and trailing whitespace (a STRING is its own string
-- representation); of another one-dimensional array of a character type
-- the elements are the parameter's characters; of BIT, CHARACTER and
-- SEVERITY_LEVEL the literal the parameter names (gate BE R5,
-- next-gate-found entry 71, F-BE-R5-STRVALUE, F-BE-R5-CHARVALUE).
-- nvc 1.23.1 prints PASS; Vivado xsim 2025.2.1 does not accept T'VALUE of
-- a composite type (VRFC 10-2989).
entity be_r5_vhdl_value_attribute_strings is end entity;
architecture a of be_r5_vhdl_value_attribute_strings is
  type cstr is array (positive range <>) of character;
  type ch is ('a', 'b', 'x', 'y');
  type chs is array (positive range <>) of ch;
begin
  process
    variable s : string(1 to 2);
    variable q : string(1 to 4);
    variable c : cstr(1 to 2);
    variable e : chs(1 to 2);
    variable ok : boolean := true;
  begin
    s := string'value("ab");
    q := string'value("""ab""");
    ok := ok and s = "ab" and q = """ab""";
    ok := ok and string'value("  xy ") = "xy";
    c := cstr'value("ab");
    ok := ok and string(c) = "ab";
    e := chs'value(" ab ");
    ok := ok and e(1) = 'a' and e(2) = 'b';
    ok := ok and bit'value("'1'") = '1' and character'value("'z'") = 'z'
      and severity_level'value(" error ") = error;
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;

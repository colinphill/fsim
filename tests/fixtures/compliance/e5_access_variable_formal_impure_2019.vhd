-- fsim: top=e5_access_variable_formal_impure_2019(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.2.2.1, 6.5.2: a formal of mode inout of an impure
-- function with no class is an interface variable (variable is assumed),
-- which may be of an access type; so is a formal of class variable written
-- with mode in. Vivado xsim 2025.2.1 (xvhdl --2019) accepts it and prints:
--   length 2 3
--   PASS
entity e5_access_variable_formal_impure_2019 is
end entity;

architecture test of e5_access_variable_formal_impure_2019 is
  type uap is access bit_vector;
  impure function g(y : inout uap) return integer is
  begin
    return y'length;
  end function;
  impure function h(variable p : in uap) return integer is
  begin
    return p'length;
  end function;
begin
  process
    variable v : uap := new bit_vector'("10");
    variable w : uap := new bit_vector'("101");
  begin
    report "length " & integer'image(g(v)) & " " & integer'image(h(w));
    report "PASS";
    wait;
  end process;
end architecture;

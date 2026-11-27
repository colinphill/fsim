-- fsim: top=e5_access_variable_formals(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 6.5.2: a formal parameter of an access type is an
-- interface variable: written with the class variable, or of mode inout or
-- out with no class (variable is assumed). Only an interface constant or
-- signal may not be of an access type. Vivado xsim 2025.2.1 accepts it and
-- prints:
--   PASS 2
--   PASS
entity e5_access_variable_formals is
end entity;

architecture test of e5_access_variable_formals is
  type uap is access bit_vector;
  procedure p1(y : inout uap) is begin end procedure;
  procedure p2(variable y : uap) is begin end procedure;
  procedure p3(y : out uap) is begin y := null; end procedure;
  procedure p4(variable y : in uap) is begin end procedure;
begin
  process
    variable v : uap := new bit_vector'("10");
    variable w : uap;
  begin
    p1(v); p2(v); p4(v); p3(w);
    assert w = null and v /= null report "wrong access values" severity failure;
    report "PASS " & integer'image(v'length);
    report "PASS";
    wait;
  end process;
end architecture;

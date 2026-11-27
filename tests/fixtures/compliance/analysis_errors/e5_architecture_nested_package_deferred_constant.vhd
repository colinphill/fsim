-- fsim-expect: FSIM-FE-VHDECL-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.8: a deferred constant of a package declared in an
-- architecture has its full declaration in that package's body, in the same
-- declarative part; here the body omits it.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3256).
entity e5_architecture_nested_package_deferred_constant is
end entity;

architecture a of e5_architecture_nested_package_deferred_constant is
  package inner is
    constant c : integer;
  end package inner;
  package body inner is
  end package body inner;
begin
  process
  begin
    report integer'image(inner.c);
    wait;
  end process;
end architecture;

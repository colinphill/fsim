-- fsim-expect: FSIM-ELAB-VHALIAS-005 top=bf_vhdl_alias_name_formal_index stage=compile std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2 c), 8.1, 9.4.3, 14.6: the name an object alias
-- aliases is a static name, each index in it a static expression. A formal
-- of a subprogram is dynamically elaborated: no globally static primary, nor
-- a locally static one, so V(K) is no static name. (Audit r43: accepted,
-- the element chosen at each use.) nvc 1.16 "aliased name is not static";
-- Vivado xsim 2025.2.1 VRFC 10-8737 "alias object must be a static name".
entity bf_vhdl_alias_name_formal_index is
end entity;

architecture test of bf_vhdl_alias_name_formal_index is
  procedure p(constant v : in string; constant k : in integer) is
    alias e : character is v(k);
  begin
    report "e " & e;
  end procedure;
begin
  process
  begin
    p("abcd", 2);
    wait;
  end process;
end architecture;

-- fsim-expect: FSIM-ELAB-VHALIAS-005 top=bf_vhdl_alias_name_dereference stage=compile std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2 c), 8.1: the name an object alias aliases is a static
-- name; a name that dereferences an access value (PTR.ALL, 8.3) is none.
-- nvc 1.16 "aliased name is not static"; Vivado xsim 2025.2.1 VRFC 10-8737
-- "alias object must be a static name".
entity bf_vhdl_alias_name_dereference is
end entity;

architecture test of bf_vhdl_alias_name_dereference is
  type ptr_t is access string;
begin
  process
    variable ptr : ptr_t := new string'("abcd");
    alias x : string is ptr.all;
  begin
    report "x " & x;
    wait;
  end process;
end architecture;

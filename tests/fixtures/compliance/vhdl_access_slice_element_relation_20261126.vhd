-- fsim: top=vhdl_access_slice_element_relation_20261126(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 8.5, 8.3, 9.2.3: an indexed name whose prefix is a
-- slice of the array an access value designates (`p(1 to 2)(2)`, an
-- implicit dereference) is a value of the element subtype INTEGER, so the
-- predefined relational operators of INTEGER order it as an integer:
-- -3 < 0 and -3 <= -1 are TRUE, -3 > 0 is FALSE. Expected values verified
-- on Vivado xsim 2025.2.1.
entity vhdl_access_slice_element_relation_20261126 is
end entity;

architecture sim of vhdl_access_slice_element_relation_20261126 is
  type a4 is array (0 to 3) of integer;
  type pa4 is access a4;
begin
  process is
    variable p : pa4 := new a4'(1, -2, -3, 4);
    variable ok : boolean := true;
  begin
    if not (p(1 to 2)(2) < 0) then
      report "p(1 to 2)(2) < 0 is FALSE" severity error;
      ok := false;
    end if;
    if not (p(1 to 2)(2) <= -1) then
      report "p(1 to 2)(2) <= -1 is FALSE" severity error;
      ok := false;
    end if;
    if p(1 to 2)(2) > 0 then
      report "p(1 to 2)(2) > 0 is TRUE" severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

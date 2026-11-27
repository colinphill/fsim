-- fsim: top=vhdl_access_slice_element_value_20261126(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 8.5, 8.3: an indexed name whose prefix is a slice of
-- the array an access value designates (`p(1 to 2)(2)`, an implicit
-- dereference) denotes an element of that array, a value of its element
-- subtype INTEGER: its image is a decimal integer (16.2.2 'IMAGE, 5.7
-- TO_STRING) and its division is the integer operation (9.2.7:
-- -3 / 2 = -1). The same holds through `p.all` and through
-- an access to an unconstrained array type, and as the value of an
-- assignment. Expected values verified on Vivado xsim 2025.2.1.
entity vhdl_access_slice_element_value_20261126 is
end entity;

architecture sim of vhdl_access_slice_element_value_20261126 is
  type a4 is array (0 to 3) of integer;
  type pa4 is access a4;
  type ua is array (natural range <>) of integer;
  type pua is access ua;
begin
  process is
    variable p : pa4 := new a4'(1, -2, -3, 4);
    variable q : pua := new ua'(10, -20, 30, 40);
    variable x : integer;
    variable ok : boolean := true;
  begin
    if integer'image(p(1 to 2)(2)) /= "-3" then
      report "p(1 to 2)(2)'image " & integer'image(p(1 to 2)(2))
        severity error;
      ok := false;
    end if;
    if integer'image(p.all(1 to 2)(1)) /= "-2" then
      report "p.all(1 to 2)(1)'image " & integer'image(p.all(1 to 2)(1))
        severity error;
      ok := false;
    end if;
    if integer'image(q(1 to 2)(1)) /= "-20" then
      report "q(1 to 2)(1)'image " & integer'image(q(1 to 2)(1))
        severity error;
      ok := false;
    end if;
    if to_string(p(1 to 2)(2)) /= "-3" then
      report "to_string " & to_string(p(1 to 2)(2)) severity error;
      ok := false;
    end if;
    if (p(1 to 2)(2) / 2) + 0 /= -1 then
      report "(p(1 to 2)(2) / 2) + 0 = "
        & integer'image((p(1 to 2)(2) / 2) + 0) severity error;
      ok := false;
    end if;
    x := p(1 to 2)(2);
    if x /= -3 then
      report "x = " & integer'image(x) severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

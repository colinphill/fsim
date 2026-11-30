-- fsim: top=vhdl_enumeration_string_literal_width(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.2, 5.3.2: a string literal is a value of the
-- one-dimensional array type its context gives, one element of the
-- element type per character. The element type ABC has three literals,
-- so the initial value "10" of an ABC_VECTOR(1 to 2) has the object's
-- length 2 (no length mismatch, 5.3.2.2) and its elements are '1' and
-- '0' (positions 2 and 1). Values from the LRM, confirmed on Vivado xsim
-- 2025.2.1.
entity vhdl_enumeration_string_literal_width is
end entity;

architecture sim of vhdl_enumeration_string_literal_width is
  type abc is ('a', '0', '1');
  type abc_vector is array (natural range <>) of abc;
  type pair is array (0 to 1) of abc_vector(1 to 2);
  function image(v : abc_vector) return string is
    variable r : string(1 to v'length);
  begin
    for i in v'range loop
      r(i - v'low + 1) := abc'image(v(i))(2);
    end loop;
    return r;
  end function;
  constant sa : abc_vector(1 to 2) := "10";
  constant sb : abc_vector(1 to 3) := "a01";
  constant pa : pair := ("01", "1a");
begin
  process
    variable va : abc_vector(1 to 2) := "0a";
    variable failures : natural := 0;
    procedure check(condition : boolean; what : string) is
    begin
      if not condition then
        report "FAIL " & what severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    check(image(sa) = "10", "sa image");
    check(abc'pos(sa(1)) = 2 and abc'pos(sa(2)) = 1, "sa positions");
    check(sa'length = 2, "sa length");
    check(image(sb) = "a01" and abc'pos(sb(3)) = 2, "sb");
    check(image(pa(0)) = "01" and image(pa(1)) = "1a", "pa images");
    check(abc'pos(pa(1)(1)) = 2, "pa position");
    check(image(va) = "0a", "va initial");
    va := "1a";
    check(image(va) = "1a" and va = "1a", "va assigned");
    check(image(sb(2 to 3)) = "01", "sb slice");
    if failures = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

-- fsim: top=bf_vhdl_nested_out_formal_static_enumeration_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An unassigned out formal starts at the left bound of its subtype (IEEE
-- 1076-2008 6.4.2.3, 14.6 b) 5)): for a procedure declared in a process
-- or a function, an enumeration range whose bounds are literals,
-- generics, constants or a 'RANGE is known when the design is elaborated.
package bf_vhdl_nested_out_formal_static_enumeration_range_pkg is
  type col is (red, green, blue, black, white);
  constant pc : col := blue;
  type ca is array (col range <>) of integer;
  constant ka : ca(green to black) := (1, 2, 3);
end package;

use work.bf_vhdl_nested_out_formal_static_enumeration_range_pkg.all;

entity bf_vhdl_nested_out_formal_static_enumeration_range is
  generic (gc : col := green);
end entity;

architecture sim of bf_vhdl_nested_out_formal_static_enumeration_range is
  function image(c : col) return string is
  begin
    return col'image(c) & " ";
  end function;
  function f return string is
    procedure np(o : out col range gc to white; q : out col range pc to white;
                 r : out col range ka'range; s : out character range 'm' to 'z';
                 t : out boolean range true to true) is
    begin
    end procedure;
    variable c1, c2, c3 : col := red;
    variable ch : character := 'a';
    variable b : boolean := false;
  begin
    np(c1, c2, c3, ch, b);
    return image(c1) & image(c2) & image(c3) & ch & " " & boolean'image(b);
  end function;
begin
  process
    procedure pp(o : out character range 'm' to 'z') is
    begin
    end procedure;
    variable ch : character := 'a';
  begin
    pp(ch);
    assert ch = 'm' report "process procedure: " & ch severity failure;
    assert f = "green blue green m true"
      report "function procedure: " & f severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

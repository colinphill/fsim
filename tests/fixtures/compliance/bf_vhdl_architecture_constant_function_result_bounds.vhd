-- fsim: top=bf_vhdl_architecture_constant_function_result_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A constant of an unconstrained STRING subtype declared in an
-- architecture or a package has the index range of its initial value
-- (IEEE 1076-2008 6.4.2.2); a function result's is the one its return
-- statement gave (16.2), not 1 to its length.
package bf_vhdl_architecture_constant_function_result_bounds_pkg is
  function mks(l, r : integer) return string;
  constant pc : string;
end package;

package body bf_vhdl_architecture_constant_function_result_bounds_pkg is
  function mks(l, r : integer) return string is
    variable a : string(l to r);
  begin
    for i in a'range loop
      a(i) := character'val(96 + i);
    end loop;
    return a;
  end function;
  constant pc : string := mks(5, 7);
end package body;

use work.bf_vhdl_architecture_constant_function_result_bounds_pkg.all;

entity bf_vhdl_architecture_constant_function_result_bounds is
end entity;

architecture sim of bf_vhdl_architecture_constant_function_result_bounds is
  subtype str is string;
  function mkd(l, r : integer) return str is
    variable a : str(l downto r);
  begin
    for i in a'range loop
      a(i) := character'val(96 + i);
    end loop;
    return a;
  end function;
  constant c0 : string := mks(3, 6);
  constant c1 : str := mks(3, 6);
  constant cd : string := mkd(9, 7);
  procedure check(tag, got, want : string) is
  begin
    assert got = want report tag & ": got " & got & ", want " & want severity failure;
  end procedure;
  function img(v : string) return string is
  begin
    return integer'image(v'left) & "," & integer'image(v'right) & " " & v;
  end function;
begin
  process
    variable n : natural := 0;
  begin
    check("c0", integer'image(c0'left) & "," & integer'image(c0'right), "3,6");
    check("c0(4 to 5)", c0(4 to 5), "de");
    check("c0(6)", (1 => c0(6)), "f");
    check("img(c0)", img(c0), "3,6 cdef");
    check("c1", img(c1), "3,6 cdef");
    check("cd", img(cd), "9,7 ihg");
    check("cd(8)", (1 => cd(8)), "h");
    check("pc", img(pc), "5,7 efg");
    for i in c0'range loop
      n := n + i;
    end loop;
    check("sum c0'range", integer'image(n), "18");
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=bf_vhdl_qualified_constrained_string_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.5: "The evaluation of a qualified expression evaluates
-- the operand and converts it to the subtype denoted by the type mark": a
-- function returning T'(s), T a constrained STRING subtype, returns T's
-- index range, wherever T is declared (nvc 1.23.1 agrees; xsim 2025.2
-- keeps the operand's range, contrary to 9.3.5).
package bf_vhdl_qualified_constrained_string_range_pkg is
  function package_mark(s : string) return string;
end package;

package body bf_vhdl_qualified_constrained_string_range_pkg is
  function package_mark(s : string) return string is
    subtype two_to_four is string(2 to 4);
  begin
    return two_to_four'(s);
  end function;
end package body;

use work.bf_vhdl_qualified_constrained_string_range_pkg.all;

entity bf_vhdl_qualified_constrained_string_range is
end entity;

architecture sim of bf_vhdl_qualified_constrained_string_range is
  subtype three is string(1 to 3);

  function b(s : string) return string is
  begin
    return integer'image(s'left) & ":" & integer'image(s'right) & ":"
      & boolean'image(s'ascending);
  end function;

  function outer_mark(s : string) return string is
  begin
    return three'(s);
  end function;

  function local_mark(s : string) return string is
    subtype down3 is string(3 downto 1);
  begin
    return down3'(s);
  end function;
begin
  process
    variable d : string(9 downto 7) := "xyz";
    variable w : string(9 downto 6) := "wxyz";
  begin
    assert b(package_mark(w(9 downto 7))) = "2:4:true"
      report "package slice " & b(package_mark(w(9 downto 7))) severity failure;
    assert b(local_mark(w(8 downto 6))) = "3:1:false"
      report "local slice " & b(local_mark(w(8 downto 6))) severity failure;
    assert b(outer_mark(d)) = "1:3:true" report "outer " & b(outer_mark(d)) severity failure;
    assert b(local_mark(d)) = "3:1:false" report "local " & b(local_mark(d)) severity failure;
    assert b(package_mark(d)) = "2:4:true" report "package " & b(package_mark(d)) severity failure;
    assert outer_mark(d) = "xyz" and local_mark(d) = "xyz" and package_mark(d) = "xyz"
      report "values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

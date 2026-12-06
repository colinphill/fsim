-- fsim: top=bf_uvvm_loop_bound_minimum_length(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A for loop's range bound may be any expression of the parameter's type
-- evaluated when the loop is entered (IEEE 1076-2008 10.10); here the
-- implicit MINIMUM/MAXIMUM of INTEGER (5.2.6) of a variable and the 'LENGTH
-- of an unconstrained formal (a universal_integer, converted, 9.3.6). UVVM
-- string_methods_pkg wrap_lines():
-- for i in (v_last_string_wrap + 1) to minimum(v_max_string_wrap + 1, C_TEXT_LINES_STR_WIDTH) loop
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_loop_bound_minimum_length_p is
  function count_after(s : string; first : natural) return natural;
  function count_up_to(s : string; first : natural) return natural;
end package;

package body bf_uvvm_loop_bound_minimum_length_p is
  function count_after(s : string; first : natural) return natural is
    constant C : string(1 to s'length) := s;
    variable v_last : natural := first;
    variable n : natural := 0;
  begin
    for i in (v_last + 1) to minimum(v_last + 3, C'length) loop
      n := n + 1;
    end loop;
    return n;
  end function;

  function count_up_to(s : string; first : natural) return natural is
    variable n : natural := 0;
  begin
    for i in 1 to maximum(first, s'length) loop
      n := n + 1;
    end loop;
    return n;
  end function;
end package body;

use work.bf_uvvm_loop_bound_minimum_length_p.all;
entity bf_uvvm_loop_bound_minimum_length is
end entity;

architecture t of bf_uvvm_loop_bound_minimum_length is
begin
  process
  begin
    assert count_after("abcdef", 1) = 3 report "FAIL: minimum, room" severity failure;
    assert count_after("abc", 2) = 1 report "FAIL: minimum, length" severity failure;
    assert count_after("ab", 2) = 0 report "FAIL: null range" severity failure;
    assert count_up_to("abc", 5) = 5 report "FAIL: maximum, variable" severity failure;
    assert count_up_to("abcdefg", 2) = 7 report "FAIL: maximum, length" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

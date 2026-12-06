-- fsim: top=bf_uvvm_string_runtime_length_argument(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The 'LENGTH of an unconstrained STRING formal is its actual's (IEEE
-- 1076-2008 4.2.2.3, 16.2.3), known only when the subprogram runs; it may be
-- an actual of a call whose STRING result is assigned. UVVM
-- string_methods_pkg justify():
-- v_formatted_val := pad_string(remove_initial_chars(val, n), ' ', v_formatted_val'length, LEFT);
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
use std.textio.all;
package bf_uvvm_srla_p is
  function pad_string(val : string; char : character; width : natural; side : side := LEFT) return string;
  function remove_initial_chars(source : string; num : natural) return string;
  function just(val : string) return string;
end package;

package body bf_uvvm_srla_p is
  function pad_string(val : string; char : character; width : natural; side : side := LEFT) return string is
    constant C_VAL_NORMALISED : string(1 to val'length) := val;
    variable v_result         : string(1 to maximum(1, width));
  begin
    if width = 0 then
      return "";
    elsif width <= C_VAL_NORMALISED'length then
      return C_VAL_NORMALISED(1 to width);
    else
      v_result := (others => char);
      if side = LEFT then
        v_result(1 to C_VAL_NORMALISED'length) := C_VAL_NORMALISED;
      else
        v_result(v_result'length - C_VAL_NORMALISED'length + 1 to v_result'length) := C_VAL_NORMALISED;
      end if;
    end if;
    return v_result;
  end function;

  function remove_initial_chars(source : string; num : natural) return string is
    constant C_SOURCE_NORMALISED : string(1 to source'length) := source;
  begin
    if C_SOURCE_NORMALISED'length <= num then
      return "";
    else
      return C_SOURCE_NORMALISED(1 + num to C_SOURCE_NORMALISED'right);
    end if;
  end function;

  function just(val : string) return string is
    variable v_formatted_val : string(1 to val'length);
    variable n               : natural := 0;
  begin
    while val(val'left + n) = ' ' and n < val'length - 1 loop
      n := n + 1;
    end loop;
    v_formatted_val := pad_string(remove_initial_chars(val, n), ' ', v_formatted_val'length, LEFT);
    return v_formatted_val;
  end function;
end package body;

use std.textio.all;
use work.bf_uvvm_srla_p.all;
entity bf_uvvm_string_runtime_length_argument is
end entity;

architecture t of bf_uvvm_string_runtime_length_argument is
begin
  process
    variable n : integer := 42;
  begin
    assert just("  abc") = "abc  " report "FAIL: literal [" & just("  abc") & "]" severity failure;
    n := n + 1;
    assert just(integer'image(n)) = "43" report "FAIL: image [" & just(integer'image(n)) & "]" severity failure;
    assert just("  " & integer'image(n)) = "43  "
      report "FAIL: concatenation [" & just("  " & integer'image(n)) & "]" severity failure;
    assert pad_string(integer'image(n), '*', integer'image(n)'length + 2, RIGHT) = "**43"
      report "FAIL: right" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

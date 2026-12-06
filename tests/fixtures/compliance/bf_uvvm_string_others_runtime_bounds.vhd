-- fsim: top=bf_uvvm_string_others_runtime_bounds(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An aggregate of one OTHERS choice assigned to a STRING variable whose
-- index range is known only when the subprogram is called takes that range
-- (IEEE 1076-2008 9.3.3.3): as many copies of its element as the target has
-- elements. UVVM string_methods_pkg pad_string():
-- variable v_result : string(1 to maximum(1, width)); v_result := (others => char);
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
use std.textio.all;
package bf_uvvm_string_others_runtime_bounds_p is
  function pad_string(val : string; char : character; width : natural;
                      side : side := LEFT) return string;
end package;

package body bf_uvvm_string_others_runtime_bounds_p is
  function pad_string(val : string; char : character; width : natural;
                      side : side := LEFT) return string is
    constant C_VAL_NORMALISED : string(1 to val'length) := val;
    variable v_result         : string(1 to maximum(1, width));
  begin
    if width = 0 then
      return "";
    elsif width <= C_VAL_NORMALISED'length then
      return C_VAL_NORMALISED(1 to width);
    end if;
    v_result := (others => char);
    if side = LEFT then
      v_result(1 to C_VAL_NORMALISED'length) := C_VAL_NORMALISED;
    else
      v_result(v_result'length - C_VAL_NORMALISED'length + 1 to v_result'length) := C_VAL_NORMALISED;
    end if;
    return v_result;
  end function;
end package body;

use std.textio.all;
use work.bf_uvvm_string_others_runtime_bounds_p.all;
entity bf_uvvm_string_others_runtime_bounds is
end entity;

architecture t of bf_uvvm_string_others_runtime_bounds is
begin
  process
    variable dots : string(1 to 6);
  begin
    dots := pad_string("ab", '.', 6);
    assert dots = "ab...." report "FAIL: left " & dots severity failure;
    dots := pad_string("ab", '-', 6, RIGHT);
    assert dots = "----ab" report "FAIL: right " & dots severity failure;
    assert pad_string("abcdef", '.', 3) = "abc" report "FAIL: truncate" severity failure;
    assert pad_string("x", '*', 4)'length = 4 report "FAIL: length" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

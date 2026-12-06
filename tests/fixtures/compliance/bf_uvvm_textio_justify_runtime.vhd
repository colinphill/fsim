-- fsim: top=bf_uvvm_textio_justify_runtime(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- STD.TEXTIO JUSTIFY (IEEE 1076-2008 16.4) with a SIDE and a WIDTH known only
-- when the subprogram is called: VALUE padded with spaces to FIELD
-- characters, before it for RIGHT and after it for LEFT, never truncated.
-- UVVM string_methods_pkg to_string(t_alert_level, width, justified):
-- return to_upper(justify(C_INNER_STRING, justified, width)).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
use std.textio.all;
package bf_uvvm_textio_justify_runtime_p is
  type t_level is (NOTE, TB_WARNING, ERROR);
  function lvl(val : t_level; width : natural; justified : side := right) return string;
  function pad(val : string; width : natural; justified : side) return string;
end package;

package body bf_uvvm_textio_justify_runtime_p is
  function lvl(val : t_level; width : natural; justified : side := right) return string is
    constant C_INNER : string := t_level'image(val);
  begin
    return justify(C_INNER, justified, width);
  end function;

  function pad(val : string; width : natural; justified : side) return string is
  begin
    return justify(val, justified, width);
  end function;
end package body;

use std.textio.all;
use work.bf_uvvm_textio_justify_runtime_p.all;
entity bf_uvvm_textio_justify_runtime is
end entity;

architecture t of bf_uvvm_textio_justify_runtime is
begin
  process
    variable s : string(1 to 12);
    variable w : natural := 4;
  begin
    assert justify("ab", right, 5) = "   ab" report "FAIL: static right" severity failure;
    assert justify("ab", left, 5) = "ab   " report "FAIL: static left" severity failure;
    s := lvl(TB_WARNING, 12);
    assert s = "  tb_warning" report "FAIL: default side [" & s & "]" severity failure;
    s := lvl(NOTE, 12, left);
    assert s = "note        " report "FAIL: left [" & s & "]" severity failure;
    assert pad("abcdef", 3, left) = "abcdef" report "FAIL: no truncation" severity failure;
    assert pad("abc", w, right) = " abc" report "FAIL: variable width" severity failure;
    assert justify("xy", left, w) = "xy  " report "FAIL: process variable width" severity failure;
    assert pad("", 0, right) = "" report "FAIL: null" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

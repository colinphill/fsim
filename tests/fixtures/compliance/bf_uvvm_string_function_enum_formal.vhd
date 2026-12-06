-- fsim: top=bf_uvvm_string_function_enum_formal(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A function returning STRING whose formals include enumeration types
-- (STD.TEXTIO.SIDE, a declared enumeration), called with literals of them
-- (5.2.2.1, 9.3.4), assigned to a STRING variable of the result's length
-- (10.6.2.1). UVVM methods_pkg log(): v_log_msg_id := to_upper(justify(
-- to_string(msg_id), left, C_LOG_MSG_ID_WIDTH, KEEP_LEADING_SPACE,
-- ALLOW_TRUNCATE)).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
use std.textio.all;
package bf_uvvm_string_function_enum_formal_p is
  type t_format_spaces is (KEEP_LEADING_SPACE, SKIP_LEADING_SPACE);
  function justify(val : string; justified : side; width : natural;
                   format : t_format_spaces) return string;
end package;

package body bf_uvvm_string_function_enum_formal_p is
  function justify(val : string; justified : side; width : natural;
                   format : t_format_spaces) return string is
    variable r : string(1 to width) := (others => ' ');
  begin
    if justified = left then
      r(1 to val'length) := val;
    else
      r(width - val'length + 1 to width) := val;
    end if;
    if format = SKIP_LEADING_SPACE and r(1) = ' ' then
      r(1) := '_';
    end if;
    return r;
  end function;
end package body;

use std.textio.all;
use work.bf_uvvm_string_function_enum_formal_p.all;
entity bf_uvvm_string_function_enum_formal is
end entity;

architecture t of bf_uvvm_string_function_enum_formal is
begin
  process
    variable v : string(1 to 8);
  begin
    v := justify("abc", left, 8, KEEP_LEADING_SPACE);
    assert v = "abc     " report "FAIL: left" severity failure;
    v := justify("abc", right, 8, SKIP_LEADING_SPACE);
    assert v = "_    abc" report "FAIL: right" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

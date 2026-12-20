-- fsim: top=bf_uvvm_std_match_runtime_slices(t) top=bf_uvvm_string_call_record_aggregate(t) top=bf_uvvm_string_element_of_logic_record(t) top=bf_uvvm_string_function_enum_formal(t) top=bf_uvvm_string_others_runtime_bounds(t) top=bf_uvvm_string_runtime_length_argument(t) top=bf_uvvm_textio_justify_runtime(t) top=bf_uvvm_textio_write_time_runtime_unit(t) top=bf_uvvm_time_to_string_constant_unit(t) top=bf_uvvm_to_hstring_runtime_length(a) top=bf_uvvm_unconstrained_constant_attributes(t) top=bf_uvvm_uniform_access_seeds(test) top=bf_uvvm_unsigned_signal_formal_length(t) top=v10b(t) top=bf_vhdl_value_sized_constant_range(sim) top=vb3_entity_prefix_architecture_declaration(t) top=vb3_package_alias_expanded_name(a) top=vb3_record_alias_indexed_element(test) top=vb3_viewed_alias_indexed_targets(test) top=vb3b_library_alias(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_uvvm_std_match_runtime_slices ====
-- NUMERIC_STD STD_MATCH (L, R: STD_ULOGIC_VECTOR) of two slices whose bounds
-- are known only at run time (IEEE 1076-2008 16.8.5, 8.5): equal lengths and
-- MATCH_TABLE elements ('-' matches all, 0/L and 1/H). UVVM methods_pkg
-- matching_values: std_match(a_value1(v_min_length - 1 downto 0), ...).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity bf_uvvm_std_match_runtime_slices is
end entity;
architecture t of bf_uvvm_std_match_runtime_slices is
  function matching(constant value1 : in std_logic_vector; constant value2 : in std_logic_vector) return boolean is
    alias a_value1 : std_logic_vector(value1'length - 1 downto 0) is value1;
    alias a_value2 : std_logic_vector(value2'length - 1 downto 0) is value2;
    variable v_min_length : natural := minimum(a_value1'length, a_value2'length);
  begin
    return std_match(a_value1(v_min_length - 1 downto 0), a_value2(v_min_length - 1 downto 0));
  end function;
begin
  process
    variable x : std_logic_vector(7 downto 0) := x"A5";
    variable y : std_logic_vector(0 to 5) := "10-1-1";
  begin
    assert matching(x, y) report "FAIL 1" severity failure;
    assert not matching(x, "000000") report "FAIL 2" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_string_call_record_aggregate ====
-- A STRING function call whose result length is known only at run time as
-- an element of a record aggregate, its length matching the element's
-- subtype (IEEE 1076-2008 9.3.3.1, 10.6.2.1; UVVM generic_sb_pkg
-- source => pad_string(source, NUL, C_SB_SOURCE_WIDTH)).
-- nvc 1.23.1 and xsim 2025.2.1: PASS.
package bf_uvvm_string_call_record_aggregate_pkg is
  function pad_string(val : string; char : character; width : natural) return string;
end package;
package body bf_uvvm_string_call_record_aggregate_pkg is
  function pad_string(val : string; char : character; width : natural) return string is
    constant C_VAL : string(1 to val'length) := val;
    variable v_result : string(1 to maximum(1, width));
  begin
    if width = 0 then
      return "";
    elsif width <= C_VAL'length then
      return C_VAL(1 to width);
    else
      v_result := (others => char);
      v_result(1 to C_VAL'length) := C_VAL;
    end if;
    return v_result;
  end function;
end package body;
use work.bf_uvvm_string_call_record_aggregate_pkg.all;
entity bf_uvvm_string_call_record_aggregate is end entity;
architecture t of bf_uvvm_string_call_record_aggregate is
  type t_r is record
    source : string(1 to 6);
    n : natural;
  end record;
begin
  process
    variable x : string(1 to 6);
    variable r : t_r;
    variable src : string(1 to 3) := "src";
    variable c : string(1 to 6);
  begin
    x := pad_string(src, '.', 6);
    r.source := pad_string(src, '.', 6);
    c := (pad_string(src, '.', 3) & "abc");
    r := (source => pad_string(src, '.', 6), n => 2);
    assert x = "src..." and r.source = "src..." and r.n = 2 and c = "srcabc" report "FAIL " & x & r.source severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_string_element_of_logic_record ====
-- A STRING element of a record that also has STD_LOGIC_VECTOR elements takes
-- the value of a function call whose result length is known only when the
-- call is evaluated (IEEE 1076-2008 10.6.2.1, 4.2.2.2). UVVM
-- td_target_support_pkg: shared_vvc_cmd.proc_call := pad_string(proc_call,
-- NUL, shared_vvc_cmd.proc_call'length), proc_call built with textio.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use std.textio.all;
entity bf_uvvm_string_element_of_logic_record is
end entity;
architecture t of bf_uvvm_string_element_of_logic_record is
  type t_cmd is record
    proc_call : string(1 to 30);
    n         : integer;
    data      : std_logic_vector(7 downto 0);
  end record;
  constant C_DEFAULT : t_cmd := ((others => NUL), 0, (others => '0'));
  function pad_string(val : string; char : character; width : natural)
    return string is
    constant C_VAL : string(1 to val'length) := val;
    variable v     : string(1 to maximum(1, width));
  begin
    if width <= C_VAL'length then
      return C_VAL(1 to width);
    end if;
    v := (others => char);
    v(1 to C_VAL'length) := C_VAL;
    return v;
  end function;
  impure function img(x : integer) return string is
    variable l : line;
  begin
    write(l, x);
    return l.all;
  end function;
  signal vv : integer := 7;
begin
  process
    variable cmd : t_cmd := C_DEFAULT;
    procedure set_fields(constant proc_call : in string) is
    begin
      cmd := C_DEFAULT;
      cmd.proc_call := pad_string(proc_call, NUL, cmd.proc_call'length);
      cmd.data := x"C3";
    end procedure;
    procedure xmit(signal s : in integer) is
      constant C_PROC_CALL : string := "xmit(" & img(s) & ")";
    begin
      set_fields(C_PROC_CALL);
    end procedure;
  begin
    xmit(vv);
    assert cmd.proc_call(1 to 8) = "xmit(7)" & NUL
      report "FAIL proc_call " & cmd.proc_call(1 to 7) severity failure;
    assert cmd.data = x"C3" report "FAIL data" severity failure;
    vv <= 12345;
    wait for 1 ns;
    xmit(vv);
    assert cmd.proc_call(1 to 12) = "xmit(12345)" & NUL
      report "FAIL proc_call 2" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_string_function_enum_formal ====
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


-- ==== bf_uvvm_string_others_runtime_bounds ====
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


-- ==== bf_uvvm_string_runtime_length_argument ====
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


-- ==== bf_uvvm_textio_justify_runtime ====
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


-- ==== bf_uvvm_textio_write_time_runtime_unit ====
-- STD.TEXTIO WRITE (L, VALUE: TIME, JUSTIFIED, FIELD, UNIT) and TO_STRING
-- (VALUE: TIME; UNIT: TIME) write VALUE in the unit of TIME whose value UNIT
-- has (IEEE 1076-2008 16.4, 5.2.6), also when UNIT is known only at run
-- time. UVVM methods_pkg: write(v_value_line, value, right, 0, v_time_unit)
-- with v_time_unit := get_time_unit(exp).
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 ignores UNIT in TO_STRING and fails
-- "FAIL to_string" (as in bf_uvvm_time_to_string_constant_unit).
use std.textio.all;
entity bf_uvvm_textio_write_time_runtime_unit is
end entity;
architecture t of bf_uvvm_textio_write_time_runtime_unit is
  function get_time_unit(constant value : time) return time is
  begin
    if value mod 1 ns = 0 ns then return ns; elsif value mod 1 ps = 0 ps then return ps; else return fs; end if;
  end function;
begin
  process
    variable l : line;
    variable u : time;
    variable value : time := 1500 ps;
  begin
    u := get_time_unit(value);
    write(l, value, right, 0, u);
    assert l.all = "1500 ps" report "FAIL '" & l.all & "'" severity failure;
    deallocate(l);
    value := 3 ns; u := get_time_unit(value);
    write(l, value, right, 0, u);
    assert l.all = "3 ns" report "FAIL '" & l.all & "'" severity failure;
    assert to_string(value, u) = "3 ns" report "FAIL to_string" severity failure;
    value := 7 fs; u := get_time_unit(value);
    assert to_string(value, u) = "7 fs" report "FAIL to_string fs" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_time_to_string_constant_unit ====
-- TO_STRING (VALUE: TIME; UNIT: TIME) formats VALUE in the unit of TIME
-- whose value UNIT has (IEEE 1076-2008 5.2.6: "The value of this parameter
-- shall be equal to one of the units declared as part of the declaration of
-- type TIME"); so does TEXTIO WRITE of a TIME (16.4). A constant names the
-- unit as well as the unit name does, and so does any TIME value equal to a
-- unit (1000 ps is NS). UVVM methods_pkg alert(): to_string(now,
-- C_LOG_TIME_BASE) with constant C_LOG_TIME_BASE : time := ns.
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 ignores UNIT (it writes every value
-- in its resolution, "15000 ps" for to_string(now, ns)); fsim follows 5.2.6.
use std.textio.all;
package bf_uvvm_time_to_string_constant_unit_p is
  constant C_LOG_TIME_BASE : time := ns;
  constant C_PS_BASE       : time := 1000 fs;
  procedure stamp(variable r : out string);
end package;

package body bf_uvvm_time_to_string_constant_unit_p is
  procedure stamp(variable r : out string) is
  begin
    r := to_string(now, C_LOG_TIME_BASE);
  end procedure;
end package body;

use std.textio.all;
use work.bf_uvvm_time_to_string_constant_unit_p.all;
entity bf_uvvm_time_to_string_constant_unit is
end entity;

architecture t of bf_uvvm_time_to_string_constant_unit is
begin
  process
    variable s : string(1 to 5);
    variable l : line;
  begin
    wait for 15 ns;
    assert to_string(now, ns) = "15 ns" report "FAIL: unit name" severity failure;
    assert to_string(now, C_LOG_TIME_BASE) = "15 ns"
      report "FAIL: constant unit [" & to_string(now, C_LOG_TIME_BASE) & "]" severity failure;
    assert to_string(now, C_PS_BASE) = "15000 ps"
      report "FAIL: unit by value [" & to_string(now, C_PS_BASE) & "]" severity failure;
    assert to_string(2500 ps, C_LOG_TIME_BASE) = "2.5 ns"
      report "FAIL: fraction [" & to_string(2500 ps, C_LOG_TIME_BASE) & "]" severity failure;
    stamp(s);
    assert s = "15 ns" report "FAIL: in a procedure [" & s & "]" severity failure;
    write(l, now, left, 0, C_PS_BASE);
    assert l.all = "15000 ps" report "FAIL: textio write [" & l.all & "]" severity failure;
    deallocate(l);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_to_hstring_runtime_length ====
-- TO_HSTRING and TO_OSTRING (IEEE 1076-2008 16.7, STD_LOGIC_1164) of a
-- formal of an unconstrained array type whose actual's length is known only
-- at run time (4.2.2.2), directly and through an alias with its own index
-- range (6.6.2): the value is padded on the left to whole digits with '0'
-- ('Z' after a leftmost 'Z'; NUMERIC_STD SIGNED, 16.8.1, with its sign
-- bit); a digit of all 'Z' is 'Z', one with another metavalue 'X'. IS_X
-- of such a value is TRUE when an element is neither '0', '1', 'L' nor 'H'.
-- UVVM string_methods_pkg to_string(val, HEX / HEX_BIN_IF_INVALID):
-- alias a_val : std_logic_vector(val'length - 1 downto 0) is val;
-- to_hstring(a_val).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_uvvm_to_hstring_runtime_length_pkg is
  function hx(val : std_logic_vector) return string;
  function ox(val : std_logic_vector) return string;
  function hs(val : signed) return string;
  function os(val : signed) return string;
  function ix(val : std_logic_vector) return boolean;
end package;
package body bf_uvvm_to_hstring_runtime_length_pkg is
  function hx(val : std_logic_vector) return string is
    alias a_val : std_logic_vector(val'length - 1 downto 0) is val;
  begin
    if val'length = 0 then
      return "";
    end if;
    return to_hstring(a_val);
  end function;
  function ox(val : std_logic_vector) return string is
  begin
    return to_ostring(val);
  end function;
  function hs(val : signed) return string is
  begin
    return to_hstring(val);
  end function;
  function os(val : signed) return string is
  begin
    return to_ostring(val);
  end function;
  function ix(val : std_logic_vector) return boolean is
    alias a_val : std_logic_vector(val'length - 1 downto 0) is val;
  begin
    return is_x(a_val);
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_uvvm_to_hstring_runtime_length_pkg.all;
entity bf_uvvm_to_hstring_runtime_length is end entity;
architecture a of bf_uvvm_to_hstring_runtime_length is
  signal vv : integer := 10;
  impure function mk(n : natural; x : boolean) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '0');
  begin
    r(n - 1) := '1';
    r(0) := '1';
    if x then
      r(n / 2) := 'X';
    end if;
    return r;
  end function;
  -- SIGNED 1_0101 of length n.
  impure function mks(n : natural) return signed is
    variable r : signed(n - 1 downto 0) := (others => '0');
  begin
    r(n - 1) := '1';
    r(n - 3) := '1';
    r(0) := '1';
    return r;
  end function;
  -- Z_0101 of length n.
  impure function mkz(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '0');
  begin
    r(n - 1) := 'Z';
    r(n - 3) := '1';
    r(0) := '1';
    return r;
  end function;
  -- 11LH of length n.
  impure function mklh(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '1');
  begin
    r(1) := 'L';
    r(0) := 'H';
    return r;
  end function;
begin
  process
  begin
    wait for 1 ns;
    -- 10 bits 10_0000_0001: hex 201, octal 1001.
    assert hx(mk(vv, false)) = "201" report "FAIL hex " & hx(mk(vv, false)) severity failure;
    assert ox(mk(vv, false)) = "1001" report "FAIL oct " & ox(mk(vv, false)) severity failure;
    -- 10 bits with bit 5 'X': 10_00X0_0001 -> "2X1".
    assert hx(mk(vv, true)) = "2X1" report "FAIL hex X " & hx(mk(vv, true)) severity failure;
    -- 8 bits 1000_0001: 81.
    assert hx(mk(vv - 2, false)) = "81" report "FAIL hex 8 " & hx(mk(vv - 2, false)) severity failure;
    assert to_hstring(mk(vv + 2, false)) = "801" report "FAIL direct" severity failure;
    -- SIGNED 1_0101 extends its sign: 1111_0101 -> F5, 110_101 -> 65.
    assert hs(mks(vv - 5)) = "F5" report "FAIL signed hex " & hs(mks(vv - 5)) severity failure;
    assert os(mks(vv - 5)) = "65" report "FAIL signed oct " & os(mks(vv - 5)) severity failure;
    -- Z_0101 pads with 'Z': ZZZZ_0101 -> Z5; ZZ0_101 -> X5 (a digit mixing Z).
    assert hx(mkz(vv - 5)) = "Z5" report "FAIL z hex " & hx(mkz(vv - 5)) severity failure;
    assert ox(mkz(vv - 5)) = "X5" report "FAIL z oct " & ox(mkz(vv - 5)) severity failure;
    -- L and H read as 0 and 1 (To_X01Z): 11LH -> D.
    assert hx(mklh(vv - 6)) = "D" report "FAIL lh " & hx(mklh(vv - 6)) severity failure;
    assert ix(mk(vv, true)) and ix(mkz(vv - 5)) report "FAIL is_x true" severity failure;
    assert not ix(mk(vv, false)) and not ix(mklh(vv - 6))
      report "FAIL is_x false" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_unconstrained_constant_attributes ====
-- IEEE 1076-2008 5.3.2.2, 16.2.3: a constant of an unconstrained array type
-- takes the index range of its value, so 'LENGTH, 'LEFT, 'RIGHT, 'HIGH and
-- 'LOW of it are known when the package is elaborated, in declaration order
-- (14.4.2). UVVM adaptations_pkg: C_LOG_PREFIX_WIDTH := C_LOG_PREFIX'length
-- with C_LOG_PREFIX : string := "UVVM: ". STRING's index subtype is POSITIVE
-- (a positional value starts at 1), INTEGER_VECTOR's NATURAL (at 0; 9.3.3.3).
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
package bf_uvvm_unconstrained_constant_attributes_p is
  constant C_PREFIX       : string  := "UVVM: ";
  constant C_PREFIX_WIDTH : natural := C_PREFIX'length;
  constant C_LINE_WIDTH   : natural := 175;
  constant C_INFO_WIDTH   : natural := C_LINE_WIDTH - C_PREFIX_WIDTH;
  constant C_PREFIX_HIGH  : positive := C_PREFIX'high;
  constant C_PREFIX_LOW   : positive := C_PREFIX'low;
  constant C_NUMS         : integer_vector := (4, 5, 6, 7);
  constant C_NUMS_LENGTH  : natural := C_NUMS'length;
  constant C_NUMS_RIGHT   : natural := C_NUMS'right;
  constant C_NUMS_HIGH    : natural := C_NUMS'high;
  constant C_FLAGS        : boolean_vector := (true, false, true);
  constant C_FLAGS_LENGTH : natural := C_FLAGS'length;
end package;

use work.bf_uvvm_unconstrained_constant_attributes_p.all;
entity bf_uvvm_unconstrained_constant_attributes is
end entity;

architecture t of bf_uvvm_unconstrained_constant_attributes is
begin
  process
  begin
    assert C_PREFIX_WIDTH = 6 and C_INFO_WIDTH = 169
      report "FAIL: STRING 'length" severity failure;
    assert C_PREFIX_HIGH = 6 and C_PREFIX_LOW = 1
      report "FAIL: STRING 'high/'low" severity failure;
    assert C_NUMS_LENGTH = 4 and C_NUMS_RIGHT = 3 and C_NUMS_HIGH = 3
      report "FAIL: INTEGER_VECTOR attributes" severity failure;
    assert C_FLAGS_LENGTH = 3 report "FAIL: BOOLEAN_VECTOR 'length" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_uniform_access_seeds ====
-- IEEE 1076.2 (MATH_REAL) UNIFORM, IEEE 1076-2019 4.2.2.1, 8.3: the SEED1
-- and SEED2 actuals may be elements of an object an access value
-- designates (`node.seeds(0)`); UNIFORM updates those elements, and the
-- access value itself is untouched. UVVM protected_types_pkg t_seeds keeps
-- its seeds in a linked list and calls
-- `uniform(v_node.seeds_id.seeds(0), v_node.seeds_id.seeds(1), v_rand)`;
-- the access value was taken for the seed and overwritten (FSIM-RUN-CHECK
-- null, stale or foreign handle at the next dereference).
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.math_real.all;

package bf_uvvm_uniform_access_seeds_pkg is
  type t_pos2 is array (0 to 1) of positive;
  type t_item;
  type t_ptr is access t_item;
  type t_item is record
    seeds     : t_pos2;
    next_item : t_ptr;
  end record;
  type t_seeds is protected
    procedure next_seeds(seeds : inout t_pos2);
  end protected;
end package;

package body bf_uvvm_uniform_access_seeds_pkg is
  type t_seeds is protected body
    variable head : t_ptr;
    procedure next_seeds(seeds : inout t_pos2) is
      variable node : t_ptr;
      variable r    : real;
    begin
      if head = null then
        head := new t_item'(seeds => (1, 2), next_item => null);
      end if;
      node := head;
      uniform(node.seeds(0), node.seeds(1), r);
      seeds(0) := node.seeds(0);
      seeds(1) := node.seeds(1);
    end procedure;
  end protected body;
end package body;

library ieee;
use ieee.math_real.all;
use work.bf_uvvm_uniform_access_seeds_pkg.all;

entity bf_uvvm_uniform_access_seeds is
end entity;

architecture test of bf_uvvm_uniform_access_seeds is
  shared variable shared_seeds : t_seeds;
begin
  -- Seeds held by an access value of the process itself.
  local_list : process
    variable node : t_ptr := new t_item'(seeds => (1, 2), next_item => null);
    variable kept : t_ptr;
    variable r    : real;
  begin
    kept := node;
    uniform(node.seeds(0), node.seeds(1), r);
    assert node = kept report "FAIL access value changed" severity failure;
    assert node.seeds(0) = 40014 and node.seeds(1) = 81384
      report "FAIL local seeds " & integer'image(node.seeds(0)) & " "
        & integer'image(node.seeds(1))
      severity failure;
    wait;
  end process;

  -- Seeds held in elements of a local array (written back after the call).
  local_array : process
    variable seeds : t_pos2 := (1, 2);
    variable r     : real;
  begin
    uniform(seeds(0), seeds(1), r);
    assert seeds(0) = 40014 and seeds(1) = 81384
      report "FAIL array seeds " & integer'image(seeds(0)) & " "
        & integer'image(seeds(1))
      severity failure;
    wait;
  end process;

  -- Seeds in a protected object's list, from two processes in turn.
  first : process
    variable s : t_pos2 := (1, 1);
  begin
    shared_seeds.next_seeds(s);
    assert s(0) = 40014 and s(1) = 81384
      report "FAIL first seeds " & integer'image(s(0)) & " "
        & integer'image(s(1))
      severity failure;
    wait;
  end process;

  second : process
    variable s : t_pos2 := (1, 1);
  begin
    wait for 1 ns;
    shared_seeds.next_seeds(s);
    assert s(0) = 1601120196 and s(1) = 1164194329
      report "FAIL second seeds " & integer'image(s(0)) & " "
        & integer'image(s(1))
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_uvvm_unsigned_signal_formal_length ====
-- A signal formal of an unconstrained array type takes the index range of
-- its actual (IEEE 1076-2008 4.2.2.3, 6.5.6.3); 'LENGTH, 'LEFT and 'RANGE of
-- the formal read that range (16.2.3). NUMERIC_STD UNSIGNED / SIGNED signals
-- (16.8.1) as well as STD_LOGIC_VECTOR. UVVM sbi_bfm_pkg sbi_write:
-- signal addr : inout unsigned; ... addr'length.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_uvvm_unsigned_signal_formal_length is
end entity;
architecture t of bf_uvvm_unsigned_signal_formal_length is
  signal a  : unsigned(7 downto 0) := x"5A";
  signal b  : unsigned(2 to 9);
  signal s  : signed(3 downto 0);
  signal sv : std_logic_vector(11 downto 4);
  procedure chk_u(signal addr : in unsigned; constant l : natural;
                  constant lf : integer; constant tag : string) is
    constant C_L : natural := addr'length;
    variable v   : unsigned(addr'length - 1 downto 0);
  begin
    assert C_L = l report "FAIL " & tag & " length" severity failure;
    assert addr'left = lf report "FAIL " & tag & " left" severity failure;
    assert v'length = l report "FAIL " & tag & " v" severity failure;
  end procedure;
  procedure chk_s(signal x : in signed; constant l : natural) is
  begin
    assert x'length = l report "FAIL signed length" severity failure;
  end procedure;
  procedure chk_v(signal x : in std_logic_vector; constant l : natural) is
  begin
    assert x'length = l and x'left = 11 report "FAIL slv" severity failure;
  end procedure;
begin
  process
  begin
    chk_u(a, 8, 7, "a");
    chk_u(b, 8, 2, "b");
    chk_s(s, 4);
    chk_v(sv, 8);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_h6_v10b ====
-- IEEE 1076-2008 15.4.3, 7.3: extended entity, component, generic and port
-- names through binding and configuration (gate BE H6 LRM-risk probe
-- v10b; found E1, the linker split extended names at '.'). Vivado xsim
-- 2025.2.1 passes.
-- component with an extended name bound by default to the entity of the same name (7.3.3); extended formals (6.5.7)
entity \Ext.C\ is generic (\g.1\ : integer := 0); port (\p.o\ : out integer); end entity;
architecture a of \Ext.C\ is begin \p.o\ <= \g.1\ + 1; end architecture;
entity v10b is end entity;
architecture t of v10b is
  component \Ext.C\ is generic (\g.1\ : integer := 0); port (\p.o\ : out integer); end component;
  signal s : integer;
begin
  u : \Ext.C\ generic map (\g.1\ => 4) port map (\p.o\ => s);
  process begin
    wait for 1 ns;
    if s = 5 then report "PASS"; else report "FAIL s=" & integer'image(s) severity error; end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_value_sized_constant_range ====
-- IEEE 1076-2008 5.3.2.2, 9.3.2: an unconstrained constant takes the index
-- range of its value; a string or bit-string literal value in the
-- unconstrained type's context starts at the index subtype's left bound in
-- its direction (NATURAL, POSITIVE: ascending). Its attributes, and
-- objects declared with its range, are the same at elaboration and at run
-- time.
entity bf_vhdl_value_sized_constant_range is
end entity;

architecture sim of bf_vhdl_value_sized_constant_range is
  constant B : bit_vector := "1010";
  constant X : bit_vector := x"A5";
  constant S : string := "abc";
  constant L : integer := B'left;
  constant R : integer := B'right;
  signal sb : bit_vector(B'range);
  signal sx : bit_vector(X'range);
  signal ss : string(S'range);
  signal s1 : bit_vector(B'left to B'right);
begin
  process
    variable vb : bit_vector(B'range);
    variable ok : boolean := true;
  begin
    ok := ok and L = 0 and R = 3 and B'left = 0 and B'right = 3;
    ok := ok and sb'length = 4 and sx'length = 8 and ss'length = 3 and s1'length = 4;
    ok := ok and vb'length = 4 and sx'left = 0 and ss'left = 1 and ss'right = 3;
    if ok then
      report "PASS";
    else
      report "FAIL L=" & integer'image(L) & " R=" & integer'image(R)
        & " sb=" & integer'image(sb'length) & " sx=" & integer'image(sx'length);
    end if;
    wait;
  end process;
end architecture;


-- ==== vb3_entity_prefix_architecture_declaration ====
-- IEEE 1076-2008/2019 8.3, 12.3: within an architecture body, an expanded
-- name whose prefix denotes the corresponding entity declaration selects a
-- declaration of the entity (a port, a generic, an entity declarative item)
-- or of the architecture body itself, also inside nested blocks and as a
-- block port's actual; a nested block's homograph does not hide it there.
-- Vivado xsim 2025.2.1 cannot run the architecture-declaration cases: xvhdl
-- --2008 analyzes them, xelab stops with VRFC 10-2990 "'outer' is not
-- declared in '<entity>'" or a SIGSEGV. Their expected values follow from
-- 1076-2008 8.3 ("An expanded name denotes a named entity declared
-- immediately within an architecture body if the prefix denotes the entity
-- declaration corresponding to the architecture body ... only allowed
-- within the architecture body") and 12.3 (visible by selection); the
-- entity-declaration cases (ec, g) pass on xsim.
entity vb3_entity_prefix_architecture_declaration is
    generic (g : integer := 4);
    constant ec : integer := 7;
end entity;

architecture t of vb3_entity_prefix_architecture_declaration is
    signal outer : bit := '1';
    constant ac : integer := 3;
begin
    ob : block
        signal outer : bit := '0';
        constant ac : integer := 30;
    begin
        ib : block
            port (i : in bit);
            port map (i => vb3_entity_prefix_architecture_declaration.outer);
        begin
            process
            begin
                wait for 1 ns;
                assert i = '1' severity failure;
                assert vb3_entity_prefix_architecture_declaration.outer = '1' severity failure;
                assert vb3_entity_prefix_architecture_declaration.ac = 3 severity failure;
                assert vb3_entity_prefix_architecture_declaration.ec = 7 severity failure;
                assert vb3_entity_prefix_architecture_declaration.g = 4 severity failure;
                assert outer = '0' and ac = 30 severity failure;
                report "PASS";
                wait;
            end process;
        end block;
    end block;
end architecture;


-- ==== vb3_package_alias_expanded_name ====
-- IEEE 1076-2019 6.6.1, 6.6.2, 8.3: a nonobject alias of a package (a
-- library unit) is an alternate name of the package, so the alias's simple
-- name as the prefix of a selected name forms an expanded name that denotes
-- a declaration of the package; also through an alias of the alias, and
-- for an alias of STD.STANDARD in a type mark.
-- Run on Vivado xsim 2025.2.1 (xvhdl --2008): PASS.
package vb3_pkp is
    constant pc : integer := 11;
    function twice (x : integer) return integer;
end package;

package body vb3_pkp is
    function twice (x : integer) return integer is
    begin
        return 2 * x;
    end function;
end package body;

entity vb3_package_alias_expanded_name is
end entity;

architecture a of vb3_package_alias_expanded_name is
    alias k is work.vb3_pkp;
    alias kk is k;
    alias s is std.standard;
    constant c : s.integer := 3;
begin
    process
    begin
        assert k.pc = 11 severity failure;
        assert kk.pc = 11 severity failure;
        assert k.twice(k.pc) = 22 severity failure;
        assert c = 3 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vb3_record_alias_indexed_element ====
-- IEEE 1076-2019 6.6.2, 8.3, 8.4: an object alias without a subtype
-- indication has the subtype of its name, so `a.f(i)` through an alias of
-- a whole record object (`alias ra is r`) or of a record part of an object
-- (`alias rr is recs(1)`) indexes element f of the record the alias denotes,
-- read and written.
-- Run on Vivado xsim 2025.2.1 (xvhdl --2008): PASS. Probe values there:
-- rr.f(3) = '1', ra.f(2) = '1'.
entity vb3_record_alias_indexed_element is
end entity;

architecture test of vb3_record_alias_indexed_element is
    type rec is record
        f : bit_vector(3 downto 0);
        g : bit;
    end record;
    type recs_t is array (0 to 2) of rec;
    signal recs : recs_t := (others => (f => "1000", g => '1'));
    alias rr is recs(1);
    signal r : rec := (f => "0100", g => '0');
    alias ra is r;
    alias rf is r.f;
begin
    rr.f(0) <= '1' after 1 ns;
    ra.f(1) <= '1' after 1 ns;
    process
        variable v : rec := (f => "0000", g => '0');
        alias va is v;
        variable i : integer := 2;
    begin
        assert rr.f(3) = '1' severity failure;
        assert ra.f(2) = '1' and ra.f(i) = '1' and rf(2) = '1' severity failure;
        va.f(i) := '1';
        assert v.f = "0100" and va.f(2) = '1' severity failure;
        wait for 2 ns;
        assert recs(1).f = "1001" and recs(0).f = "1000" severity failure;
        assert r.f = "0110" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vb3_viewed_alias_indexed_targets ====
-- IEEE 1076-2019 6.6.2, 8.4, 8.5, 10.5.2.1, 10.6.2.1, 6.5.7.1: an object
-- alias whose subtype indication imposes its own index ranges views the
-- aliased object (or part) by position: its element at index i is the
-- object's element at the same position from the left, so an indexed name
-- or a slice of the alias, read or written, denotes that element of the
-- object (an alias of a slice, of a whole object, of a record element, of
-- an array element, of an unconstrained port, a view of a view; a static
-- or a dynamic index; an element of a slice of the alias). A port of a
-- block associated with a slice of a signal views it the same way with the
-- port's index range.
-- Run on Vivado xsim 2025.2.1 (xvhdl --2008): PASS. Probe values there:
-- a2 x(7..4)="0100", b4l(2)='1'; a2v x="0011", vv(3)='1'; c s(4..7)="0100";
-- vw s="01001000", r.f="0001", m(1)="1000", q="0100", pv(2)='1'.
entity vb3_vw_sub is
    port (p : inout bit_vector);
end entity;

architecture a of vb3_vw_sub is
    alias pv : bit_vector(1 to 4) is p;
begin
    process
    begin
        pv(2) <= '1';
        wait for 1 ns;
        assert pv(2) = '1' and p(p'left - 1) = '1' severity failure;
        wait;
    end process;
end architecture;

entity vb3_viewed_alias_indexed_targets is
end entity;

architecture test of vb3_viewed_alias_indexed_targets is
    type rec is record
        f : bit_vector(7 downto 4);
        g : bit;
    end record;
    type arr is array (0 to 1) of bit_vector(0 to 3);
    signal x : bit_vector(7 downto 0) := x"00";
    alias b4l : bit_vector(1 to 4) is x(7 downto 4);
    signal y : bit_vector(7 downto 0) := x"00";
    alias y4l : bit_vector(1 to 4) is y(7 downto 4);
    signal s : bit_vector(7 downto 0) := x"00";
    alias sv : bit_vector(1 to 8) is s;
    alias sc : bit_vector(0 to 3) is sv(5 to 8);
    signal r : rec := (f => "0000", g => '0');
    alias rv : bit_vector(1 to 4) is r.f;
    signal m : arr := (others => "0000");
    alias mv : bit_vector(3 downto 0) is m(1);
    signal q : bit_vector(3 downto 0) := "0000";
    signal c : bit_vector(0 to 7) := x"00";
begin
    b4l(2) <= '1' after 1 ns;
    y4l(3 to 4) <= "11" after 1 ns;
    sv(2) <= '1';
    sc(0) <= '1';
    rv(4) <= '1';
    mv(3) <= '1';
    u : entity work.vb3_vw_sub port map (p => q);
    b : block
        port (v : out bit_vector(0 to 3));
        port map (v => c(4 to 7));
    begin
        v(1) <= '1' after 1 ns;
    end block;
    process
        variable vv : bit_vector(0 to 7) := x"00";
        alias va : bit_vector(10 downto 7) is vv(2 to 5);
        variable i : integer := 3;
    begin
        va(9) := '1';
        assert vv(3) = '1' and va(9) = '1' severity failure;
        va(i + 5) := '1';
        assert vv(4) = '1' and va(8) = '1' severity failure;
        wait for 2 ns;
        assert x = "01000000" and b4l(2) = '1' severity failure;
        assert y = "00110000" and y4l(3) = '1' severity failure;
        assert s = "01001000" severity failure;
        assert sv(2) = '1' and sc(0) = '1' and sv(i + 1) = '0' severity failure;
        assert r.f = "0001" and rv(4) = '1' and rv(i) = '0' severity failure;
        assert m(1) = "1000" and mv(3) = '1' and mv(i) = '1' severity failure;
        assert q = "0100" severity failure;
        assert c = "00000100" severity failure;
        -- An element of a slice of a view (the slice has the view's range).
        assert sv(1 to 2)(2) = '1' and sv(3 to 4)(4) = '0' severity failure;
        assert rv(3 to 4)(4) = '1' and rv(1 to 2)(2) = '0' severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vb3b_library_alias ====
-- IEEE 1076-2008 6.6.1, 6.6.3, 8.3, 13.2: a library is a named entity, and
-- an alias of it (`alias l is work;`; 6.6.1 excludes only labels, loop
-- parameters and generate parameters) is a nonobject alias whose simple
-- name, as the prefix of an expanded name, denotes the library: `l.pkg.c`
-- is C of the library's package PKG, also through an alias of the alias.
-- Not verified on a commercial simulator: Vivado xsim 2025.2.1 accepts
-- `alias l is work;` but rejects `l.vb3b_library_alias_pkg.pc` (VRFC
-- 10-2987, it looks for a library named l); the expected values follow
-- from the clauses above (lead decision 11-25: legal).
package vb3b_library_alias_pkg is
  constant pc : integer := 11;
end package;

entity vb3b_library_alias is
end entity;

architecture a of vb3b_library_alias is
  alias l is work;
  alias l2 is l;
  alias s is std.standard;
  constant c : s.integer := 3;
begin
  process
  begin
    assert c = 3 severity failure;
    assert l.vb3b_library_alias_pkg.pc = 11 severity failure;
    assert l2.vb3b_library_alias_pkg.pc = 11 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

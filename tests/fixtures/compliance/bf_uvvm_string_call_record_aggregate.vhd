-- fsim: top=bf_uvvm_string_call_record_aggregate(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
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

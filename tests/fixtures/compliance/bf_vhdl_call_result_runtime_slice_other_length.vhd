-- fsim: top=bf_vhdl_call_result_runtime_slice_other_length(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice with run-time bounds of a function's result compared with an
-- array of another length is unequal, with no error (9.2.3), and orders
-- element by element.
entity bf_vhdl_call_result_runtime_slice_other_length is
end entity;

architecture sim of bf_vhdl_call_result_runtime_slice_other_length is
  constant c2 : bit_vector(1 to 2) := "11";
  constant c3 : bit_vector(1 to 3) := "111";
  function mk(l, r : integer) return bit_vector is
    variable a : bit_vector(l to r) := (others => '1');
  begin
    return a;
  end function;
begin
  process
    variable k : integer := 4;
    variable m : integer := 6;
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check(not (mk(3, 10)(k to m) = c2), "= other length");
    check(c2 /= mk(3, 10)(k to m), "/= other length");
    check(mk(3, 10)(k to m) = c3, "= same length");
    check(c2 < mk(3, 10)(k to m), "< proper prefix");
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;

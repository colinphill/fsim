-- fsim: top=bf_vhdl_qualified_runtime_slice_relations(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice qualified by an unconstrained subtype of BIT_VECTOR keeps the
-- slice's value and index range (9.3.5), whether its range is written with
-- run-time bounds or is a function result's 'RANGE; a slice by such a
-- 'RANGE compares with a value of static length (9.2.3).
entity bf_vhdl_qualified_runtime_slice_relations is
end entity;

architecture sim of bf_vhdl_qualified_runtime_slice_relations is
  subtype T is bit_vector;
  constant c8 : T(1 to 8) := "10110100";
  constant c3 : T(1 to 3) := "011";
  function mk(l, r : integer) return T is
    variable a : T(l to r) := (others => '1');
  begin
    return a;
  end function;
begin
  process
    variable v8 : T(1 to 8) := "10110100";
    variable k : integer := 2;
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check(T'(v8(k to 4)) = c3, "qualified run-time slice =");
    check(not (T'(v8(k to 4)) /= c3), "qualified run-time slice /=");
    check(T'(v8(mk(2, 4)'range)) = c3, "qualified call-range slice");
    check(T'(c8(mk(2, 4)'range)) = c3, "qualified constant call-range slice");
    check(c8(mk(2, 4)'range) = c3, "constant call-range slice");
    check(v8(mk(2, 4)'range) = v8(2 to 4), "variable call-range slice");
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;

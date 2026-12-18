-- fsim: top=bf_vhdl_line_slice_assignment(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An assignment to a slice of a LINE's designated STRING (IEEE 1076-2008
-- 8.5, 10.6.2.1) replaces only the elements the slice selects: written
-- through `.all` or implicitly (8.3), by a static, run-time or
-- range-attribute range, in a string whose range does not start at 1.
library std;
use std.textio.all;

entity bf_vhdl_line_slice_assignment is
end entity;

architecture sim of bf_vhdl_line_slice_assignment is
  function mk(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
  function zs(n : natural) return string is
    variable a : string(1 to n) := (others => 'Z');
  begin
    return a;
  end function;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got '" & got & "', expected '" & want & "'"
          severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure by_range(tag : string; x : string) is
      variable l : line := new string'("abcde");
      variable want : string(1 to 5) := "abcde";
    begin
      for i in x'range loop
        want(i) := 'Z';
      end loop;
      l.all(x'range) := zs(x'length);
      expect(tag, l.all, want);
    end procedure;
    variable l : line;
    variable k : integer := 2;
    variable vx : string(2 to 4);
    constant s : string(1 to 5) := "abcde";
  begin
    l := new string'("abcde");
    l.all(2 to 4) := "PQR";
    expect("static .all", l.all, "aPQRe");
    l(1 to 2) := "XY";
    expect("static implicit", l.all, "XYQRe");
    l.all(k + 2 to k + 3) := "uv";
    expect("run-time", l.all, "XYQuv");
    l.all(vx'range) := "123";
    expect("variable range", l.all, "X123v");
    l.all(3 to 2) := "";
    expect("null", l.all, "X123v");
    by_range("formal range", vx);
    by_range("function-result range", mk(3, 4));
    l := new string'(s(2 to 4));
    l.all(3 to 4) := "XY";
    expect("from 2", l.all, "bXY");
    expect("from 2 left", integer'image(l'left), "2");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

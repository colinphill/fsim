-- fsim: top=bf_vhdl_shaped_slice_constant_bounds_once(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A STRING constant initialized from a slice of an unconstrained formal has
-- the slice's index range, its bounds evaluated once at the declaration
-- (IEEE 1076-2008 6.4.2.2, 8.5, 14.4.2.5), also when the actual is a
-- function result and the bounds call functions (one impure, without
-- parameters), convert, qualify, index or take another such constant's
-- range. (nvc and xsim both call the
-- impure bound function three times for one declaration; every other value
-- here matches both.)
entity bf_vhdl_shaped_slice_constant_bounds_once is
end entity;

architecture sim of bf_vhdl_shaped_slice_constant_bounds_once is
  function mka(n : integer) return string is
    variable r : string(n to n + 4) := "abcde";
  begin
    return r;
  end function;
  function inc(n : integer) return integer is
  begin
    return n + 1;
  end function;
  type iarr is array (0 to 1) of integer;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag, name : string; got, want : integer) is
    begin
      if got /= want then
        report tag & " " & name & ": got " & integer'image(got)
          & ", expected " & integer'image(want) severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure k(tag : string; s : string) is
      variable calls : integer := 0;
      impure function first return integer is
      begin
        calls := calls + 1;
        return s'low + calls;
      end function;
      variable ia : iarr := (s'low + 1, s'high);
      constant k1 : string := s(inc(s'low) to s'high);
      constant k2 : string := s(first to s'high);
      constant k3 : string := s(integer(ia(0)) to s'high);
      constant k4 : string := s(natural'(s'low + 1) to s'high);
      constant k5 : string := string'(s(inc(s'low) to s'high));
      constant k6 : string := s(maximum(s'low, 0) + 1 to s'high);
      constant k7 : string := s(k1'range);
    begin
      expect(tag, "calls", calls, 1);
      expect(tag, "k1'left", k1'left, s'low + 1);
      expect(tag, "k1'right", k1'right, s'high);
      expect(tag, "k2'left", k2'left, s'low + 1);
      expect(tag, "k2'right", k2'right, s'high);
      expect(tag, "k2 first", character'pos(k2(k2'left)), character'pos('b'));
      expect(tag, "k3'left", k3'left, s'low + 1);
      expect(tag, "k4'left", k4'left, s'low + 1);
      expect(tag, "k5'left", k5'left, s'low + 1);
      expect(tag, "k5'right", k5'right, s'high);
      expect(tag, "k6'left", k6'left, s'low + 1);
      expect(tag, "k6 last", character'pos(k6(s'high)), character'pos('e'));
      expect(tag, "k7'left", k7'left, s'low + 1);
      expect(tag, "k7'right", k7'right, s'high);
      expect(tag, "k7 first", character'pos(k7(k7'left)), character'pos('b'));
      expect(tag, "calls after", calls, 1);
    end procedure;
    variable va : string(7 to 11) := "abcde";
  begin
    k("variable", va);
    k("function result", mka(20));
    k("variable again", va);
    k("function result again", mka(30));
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

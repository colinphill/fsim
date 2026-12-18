-- fsim: top=bf_vhdl_null_slice_other_direction(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A null slice of a STRING (IEEE 1076-2008 8.5) is empty and has the null
-- range's bounds, also when that range runs the other way from the prefix's
-- index range: fsim, like nvc, checks the direction of non-null slices only
-- (xsim rejects these; whether 8.5's direction rule also covers null slices
-- is an open question for the project, Q-R31-1). Elements between the
-- bounds must never be taken.
entity bf_vhdl_null_slice_other_direction is
end entity;

architecture sim of bf_vhdl_null_slice_other_direction is
  function mkn(n : integer; l : integer) return string is
    variable r : string(n to n + l - 1) := (others => 'z');
  begin
    return r;
  end function;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag : string; s : string; left, right : integer) is
    begin
      if s'length /= 0 or s'left /= left or s'right /= right then
        report tag & ": got " & integer'image(s'left) & ","
          & integer'image(s'right) & " length " & integer'image(s'length)
          & " '" & s & "', expected " & integer'image(left) & ","
          & integer'image(right) & " length 0" severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure p(tag : string; s : string) is
      variable x : string(s'range);
      variable bigd : string(60 downto 1) := (others => '-');
      constant k : string := bigd(x'range);
    begin
      expect(tag & " bigd(x'range)", bigd(x'range), s'left, s'right);
      expect(tag & " bigd(s'range)", bigd(s'range), s'left, s'right);
      expect(tag & " constant", k, s'left, s'right);
      expect(tag & " concatenated", bigd(x'range) & "", 1, 0);
    end procedure;
    variable vn : string(5 to 4);
  begin
    p("function result", mkn(5, 0));
    p("variable", vn);
    p("function result again", mkn(30, 0));
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

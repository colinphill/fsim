-- fsim: top=bf_vhdl_slice_constant_bounds_at_declaration(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.2, 8.5, 14.4.2.5: a STRING constant initialized
-- from a slice of an unconstrained formal has the range the slice had when
-- the declaration was elaborated, its initial value evaluated once: later
-- changes to the variables in the slice's bounds do not change it, and an
-- impure function in a bound runs once (audit r28 F1/F1b: the range
-- followed the variables, and the function ran twice). xsim agrees on
-- procedure p, where nvc too follows the variables; on q, nvc stops on a
-- second evaluation's range and xsim calls the function three times.
entity bf_vhdl_slice_constant_bounds_at_declaration is
end entity;

architecture sim of bf_vhdl_slice_constant_bounds_at_declaration is
begin
  process
    variable failures : integer := 0;
    variable va : string(7 to 11) := "abcde";

    procedure expect(tag : string; got, want : integer) is
    begin
      report tag & " " & integer'image(got);
      if got /= want then
        report tag & ": got " & integer'image(got) & ", expected " & integer'image(want)
          severity error;
        failures := failures + 1;
      end if;
    end procedure;

    procedure p(s : string) is
      variable lo : integer := s'low + 1;
      variable hi : integer := s'high;
      constant c : string := s(lo to hi);
      constant q : string := string'(s(lo to hi));
    begin
      expect("p c'left", c'left, 8);
      expect("p q'left", q'left, 8);
      lo := lo + 1;
      hi := hi - 1;
      expect("p c'left after", c'left, 8);
      expect("p c'right after", c'right, 11);
      expect("p q'left after", q'left, 8);
      lo := 1;
      expect("p c'low", c'low, 8);
      expect("p c'high", c'high, 11);
      expect("p c(8)", character'pos(c(8)), character'pos('b'));
      expect("p c(11)", character'pos(c(11)), character'pos('e'));
    end procedure;

    procedure q(s : string) is
      variable calls : integer := 0;
      impure function first return integer is
      begin
        calls := calls + 1;
        return s'low + calls;
      end function;
      constant c : string := s(first to s'high);
    begin
      expect("q calls", calls, 1);
      expect("q c'left", c'left, 8);
      expect("q c'length", c'length, 4);
      expect("q c(8)", character'pos(c(8)), character'pos('b'));
    end procedure;
  begin
    p(va);
    q(va);
    if failures = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

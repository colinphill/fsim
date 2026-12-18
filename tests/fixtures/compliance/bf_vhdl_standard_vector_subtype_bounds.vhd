-- fsim: top=bf_vhdl_standard_vector_subtype_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A subtype declared without a constraint of an unconstrained STD.STANDARD
-- array (BIT_VECTOR, BOOLEAN_VECTOR, INTEGER_VECTOR, REAL_VECTOR,
-- TIME_VECTOR) is unconstrained too (IEEE 1076-2008 5.3.2.2, 6.3): a formal
-- of that subtype takes its actual's index range (4.2.2.1, 6.5.6.2) and a
-- function result has the bounds of the value returned. A mark of such a
-- subtype, or of a subtype of one, was taken as constrained with no
-- constraint: bounds from the index subtype (0 to 7 for 1 to 8).
package bf_vhdl_standard_vector_subtype_bounds_pkg is
  subtype bits is bit_vector;
  subtype bits2 is bits;
  subtype bools is boolean_vector;
  subtype ints is integer_vector;
  subtype reals is real_vector;
  subtype times is time_vector;
end package;

use work.bf_vhdl_standard_vector_subtype_bounds_pkg.all;

entity bf_vhdl_standard_vector_subtype_bounds is
end entity;

architecture sim of bf_vhdl_standard_vector_subtype_bounds is
  subtype local_bits is bit_vector;

  function id(s : bits) return bits is
  begin
    return s;
  end function;

  function id2(s : bits2) return bits2 is
  begin
    return s;
  end function;

  function idl(s : local_bits) return local_bits is
  begin
    return s;
  end function;

  function left_of(s : bits) return integer is
  begin
    return s'left;
  end function;

  function idb(s : bools) return bools is
  begin
    return s;
  end function;

  function idi(s : ints) return ints is
  begin
    return s;
  end function;

  function idr(s : reals) return reals is
  begin
    return s;
  end function;

  function idt(s : times) return times is
  begin
    return s;
  end function;
begin
  process
    variable errors : natural := 0;
    variable v8 : bits(1 to 8) := "10110100";
    variable d8 : bits(8 downto 1) := "10110100";

    procedure check(what : string; got, want : integer) is
    begin
      if got /= want then
        report what & ": got " & integer'image(got) & ", expected "
          & integer'image(want) severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure check(what : string; got, want : bit_vector) is
    begin
      if got /= want then
        report what & ": got " & to_string(got) & ", expected "
          & to_string(want) severity error;
        errors := errors + 1;
      end if;
    end procedure;

    procedure slice_of(f : bits; want : bit_vector) is
    begin
      check("formal left", f'left, 1);
      check("formal right", f'right, 8);
      check("formal slice", f(2 to 4), want);
    end procedure;

    constant r : bits := id(v8);
    constant rd : bits := id(d8);
    constant b : bools := idb((true, false, true));
    constant i : ints := idi((10 => 3, 11 => 4));
    constant re : reals := idr((5 => 1.0, 6 => 2.0));
    constant t : times := idt((2 => 1 ns, 3 => 2 ns));
  begin
    check("result left", r'left, 1);
    check("result right", r'right, 8);
    check("result slice", r(2 to 4), "011");
    check("descending result left", rd'left, 8);
    check("descending result slice", rd(7 downto 5), "011");
    check("call left", id(v8)'left, 1);
    check("chained subtype left", id2(v8)'left, 1);
    check("chained subtype slice", id2(v8)(2 to 4), "011");
    check("call slice", id(v8)(2 to 4), "011");
    check("local subtype left", idl(v8)'left, 1);
    check("formal left in callee", left_of(v8), 1);
    check("formal left of a slice", left_of(v8(3 to 5)), 3);
    slice_of(id(v8), "011");
    slice_of(v8, "011");
    check("boolean_vector left", b'left, 0);
    check("boolean_vector length", b'length, 3);
    check("integer_vector left", i'left, 10);
    check("integer_vector element", i(11), 4);
    check("real_vector left", re'left, 5);
    check("time_vector left", t'left, 2);
    check("time_vector element", t(3) / 1 ns, 2);
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

-- fsim: top=bf_vhdl_qualified_standard_vector_subtype_concatenation(sim) top=bf_vhdl_qualified_unconstrained_constant_bounds(sim) top=m42_qualified_character_array_literal(test) top=bf_vhdl_range_attribute_slice_relation_runtime_lengths(sim) top=bf_vhdl_range_choice_aggregate_of_unconstrained_object(sim) top=bf_vhdl_range_choice_aggregate_of_vector_elements(sim) top=bf_vhdl_range_slice_forms(sim) top=bf_vhdl_range_slice_static_comparison(sim) top=vhdl_range_choice_cardinality_batch57(test) top=vhdl_rank2_constrained_shadow_natural_batch58(test) top=bf_vhdl_read_into_heap_field(sim) top=bf_vhdl_read_string_element_length(sim) top=bf_vhdl_real_generic_actuals top=bf_vhdl_real_integer_array_conversion top=bf_vhdl_real_subtype_defaults top=vhdl_real_arithmetic(sim) top=vhdl_real_generic_actual_fold_20261127(sim) top=vhdl_real_generic_user_operator_actual_20261127(sim) top=q08_record_ext(t) top=be_r5_vhdl_record_subtype_port(sim) top=vhdl_range_name_direction(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 21 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_qualified_standard_vector_subtype_concatenation ====
-- T'(v) with T a subtype of an unconstrained STANDARD vector (6.3) is v,
-- of v's length (IEEE 1076-2008 9.3.5), also as an operand of a
-- concatenation, whose result starts at the index subtype's 'LEFT (9.2.5).
entity bf_vhdl_qualified_standard_vector_subtype_concatenation is
end entity;

architecture sim of bf_vhdl_qualified_standard_vector_subtype_concatenation is
  subtype T is bit_vector;
  subtype B is boolean_vector;
  subtype I is integer_vector;
  constant ku : T := bit'('1') & T'("10110100");
  constant k2 : T := T'("10") & T'("11");
  constant kb : B := B'(true, false) & true;
  constant ki : I := I'(5, 6, 7) & 8;
  procedure check(tag, got, want : string) is
  begin
    assert got = want report tag & ": got " & got & ", want " & want severity failure;
  end procedure;
  function img(v : T) return string is
  begin
    return integer'image(v'left) & "," & integer'image(v'right) & " " & to_string(v);
  end function;
begin
  process
    variable v : T(1 to 4) := "0110";
  begin
    check("ku", img(ku), "0,8 110110100");
    check("k2", img(k2), "0,3 1011");
    check("'1' & T'(v)", img('1' & T'(v)), "0,4 10110");
    check("T'(v) & '0'", img(T'(v) & '0'), "0,4 01100");
    check("kb", integer'image(kb'length) & " " & boolean'image(kb(2)), "3 true");
    check("ki", integer'image(ki'right) & " " & integer'image(ki(3)), "3 8");
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_qualified_unconstrained_constant_bounds ====
--
-- A constant of an unconstrained array subtype takes the index range of
-- its value (IEEE 1076-2008 6.4.2.2); a qualified expression whose type
-- mark is unconstrained has its operand's (9.3.5), and a string literal or
-- positional aggregate of an unconstrained type starts at the index
-- subtype's 'LEFT, in its direction (9.3.2, 9.3.3.3): NATURAL'LEFT = 0,
-- ascending, for STD_LOGIC_VECTOR and BIT_VECTOR.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_qualified_unconstrained_constant_bounds is
end entity;

architecture sim of bf_vhdl_qualified_unconstrained_constant_bounds is
  subtype T is std_logic_vector;
  constant q1 : std_logic_vector := std_logic_vector'("10XZ01UH");
  constant q2 : T := T'("10XZ01UH");
  constant q3 : T := T'("10" & "XZ01UH");
  constant q4 : bit_vector := bit_vector'("1011");
  constant q5 : T := T'('1', '0', 'Z');
  constant q6 : string := string'("abc");

  function bounds(l, r : integer; a : boolean) return string is
  begin
    return integer'image(l) & "," & integer'image(r) & "," & boolean'image(a);
  end function;

  procedure check(tag, got, want : string; ok : inout boolean) is
  begin
    if got /= want then
      report tag & ": got " & got & ", want " & want severity error;
      ok := false;
    end if;
  end procedure;
begin
  process
    variable ok : boolean := true;
  begin
    check("q1", bounds(q1'left, q1'right, q1'ascending), "0,7,true", ok);
    check("q2", bounds(q2'left, q2'right, q2'ascending), "0,7,true", ok);
    check("q3", bounds(q3'left, q3'right, q3'ascending), "0,7,true", ok);
    check("q4", bounds(q4'left, q4'right, q4'ascending), "0,3,true", ok);
    check("q5", bounds(q5'left, q5'right, q5'ascending), "0,2,true", ok);
    check("q6", bounds(q6'left, q6'right, q6'ascending), "1,3,true", ok);
    check("q1(2)", to_string(q1(2)), "X", ok);
    check("q2(1 to 3)", to_string(q2(1 to 3)), "0XZ", ok);
    check("q5(2)", to_string(q5(2)), "Z", ok);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== m42_qualified_character_array_literal ====
-- IEEE 1076-2008 9.3.2, 9.3.5: a string literal qualified by a
-- one-dimensional array type of a character type (here a user array of
-- CHARACTER) is the value of that type whose elements are the literals its
-- characters denote; an unconstrained type mark takes the literal's
-- length. It is assigned, passed as an actual and compared.
-- Values verified on Vivado xsim 2025.2.1.
entity m42_qualified_character_array_literal is
end entity;

architecture test of m42_qualified_character_array_literal is
    type chars is array (positive range <>) of character;
    subtype chars2 is chars(1 to 2);
    function img(c : chars) return string is
        variable r : string(1 to c'length);
    begin
        for i in c'range loop
            r(i - c'low + 1) := c(i);
        end loop;
        return r;
    end function;
begin
    process
        constant c : chars := "cd";
        variable v : chars(1 to 2);
        variable w : chars2;
    begin
        v := chars'("ef");
        w := chars2'("gh");
        assert v = ('e', 'f') report "v" severity failure;
        assert w(2) = 'h' report "w" severity failure;
        assert img(chars'("ij")) = "ij" report "actual" severity failure;
        assert chars'("01") = ('0', '1') report "digits" severity failure;
        report "c=" & img(c) & " len=" & integer'image(c'length) & " v=" & img(v)
            & " w=" & img(w) & " q=" & img(chars'("kl"));
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== bf_vhdl_range_attribute_slice_relation_runtime_lengths ====
-- An equality relation (9.2.3) of a slice by a range attribute of an
-- object of static length (8.5), whose range only run time gives, with a
-- value whose length only run time gives (an unconstrained formal or a
-- slice of one): equal lengths and equal elements, whatever the bounds.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_range_attribute_slice_relation_runtime_lengths is
end entity;

architecture sim of bf_vhdl_range_attribute_slice_relation_runtime_lengths is
  constant c8 : std_logic_vector(1 to 8) := "10XZ01UH";
  constant d8 : std_logic_vector(8 downto 1) := "10XZ01UH";
  constant b8 : bit_vector(1 to 8) := "10110100";
  type iv is array (natural range <>) of integer;
  constant i8 : iv(1 to 8) := (1, 2, 3, 4, 5, 6, 7, 8);
begin
  process
    variable ok : boolean := true;
    procedure check(tag : string; got, want : boolean) is
    begin
      if got /= want then
        report tag & ": got " & boolean'image(got) severity error;
        ok := false;
      end if;
    end procedure;
    procedure u(f : std_logic_vector; x : std_logic_vector; xd : std_logic_vector;
                xn : std_logic_vector; g : bit_vector; y : bit_vector;
                h : iv; z : iv) is
    begin
      check("both run-time", c8(x'range) = f(x'range), true);
      check("written right", c8(x'range) = f(2 to 4), true);
      check("formal right", c8(x'range) = f, false);
      check("formal left", f = c8(x'range), false);
      check("other part", c8(x'range) = f(3 to 5), false);
      check("not equal", c8(x'range) /= f(x'range), false);
      check("descending", d8(xd'range) = f(5 to 7), true);
      check("reverse range", d8(x'reverse_range) = f(5 to 7), true);
      check("null range", c8(xn'range) = f(xn'range), true);
      check("null against elements", c8(xn'range) = f(x'range), false);
      check("bit", b8(y'range) = g(y'range), true);
      check("bit unequal", b8(y'range) = g(1 to 3), false);
      check("integer", i8(z'range) = h(z'range), true);
    end procedure;
    variable v8 : std_logic_vector(1 to 8) := "10XZ01UH";
    variable v24 : std_logic_vector(2 to 4);
    variable v42 : std_logic_vector(4 downto 2);
    variable vn : std_logic_vector(5 to 4);
    variable w8 : bit_vector(1 to 8) := "10110100";
    variable w24 : bit_vector(2 to 4);
    variable j8 : iv(1 to 8) := (1, 2, 3, 4, 5, 6, 7, 8);
    variable j24 : iv(2 to 4);
  begin
    u(v8, v24, v42, vn, w8, w24, j8, j24);
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_range_choice_aggregate_of_unconstrained_object ====
-- An aggregate whose sole choice is x'RANGE (or x'REVERSE_RANGE) of an
-- unconstrained formal or port has one element for every index of x's
-- range, known only when it is evaluated (IEEE 1076-2008 9.3.3.3, 16.2.3),
-- not one element. Its index range runs from the smallest to the largest
-- choice in the direction of the index subtype of its base type
-- (9.3.3.3), whatever x's direction.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_range_choice_aggregate_child is
  port (p : in bit_vector; ok : out bit);
end entity;

architecture sim of bf_vhdl_range_choice_aggregate_child is
  signal w : bit_vector(p'length * 2 downto 1);
begin
  w <= p & p;
  ok <= '1' when w = p & (p'range => '1') else '0';
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_range_choice_aggregate_of_unconstrained_object is
end entity;

architecture sim of bf_vhdl_range_choice_aggregate_of_unconstrained_object is
  function nonzero(x : std_logic_vector) return boolean is
  begin
    return x /= (x'range => '0');
  end function;

  function zero(x : bit_vector) return boolean is
  begin
    return x = (x'reverse_range => '0');
  end function;

  -- The constant takes the aggregate's bounds and direction: NATURAL is
  -- ascending, so x'LOW to x'HIGH.
  function shaped(x : bit_vector) return boolean is
    constant ones : bit_vector := (x'range => '1');
    constant back : bit_vector := (x'reverse_range => '0');
  begin
    return ones'length = x'length and ones'ascending
      and ones'left = x'low and ones'right = x'high
      and ones = (1 to x'length => '1')
      and back'ascending and back'left = x'low and back'right = x'high
      and back = (1 to x'length => '0');
  end function;

  -- A descending index subtype gives a descending aggregate: x'HIGH
  -- downto x'LOW.
  subtype down_index is integer range 20 downto 0;
  type down_vector is array (down_index range <>) of bit;
  function down_ones(x : down_vector) return down_vector is
  begin
    return (x'range => '1');
  end function;
  function down_back(x : down_vector) return down_vector is
  begin
    return (x'reverse_range => '1');
  end function;
  function shaped_down(x : down_vector) return boolean is
  begin
    return not down_ones(x)'ascending and down_ones(x)'left = x'high
      and down_ones(x)'right = x'low and down_back(x)'left = x'high
      and down_back(x)'right = x'low and down_ones(x)'length = x'length;
  end function;

  signal ones3 : bit_vector(0 to 2) := "111";
  signal mixed3 : bit_vector(0 to 2) := "101";
  signal ok_ones, ok_mixed : bit;
begin
  u_ones : entity work.bf_vhdl_range_choice_aggregate_child port map (p => ones3, ok => ok_ones);
  u_mixed : entity work.bf_vhdl_range_choice_aggregate_child port map (p => mixed3, ok => ok_mixed);

  process
    variable up : std_logic_vector(2 to 5) := "0000";
    variable down : std_logic_vector(7 downto 4) := "0000";
    variable bup : bit_vector(2 to 5) := "0000";
    variable bdown : bit_vector(7 downto 4) := "0000";
    variable dup : down_vector(3 to 6) := "0000";
    variable ddown : down_vector(9 downto 8) := "00";
  begin
    assert not nonzero(up) and not nonzero(down) report "nonzero of zeros" severity failure;
    up(3) := '1';
    down(7) := 'H';
    assert nonzero(up) and nonzero(down) report "nonzero of non-zeros" severity failure;
    assert zero("0000") and not zero("0010") report "zero" severity failure;
    assert shaped(bup) report "constants over 2 to 5" severity failure;
    assert shaped(bdown) report "constants over 7 downto 4" severity failure;
    assert shaped_down(dup) report "descending index over 3 to 6" severity failure;
    assert shaped_down(ddown) report "descending index over 9 downto 8" severity failure;
    wait for 1 ns;
    assert ok_ones = '1' and ok_mixed = '0'
      report "port aggregate " & to_string(ok_ones) & to_string(ok_mixed) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_range_choice_aggregate_of_vector_elements ====
-- An aggregate whose choice is x'RANGE (or 'REVERSE_RANGE) of an
-- unconstrained formal has one element for each index of x's range (IEEE
-- 1076-2008 9.3.3.3, 16.2.3), also when the element is itself an array:
-- as an initializer and in an assignment of a local sized by x.
entity bf_vhdl_range_choice_aggregate_of_vector_elements is
end entity;

architecture sim of bf_vhdl_range_choice_aggregate_of_vector_elements is
  type sv is array (natural range <>) of bit_vector(3 downto 0);
  type iv is array (natural range <>) of integer;
  type av is array (natural range <>) of iv(0 to 1);
  function init(x : sv) return sv is
    variable r : sv(x'range) := (x'range => "1010");
  begin
    return r;
  end function;
  function assign(x : sv) return sv is
    variable r : sv(x'range);
  begin
    r := (x'reverse_range => x(x'left));
    return r;
  end function;
  function pairs(x : av) return av is
    constant r : av(x'range) := (x'range => (7, 9));
  begin
    return r;
  end function;
begin
  process
    variable w : sv(2 to 4) := (x"1", x"2", x"3");
    variable a : av(5 downto 4);
  begin
    w := init(w);
    assert w = (x"a", x"a", x"a") report "init" severity failure;
    w := (x"6", x"0", x"0");
    w := assign(w);
    assert w = (x"6", x"6", x"6") report "assign" severity failure;
    a := pairs(a);
    assert a(5) = (7, 9) and a(4) = (7, 9) report "pairs" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_range_slice_forms ====
-- Slices by a range attribute, `p(r'range)` (IEEE 1076-2008 8.5), whose
-- range is known only at run time: converted to STRING, keeping their
-- bounds (9.3.6), by a
-- function call's range (16.2.3), and compared with a null string (9.2.3)
-- whatever the prefix (formal, local variable, constrained constant).
-- nvc passes it; xsim 2025.2 passes it without the s(mk(l, r)'range)
-- checks, on which its xelab stops with SIGSEGV.
entity bf_vhdl_range_slice_forms is
end entity;

architecture sim of bf_vhdl_range_slice_forms is
  function mk(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
  function b(s : string) return string is
  begin
    return integer'image(s'left) & "," & integer'image(s'right) & ":" & s;
  end function;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got " & got & ", expected " & want severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure expect(tag : string; got, want : boolean) is
    begin
      expect(tag, boolean'image(got), boolean'image(want));
    end procedure;
    procedure u(tag : string; s : string; x : string; l, r : integer;
                want : string) is
      variable lv : string(1 to 5) := "abcde";
      constant kc : string(1 to 5) := "abcde";
    begin
      expect(tag & " b(string(s(x'range)))", b(string(s(x'range))),
        integer'image(x'left) & "," & integer'image(x'right) & ":" & want);
      expect(tag & " string(s(x'range)) & ""!""", string(s(x'range)) & "!",
        want & "!");
      expect(tag & " s(mk'range) = """"", s(mk(l, r)'range) = "",
        want'length = 0);
      expect(tag & " s(mk'range) = want", s(mk(l, r)'range) = want, true);
      expect(tag & " lv(x'range) = """"", lv(x'range) = "", want'length = 0);
      expect(tag & " kc(x'range) = """"", kc(x'range) = "", want'length = 0);
      expect(tag & " lv(x'range) /= """"", lv(x'range) /= "",
        want'length /= 0);
    end procedure;
    variable va : string(1 to 5) := "abcde";
    variable vx : string(2 to 4);
    variable vn : string(3 to 2);
  begin
    u("variable range", va, vx, 2, 4, "bcd");
    u("null variable range", va, vn, 3, 2, "");
    u("function-result range", va, mk(2, 4), 2, 4, "bcd");
    u("null function-result range", va, mk(4, 3), 4, 3, "");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_range_slice_static_comparison ====
-- A slice of an unconstrained STRING formal by another object's range,
-- `s(x'range)`, has the length of that range, known when it is evaluated
-- (IEEE 1076-2008 8.5); compared with a string of static length it is equal
-- exactly when lengths and elements match (9.2.3), null or not.
entity bf_vhdl_range_slice_static_comparison is
end entity;

architecture sim of bf_vhdl_range_slice_static_comparison is
  function mkx(l, r : integer) return string is
    variable a : string(l to r) := (others => '.');
  begin
    return a;
  end function;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag, name : string; got, want : boolean) is
    begin
      if got /= want then
        report tag & " " & name & ": got " & boolean'image(got)
          & ", expected " & boolean'image(want) severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure u(tag : string; s : string; x : string; want : string) is
      constant z : string(1 to 0) := "";
    begin
      expect(tag, "= literal", s(x'range) = want, true);
      expect(tag, "/= literal", s(x'range) /= want, false);
      expect(tag, "literal =", want = s(x'range), true);
      expect(tag, "= """"", s(x'range) = "", want'length = 0);
      expect(tag, "= z", s(x'range) = z, want'length = 0);
      expect(tag, "= ""xyz""", s(x'range) = "xyz", false);
      if s(x'range) = "" then
        expect(tag, "if = """"", true, want'length = 0);
      else
        expect(tag, "if = """"", false, want'length = 0);
      end if;
    end procedure;
    variable va : string(1 to 5) := "abcde";
    variable vx : string(2 to 4);
    variable vn : string(3 to 2);
  begin
    u("null function-result range", va, mkx(3, 2), "");
    u("function-result range", va, mkx(2, 4), "bcd");
    u("null variable range", va, vn, "");
    u("variable range", va, vx, "bcd");
    u("literal prefix, null range", "abcde", mkx(4, 3), "");
    u("literal prefix", "abcde", mkx(5, 5), "e");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_range_choice_cardinality_batch57 ====
entity range_choice_pad is
    generic (width : positive);
    port (
        x : out bit_vector(31 downto 0);
        y : in bit_vector(width - 1 downto 0) );
end entity;

architecture test of range_choice_pad is
    signal sampled : bit_vector(width - 1 downto 0);
begin
    sampled <= y;
    x <= (31 downto width => '0') & sampled;
end architecture;

entity vhdl_range_choice_cardinality_batch57 is
end entity;

architecture test of vhdl_range_choice_cardinality_batch57 is
    type row_t is array (3 downto 0) of bit;
    type matrix_t is array (natural range <>) of row_t;
    subtype quad_t is matrix_t(3 downto 0);
    signal input8 : bit_vector(7 downto 0) := X"55";
    signal padded8 : bit_vector(31 downto 0);
    signal input12 : bit_vector(11 downto 0) := X"ABC";
    signal padded12 : bit_vector(31 downto 0);
begin
    pad8 : entity work.range_choice_pad
        generic map (width => 8)
        port map (x => padded8, y => input8);
    pad12 : entity work.range_choice_pad
        generic map (width => 12)
        port map (x => padded12, y => input12);

    check : process is
        variable descending : bit_vector(7 downto 0);
        variable ascending : bit_vector(7 downto 0);
        variable a : bit_vector(11 downto 0);
        variable b : bit_vector(11 downto 0);
        variable joined : bit_vector(31 downto 0);
        variable mixed_scalar_choices : bit_vector(11 downto 0);
        variable rows : matrix_t(0 to 7);
    begin
        descending := (7 downto 4 => '0') & X"C";
        ascending := (4 to 7 => '0') & X"C";
        assert descending = X"0C" and ascending = X"0C"
            report "static ascending or descending range width was wrong"
            severity failure;

        -- Scalar-valued range choices do not choose an inferred aggregate
        -- direction. BIT_VECTOR inherits NATURAL's ascending direction,
        -- even though the target is descending and the choices mix directions.
        mixed_scalar_choices := (
            0 to 3 => '1',
            7 downto 4 => '0'
        ) & X"C";
        assert mixed_scalar_choices = X"F0C"
            report "scalar range-choice direction overrode the base index subtype"
            severity failure;

        a := X"FAE";
        b := X"182";
        joined := (15 downto 12 => a(11), 11 downto 0 => a)
            & (15 downto 12 => b(11), 11 downto 0 => b);
        assert joined = X"FFAE0182"
            report "array-valued range choice was counted per index"
            severity failure;

        -- Concatenation appends the right operand after the left operand.
        -- 9.3.3.1: an aggregate operand of "&" is typed by context alone
        -- (MATRIX_T or ROW_T for either operand), so each is qualified.
        rows := quad_t'(3 downto 0 => row_t'('1', '0', '1', '0'))
            & quad_t'(3 downto 0 => row_t'('0', '1', '0', '1'));
        for index in 0 to 3 loop
            assert rows(index) = row_t'('1', '0', '1', '0')
                    and rows(index + 4) = row_t'('0', '1', '0', '1')
                report "array-valued elements were treated as array slices"
                severity failure;
        end loop;

        wait for 1 ns;
        assert padded8 = X"00000055"
            report "generic range cardinality failed for width 8"
            severity failure;
        assert padded12 = X"00000ABC"
            report "generic range cardinality failed for width 12"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_rank2_constrained_shadow_natural_batch58 ====
entity vhdl_rank2_constrained_shadow_natural_batch58 is
end entity;

architecture test of vhdl_rank2_constrained_shadow_natural_batch58 is
begin
    process is
        type natural is range 11 to 15;
        type local_matrix is array (natural range 11 to 12, natural range 11 to 12) of integer;
        constant values : local_matrix := ((1, 2), (3, 4));
    begin
        assert values'left(1) = 11 and values'right(1) = 12;
        assert values'left(2) = 11 and values'right(2) = 12;
        assert values(11, 11) = 1 and values(12, 12) = 4;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== bf_vhdl_read_into_heap_field ====
-- IEEE 1076-2008 5.5.2, 8.3: READ's VALUE may be a selected name through an
-- access value (`a.k`, `a.all.k`): the value read goes into the designated
-- record's element; the access value itself is unchanged.
entity bf_vhdl_read_into_heap_field is
end entity;

architecture sim of bf_vhdl_read_into_heap_field is
  type rec is record
    k : integer;
    tag : string(1 to 6);
  end record;
  type rec_ptr is access rec;
  type int_file is file of integer;
begin
  process
    variable a : rec_ptr;
    variable b : rec_ptr;
    variable ok : boolean := true;
    file fo : int_file;
  begin
    a := new rec'(1, "aaaaaa");
    b := a;
    file_open(fo, "bf_vhdl_read_into_heap_field.bin", write_mode);
    write(fo, 42);
    write(fo, 43);
    write(fo, 44);
    file_close(fo);
    file_open(fo, "bf_vhdl_read_into_heap_field.bin", read_mode);
    read(fo, a.k);
    ok := ok and a.k = 42 and a.tag = "aaaaaa" and b.k = 42;
    read(fo, a.all.k);
    ok := ok and a.k = 43 and b.k = 43;
    read(fo, b.k);
    ok := ok and a.k = 44 and a.tag = "aaaaaa";
    file_close(fo);
    deallocate(a);
    if ok then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_read_string_element_length ====
-- IEEE 1076-2008 5.5.2: READ(F, VALUE, LENGTH) of a file of STRING
-- of an element no longer than VALUE replaces VALUE's first elements, keeps
-- the rest, and sets LENGTH to the element's length; VALUE's length never
-- changes.
entity bf_vhdl_read_string_element_length is
end entity;

architecture sim of bf_vhdl_read_string_element_length is
  type text_file is file of string;
begin
  process
    file f : text_file;
    variable s : string(1 to 8) := "ssssssss";
    variable len : natural;
    variable ok : boolean := true;
  begin
    file_open(f, "bf_vhdl_read_string_element_length.bin", write_mode);
    write(f, string'("abcd"));
    file_close(f);
    file_open(f, "bf_vhdl_read_string_element_length.bin", read_mode);
    read(f, s, len);
    ok := ok and s = "abcdssss" and len = 4 and s'length = 8;
    file_close(f);
    if ok then
      report "PASS";
    else
      report "FAIL s=" & s & " len=" & integer'image(len);
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_real_generic_actuals ====
-- A REAL generic's actual may be an expression of a generate parameter, and
-- the generic may be used wherever a REAL constant may (IEEE 1076-2008
-- 6.5.6.2, 11.9).
entity bf_vhdl_real_generic_actuals_unit is
  generic (index : positive; low : real; high : real := 2.0; step : time);
end entity;

architecture test of bf_vhdl_real_generic_actuals_unit is
  constant total : real := low + high;
  signal started : boolean := false;
begin
  process
    variable copy : real;
  begin
    copy := low;
    assert copy = real(index) + 2.0 report "wrong generic value" severity failure;
    assert total = real(index) * 1.5 + 2.0 report "wrong sum" severity failure;
    assert low + 1.0 = high + (3.0 + real(index) * 0.5)
      report "wrong operand" severity failure;
    assert integer(low * 10.0) = index * 10 + 20
      report "wrong conversion" severity failure;
    assert (low > 3.5) = (index = 2) report "wrong comparison" severity failure;
    wait for step;
    assert now = index * 2 ns report "wrong time" severity failure;
    started <= true;
    wait;
  end process;
end architecture;

entity bf_vhdl_real_generic_actuals is
end entity;

architecture test of bf_vhdl_real_generic_actuals is
begin
  copies : for i in 1 to 2 generate
    constant half : real := real(i) * 0.5;
  begin
    unit : entity work.bf_vhdl_real_generic_actuals_unit
      generic map (i, real(i) + 2.0, half, i * 2 ns);
  end generate;

  process
  begin
    wait for 10 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_real_integer_array_conversion ====
-- IEEE 1076-2008 9.3.6: arrays whose elements are REAL and INTEGER convert element by element; the result of a
-- conversion to an unconstrained type has the operand's length.
entity bf_vhdl_real_integer_array_conversion is end entity;
architecture sim of bf_vhdl_real_integer_array_conversion is
  type integers is array (natural range <>) of integer;
  type naturals is array (natural range <>) of natural;
  type reals is array (natural range <>) of real;
begin
  process
    variable i : integers(0 to 5) := (0, 1, 2, 3, 4, 5);
    variable n : naturals(0 to 5);
    variable r : reals(0 to 2) := (1.4, 2.6, 9.9);
  begin
    n(0 to 2) := naturals(r);
    assert n(0 to 2) = (1, 3, 10) severity failure;
    r := reals(i(3 to 5));
    assert r = (3.0, 4.0, 5.0) severity failure;
    i(4 to 5) := integers(r(0 to 1));
    assert i = (0, 1, 2, 3, 3, 4) severity failure;
    n := naturals(i);
    assert n(5) = 4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_real_subtype_defaults ====
-- An object of a scalar subtype without a default expression has the subtype's left bound
-- (IEEE 1076-2008 6.4.2.3, 6.4.2.4), also a REAL bound given by a generic, a constant's element or
-- a function call.
entity bf_vhdl_real_subtype_defaults_part is
  generic (low : real; first : integer; expected : integer);
end entity;
architecture test of bf_vhdl_real_subtype_defaults_part is
  subtype level is real range low to 90.0;
  subtype number is integer range first to 99;
  type pair is record
    value : level;
    count : number;
  end record;
  signal exact : level;
  signal whole : number;
  signal both : pair;
begin
  process
    variable held : level;
  begin
    assert exact = low and whole = first and held = low and both.value = low and both.count = first
      report "bounds from generics" severity failure;
    assert integer(exact) = expected report "another instance's bound" severity failure;
    wait;
  end process;
end architecture;

entity bf_vhdl_real_subtype_defaults is
end entity;
architecture test of bf_vhdl_real_subtype_defaults is
  function above(x : real) return real is
  begin
    return x + 1.0;
  end function;
  type real_table is array (natural range <>) of real;
  type limits is record
    low : real;
    high : real;
  end record;
  constant table : real_table(1 to 2) := (4.0, 5.0);
  constant given : limits := (6.0, 80.0);
  constant called : real := above(4.0);
  subtype from_call is real range above(2.0) to 9.0;
  subtype from_element is real range table(2) to 90.0;
  subtype from_member is real range given.low to given.high;
  subtype from_constant is real range called to 90.0;
  subtype downward is real range given.high downto given.low;
  impure function elaborated return integer is
  begin
    return 3;
  end function;
  subtype from_impure is integer range elaborated to 90;
  type holder is record
    first : integer;
    second : from_call;
  end record;
  type row is array (1 to 2) of from_call;
  signal a : from_call;
  signal b : from_element;
  signal c : from_member;
  signal d : from_constant;
  signal e : downward;
begin
  parts : for i in 1 to 2 generate
    subtype scaled is real range real(i) to 50.0;
    signal local : scaled;
  begin
    part : entity work.bf_vhdl_real_subtype_defaults_part generic map (real(i) + 2.0, i, i + 2);
    check : assert local = real(i) report "a generate parameter's bound" severity failure;
  end generate;
  computed : entity work.bf_vhdl_real_subtype_defaults_part generic map (above(6.0), integer(above(1.0)), 7);

  process
    variable held : from_call;
    variable whole : from_impure;
    variable inside : holder;
    variable each : row;
  begin
    assert whole = 3 and inside.second = 3.0 and each(2) = 3.0
      report "a function call's bound in a variable" severity failure;
    assert a = 3.0 and held = 3.0 report "a function call's bound" severity failure;
    assert b = 5.0 report "an array element's bound" severity failure;
    assert c = 6.0 report "a record element's bound" severity failure;
    assert d = 5.0 report "a constant's bound" severity failure;
    assert e = 80.0 report "a descending range" severity failure;
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_real_arithmetic ====
-- IEEE 1076-2008 5.2.5 and 9.2: runtime REAL arithmetic, comparison,
-- negation, conversion, and images.
entity vhdl_real_arithmetic is
end entity;

architecture sim of vhdl_real_arithmetic is
  signal level : real := 0.0;

  function halve(x : real) return real is
  begin
    return x / 2.0;
  end function;
begin
  process
    variable x : real := -0.25;
    variable y : real;
    variable n : integer;
    variable failures : natural := 0;
  begin
    if not (x < 0.0) then failures := failures + 1; end if;
    y := x * 2.0;
    if y /= -0.5 then failures := failures + 1; end if;
    y := -x + 1.0;
    if y /= 1.25 then failures := failures + 1; end if;
    y := abs x;
    if y /= 0.25 then failures := failures + 1; end if;
    if halve(3.0) /= 1.5 then failures := failures + 1; end if;
    n := integer(2.6);
    if n /= 3 then failures := failures + 1; end if;
    y := real(7) / 2.0;
    if y /= 3.5 then failures := failures + 1; end if;
    level <= y;
    wait for 1 ns;
    if level <= 3.0 or level >= 4.0 then failures := failures + 1; end if;
    report "y=" & real'image(y);
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_real_generic_actual_fold_20261127 ====
-- IEEE 1076-2008 6.5.6.2, 9.4.3, 9.2.3, 11.8: a REAL generic has the value of
-- its actual (r => 2.5, default 1.0) wherever it is read: in a run-time
-- read (r = 2.5), in a constant initializer folded at elaboration (n := INTEGER(r * 2.0) = 5,
-- half := r / 2.0 = 1.25), and in the REAL relations of if-generate
-- conditions (globally static): r > 2.0, r = 2.5 and half <= 1.0, and in a
-- loop-generate bound (1 to INTEGER(r * 2.0): 5 iterations).
-- Verified on Vivado xsim 2025.2.1 (g1, g3, g5 elaborated; PASS).
entity vrgaf_cell is
  generic (r : real := 1.0);
  port (count : out natural);
end entity;

architecture a of vrgaf_cell is
  constant n : integer := integer(r * 2.0);
  constant half : real := r / 2.0;
  signal c1, c2, c3, c4, c5 : natural := 0;
  type hit_array is array (1 to 8) of natural;
  signal hits : hit_array := (others => 0);
begin
  gl : for i in 1 to integer(r * 2.0) generate
    hits(i) <= 1;
  end generate;
  g1 : if r > 2.0 generate
    c1 <= 1;
  end generate;
  g2 : if half <= 1.0 generate
    c2 <= 10;
  end generate;
  g3 : if r = 2.5 generate
    c3 <= 100;
  end generate;
  g4 : if n /= 5 generate
    c4 <= 1000;
  end generate;
  g5 : if n = 5 generate
    c5 <= 10000;
  end generate;
  count <= c1 + c2 + c3 + c4 + c5;
  check : process
    variable total : natural := 0;
  begin
    wait for 0 ns;
    for k in hits'range loop
      total := total + hits(k);
    end loop;
    assert total = 5
      report "FAIL: loop-generate iterations " & integer'image(total)
      severity failure;
    assert r = 2.5 and n = 5 and half = 1.25
      report "FAIL: r=" & real'image(r) & " n=" & integer'image(n)
        & " half=" & real'image(half)
      severity failure;
    wait;
  end process;
end architecture;

entity vhdl_real_generic_actual_fold_20261127 is
end entity;

architecture sim of vhdl_real_generic_actual_fold_20261127 is
  signal count : natural;
begin
  u : entity work.vrgaf_cell
    generic map (r => 2.5)
    port map (count => count);

  check : process
  begin
    wait for 1 ns;
    assert count = 10101
      report "FAIL: count = " & integer'image(count) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_real_generic_user_operator_actual_20261127 ====
-- IEEE 1076-2008 6.5.6.2, 9.4.3, 14.4.2.1: the actual of a REAL generic may
-- call a user-defined operator ("*" overloaded for REAL here, returning
-- l + r): the actual is globally static and its value is computed at
-- elaboration, 3.0 * 4.0 = 7.0. The instance reads that value at run time
-- and in an if-generate condition (r > 6.5).
-- Verified on Vivado xsim 2025.2.1 (PASS).
package vrguoa_ops is
  function "*" (l, r : real) return real;
end package;

package body vrguoa_ops is
  function "*" (l, r : real) return real is
  begin
    return l + r;
  end function;
end package body;

entity vrguoa_cell is
  generic (r : real := 1.0);
  port (seen : out natural);
end entity;

architecture a of vrguoa_cell is
begin
  g1 : if r > 6.5 generate
    seen <= 1;
  end generate;
  g2 : if r <= 6.5 generate
    seen <= 2;
  end generate;
  check : process
  begin
    assert r = 7.0
      report "FAIL: r = " & real'image(r) severity failure;
    wait;
  end process;
end architecture;

use work.vrguoa_ops.all;

entity vhdl_real_generic_user_operator_actual_20261127 is
end entity;

architecture sim of vhdl_real_generic_user_operator_actual_20261127 is
  constant x : real := 3.0;
  constant y : real := 4.0;
  signal seen : natural;
begin
  u : entity work.vrguoa_cell
    generic map (r => x * y)
    port map (seen => seen);

  check : process
  begin
    wait for 1 ns;
    assert seen = 1
      report "FAIL: seen = " & integer'image(seen) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_h6_q08_record_ext ====
-- IEEE 1076-2008 15.4.3, 5.3.3, 8.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): extended record element names. Gate BE H6 LRM-risk probe q08_record_ext. Vivado xsim 2025.2.1 passes.
entity q08_record_ext is end entity;
architecture t of q08_record_ext is
  type r is record \E.f\ : integer; g : integer; end record;
  signal s : r := (\E.f\ => 1, g => 2);
  constant \C.k\ : integer := 9;
begin
  process begin wait for 1 ns; if s.\E.f\ = 1 and s.g = 2 and \C.k\ = 9 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;


-- ==== be_r5_vhdl_record_subtype_port ====
-- IEEE 1076-2008 5.3.3, 6.5.6.3, 6.5.7.1: a port whose type mark is a
-- subtype of a record type with an unconstrained INTEGER_VECTOR element
-- associates with an actual of that record subtype, in a block port map and
-- in an entity port map. A record has no whole-value signedness: its
-- elements are checked by their own subtypes (gate BE R5: the block form,
-- nvc issue950, and the entity form were rejected with a signedness mismatch,
-- FSIM-ELAB-VHBLOCK-003 / FSIM-ELAB-BIND-021). Vivado xsim 2025.2.1 and
-- nvc 1.23.1 print PASS.
package be_r5_rsp_pkg is
  type t_base is record
    f : integer_vector;
  end record;
  subtype t_rec is t_base;
end package;

use work.be_r5_rsp_pkg.all;
entity be_r5_rsp_child is
  port (p : inout t_rec);
end entity;

architecture rtl of be_r5_rsp_child is
begin
  p <= (f => (4, 5, 6));
end architecture;

use work.be_r5_rsp_pkg.all;
entity be_r5_vhdl_record_subtype_port is
end entity;

architecture sim of be_r5_vhdl_record_subtype_port is
  signal s : t_rec(f(1 to 3)) := (f => (others => -1));
  signal e : t_rec(f(1 to 3)) := (f => (others => -1));
begin
  b : block is
    port (p : inout t_rec);
    port map (s);
  begin
    p <= (f => (1, 2, 3));
  end block;

  u : entity work.be_r5_rsp_child port map (e);

  check : process
  begin
    wait for 1 ns;
    assert s.f = (1, 2, 3) and e.f = (4, 5, 6)
      report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_range_name_direction ====
-- A range written as a name has the direction of the range it names (IEEE
-- 1076-2008 5.2.1, 16.2.3), also with one element or none, where the
-- bounds' order does not tell it.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vhdl_range_name_direction_child is
  generic (g : bit_vector; pass : std_logic_vector;
    init : std_logic_vector := x"A5"; ints : integer_vector := (1, 2, 3));
  port (p : in unsigned; q : in std_logic_vector; e : in unsigned);
end entity;

architecture rtl of vhdl_range_name_direction_child is
  signal sp : unsigned(p'range);
  signal sq : std_logic_vector(q'reverse_range);
  signal sg : bit_vector(g'range);
  -- The same through index subtypes, which the range they name reaches.
  subtype initbits is natural range init'range;
  subtype passbits is natural range pass'range;
  subtype introw is integer_vector(ints'range);
  signal seen : bit_vector(1 to 3) := "000";
  function blank return unsigned is
    subtype portbits is natural range p'range;
    variable v : unsigned(portbits) := (others => '0');
  begin
    return v;
  end function;
  constant kblank : unsigned := blank;
begin
  steps : for i in passbits generate
    seen(i) <= '1';
  end generate;
  process
    variable vinit : std_logic_vector(initbits) := init;
    variable vints : introw := ints;
    variable vzero : introw;
  begin
    assert vinit'ascending and vinit'left = 0 and vinit'length = 8 and vinit(2) = '1'
      report "variable of a default generic's index subtype" severity failure;
    assert vints'ascending and vints'right = 2 and vints(1) = 2
        and vzero(1) = integer'left
      report "variable of a default INTEGER_VECTOR generic's subtype" severity failure;
    assert not kblank'ascending and kblank'left = 5 and kblank'length = 1
      report "function local of a port's index subtype" severity failure;
    assert not sp'ascending and sp'left = 5 and sp'length = 1
      report "signal with a one-element port's range" severity failure;
    assert sq'ascending and sq'left = 1 and sq'length = 0
      report "signal with a null port's reverse range" severity failure;
    assert not e'ascending and e'left = 0 and e'length = 0
      report "null UNSIGNED port" severity failure;
    assert not sg'ascending and sg'left = 3 and sg'length = 1
      report "signal with a one-element generic's range" severity failure;
    wait for 1 ns;
    assert seen = "110"
      report "generate over the index subtype of a generic's constant actual" severity failure;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vhdl_range_name_direction is
end entity;

architecture sim of vhdl_range_name_direction is
  constant k1 : bit_vector(3 downto 3) := "1";
  constant k0 : bit_vector(1 downto 2) := "";
  constant kw : bit_vector(4 downto 1) := "0000";
  constant ks : string := "a";
  subtype one is integer range 7 downto 7;
  subtype none is integer range 2 downto 5;
  type matrix is array (natural range <>, natural range <>) of bit;
  constant km : matrix(0 to 1, 4 downto 4) := (others => (others => '0'));
  type rec is record
    e : std_logic_vector(k1'range);
    n : std_logic_vector(k0'range);
    v : std_logic_vector(k1'reverse_range);
    w : std_logic_vector(kw'reverse_range);
  end record;
  type words is array (0 to 1) of unsigned(kw'reverse_range);
  signal r : rec;
  signal u : unsigned(5 downto 5) := "0";
  signal n : std_logic_vector(0 downto 1);
  signal ue : unsigned(0 downto 1);
  signal m : words;
  function part(v : bit_vector; l, r : integer) return bit_vector is
  begin
    return v(l downto r);
  end function;
  constant kup : bit_vector(0 to 4) := "00000";
  constant kslice : bit_vector := kup(3 to 3);
  constant kcall : bit_vector := part(kw, 2, 2);
  constant klit : std_logic_vector := "0";
  signal sslice : bit_vector(kslice'range);
  signal scall : bit_vector(kcall'range);
  signal slit : std_logic_vector(klit'range);
  -- The same ranges through a named subtype, an index subtype, 'subtype
  -- and a subprogram's record.
  constant khex : std_logic_vector := x"A" & x"5";
  subtype hexword is std_logic_vector(khex'range);
  signal shex : hexword := khex;
  constant kpass : std_logic_vector := khex(1 to 2);
  constant ksum : unsigned := to_unsigned(9, 4) + 1;
  subtype sumindex is natural range ksum'range;
  signal ssum : unsigned(sumindex);
  signal wide : std_logic_vector(5 downto 2) := "1010";
  subtype wideindex is natural range wide'range;
  signal sindex : std_logic_vector(wideindex);
  signal up4 : std_logic_vector(1 to 4) := "0110";
  alias awide : std_logic_vector(wide'subtype'range) is up4;
  procedure local_record(variable x : inout std_logic_vector) is
    subtype xindex is natural range x'range;
    type local is record f : std_logic_vector(x'range); end record;
    variable l : local;
    variable i : std_logic_vector(xindex);
  begin
    l.f := x;
    i := x;
    assert not l.f'ascending and l.f'left = 5 and l.f(5) = '1' and l.f(4) = '0'
      report "local record element with a formal's range" severity failure;
    assert not i'ascending and i'left = 5 and i(5) = '1' and i(4) = '0'
      report "local variable of a formal's index subtype" severity failure;
  end procedure;
  procedure null_elements(variable x : inout std_logic_vector) is
    type rows is array (1 to 2) of std_logic_vector(x'range);
    variable l : rows;
  begin
    assert not l(1)'ascending and l(1)'left = 2 and l(1)'length = 0
      report "local array of a null formal's range" severity failure;
  end procedure;
  procedure null_formal(signal x : in unsigned) is
  begin
    assert not x'ascending and x'length = 0
      report "null UNSIGNED signal parameter" severity failure;
  end procedure;
  procedure formal(s : string := "b"; name : string; up : boolean) is
    variable v : string(s'range);
  begin
    assert v'ascending = up report name severity failure;
  end procedure;
begin
  child : entity work.vhdl_range_name_direction_child
    generic map (g => k1, pass => kpass) port map (p => u, q => n, e => ue);
  steps : for i in shex'range generate
    assert i <= 7 and shex(i) = khex(i)
      report "generate over a signal of a constant range's subtype" severity failure;
  end generate;
  process
    variable pattern : std_logic_vector(5 downto 2) := "1010";
    variable a : bit_vector(k1'range);
    variable b : bit_vector(k0'range);
    variable c : bit_vector(k0'reverse_range);
    variable d : bit_vector(one'range);
    variable e : bit_vector(none'range);
    variable f : bit_vector(km'range(2));
    variable s : string(ks'range);
    variable x : string(4 downto 4) := "x";
    variable none_v : std_logic_vector(2 downto 3) := "";
    variable sum_v : unsigned(sumindex);
  begin
    assert not a'ascending and a'length = 1
      report "variable with a one-element range" severity failure;
    assert not b'ascending and b'length = 0 and b'low = 2 and b'high = 1
      report "variable with a null range" severity failure;
    assert c'ascending and c'left = 2 and c'length = 0
      report "variable with a null reverse range" severity failure;
    assert not d'ascending and d'length = 1
      report "variable with a one-element subtype's range" severity failure;
    assert not e'ascending and e'length = 0 and none'low = 5
      report "variable with a null subtype's range" severity failure;
    assert not f'ascending and f'left = 4 and f'length = 1
      report "variable with the range of a second index" severity failure;
    assert s'ascending and s'length = 1
      report "variable with a string literal's range" severity failure;
    assert not r.e'ascending and r.e'length = 1
      report "record element with a one-element range" severity failure;
    assert not r.n'ascending and r.n'length = 0
      report "record element with a null range" severity failure;
    assert r.v'ascending and r.v'length = 1
      report "record element with a one-element reverse range" severity failure;
    assert r.w'ascending and r.w'left = 1 and r.w'length = 4
      report "record element with a reverse range" severity failure;
    assert m(1)'ascending and m(1)'left = 1 and m(1)'length = 4
      report "array element with a reverse range" severity failure;
    assert sslice'ascending and sslice'left = 3 and sslice'length = 1
      report "signal with the range of a constant slice" severity failure;
    assert not scall'ascending and scall'left = 2 and scall'length = 1
      report "signal with the range of a constant function result" severity failure;
    assert slit'ascending and slit'left = 0 and slit'length = 1
      report "signal with the range of a constant literal" severity failure;
    assert shex'ascending and shex'left = 0 and shex'length = 8
      report "signal of a constant range's subtype" severity failure;
    assert not sindex'ascending and sindex'left = 5 and sindex'length = 4
      report "signal of an array range's index subtype" severity failure;
    assert not awide'ascending and awide'left = 5 and awide(5) = '0' and awide(4) = '1'
      report "alias with the range of an object's subtype" severity failure;
    assert not ssum'ascending and ssum'left = 3 and not sum_v'ascending and sum_v'length = 4
      report "objects of a computed constant's index subtype" severity failure;
    local_record(pattern);
    null_elements(none_v);
    null_formal(ue);
    formal(name => "a formal's default decides its range", up => true);
    formal(x, "a formal's default does not decide its actual's range", false);
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=vhdl_sensitivity_selected_names_20261128(sim) top=vhdl_sequential_block_local_package_20261128(sim) top=k3_served_method_index(a) top=e3_standard_array_attribute_subtypes(test) top=k3_standard_images(a) top=vhdl_std_env_names_without_actuals_2019(test) top=bf_vhdl2019_string_representations top=bf_vhdl_string_function_inout_wide(sim) top=vhdl_string_variable_call_bounds_return(sim) top=e5_vhdl2019_time_array_ordering(test) top=d8_to_string_record_2019(test) top=k3_type_class_pos_image(a) top=k3_type_class_qualified(a) top=k3_user_boolean_type(a) top=be_r5_vhdl_value_attribute_strings(a) top=d8_view_element_subtypes_tb(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 16 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_sensitivity_selected_names_20261128 ====
-- IEEE 1076-2019 11.3, 10.2: a process sensitivity list is the sensitivity
-- clause of the equivalent wait statement at the end of the process; a
-- selected name in it denotes the record element (or the element of a
-- mode-view port, 6.5.2) it names, so the process resumes when that
-- element changes and not when another element of the same record does.
-- f and \F\ are two elements (15.4.3). Vivado xsim 2025.2.1 passes every
-- check.
library ieee;
use ieee.std_logic_1164.all;

package vhdl_sensitivity_selected_names_pkg is
  type bus_t is record
    f : integer;
    \F\ : std_logic_vector(0 to 3);
    g : integer;
  end record;
  view leaf_v of bus_t is
    f : out;
    \F\ : in;
    g : in;
  end view;
end package;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_sensitivity_selected_names_pkg.all;
entity vhdl_sensitivity_selected_names_leaf is
  port (p : view leaf_v);
end entity;
architecture rtl of vhdl_sensitivity_selected_names_leaf is
begin
  -- Resumes on p.\F\ only: p.g changes do not count.
  process (p.\F\)
    variable wakes : integer := 0;
  begin
    wakes := wakes + 1;
    p.f <= wakes;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.vhdl_sensitivity_selected_names_pkg.all;
entity vhdl_sensitivity_selected_names_20261128 is
end entity;
architecture sim of vhdl_sensitivity_selected_names_20261128 is
  signal s : bus_t := (f => 0, \F\ => "0000", g => 0);
  signal r : bus_t := (f => 0, \F\ => "0000", g => 0);
  signal count_f, count_upper : integer := 0;
begin
  u : entity work.vhdl_sensitivity_selected_names_leaf port map (p => s);
  -- Resumes on r.f only.
  process (r.f)
  begin
    count_f <= count_f + 1;
  end process;
  -- Resumes on r.\F\ only.
  process (r.\F\)
  begin
    count_upper <= count_upper + 1;
  end process;
  process
  begin
    wait for 1 ns;
    s.g <= 5;
    r.g <= 5;
    wait for 1 ns;
    s.g <= 6;
    r.\F\ <= "1010";
    wait for 1 ns;
    s.\F\ <= "1100";
    r.f <= 3;
    wait for 1 ns;
    s.\F\ <= "0011";
    wait for 1 ns;
    -- Initialization runs each process once (14.7.5.2), then one resume
    -- per change of the element named.
    assert s.f = 3 report "FAIL: leaf wakes " & integer'image(s.f) severity failure;
    assert count_f = 2 report "FAIL: r.f wakes " & integer'image(count_f) severity failure;
    assert count_upper = 2 report "FAIL: r.\F\ wakes " & integer'image(count_upper) severity failure;
    report "s.f=" & integer'image(s.f) & " count_f=" & integer'image(count_f)
      & " count_upper=" & integer'image(count_upper);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_sequential_block_local_package_20261128 ====
-- IEEE 1076-2019 10.15, 11.3: the declarative part of a sequential block
-- statement is that of a process, so it may declare a package and its body
-- (4.7, 4.8). Its declarations are visible by selection in the block's
-- statements (12.3, 8.3): lp.base is 4 and lp.twice(lp.base) is 8, and a
-- use clause of the package in the block (12.4) makes twice directly
-- visible: twice(1) is 2. Vivado xsim 2025.2.1 does not simulate a VHDL-2019
-- sequential block statement (XSIM 43-5639); the values are those the LRM
-- rules above give.
entity vhdl_sequential_block_local_package_20261128 is
end entity;

architecture sim of vhdl_sequential_block_local_package_20261128 is
begin
  process
    variable r : integer := 0;
  begin
    blk : block is
      package lp is
        constant base : integer := 4;
        function twice(v : integer) return integer;
      end package;
      package body lp is
        function twice(v : integer) return integer is
        begin
          return v * 2;
        end function;
      end package body;
      use lp.all;
    begin
      r := lp.twice(lp.base) + twice(1);
    end block;
    assert r = 10 report "FAIL: r" severity failure;
    report "r=" & integer'image(r);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k3_served_method_index ====
-- IEEE 1076-2019 8.4, 4.2.2.1, 16.12: `rs.simple_name(1)` calls the
-- parameterless STD.REFLECTION method SIMPLE_NAME and indexes its STRING
-- result (the function call without actuals, then the indexed name), since
-- the method has no formal parameter the actual could associate with.
use std.reflection.all;
entity k3_served_method_index is
end entity;

architecture a of k3_served_method_index is
  type pair_t is record
    first  : integer;
    second : bit;
  end record;
begin
  process
    variable st : subtype_mirror;
    variable rs : record_subtype_mirror;
    variable c  : character;
  begin
    st := pair_t'reflect;
    rs := st.to_record;
    c := rs.simple_name(1);
    assert c = 'p' report "simple_name(1)" severity failure;
    assert rs.simple_name(6) = 't' report "simple_name(6)" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e3_standard_array_attribute_subtypes ====
-- IEEE 1076-2019 16.2.3: A'ELEMENT and A'INDEX of a STD.STANDARD array type
-- (16.3: INTEGER_VECTOR is indexed by NATURAL, STRING by POSITIVE) are
-- subtype indications of the element type and the index subtype; a value of
-- that type is assigned to an object declared with them.
entity e3_standard_array_attribute_subtypes is
end entity;

architecture test of e3_standard_array_attribute_subtypes is
begin
    process
        variable i : integer_vector'index := 2;
        variable e : integer_vector'element := -7;
        variable c : string'element := 'q';
        variable p : string'index := 1;
        variable b : bit_vector'element := '1';
        variable failures : natural := 0;
    begin
        if i /= 2 or e /= -7 or c /= 'q' or p /= 1 or b /= '1' then
            failures := failures + 1;
        end if;
        if failures = 0 then
            report "PASS";
        else
            report "FAIL" severity failure;
        end if;
        wait;
    end process;
end architecture;


-- ==== k3_standard_images ====
-- IEEE 1076-2019 5.7, 16.2.2: TO_STRING and T'IMAGE of values of the
-- STD.STANDARD types BOOLEAN, CHARACTER, SEVERITY_LEVEL, FILE_OPEN_KIND and
-- TIME. An identifier images in lowercase, a character literal in
-- apostrophes for 'IMAGE and as itself for TO_STRING, a TIME value in the
-- resolution limit (5.2.4.2; 1 fs here). A subtype images as its base
-- type; an alias of a STANDARD TO_STRING or TO_HSTRING (6.6.3) and an
-- expanded name of one call that function.
entity k3_standard_images is
end entity;

architecture a of k3_standard_images is
  signal sb : boolean := true;
  signal sk : file_open_kind := append_mode;
  subtype sev is severity_level;
  alias img is to_string [integer return string];
  alias hx is to_hstring [bit_vector return string];
begin
  process
    variable b  : boolean := false;
    variable c  : character := 'q';
    variable n  : character := nul;
    variable s  : severity_level := error;
    variable k  : file_open_kind := write_mode;
    variable st : file_open_status := name_error;
    variable t  : time := 5 ns;
    variable d  : delay_length := 3 ps;
    variable sv : sev := warning;
    variable bv : bit_vector(7 downto 0) := x"a5";
  begin
    assert boolean'image(b) = "false" report "boolean'image" severity failure;
    assert to_string(b) = "false" report "to_string boolean" severity failure;
    assert boolean'image(sb) = "true" report "boolean'image signal" severity failure;
    assert to_string(sb) = "true" report "to_string boolean signal" severity failure;
    assert character'image(c) = "'q'" report "character'image" severity failure;
    assert to_string(c) = "q" report "to_string character" severity failure;
    assert character'image(n) = "nul" report "character'image nul" severity failure;
    assert severity_level'image(s) = "error" report "severity_level'image" severity failure;
    assert to_string(s) = "error" report "to_string severity_level" severity failure;
    assert file_open_kind'image(k) = "write_mode" report "file_open_kind'image" severity failure;
    assert to_string(k) = "write_mode" report "to_string file_open_kind" severity failure;
    assert to_string(sk) = "append_mode" report "to_string file_open_kind signal" severity failure;
    assert file_open_status'image(st) = "name_error" report "file_open_status'image" severity failure;
    assert time'image(t) = "5000000 fs" report "time'image" severity failure;
    assert to_string(t) = "5000000 fs" report "to_string time" severity failure;
    assert delay_length'image(d) = "3000 fs" report "delay_length'image" severity failure;
    assert to_string(d) = "3000 fs" report "to_string delay_length" severity failure;
    assert sev'image(sv) = "warning" report "subtype sev'image" severity failure;
    assert to_string(sv) = "warning" report "to_string subtype sev" severity failure;
    assert img(42) = "42" report "alias of to_string" severity failure;
    assert hx(bv) = "A5" report "alias of to_hstring" severity failure;
    assert std.standard.to_string(false) = "false"
      report "expanded std.standard.to_string" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_std_env_names_without_actuals_2019 ====
-- IEEE 1076-2019 9.3.4, 12.5, 16.5: a function name written without actuals
-- is a call when the function has no formal without a default: NOW and the
-- STD.ENV functions VHDL_VERSION and TOOL_NAME (no formals), a function all
-- of whose formals have defaults, and the overload without formals of an
-- overloaded function. GETVHDLASSERTFORMAT with its LEVEL actual is a call
-- as usual. Verified on Vivado xsim 2025.2.1.
use std.env.all;

entity vhdl_std_env_names_without_actuals_2019 is
end entity;

architecture test of vhdl_std_env_names_without_actuals_2019 is
  function g(x : integer := 3) return integer is
  begin
    return x;
  end function;
  function h return integer is
  begin
    return 5;
  end function;
  function h(x : integer) return integer is
  begin
    return x + 1;
  end function;
begin
  process
    variable b : boolean;
    variable t : time;
  begin
    wait for 2 ns;
    t := now;
    assert t = 2 ns report "now" severity failure;
    assert now = 2 ns report "now in a relation" severity failure;
    assert vhdl_version /= "" report "vhdl_version" severity failure;
    assert tool_name /= "" report "tool_name" severity failure;
    b := GetVhdlAssertFormat(note) = "" or GetVhdlAssertFormat(note) /= "";
    assert b report "GetVhdlAssertFormat(note)" severity failure;
    assert g = 3 report "all formals defaulted" severity failure;
    assert h = 5 report "overload without formals" severity failure;
    assert h(1) = 2 report "overload with a formal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl2019_string_representations ====
-- TO_STRING and X'IMAGE of composite values: a STRING is its own string representation, an array of
-- character literals is the string of them, and any other array or record lists its elements in
-- parentheses (IEEE 1076-2019 5.7, 16.2.2, 16.3).
entity bf_vhdl2019_string_representations is
end entity;

architecture test of bf_vhdl2019_string_representations is
  type color is (red, green);
  type colors is array (natural range <>) of color;
  type digit is ('0', '1', '2');
  type digits is array (natural range <>) of digit;
  type item is record
    count : integer;
    name  : string(1 to 2);
    flags : boolean_vector(0 to 1);
  end record;

  function shown(v : integer_vector) return string is
  begin
    return to_string(v);
  end function;

  function shown(v : string) return string is
  begin
    return to_string(v) & v'image;
  end function;

  function shown(v : colors) return string is
  begin
    return to_string(v) & v'image;
  end function;

  function shown(v : digits) return string is
  begin
    return to_string(v) & v'image;
  end function;

  procedure check(actual, expected : string) is
  begin
    assert actual = expected report "got " & actual & " expected " & expected severity failure;
  end procedure;
begin
  process
    variable word    : string(1 to 5) := "hello";
    variable quotes  : string(3 to 5) := "a""b";
    variable numbers : integer_vector(1 to 3) := (1, -2, 3);
    variable falling : integer_vector(2 downto 1) := (7, 8);
    variable flags   : boolean_vector(0 to 1) := (true, false);
    variable times   : time_vector(0 to 1) := (5 ns, 0 ns);
    variable tints   : colors(1 to 2) := (green, red);
    variable marks   : digits(1 to 3) := "201";
    variable whole   : item := (4, "xy", (false, true));
    variable count   : natural := 2;
  begin
    for pass in 1 to 2 loop
      check(to_string(word), "hello");
      check(to_string(word(2 to 3)), "el");
      check(to_string(word & "!"), "hello!");
      check(word'image, """hello""");
      check(quotes'image, """a""""b""");
      check(to_string(quotes), "a""b");
      check(to_string(numbers), "(1,-2,3)");
      check(numbers'image, "(1,-2,3)");
      check(to_string(falling), "(7,8)");
      check(to_string(flags), "(true,false)");
      check(to_string(tints), "(green,red)");
      check(to_string(marks), "201");
      check(marks'image, """201""");
      check(to_string(whole), "(4,xy,(false,true))");
      check(whole'image, "(4,""xy"",(false,true))");
      check(shown(numbers), "(1,-2,3)");
      check(shown(numbers(1 to count)), "(1,-2)");
      check(shown(falling), "(7,8)");
      check(shown(numbers(1 to 0)), "()");
      check(shown(quotes), "a""b""a""""b""");
      check(shown(tints), "(green,red)(green,red)");
      check(shown(marks), "201""201""");
      assert times'image'length > 4 report "times " & times'image severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_string_function_inout_wide ====
-- IEEE 1076-2019 4.2.2.1: an impure function's inout array parameter
-- (2019 allows inout and out parameters of functions); a function
-- returning STRING passes the formal's final value back to its actual at
-- each call (audit r23 F2: the second call started from a stale frame
-- copy, then failed).
package bf_vhdl_string_function_inout_wide_pkg is
  type iv is array (0 to 9) of integer;
  impure function nm(x : inout iv) return string;
  impure function ni(x : inout iv) return integer;
end package;

package body bf_vhdl_string_function_inout_wide_pkg is
  impure function nm(x : inout iv) return string is
  begin
    x(0) := x(0) + 1; x(9) := x(9) + 5; return "n" & integer'image(x(0));
  end;
  impure function ni(x : inout iv) return integer is
  begin
    x(0) := x(0) + 1; x(9) := x(9) + 5; return x(0);
  end;
end package body;

use work.bf_vhdl_string_function_inout_wide_pkg.all;

entity bf_vhdl_string_function_inout_wide is
end entity;

architecture sim of bf_vhdl_string_function_inout_wide is
  type rec is record a : iv; k : integer; end record;
begin
  process
    variable v : iv := (1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
    variable r : rec := ((others => 4), 2);
    variable n : integer;
  begin
    assert nm(v) = "n2" report "first call" severity failure;
    assert nm(v) = "n3" report "second call" severity failure;
    assert v(0) = 3 and v(9) = 20 report "v after nm" severity failure;
    n := ni(v); n := n + ni(v);
    assert v(0) = 5 and v(9) = 30 and n = 9 report "v after ni" severity failure;
    assert nm(r.a) = "n5" report "record field" severity failure;
    n := ni(r.a);
    assert r.a(0) = 6 and r.a(9) = 14 and n = 6 report "record after" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_string_variable_call_bounds_return ====
-- IEEE 1076-2019 6.4.2.4: a variable of an unconstrained STRING subtype
-- takes the index range of its initial value, here the result of a call of
-- a function with a body (4.2.1: a result has the bounds of the value
-- returned); 10.12 (2019 sequential block statement in a case alternative of
-- an impure function); 4.2.2.2: an unconstrained STRING formal takes the
-- bounds of its actual, the result of such a function that returns the
-- variable, also through a function whose local takes the formal's index
-- range (5.3.2.2). Expected values from the LRM; not verified on another simulator.
entity vhdl_string_variable_call_bounds_return is
end entity;

architecture sim of vhdl_string_variable_call_bounds_return is
  impure function show(n : integer) return string is
    impure function image(x : integer) return string is
    begin
      return integer'image(x);
    end function;
    impure function placed(x : integer) return string is
      variable t : string(5 to 6) := "ab";
    begin
      return t;
    end function;
    impure function reversed(x : integer) return string is
      variable t : string(3 downto 2) := "cd";
    begin
      return t;
    end function;
  begin
    case n is
      when 42 =>
        block
          variable s : string := image(n);
        begin
          return s;
        end block;
      when 5 =>
        block
          variable s : string := placed(n);
        begin
          return s;
        end block;
      when 3 =>
        block
          variable s : string := reversed(n);
        begin
          s(2) := 'e';
          return s;
        end block;
      when others =>
        return "(" & image(n) & ")";
    end case;
  end function;

  -- 5.3.2.2: R has the index range of S, which a call result gives.
  function copy(s : string) return string is
    variable r : string(s'range);
  begin
    for i in s'range loop
      r(i) := s(i);
    end loop;
    return r;
  end function;

  procedure check(constant got : in string; constant expected : in string;
                  constant left : in integer; constant ascending : in boolean) is
  begin
    assert got = expected
      report "got """ & got & """ expected """ & expected & """" severity failure;
    assert got'left = left
      report "got'left " & integer'image(got'left) severity failure;
    assert got'ascending = ascending severity failure;
  end procedure;
begin
  process
  begin
    check(show(42), "42", 1, true);
    check(show(7), "(7)", 1, true);
    check(show(5), "ab", 5, true);
    check(show(3), "ce", 3, false);
    check(copy(show(7)), "(7)", 1, true);
    check(copy(show(5)), "ab", 5, true);
    check(copy(show(3)), "ce", 3, false);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e5_vhdl2019_time_array_ordering ====
-- IEEE 1076-2019 9.2.3: the ordinary ordering operators are defined for any
-- scalar array type, a one-dimensional array of a scalar type: an array of
-- TIME is ordered element by element from the left. Expected values
-- derived from the LRM, not verified on a commercial simulator (Vivado
-- xsim 2025.2.1 with --2019 keeps the VHDL-2008 discrete-array rule and
-- rejects the operators, VRFC 10-724):
--   (1 ns, 2 ns) < (1 ns, 3 ns) = TRUE, <= TRUE, > FALSE, >= FALSE
--   (2 ns, 0 ns) > (1 ns, 9 ns) = TRUE
entity e5_vhdl2019_time_array_ordering is
end entity;

architecture test of e5_vhdl2019_time_array_ordering is
  type times is array (0 to 1) of time;
begin
  process
    variable x : times := (1 ns, 2 ns);
    variable y : times := (1 ns, 3 ns);
    variable z : times := (2 ns, 0 ns);
    variable w : times := (1 ns, 9 ns);
  begin
    assert x < y and x <= y and not (x > y) and not (x >= y) and z > w
      report "TIME array ordering" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_to_string_record_2019 ====
-- IEEE 1076-2019 5.3.3.3, 5.3.2.4: TO_STRING is implicitly declared for a
-- representable record type and for a representable array of any
-- dimensionality.
entity d8_to_string_record_2019 is
end entity;

architecture test of d8_to_string_record_2019 is
    type rec_t is record
        a : integer;
    end record;
    type matrix_t is array (0 to 1, 0 to 1) of integer;
begin
    p1 : process is
        variable r : rec_t := ( a => 5 );
        variable m : matrix_t := ( (1, 2), (3, 4) );
        constant sr : string := to_string(r);
        constant sm : string := to_string(m);
    begin
        assert sr'length > 0 severity failure;
        assert sm'length > 0 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== k3_type_class_pos_image ====
-- IEEE 1076-2019 16.2.2, 16.12: T'POS of a value of STD.REFLECTION's
-- enumeration type TYPE_CLASS is the literal's position (5.2.2.1:
-- CLASS_ENUMERATION is 0, CLASS_PROTECTED 8), a universal integer that
-- INTEGER'IMAGE images in decimal.
use std.reflection.all;
entity k3_type_class_pos_image is
end entity;

architecture a of k3_type_class_pos_image is
  type pair_t is record
    first  : integer;
    second : bit;
  end record;
begin
  process
    variable x  : type_class := class_physical;
    variable st : subtype_mirror;
  begin
    assert integer'image(type_class'pos(x)) = "3"
      report "type_class'pos image" severity failure;
    assert type_class'pos(class_protected) = 8
      report "type_class'pos literal" severity failure;
    st := pair_t'reflect;
    x := st.get_type_class;
    assert integer'image(type_class'pos(x)) = "4"
      report "type_class'pos of get_type_class" severity failure;
    assert type_class'image(x) = "class_record"
      report "type_class'image" severity failure;
    assert to_string(type_class'val(5)) = "class_array"
      report "type_class'val" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k3_type_class_qualified ====
-- IEEE 1076-2019 9.3.5, 16.12: a qualified expression whose type mark is
-- STD.REFLECTION's TYPE_CLASS (a type the compiler serves, with no
-- declaration of its own) states that its operand is of that type; its
-- value is the operand's (CLASS_PHYSICAL, position 3, 5.2.2.1).
use std.reflection.all;
entity k3_type_class_qualified is
end entity;

architecture a of k3_type_class_qualified is
begin
  process
    variable tc : type_class := class_physical;
    variable copy : type_class := class_enumeration;
  begin
    copy := type_class'(tc);
    assert copy = class_physical
      report "type_class'(tc) assigned" severity failure;
    assert type_class'(tc) = class_physical
      report "type_class'(tc) compared" severity failure;
    assert type_class'pos(type_class'(tc)) = 3
      report "type_class'pos(type_class'(tc))" severity failure;
    assert type_class'(class_array) = class_array
      report "type_class'(class_array)" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k3_user_boolean_type ====
-- IEEE 1076-2019 12.3, 12.4, 5.7, 16.2.2: a type a package declares with
-- the identifier of a STD.STANDARD type is a type of its own; its values
-- image by its own literals (a physical value in its own primary unit),
-- never as those of STANDARD.BOOLEAN, SEVERITY_LEVEL, FILE_OPEN_KIND,
-- CHARACTER, BIT or TIME.
package k3_user_boolean_pkg is
  type boolean is (no, maybe, yes);
  type severity_level is (low, high);
  type file_open_kind is ('r', 'w');
end package;

package k3_user_standard_names_pkg is
  type character is (lo, hi);
  type bit is (zero, one);
  type time is range 0 to 100
    units
      tick;
      tock = 10 tick;
    end units;
end package;

use work.k3_user_boolean_pkg.all;
use work.k3_user_standard_names_pkg.all;
entity k3_user_boolean_type is
end entity;

architecture a of k3_user_boolean_type is
  signal sig : work.k3_user_boolean_pkg.boolean := maybe;
begin
  process
    variable b : work.k3_user_boolean_pkg.boolean := yes;
    variable s : work.k3_user_boolean_pkg.severity_level := high;
    variable k : work.k3_user_boolean_pkg.file_open_kind := 'w';
    variable sb : std.standard.boolean := true;
    variable c : work.k3_user_standard_names_pkg.character := hi;
    variable u : work.k3_user_standard_names_pkg.bit := one;
    variable t : work.k3_user_standard_names_pkg.time := 3 tock;
  begin
    assert work.k3_user_boolean_pkg.boolean'image(b) = "yes"
      report "user boolean'image" severity failure;
    assert to_string(b) = "yes" report "to_string user boolean" severity failure;
    assert to_string(sig) = "maybe" report "to_string user boolean signal" severity failure;
    assert work.k3_user_boolean_pkg.boolean'pos(b) = 2
      report "user boolean'pos" severity failure;
    assert work.k3_user_boolean_pkg.severity_level'image(s) = "high"
      report "user severity_level'image" severity failure;
    assert to_string(s) = "high" report "to_string user severity_level" severity failure;
    assert work.k3_user_boolean_pkg.file_open_kind'image(k) = "'w'"
      report "user file_open_kind'image" severity failure;
    assert to_string(k) = "w" report "to_string user file_open_kind" severity failure;
    assert std.standard.boolean'image(sb) = "true"
      report "standard boolean'image" severity failure;
    assert to_string(sb) = "true" report "to_string standard boolean" severity failure;
    assert work.k3_user_standard_names_pkg.character'image(c) = "hi"
      report "user character'image" severity failure;
    assert to_string(c) = "hi" report "to_string user character" severity failure;
    assert work.k3_user_standard_names_pkg.bit'image(u) = "one"
      report "user bit'image" severity failure;
    assert to_string(u) = "one" report "to_string user bit" severity failure;
    assert work.k3_user_standard_names_pkg.time'image(t) = "30 tick"
      report "user time'image" severity failure;
    assert to_string(t) = "30 tick" report "to_string user time" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_value_attribute_strings ====
-- IEEE 1076-2019 16.2.2, 5.7: T'VALUE of STRING is its parameter without
-- leading and trailing whitespace (a STRING is its own string
-- representation); of another one-dimensional array of a character type
-- the elements are the parameter's characters; of BIT, CHARACTER and
-- SEVERITY_LEVEL the literal the parameter names (gate BE R5,
-- next-gate-found entry 71, F-BE-R5-STRVALUE, F-BE-R5-CHARVALUE).
-- nvc 1.23.1 prints PASS; Vivado xsim 2025.2.1 does not accept T'VALUE of
-- a composite type (VRFC 10-2989).
entity be_r5_vhdl_value_attribute_strings is end entity;
architecture a of be_r5_vhdl_value_attribute_strings is
  type cstr is array (positive range <>) of character;
  type ch is ('a', 'b', 'x', 'y');
  type chs is array (positive range <>) of ch;
begin
  process
    variable s : string(1 to 2);
    variable q : string(1 to 4);
    variable c : cstr(1 to 2);
    variable e : chs(1 to 2);
    variable ok : boolean := true;
  begin
    s := string'value("ab");
    q := string'value("""ab""");
    ok := ok and s = "ab" and q = """ab""";
    ok := ok and string'value("  xy ") = "xy";
    c := cstr'value("ab");
    ok := ok and string(c) = "ab";
    e := chs'value(" ab ");
    ok := ok and e(1) = 'a' and e(2) = 'b';
    ok := ok and bit'value("'1'") = '1' and character'value("'z'") = 'z'
      and severity_level'value(" error ") = error;
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== d8_view_element_subtypes ====
-- IEEE 1076-2019 6.5.2: the element subtypes of a mode view are the ones
-- written in the view's record type declaration. They denote what is
-- visible there, not at the entity that uses the view, even when the
-- entity's use clause follows the package in the same file (12.4).
package d8_view_pack is
  subtype word is bit_vector(1 to 3);

  type pair_t is record
    a : word;
    b : natural;
  end record;

  view pair_in of pair_t is
    a : in;
    b : in;
  end view;
end package;

use work.d8_view_pack.all;

entity d8_view_sub is
  port (i : view pair_in; ok : out boolean);
end entity;

architecture a of d8_view_sub is
begin
  ok <= i.a = "101" and i.b = 7;
end architecture;

use work.d8_view_pack.all;

entity d8_view_element_subtypes_tb is
end entity;

architecture a of d8_view_element_subtypes_tb is
  signal s  : pair_t := (a => "101", b => 7);
  signal ok : boolean;
begin
  u : entity work.d8_view_sub port map (i => s, ok => ok);

  process
  begin
    wait for 1 ns;
    assert ok severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

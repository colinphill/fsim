-- fsim: top=vhdl_string_concat_actual_range_batch59(sim) top=vhdl_string_input_port_bytes_batch57(sim) top=vhdl_string_local_aggregate_bytes(sim) top=vhdl_string_port_profile_batch57(sim) top=vhdl_string_slice_assignment_batch57(sim) top=e2_audit_synopsys_arith_1(t) top=e2_audit_synopsys_arith_10(t) top=e2_audit_synopsys_arith_11(t) top=e2_audit_synopsys_arith_12(t) top=e2_audit_synopsys_arith_2(t) top=e2_audit_synopsys_arith_3(t) top=e2_audit_synopsys_arith_4(t) top=e2_audit_synopsys_arith_5(t) top=e2_audit_synopsys_arith_6(t) top=e2_audit_synopsys_arith_7(t) top=e2_audit_synopsys_arith_8(t) top=e2_audit_synopsys_arith_9(t) top=e2_audit_synopsys_misc_1(test) top=e2_audit_synopsys_misc_2(test) top=e2_audit_synopsys_misc_3(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_string_concat_actual_range_batch59 ====
entity vhdl_string_concat_actual_range_batch59 is
end entity;

architecture sim of vhdl_string_concat_actual_range_batch59 is
  subtype reverse_four is string(4 downto 1);
  constant ascending_text : string(4 to 6) := "aba";
  constant descending_text : string(4 downto 2) := "aba";
  constant empty_text : string(3 downto 4) := "";

  function "&"(source_text : string; enabled : boolean)
      return reverse_four is
  begin
    return reverse_four'("abaa");
  end function;

  function "&"(enabled : boolean; source_text : string)
      return reverse_four is
  begin
    return reverse_four'("abaa");
  end function;

  function "&"(left_text : string; right_text : string)
      return boolean is
  begin
    return false;
  end function;

  function count_as(
    value : string;
    expected_left : integer;
    expected_right : integer;
    expected_ascending : boolean;
    expected_count : integer) return integer is
    variable count : integer := 0;
  begin
    assert value'left = expected_left
      report "STRING concatenation actual left bound was incorrect"
      severity failure;
    assert value'right = expected_right
      report "STRING concatenation actual right bound was incorrect"
      severity failure;
    assert value'ascending = expected_ascending
      report "STRING concatenation actual direction was incorrect"
      severity failure;
    if expected_ascending then
      assert value'length = expected_right - expected_left + 1
        report "STRING concatenation actual length was incorrect"
        severity failure;
    else
      assert value'length = expected_left - expected_right + 1
        report "STRING concatenation actual length was incorrect"
        severity failure;
    end if;
    for index in value'range loop
      if value(index) = 'a' then
        count := count + 1;
      end if;
    end loop;
    assert count = expected_count
      report "STRING concatenation actual contents were incorrect"
      severity failure;
    return count;
  end function;
begin
  predefined_cases : process
  begin
    -- These user overloads are visible here. The BOOLEAN-parameter overloads
    -- are inapplicable, and the STRING-parameter overload returns BOOLEAN;
    -- none hides predefined STRING concatenation in this STRING context.
    assert count_as(ascending_text & "baa", 1, 6, true, 4) = 4;
    assert count_as("baa" & ascending_text, 1, 6, true, 4) = 4;
    assert count_as(('b', 'a', 'a') & ascending_text, 1, 6, true, 4) = 4;
    assert count_as(ascending_text & 'a', 1, 4, true, 3) = 3;
    assert count_as('a' & "baa", 1, 4, true, 3) = 3;
    assert count_as("baa" & 'a', 1, 4, true, 3) = 3;
    assert count_as(descending_text & 'a', 1, 4, true, 3) = 3;
    assert count_as(empty_text & descending_text, 1, 3, true, 2) = 2;
    assert count_as(ascending_text, 4, 6, true, 2) = 2;
    assert count_as(descending_text, 4, 2, false, 2) = 2;
    -- The same user overload is selected when the expected result is BOOLEAN.
    assert not (ascending_text & "baa")
      report "BOOLEAN-result overload was not selected in BOOLEAN context"
      severity failure;
    report "PASS" severity note;
    wait;
  end process;

  selected_operator_case : process
  begin
    -- Applicable same-scope overloads return the constrained subtype and
    -- retain its descending bounds in either operand order.
    assert count_as(ascending_text & true, 4, 1, false, 3) = 3;
    assert count_as(false & ascending_text, 4, 1, false, 3) = 3;
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_string_input_port_bytes_batch57 ====
-- VHDL STRING input ports retain every CHARACTER byte, including NUL, while
-- unconstrained formals keep the actual array's length and index direction.
entity vhdl_string_input_port_bytes_batch57 is
  port (
    ascending_text : in string(1 to 3) := "abc";
    descending_text : in string(3 downto 1) := "xyz";
    embedded_nul_text : in string(1 to 2) :=
      (1 => character'val(0), 2 => 'A');
    null_text : in string(1 to 0) := ""
  );
end entity;

architecture sim of vhdl_string_input_port_bytes_batch57 is
  constant embedded_nul_expected : string(1 to 2) :=
    (1 => character'val(0), 2 => 'A');

  procedure check_text(
    value : in string;
    expected : in string;
    expected_left : in integer;
    expected_right : in integer;
    expected_ascending : in boolean;
    expected_length : in integer;
    result : out boolean) is
  begin
    result := value = expected
      and value'left = expected_left
      and value'right = expected_right
      and value'ascending = expected_ascending
      and value'length = expected_length;
  end procedure;
begin
  test : process
    variable result : boolean;
  begin
    check_text(ascending_text, "abc", 1, 3, true, 3, result);
    assert result report "FAIL ascending STRING port bytes or bounds"
      severity failure;
    check_text(descending_text, "xyz", 3, 1, false, 3, result);
    assert result report "FAIL descending STRING port bytes or bounds"
      severity failure;
    check_text(
      embedded_nul_text, embedded_nul_expected, 1, 2, true, 2, result);
    assert result report "FAIL embedded NUL in STRING port"
      severity failure;
    check_text(null_text, "", 1, 0, true, 0, result);
    assert result report "FAIL null STRING port bounds or length"
      severity failure;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_string_local_aggregate_bytes_batch56 ====
-- Keep fixed-length CHARACTER aggregates byte exact, including NULs.
entity vhdl_string_local_aggregate_bytes is
end entity;

architecture sim of vhdl_string_local_aggregate_bytes is
begin
  process
    variable bytes : string(9 downto 5) := (NUL, 'A', NUL, ' ', NUL);
  begin
    assert bytes'left = 9 and bytes'right = 5 and bytes'length = 5
      report "FAIL string bounds" severity failure;
    assert bytes(9) = NUL and bytes(8) = 'A' and bytes(7) = NUL
      and bytes(6) = ' ' and bytes(5) = NUL
      report "FAIL NUL or descending CHARACTER aggregate" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_string_port_profile_batch57 ====

package vhdl_string_port_profile_batch57_types is
  type character_array is array (natural range <>) of character;
end package;

use work.vhdl_string_port_profile_batch57_types.all;
entity vhdl_string_port_profile_batch57 is
  port (
    builtin_text : in string(1 to 3) := "abc";
    user_text : in character_array(0 to 2) := "abc"
  );
end entity;

architecture sim of vhdl_string_port_profile_batch57 is
  function select_text(value : string) return integer;
  function select_text(value : character_array) return integer;
  function make_text return string;
  function make_characters return character_array;

  function select_text(value : string) return integer is
  begin
    return 1;
  end function;

  function select_text(value : character_array) return integer is
  begin
    return 0;
  end function;

  function make_text return string is
  begin
    return "abc";
  end function;

  function make_characters return character_array is
  begin
    return "abc";
  end function;

  procedure check_text(value : in string; result : out boolean) is
  begin
    result := value = "abc";
  end procedure;
begin
  check_profiles : process
    variable result : boolean;
  begin
    assert select_text(builtin_text) = 1
      report "FAIL STRING port selected the character_array overload"
      severity failure;
    assert select_text(user_text) = 0
      report "FAIL character_array port selected the STRING overload"
      severity failure;
    assert select_text(make_characters) = 0
      report "FAIL character_array result selected the STRING overload"
      severity failure;
    assert select_text(make_text) = 1
      report "FAIL STRING function result selected an incompatible profile"
      severity failure;
    assert select_text("a" & make_text) = 1
      report "FAIL STRING concatenation selected an incompatible profile"
      severity failure;
    check_text(builtin_text, result);
    assert result
      report "FAIL STRING port actual was not accepted by the procedure"
      severity failure;
    check_text("" & make_text, result);
    assert result
      report "FAIL STRING concatenation was not accepted by the procedure"
      severity failure;
    assert false report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_string_slice_assignment_batch57 ====
-- STRING slice writes preserve bytes outside ascending, descending, and
-- overlapping selected ranges.
entity vhdl_string_slice_assignment_batch57 is
end entity;

architecture sim of vhdl_string_slice_assignment_batch57 is
begin
    check : process is
        variable ascending : string(1 to 6) := "ABCDEF";
        variable descending : string(8 downto 1) := "ABCDEFGH";
        variable overlapping : string(1 to 8) := "ABCDEFGH";
    begin
        ascending(3 to 4) := "Hi";
        assert ascending = "ABHiEF"
            report "ascending STRING slice did not preserve the base value"
            severity failure;

        descending(6 downto 4) := "xyz";
        assert descending = "ABxyzFGH"
            report "descending STRING slice did not preserve the base value"
            severity failure;

        overlapping(3 to 6) := overlapping(1 to 4);
        assert overlapping = "ABABCDGH"
            report "overlapping STRING slice used bytes after the update"
            severity failure;
        assert false report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== e2_audit_synopsys_arith_1 ====
-- Synopsys STD_LOGIC_ARITH "+" (third_party/synopsys-ieee/std_logic_arith.vhdl, the body is the definition):
-- every overload (UNSIGNED/SIGNED/INTEGER/STD_ULOGIC operands, UNSIGNED/SIGNED/STD_LOGIC_VECTOR result), ordinary values, wrap, H/L, metavalues.
-- Expected values: operands convert with CONV_UNSIGNED/CONV_SIGNED (:2093-2260) to the length of the overload, then plus/unsigned_plus (:518-597).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_1 is end entity;

architecture t of e2_audit_synopsys_arith_1 is
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_01111 : unsigned(4 downto 0) := "01111";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_101 : unsigned(2 downto 0) := "101";
  constant cU_101_a : unsigned(0 to 2) := "101";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
    variable r_s3 : signed(2 downto 0);
    variable r_s4 : signed(3 downto 0);
    variable r_s5 : signed(4 downto 0);
    variable r_u3 : unsigned(2 downto 0);
    variable r_u4 : unsigned(3 downto 0);
    variable r_u5 : unsigned(4 downto 0);
    variable r_v3 : std_logic_vector(2 downto 0);
    variable r_v4 : std_logic_vector(3 downto 0);
    variable r_v5 : std_logic_vector(4 downto 0);
  begin
    r_u4 := cU_0011_a + cU_0011; chk(std_logic_vector(r_u4), "0110", "+ UU aligned0");  -- :671 len=4 conv 0011,0011 -> 0110
    r_u4 := cU_1111 + cU_1111; chk(std_logic_vector(r_u4), "1110", "+ UU aligned1");  -- :671 len=4 conv 1111,1111 -> 1110
    r_u3 := cU_101 + cU_101; chk(std_logic_vector(r_u3), "010", "+ UU aligned2");  -- :671 len=3 conv 101,101 -> 010
    r_u4 := cU_0011 + cU_1111; chk(std_logic_vector(r_u4), "0010", "+ UU shift0");  -- :671 len=4 conv 0011,1111 -> 0010
    r_u4 := cU_1111 + cU_101_a; chk(std_logic_vector(r_u4), "0100", "+ UU shift1");  -- :671 len=4 conv 1111,0101 -> 0100
    r_u5 := cU_101_a + cU_01111; chk(std_logic_vector(r_u5), "10100", "+ UU shift2");  -- :671 len=5 conv 00101,01111 -> 10100
    r_u4 := cU_H0L1 + cU_0011; chk(std_logic_vector(r_u4), "1100", "+ UU H/L");  -- :671 len=4 conv 1001,0011 -> 1100
    r_u4 := cU_01X0 + cU_1111; chk(std_logic_vector(r_u4), "XXXX", "+ UU meta-left");  -- :671 len=4 conv XXXX,1111 -> XXXX
    r_u4 := cU_1111 + cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "+ UU meta-right");  -- :671 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cU_0011_a + cU_0011; chk(r_v4, "0110", "+ UU>V aligned0");  -- :794 len=4 conv 0011,0011 -> 0110
    r_v4 := cU_1111 + cU_1111; chk(r_v4, "1110", "+ UU>V aligned1");  -- :794 len=4 conv 1111,1111 -> 1110
    r_v3 := cU_101 + cU_101; chk(r_v3, "010", "+ UU>V aligned2");  -- :794 len=3 conv 101,101 -> 010
    r_v4 := cU_0011 + cU_1111; chk(r_v4, "0010", "+ UU>V shift0");  -- :794 len=4 conv 0011,1111 -> 0010
    r_v4 := cU_1111 + cU_101_a; chk(r_v4, "0100", "+ UU>V shift1");  -- :794 len=4 conv 1111,0101 -> 0100
    r_v5 := cU_101_a + cU_01111; chk(r_v5, "10100", "+ UU>V shift2");  -- :794 len=5 conv 00101,01111 -> 10100
    r_v4 := cU_H0L1 + cU_0011; chk(r_v4, "1100", "+ UU>V H/L");  -- :794 len=4 conv 1001,0011 -> 1100
    r_v4 := cU_01X0 + cU_1111; chk(r_v4, "XXXX", "+ UU>V meta-left");  -- :794 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cU_1111 + cU_01X0; chk(r_v4, "XXXX", "+ UU>V meta-right");  -- :794 len=4 conv 1111,XXXX -> XXXX
    r_s4 := cS_0011_a + cS_0011; chk(std_logic_vector(r_s4), "0110", "+ SS aligned0");  -- :681 len=4 conv 0011,0011 -> 0110
    r_s4 := cS_1111 + cS_1111; chk(std_logic_vector(r_s4), "1110", "+ SS aligned1");  -- :681 len=4 conv 1111,1111 -> 1110
    r_s3 := cS_110 + cS_110; chk(std_logic_vector(r_s3), "100", "+ SS aligned2");  -- :681 len=3 conv 110,110 -> 100
    r_s4 := cS_0011 + cS_1111; chk(std_logic_vector(r_s4), "0010", "+ SS shift0");  -- :681 len=4 conv 0011,1111 -> 0010
    r_s4 := cS_1111 + cS_110_a; chk(std_logic_vector(r_s4), "1101", "+ SS shift1");  -- :681 len=4 conv 1111,1110 -> 1101
    r_s5 := cS_110_a + cS_00011; chk(std_logic_vector(r_s5), "00001", "+ SS shift2");  -- :681 len=5 conv 11110,00011 -> 00001
    r_s4 := cS_H0L1 + cS_0011; chk(std_logic_vector(r_s4), "1100", "+ SS H/L");  -- :681 len=4 conv 1001,0011 -> 1100
    r_s4 := cS_0Z10 + cS_1111; chk(std_logic_vector(r_s4), "XXXX", "+ SS meta-left");  -- :681 len=4 conv XXXX,1111 -> XXXX
    r_s4 := cS_1111 + cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "+ SS meta-right");  -- :681 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cS_0011_a + cS_0011; chk(r_v4, "0110", "+ SS>V aligned0");  -- :805 len=4 conv 0011,0011 -> 0110
    r_v4 := cS_1111 + cS_1111; chk(r_v4, "1110", "+ SS>V aligned1");  -- :805 len=4 conv 1111,1111 -> 1110
    r_v3 := cS_110 + cS_110; chk(r_v3, "100", "+ SS>V aligned2");  -- :805 len=3 conv 110,110 -> 100
    r_v4 := cS_0011 + cS_1111; chk(r_v4, "0010", "+ SS>V shift0");  -- :805 len=4 conv 0011,1111 -> 0010
    r_v4 := cS_1111 + cS_110_a; chk(r_v4, "1101", "+ SS>V shift1");  -- :805 len=4 conv 1111,1110 -> 1101
    r_v5 := cS_110_a + cS_00011; chk(r_v5, "00001", "+ SS>V shift2");  -- :805 len=5 conv 11110,00011 -> 00001
    r_v4 := cS_H0L1 + cS_0011; chk(r_v4, "1100", "+ SS>V H/L");  -- :805 len=4 conv 1001,0011 -> 1100
    r_v4 := cS_0Z10 + cS_1111; chk(r_v4, "XXXX", "+ SS>V meta-left");  -- :805 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cS_1111 + cS_0Z10; chk(r_v4, "XXXX", "+ SS>V meta-right");  -- :805 len=4 conv 1111,XXXX -> XXXX
    r_u4 := cU_0011_a + 3; chk(std_logic_vector(r_u4), "0110", "+ UI aligned0");  -- :711 len=5 conv 00011,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 + (-1); chk(std_logic_vector(r_u4), "1110", "+ UI aligned1");  -- :711 len=5 conv 01111,11111 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101 + 5; chk(std_logic_vector(r_u3), "010", "+ UI aligned2");  -- :711 len=4 conv 0101,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_0011 + (-1); chk(std_logic_vector(r_u4), "0010", "+ UI shift0");  -- :711 len=5 conv 00011,11111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 + 5; chk(std_logic_vector(r_u4), "0100", "+ UI shift1");  -- :711 len=5 conv 01111,00101 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101_a + 6; chk(std_logic_vector(r_u3), "011", "+ UI shift2");  -- :711 len=4 conv 0101,0110 -> 011 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_H0L1 + 3; chk(std_logic_vector(r_u4), "1100", "+ UI H/L");  -- :711 len=5 conv 01001,00011 -> 1100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_01X0 + (-1); chk(std_logic_vector(r_u4), "XXXX", "+ UI meta-left");  -- :711 len=5 conv XXXXX,11111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_0011_a + 3; chk(r_v4, "0110", "+ UI>V aligned0");  -- :838 len=5 conv 00011,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 + (-1); chk(r_v4, "1110", "+ UI>V aligned1");  -- :838 len=5 conv 01111,11111 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101 + 5; chk(r_v3, "010", "+ UI>V aligned2");  -- :838 len=4 conv 0101,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_0011 + (-1); chk(r_v4, "0010", "+ UI>V shift0");  -- :838 len=5 conv 00011,11111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 + 5; chk(r_v4, "0100", "+ UI>V shift1");  -- :838 len=5 conv 01111,00101 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101_a + 6; chk(r_v3, "011", "+ UI>V shift2");  -- :838 len=4 conv 0101,0110 -> 011 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_H0L1 + 3; chk(r_v4, "1100", "+ UI>V H/L");  -- :838 len=5 conv 01001,00011 -> 1100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_01X0 + (-1); chk(r_v4, "XXXX", "+ UI>V meta-left");  -- :838 len=5 conv XXXXX,11111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := 3 + cU_0011; chk(std_logic_vector(r_u4), "0110", "+ IU aligned0");  -- :722 len=5 conv 00011,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := (-1) + cU_1111; chk(std_logic_vector(r_u4), "1110", "+ IU aligned1");  -- :722 len=5 conv 11111,01111 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := 5 + cU_101; chk(std_logic_vector(r_u3), "010", "+ IU aligned2");  -- :722 len=4 conv 0101,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := 3 + cU_1111; chk(std_logic_vector(r_u4), "0010", "+ IU shift0");  -- :722 len=5 conv 00011,01111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := (-1) + cU_101_a; chk(std_logic_vector(r_u3), "100", "+ IU shift1");  -- :722 len=4 conv 1111,0101 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u5 := 5 + cU_01111; chk(std_logic_vector(r_u5), "10100", "+ IU shift2");  -- :722 len=6 conv 000101,001111 -> 10100 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_u4 := 100 + cU_0011; chk(std_logic_vector(r_u4), "0111", "+ IU H/L");  -- :722 len=5 conv 00100,00011 -> 0111 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := (-1) + cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "+ IU meta-right");  -- :722 len=5 conv 11111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := 3 + cU_0011; chk(r_v4, "0110", "+ IU>V aligned0");  -- :849 len=5 conv 00011,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := (-1) + cU_1111; chk(r_v4, "1110", "+ IU>V aligned1");  -- :849 len=5 conv 11111,01111 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := 5 + cU_101; chk(r_v3, "010", "+ IU>V aligned2");  -- :849 len=4 conv 0101,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := 3 + cU_1111; chk(r_v4, "0010", "+ IU>V shift0");  -- :849 len=5 conv 00011,01111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := (-1) + cU_101_a; chk(r_v3, "100", "+ IU>V shift1");  -- :849 len=4 conv 1111,0101 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v5 := 5 + cU_01111; chk(r_v5, "10100", "+ IU>V shift2");  -- :849 len=6 conv 000101,001111 -> 10100 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_v4 := 100 + cU_0011; chk(r_v4, "0111", "+ IU>V H/L");  -- :849 len=5 conv 00100,00011 -> 0111 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := (-1) + cU_01X0; chk(r_v4, "XXXX", "+ IU>V meta-right");  -- :849 len=5 conv 11111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_s4 := cS_0011_a + 3; chk(std_logic_vector(r_s4), "0110", "+ SI aligned0");  -- :733 len=4 conv 0011,0011 -> 0110
    r_s4 := cS_1111 + (-1); chk(std_logic_vector(r_s4), "1110", "+ SI aligned1");  -- :733 len=4 conv 1111,1111 -> 1110
    r_s3 := cS_110 + 5; chk(std_logic_vector(r_s3), "011", "+ SI aligned2");  -- :733 len=3 conv 110,101 -> 011
    r_s4 := cS_0011 + (-1); chk(std_logic_vector(r_s4), "0010", "+ SI shift0");  -- :733 len=4 conv 0011,1111 -> 0010
    r_s4 := cS_1111 + 5; chk(std_logic_vector(r_s4), "0100", "+ SI shift1");  -- :733 len=4 conv 1111,0101 -> 0100
    r_s3 := cS_110_a + 6; chk(std_logic_vector(r_s3), "100", "+ SI shift2");  -- :733 len=3 conv 110,110 -> 100
    r_s4 := cS_H0L1 + 3; chk(std_logic_vector(r_s4), "1100", "+ SI H/L");  -- :733 len=4 conv 1001,0011 -> 1100
    r_s4 := cS_0Z10 + (-1); chk(std_logic_vector(r_s4), "XXXX", "+ SI meta-left");  -- :733 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cS_0011_a + 3; chk(r_v4, "0110", "+ SI>V aligned0");  -- :860 len=4 conv 0011,0011 -> 0110
    r_v4 := cS_1111 + (-1); chk(r_v4, "1110", "+ SI>V aligned1");  -- :860 len=4 conv 1111,1111 -> 1110
    r_v3 := cS_110 + 5; chk(r_v3, "011", "+ SI>V aligned2");  -- :860 len=3 conv 110,101 -> 011
    r_v4 := cS_0011 + (-1); chk(r_v4, "0010", "+ SI>V shift0");  -- :860 len=4 conv 0011,1111 -> 0010
    r_v4 := cS_1111 + 5; chk(r_v4, "0100", "+ SI>V shift1");  -- :860 len=4 conv 1111,0101 -> 0100
    r_v3 := cS_110_a + 6; chk(r_v3, "100", "+ SI>V shift2");  -- :860 len=3 conv 110,110 -> 100
    r_v4 := cS_H0L1 + 3; chk(r_v4, "1100", "+ SI>V H/L");  -- :860 len=4 conv 1001,0011 -> 1100
    r_v4 := cS_0Z10 + (-1); chk(r_v4, "XXXX", "+ SI>V meta-left");  -- :860 len=4 conv XXXX,1111 -> XXXX
    r_s4 := 3 + cS_0011; chk(std_logic_vector(r_s4), "0110", "+ IS aligned0");  -- :743 len=4 conv 0011,0011 -> 0110
    r_s4 := (-1) + cS_1111; chk(std_logic_vector(r_s4), "1110", "+ IS aligned1");  -- :743 len=4 conv 1111,1111 -> 1110
    r_s3 := 5 + cS_110; chk(std_logic_vector(r_s3), "011", "+ IS aligned2");  -- :743 len=3 conv 101,110 -> 011
    r_s4 := 3 + cS_1111; chk(std_logic_vector(r_s4), "0010", "+ IS shift0");  -- :743 len=4 conv 0011,1111 -> 0010
    r_s3 := (-1) + cS_110_a; chk(std_logic_vector(r_s3), "101", "+ IS shift1");  -- :743 len=3 conv 111,110 -> 101
    r_s5 := 5 + cS_00011; chk(std_logic_vector(r_s5), "01000", "+ IS shift2");  -- :743 len=5 conv 00101,00011 -> 01000
    r_s4 := 100 + cS_0011; chk(std_logic_vector(r_s4), "0111", "+ IS H/L");  -- :743 len=4 conv 0100,0011 -> 0111
    r_s4 := (-1) + cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "+ IS meta-right");  -- :743 len=4 conv 1111,XXXX -> XXXX
    r_v4 := 3 + cS_0011; chk(r_v4, "0110", "+ IS>V aligned0");  -- :871 len=4 conv 0011,0011 -> 0110
    r_v4 := (-1) + cS_1111; chk(r_v4, "1110", "+ IS>V aligned1");  -- :871 len=4 conv 1111,1111 -> 1110
    r_v3 := 5 + cS_110; chk(r_v3, "011", "+ IS>V aligned2");  -- :871 len=3 conv 101,110 -> 011
    r_v4 := 3 + cS_1111; chk(r_v4, "0010", "+ IS>V shift0");  -- :871 len=4 conv 0011,1111 -> 0010
    r_v3 := (-1) + cS_110_a; chk(r_v3, "101", "+ IS>V shift1");  -- :871 len=3 conv 111,110 -> 101
    r_v5 := 5 + cS_00011; chk(r_v5, "01000", "+ IS>V shift2");  -- :871 len=5 conv 00101,00011 -> 01000
    r_v4 := 100 + cS_0011; chk(r_v4, "0111", "+ IS>V H/L");  -- :871 len=4 conv 0100,0011 -> 0111
    r_v4 := (-1) + cS_0Z10; chk(r_v4, "XXXX", "+ IS>V meta-right");  -- :871 len=4 conv 1111,XXXX -> XXXX
    r_u4 := cU_0011_a + '1'; chk(std_logic_vector(r_u4), "0100", "+ UB aligned0");  -- :753 len=4 conv 0011,0001 -> 0100
    r_u4 := cU_1111 + '0'; chk(std_logic_vector(r_u4), "1111", "+ UB aligned1");  -- :753 len=4 conv 1111,0000 -> 1111
    r_u3 := cU_101 + 'H'; chk(std_logic_vector(r_u3), "110", "+ UB aligned2");  -- :753 len=3 conv 101,001 -> 110
    r_u4 := cU_0011 + '0'; chk(std_logic_vector(r_u4), "0011", "+ UB shift0");  -- :753 len=4 conv 0011,0000 -> 0011
    r_u4 := cU_1111 + 'H'; chk(std_logic_vector(r_u4), "0000", "+ UB shift1");  -- :753 len=4 conv 1111,0001 -> 0000
    r_u3 := cU_101_a + 'L'; chk(std_logic_vector(r_u3), "101", "+ UB shift2");  -- :753 len=3 conv 101,000 -> 101
    r_u4 := cU_H0L1 + '1'; chk(std_logic_vector(r_u4), "1010", "+ UB H/L");  -- :753 len=4 conv 1001,0001 -> 1010
    r_u4 := cU_01X0 + '0'; chk(std_logic_vector(r_u4), "XXXX", "+ UB meta-left");  -- :753 len=4 conv XXXX,0000 -> XXXX
    r_u4 := cU_1111 + 'W'; chk(std_logic_vector(r_u4), "XXXX", "+ UB meta-right");  -- :753 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cU_0011_a + '1'; chk(r_v4, "0100", "+ UB>V aligned0");  -- :882 len=4 conv 0011,0001 -> 0100
    r_v4 := cU_1111 + '0'; chk(r_v4, "1111", "+ UB>V aligned1");  -- :882 len=4 conv 1111,0000 -> 1111
    r_v3 := cU_101 + 'H'; chk(r_v3, "110", "+ UB>V aligned2");  -- :882 len=3 conv 101,001 -> 110
    r_v4 := cU_0011 + '0'; chk(r_v4, "0011", "+ UB>V shift0");  -- :882 len=4 conv 0011,0000 -> 0011
    r_v4 := cU_1111 + 'H'; chk(r_v4, "0000", "+ UB>V shift1");  -- :882 len=4 conv 1111,0001 -> 0000
    r_v3 := cU_101_a + 'L'; chk(r_v3, "101", "+ UB>V shift2");  -- :882 len=3 conv 101,000 -> 101
    r_v4 := cU_H0L1 + '1'; chk(r_v4, "1010", "+ UB>V H/L");  -- :882 len=4 conv 1001,0001 -> 1010
    r_v4 := cU_01X0 + '0'; chk(r_v4, "XXXX", "+ UB>V meta-left");  -- :882 len=4 conv XXXX,0000 -> XXXX
    r_v4 := cU_1111 + 'W'; chk(r_v4, "XXXX", "+ UB>V meta-right");  -- :882 len=4 conv 1111,XXXX -> XXXX
    r_u4 := '1' + cU_0011; chk(std_logic_vector(r_u4), "0100", "+ BU aligned0");  -- :763 len=4 conv 0001,0011 -> 0100
    r_u4 := '0' + cU_1111; chk(std_logic_vector(r_u4), "1111", "+ BU aligned1");  -- :763 len=4 conv 0000,1111 -> 1111
    r_u3 := 'H' + cU_101; chk(std_logic_vector(r_u3), "110", "+ BU aligned2");  -- :763 len=3 conv 001,101 -> 110
    r_u4 := '1' + cU_1111; chk(std_logic_vector(r_u4), "0000", "+ BU shift0");  -- :763 len=4 conv 0001,1111 -> 0000
    r_u3 := '0' + cU_101_a; chk(std_logic_vector(r_u3), "101", "+ BU shift1");  -- :763 len=3 conv 000,101 -> 101
    r_u5 := 'H' + cU_01111; chk(std_logic_vector(r_u5), "10000", "+ BU shift2");  -- :763 len=5 conv 00001,01111 -> 10000
    r_u4 := 'H' + cU_0011; chk(std_logic_vector(r_u4), "0100", "+ BU H/L");  -- :763 len=4 conv 0001,0011 -> 0100
    r_u4 := 'U' + cU_1111; chk(std_logic_vector(r_u4), "XXXX", "+ BU meta-left");  -- :763 len=4 conv XXXX,1111 -> XXXX
    r_u4 := '0' + cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "+ BU meta-right");  -- :763 len=4 conv 0000,XXXX -> XXXX
    r_v4 := '1' + cU_0011; chk(r_v4, "0100", "+ BU>V aligned0");  -- :893 len=4 conv 0001,0011 -> 0100
    r_v4 := '0' + cU_1111; chk(r_v4, "1111", "+ BU>V aligned1");  -- :893 len=4 conv 0000,1111 -> 1111
    r_v3 := 'H' + cU_101; chk(r_v3, "110", "+ BU>V aligned2");  -- :893 len=3 conv 001,101 -> 110
    r_v4 := '1' + cU_1111; chk(r_v4, "0000", "+ BU>V shift0");  -- :893 len=4 conv 0001,1111 -> 0000
    r_v3 := '0' + cU_101_a; chk(r_v3, "101", "+ BU>V shift1");  -- :893 len=3 conv 000,101 -> 101
    r_v5 := 'H' + cU_01111; chk(r_v5, "10000", "+ BU>V shift2");  -- :893 len=5 conv 00001,01111 -> 10000
    r_v4 := 'H' + cU_0011; chk(r_v4, "0100", "+ BU>V H/L");  -- :893 len=4 conv 0001,0011 -> 0100
    r_v4 := 'U' + cU_1111; chk(r_v4, "XXXX", "+ BU>V meta-left");  -- :893 len=4 conv XXXX,1111 -> XXXX
    r_v4 := '0' + cU_01X0; chk(r_v4, "XXXX", "+ BU>V meta-right");  -- :893 len=4 conv 0000,XXXX -> XXXX
    r_s4 := cS_0011_a + '1'; chk(std_logic_vector(r_s4), "0100", "+ SB aligned0");  -- :773 len=4 conv 0011,0001 -> 0100
    r_s4 := cS_1111 + '0'; chk(std_logic_vector(r_s4), "1111", "+ SB aligned1");  -- :773 len=4 conv 1111,0000 -> 1111
    r_s3 := cS_110 + 'H'; chk(std_logic_vector(r_s3), "111", "+ SB aligned2");  -- :773 len=3 conv 110,001 -> 111
    r_s4 := cS_0011 + '0'; chk(std_logic_vector(r_s4), "0011", "+ SB shift0");  -- :773 len=4 conv 0011,0000 -> 0011
    r_s4 := cS_1111 + 'H'; chk(std_logic_vector(r_s4), "0000", "+ SB shift1");  -- :773 len=4 conv 1111,0001 -> 0000
    r_s3 := cS_110_a + 'L'; chk(std_logic_vector(r_s3), "110", "+ SB shift2");  -- :773 len=3 conv 110,000 -> 110
    r_s4 := cS_H0L1 + '1'; chk(std_logic_vector(r_s4), "1010", "+ SB H/L");  -- :773 len=4 conv 1001,0001 -> 1010
    r_s4 := cS_0Z10 + '0'; chk(std_logic_vector(r_s4), "XXXX", "+ SB meta-left");  -- :773 len=4 conv XXXX,0000 -> XXXX
    r_s4 := cS_1111 + 'X'; chk(std_logic_vector(r_s4), "XXXX", "+ SB meta-right");  -- :773 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cS_0011_a + '1'; chk(r_v4, "0100", "+ SB>V aligned0");  -- :904 len=4 conv 0011,0001 -> 0100
    r_v4 := cS_1111 + '0'; chk(r_v4, "1111", "+ SB>V aligned1");  -- :904 len=4 conv 1111,0000 -> 1111
    r_v3 := cS_110 + 'H'; chk(r_v3, "111", "+ SB>V aligned2");  -- :904 len=3 conv 110,001 -> 111
    r_v4 := cS_0011 + '0'; chk(r_v4, "0011", "+ SB>V shift0");  -- :904 len=4 conv 0011,0000 -> 0011
    r_v4 := cS_1111 + 'H'; chk(r_v4, "0000", "+ SB>V shift1");  -- :904 len=4 conv 1111,0001 -> 0000
    r_v3 := cS_110_a + 'L'; chk(r_v3, "110", "+ SB>V shift2");  -- :904 len=3 conv 110,000 -> 110
    r_v4 := cS_H0L1 + '1'; chk(r_v4, "1010", "+ SB>V H/L");  -- :904 len=4 conv 1001,0001 -> 1010
    r_v4 := cS_0Z10 + '0'; chk(r_v4, "XXXX", "+ SB>V meta-left");  -- :904 len=4 conv XXXX,0000 -> XXXX
    r_v4 := cS_1111 + 'X'; chk(r_v4, "XXXX", "+ SB>V meta-right");  -- :904 len=4 conv 1111,XXXX -> XXXX
    r_s4 := '1' + cS_0011; chk(std_logic_vector(r_s4), "0100", "+ BS aligned0");  -- :783 len=4 conv 0001,0011 -> 0100
    r_s4 := '0' + cS_1111; chk(std_logic_vector(r_s4), "1111", "+ BS aligned1");  -- :783 len=4 conv 0000,1111 -> 1111
    r_s3 := 'H' + cS_110; chk(std_logic_vector(r_s3), "111", "+ BS aligned2");  -- :783 len=3 conv 001,110 -> 111
    r_s4 := '1' + cS_1111; chk(std_logic_vector(r_s4), "0000", "+ BS shift0");  -- :783 len=4 conv 0001,1111 -> 0000
    r_s3 := '0' + cS_110_a; chk(std_logic_vector(r_s3), "110", "+ BS shift1");  -- :783 len=3 conv 000,110 -> 110
    r_s5 := 'H' + cS_00011; chk(std_logic_vector(r_s5), "00100", "+ BS shift2");  -- :783 len=5 conv 00001,00011 -> 00100
    r_s4 := 'H' + cS_0011; chk(std_logic_vector(r_s4), "0100", "+ BS H/L");  -- :783 len=4 conv 0001,0011 -> 0100
    r_s4 := '-' + cS_1111; chk(std_logic_vector(r_s4), "XXXX", "+ BS meta-left");  -- :783 len=4 conv XXXX,1111 -> XXXX
    r_s4 := '0' + cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "+ BS meta-right");  -- :783 len=4 conv 0000,XXXX -> XXXX
    r_v4 := '1' + cS_0011; chk(r_v4, "0100", "+ BS>V aligned0");  -- :915 len=4 conv 0001,0011 -> 0100
    r_v4 := '0' + cS_1111; chk(r_v4, "1111", "+ BS>V aligned1");  -- :915 len=4 conv 0000,1111 -> 1111
    r_v3 := 'H' + cS_110; chk(r_v3, "111", "+ BS>V aligned2");  -- :915 len=3 conv 001,110 -> 111
    r_v4 := '1' + cS_1111; chk(r_v4, "0000", "+ BS>V shift0");  -- :915 len=4 conv 0001,1111 -> 0000
    r_v3 := '0' + cS_110_a; chk(r_v3, "110", "+ BS>V shift1");  -- :915 len=3 conv 000,110 -> 110
    r_v5 := 'H' + cS_00011; chk(r_v5, "00100", "+ BS>V shift2");  -- :915 len=5 conv 00001,00011 -> 00100
    r_v4 := 'H' + cS_0011; chk(r_v4, "0100", "+ BS>V H/L");  -- :915 len=4 conv 0001,0011 -> 0100
    r_v4 := '-' + cS_1111; chk(r_v4, "XXXX", "+ BS>V meta-left");  -- :915 len=4 conv XXXX,1111 -> XXXX
    r_v4 := '0' + cS_0Z10; chk(r_v4, "XXXX", "+ BS>V meta-right");  -- :915 len=4 conv 0000,XXXX -> XXXX
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_arith_10 ====
-- Synopsys STD_LOGIC_ARITH comparison operators (third_party/synopsys-ieee/std_logic_arith.vhdl, the body is the definition): 
-- all six operators with one UNSIGNED and one SIGNED operand: the UNSIGNED operand converts with CONV_SIGNED (zero extension) to max(Ll+1,Rl) / max(Ll,Rl+1) elements, then the signed compare.
-- CHANGED RESULT expected: the projected package rejects the relational operators (FSIM-ELAB-066).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_10 is end entity;

architecture t of e2_audit_synopsys_arith_10 is
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_01111 : unsigned(4 downto 0) := "01111";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_101 : unsigned(2 downto 0) := "101";
  constant cU_101_a : unsigned(0 to 2) := "101";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
  begin
    chkb(cU_0011_a < cS_0011, false, "< US aligned0");  -- :1397 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cU_1111 < cS_1111, false, "< US aligned1");  -- :1397 is_less of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> false
    chkb(cU_101 < cS_110, false, "< US aligned2");  -- :1397 is_less of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> false
    chkb(cU_0011 < cS_1111, false, "< US shift0");  -- :1397 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 < cS_110_a, false, "< US shift1");  -- :1397 is_less of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> false
    chkb(cU_101_a < cS_00011, false, "< US shift2");  -- :1397 is_less of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> false
    chkb(cU_H0L1 < cS_0011, false, "< US H/L");  -- :1397 is_less of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> false
    chkb(cU_01X0 < cS_1111, false, "< US meta-left");  -- :1397 is_less of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 < cS_0Z10, false, "< US meta-right");  -- :1397 is_less of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a < cU_0011, false, "< SU aligned0");  -- :1407 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cS_1111 < cU_1111, true, "< SU aligned1");  -- :1407 is_less of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> true
    chkb(cS_110 < cU_101, true, "< SU aligned2");  -- :1407 is_less of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> true
    chkb(cS_0011 < cU_1111, true, "< SU shift0");  -- :1407 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> true
    chkb(cS_1111 < cU_101_a, true, "< SU shift1");  -- :1407 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(cS_110_a < cU_01111, true, "< SU shift2");  -- :1407 is_less of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> true
    chkb(cS_H0L1 < cU_0011, true, "< SU H/L");  -- :1407 is_less of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> true
    chkb(cS_0Z10 < cU_1111, false, "< SU meta-left");  -- :1407 is_less of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 < cU_01X0, true, "< SU meta-right");  -- :1407 is_less of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> true
    chkb(cU_0011_a <= cS_0011, true, "<= US aligned0");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cU_1111 <= cS_1111, false, "<= US aligned1");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> false
    chkb(cU_101 <= cS_110, false, "<= US aligned2");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> false
    chkb(cU_0011 <= cS_1111, false, "<= US shift0");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 <= cS_110_a, false, "<= US shift1");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> false
    chkb(cU_101_a <= cS_00011, false, "<= US shift2");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> false
    chkb(cU_H0L1 <= cS_0011, false, "<= US H/L");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> false
    chkb(cU_01X0 <= cS_1111, false, "<= US meta-left");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 <= cS_0Z10, false, "<= US meta-right");  -- :1479 is_less_or_equal of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a <= cU_0011, true, "<= SU aligned0");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cS_1111 <= cU_1111, true, "<= SU aligned1");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> true
    chkb(cS_110 <= cU_101, true, "<= SU aligned2");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> true
    chkb(cS_0011 <= cU_1111, true, "<= SU shift0");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> true
    chkb(cS_1111 <= cU_101_a, true, "<= SU shift1");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(cS_110_a <= cU_01111, true, "<= SU shift2");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> true
    chkb(cS_H0L1 <= cU_0011, true, "<= SU H/L");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> true
    chkb(cS_0Z10 <= cU_1111, false, "<= SU meta-left");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 <= cU_01X0, true, "<= SU meta-right");  -- :1489 is_less_or_equal of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> true
    chkb(cU_0011_a > cS_0011, false, "> US aligned0");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cU_1111 > cS_1111, true, "> US aligned1");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> true
    chkb(cU_101 > cS_110, true, "> US aligned2");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> true
    chkb(cU_0011 > cS_1111, true, "> US shift0");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 > cS_110_a, true, "> US shift1");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> true
    chkb(cU_101_a > cS_00011, true, "> US shift2");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> true
    chkb(cU_H0L1 > cS_0011, true, "> US H/L");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> true
    chkb(cU_01X0 > cS_1111, true, "> US meta-left");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 > cS_0Z10, false, "> US meta-right");  -- :1561 is_less(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a > cU_0011, false, "> SU aligned0");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cS_1111 > cU_1111, false, "> SU aligned1");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> false
    chkb(cS_110 > cU_101, false, "> SU aligned2");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> false
    chkb(cS_0011 > cU_1111, false, "> SU shift0");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 > cU_101_a, false, "> SU shift1");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(cS_110_a > cU_01111, false, "> SU shift2");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> false
    chkb(cS_H0L1 > cU_0011, false, "> SU H/L");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> false
    chkb(cS_0Z10 > cU_1111, false, "> SU meta-left");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 > cU_01X0, false, "> SU meta-right");  -- :1571 is_less(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cU_0011_a >= cS_0011, true, ">= US aligned0");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cU_1111 >= cS_1111, true, ">= US aligned1");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> true
    chkb(cU_101 >= cS_110, true, ">= US aligned2");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> true
    chkb(cU_0011 >= cS_1111, true, ">= US shift0");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 >= cS_110_a, true, ">= US shift1");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> true
    chkb(cU_101_a >= cS_00011, true, ">= US shift2");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> true
    chkb(cU_H0L1 >= cS_0011, true, ">= US H/L");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> true
    chkb(cU_01X0 >= cS_1111, true, ">= US meta-left");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 >= cS_0Z10, false, ">= US meta-right");  -- :1643 is_less_or_equal(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a >= cU_0011, true, ">= SU aligned0");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cS_1111 >= cU_1111, false, ">= SU aligned1");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> false
    chkb(cS_110 >= cU_101, false, ">= SU aligned2");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> false
    chkb(cS_0011 >= cU_1111, false, ">= SU shift0");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 >= cU_101_a, false, ">= SU shift1");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(cS_110_a >= cU_01111, false, ">= SU shift2");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> false
    chkb(cS_H0L1 >= cU_0011, false, ">= SU H/L");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> false
    chkb(cS_0Z10 >= cU_1111, false, ">= SU meta-left");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 >= cU_01X0, false, ">= SU meta-right");  -- :1653 is_less_or_equal(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cU_0011_a = cS_0011, true, "= US aligned0");  -- :1750 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cU_1111 = cS_1111, false, "= US aligned1");  -- :1750 bitwise_eql of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> false
    chkb(cU_101 = cS_110, false, "= US aligned2");  -- :1750 bitwise_eql of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> false
    chkb(cU_0011 = cS_1111, false, "= US shift0");  -- :1750 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 = cS_110_a, false, "= US shift1");  -- :1750 bitwise_eql of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> false
    chkb(cU_101_a = cS_00011, false, "= US shift2");  -- :1750 bitwise_eql of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> false
    chkb(cU_H0L1 = cS_0011, false, "= US H/L");  -- :1750 bitwise_eql of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> false
    chkb(cU_01X0 = cS_1111, false, "= US meta-left");  -- :1750 bitwise_eql of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 = cS_0Z10, false, "= US meta-right");  -- :1750 bitwise_eql of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a = cU_0011, true, "= SU aligned0");  -- :1759 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cS_1111 = cU_1111, false, "= SU aligned1");  -- :1759 bitwise_eql of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> false
    chkb(cS_110 = cU_101, false, "= SU aligned2");  -- :1759 bitwise_eql of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> false
    chkb(cS_0011 = cU_1111, false, "= SU shift0");  -- :1759 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 = cU_101_a, false, "= SU shift1");  -- :1759 bitwise_eql of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(cS_110_a = cU_01111, false, "= SU shift2");  -- :1759 bitwise_eql of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> false
    chkb(cS_H0L1 = cU_0011, false, "= SU H/L");  -- :1759 bitwise_eql of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> false
    chkb(cS_0Z10 = cU_1111, false, "= SU meta-left");  -- :1759 bitwise_eql of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> false
    chkb(cS_1111 = cU_01X0, false, "= SU meta-right");  -- :1759 bitwise_eql of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cU_0011_a /= cS_0011, false, "/= US aligned0");  -- :1824 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cU_1111 /= cS_1111, true, "/= US aligned1");  -- :1824 bitwise_neq of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> true
    chkb(cU_101 /= cS_110, true, "/= US aligned2");  -- :1824 bitwise_neq of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=1110 -> true
    chkb(cU_0011 /= cS_1111, true, "/= US shift0");  -- :1824 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 /= cS_110_a, true, "/= US shift1");  -- :1824 bitwise_neq of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11110 -> true
    chkb(cU_101_a /= cS_00011, true, "/= US shift2");  -- :1824 bitwise_neq of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> true
    chkb(cU_H0L1 /= cS_0011, true, "/= US H/L");  -- :1824 bitwise_neq of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> true
    chkb(cU_01X0 /= cS_1111, true, "/= US meta-left");  -- :1824 bitwise_neq of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 /= cS_0Z10, true, "/= US meta-right");  -- :1824 bitwise_neq of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=XXXXX -> true
    chkb(cS_0011_a /= cU_0011, false, "/= SU aligned0");  -- :1833 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cS_1111 /= cU_1111, true, "/= SU aligned1");  -- :1833 bitwise_neq of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> true
    chkb(cS_110 /= cU_101, true, "/= SU aligned2");  -- :1833 bitwise_neq of CONV_SIGNED(L)=1110 CONV_SIGNED(R)=0101 -> true
    chkb(cS_0011 /= cU_1111, true, "/= SU shift0");  -- :1833 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> true
    chkb(cS_1111 /= cU_101_a, true, "/= SU shift1");  -- :1833 bitwise_neq of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(cS_110_a /= cU_01111, true, "/= SU shift2");  -- :1833 bitwise_neq of CONV_SIGNED(L)=111110 CONV_SIGNED(R)=001111 -> true
    chkb(cS_H0L1 /= cU_0011, true, "/= SU H/L");  -- :1833 bitwise_neq of CONV_SIGNED(L)=11001 CONV_SIGNED(R)=00011 -> true
    chkb(cS_0Z10 /= cU_1111, true, "/= SU meta-left");  -- :1833 bitwise_neq of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=01111 -> true
    chkb(cS_1111 /= cU_01X0, true, "/= SU meta-right");  -- :1833 bitwise_neq of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> true
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_arith_11 ====
-- Synopsys STD_LOGIC_ARITH SHL and SHR (third_party/synopsys-ieee/std_logic_arith.vhdl :1879-1999): the COUNT is read with MAKE_BINARY (H=1, L=0); a metavalue anywhere in COUNT gives all X (:1886-1892);
-- bits shift by 2**i for every set COUNT bit i, vacated elements are 0 (SHR of SIGNED: the original sign element, taken raw, :1985-1990); the elements of ARG itself are moved unchanged (a metavalue in ARG is not an error).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_11 is end entity;

architecture t of e2_audit_synopsys_arith_11 is
  constant cS_0 : signed(0 downto 0) := "0";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_01X0Z : signed(4 downto 0) := "01X0Z";
  constant cS_1 : signed(0 downto 0) := "1";
  constant cS_10010110 : signed(7 downto 0) := "10010110";
  constant cS_1X01 : signed(3 downto 0) := "1X01";
  constant cS_H011 : signed(3 downto 0) := "H011";
  constant cS_L100 : signed(3 downto 0) := "L100";
  constant cU_0 : unsigned(0 downto 0) := "0";
  constant cU_000 : unsigned(2 downto 0) := "000";
  constant cU_001 : unsigned(2 downto 0) := "001";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_00H : unsigned(2 downto 0) := "00H";
  constant cU_010 : unsigned(2 downto 0) := "010";
  constant cU_011 : unsigned(2 downto 0) := "011";
  constant cU_01X0Z : unsigned(4 downto 0) := "01X0Z";
  constant cU_0L1 : unsigned(2 downto 0) := "0L1";
  constant cU_0X1 : unsigned(2 downto 0) := "0X1";
  constant cU_1 : unsigned(0 downto 0) := "1";
  constant cU_10000 : unsigned(4 downto 0) := "10000";
  constant cU_10010110 : unsigned(7 downto 0) := "10010110";
  constant cU_11 : unsigned(1 downto 0) := "11";
  constant cU_111 : unsigned(2 downto 0) := "111";
  constant cU_1X01 : unsigned(3 downto 0) := "1X01";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant cU_U : unsigned(0 downto 0) := "U";
  constant cU_Z00 : unsigned(2 downto 0) := "Z00";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
    variable r_s1 : signed(0 downto 0);
    variable r_s4 : signed(3 downto 0);
    variable r_s5 : signed(4 downto 0);
    variable r_s8 : signed(7 downto 0);
    variable r_u1 : unsigned(0 downto 0);
    variable r_u2 : unsigned(1 downto 0);
    variable r_u4 : unsigned(3 downto 0);
    variable r_u5 : unsigned(4 downto 0);
    variable r_u8 : unsigned(7 downto 0);
  begin
    r_u8 := shl(cU_10010110, cU_000); chk(std_logic_vector(r_u8), "10010110", "shl U 10010110/000");  -- :1879 control=MAKE_BINARY(COUNT)=000  -> 10010110
    r_u8 := shl(cU_10010110, cU_001); chk(std_logic_vector(r_u8), "00101100", "shl U 10010110/001");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> 00101100
    r_u8 := shl(cU_10010110, cU_010); chk(std_logic_vector(r_u8), "01011000", "shl U 10010110/010");  -- :1879 control=MAKE_BINARY(COUNT)=010  -> 01011000
    r_u4 := shl(cU_0011_a, cU_011); chk(std_logic_vector(r_u4), "1000", "shl U 0011/011");  -- :1879 control=MAKE_BINARY(COUNT)=011  -> 1000
    r_u4 := shl(cU_0011, cU_111); chk(std_logic_vector(r_u4), "0000", "shl U 0011/111");  -- :1879 control=MAKE_BINARY(COUNT)=111  -> 0000
    r_u4 := shl(cU_0011, cU_1); chk(std_logic_vector(r_u4), "0110", "shl U 0011/1");  -- :1879 control=MAKE_BINARY(COUNT)=1  -> 0110
    r_u4 := shl(cU_1X01, cU_00H); chk(std_logic_vector(r_u4), "X010", "shl U 1X01/00H");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> X010
    r_u4 := shl(cU_1X01, cU_0X1); chk(std_logic_vector(r_u4), "XXXX", "shl U 1X01/0X1");  -- :1879 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_u4 := shl(cU_1X01, cU_Z00); chk(std_logic_vector(r_u4), "XXXX", "shl U 1X01/Z00");  -- :1879 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_u4 := shl(cU_H0L1, cU_U); chk(std_logic_vector(r_u4), "XXXX", "shl U H0L1/U");  -- :1879 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXX
    r_u4 := shl(cU_H0L1, cU_0L1); chk(std_logic_vector(r_u4), "0L10", "shl U H0L1/0L1");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> 0L10
    r_u4 := shl(cU_H0L1, cU_10000); chk(std_logic_vector(r_u4), "0000", "shl U H0L1/10000");  -- :1879 control=MAKE_BINARY(COUNT)=10000  -> 0000
    r_u2 := shl(cU_11, cU_000); chk(std_logic_vector(r_u2), "11", "shl U 11/000");  -- :1879 control=MAKE_BINARY(COUNT)=000  -> 11
    r_u2 := shl(cU_11, cU_001); chk(std_logic_vector(r_u2), "10", "shl U 11/001");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> 10
    r_u2 := shl(cU_11, cU_010); chk(std_logic_vector(r_u2), "00", "shl U 11/010");  -- :1879 control=MAKE_BINARY(COUNT)=010  -> 00
    r_u1 := shl(cU_1, cU_011); chk(std_logic_vector(r_u1), "0", "shl U 1/011");  -- :1879 control=MAKE_BINARY(COUNT)=011  -> 0
    r_u1 := shl(cU_1, cU_111); chk(std_logic_vector(r_u1), "0", "shl U 1/111");  -- :1879 control=MAKE_BINARY(COUNT)=111  -> 0
    r_u1 := shl(cU_1, cU_1); chk(std_logic_vector(r_u1), "0", "shl U 1/1");  -- :1879 control=MAKE_BINARY(COUNT)=1  -> 0
    r_u1 := shl(cU_0, cU_00H); chk(std_logic_vector(r_u1), "0", "shl U 0/00H");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> 0
    r_u1 := shl(cU_0, cU_0X1); chk(std_logic_vector(r_u1), "X", "shl U 0/0X1");  -- :1879 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_u1 := shl(cU_0, cU_Z00); chk(std_logic_vector(r_u1), "X", "shl U 0/Z00");  -- :1879 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_u5 := shl(cU_01X0Z, cU_U); chk(std_logic_vector(r_u5), "XXXXX", "shl U 01X0Z/U");  -- :1879 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXXX
    r_u5 := shl(cU_01X0Z, cU_0L1); chk(std_logic_vector(r_u5), "1X0Z0", "shl U 01X0Z/0L1");  -- :1879 control=MAKE_BINARY(COUNT)=001  -> 1X0Z0
    r_u5 := shl(cU_01X0Z, cU_10000); chk(std_logic_vector(r_u5), "00000", "shl U 01X0Z/10000");  -- :1879 control=MAKE_BINARY(COUNT)=10000  -> 00000
    r_u8 := shr(cU_10010110, cU_000); chk(std_logic_vector(r_u8), "10010110", "shr U 10010110/000");  -- :1938 control=MAKE_BINARY(COUNT)=000  -> 10010110
    r_u8 := shr(cU_10010110, cU_001); chk(std_logic_vector(r_u8), "01001011", "shr U 10010110/001");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 01001011
    r_u8 := shr(cU_10010110, cU_010); chk(std_logic_vector(r_u8), "00100101", "shr U 10010110/010");  -- :1938 control=MAKE_BINARY(COUNT)=010  -> 00100101
    r_u4 := shr(cU_0011_a, cU_011); chk(std_logic_vector(r_u4), "0000", "shr U 0011/011");  -- :1938 control=MAKE_BINARY(COUNT)=011  -> 0000
    r_u4 := shr(cU_0011, cU_111); chk(std_logic_vector(r_u4), "0000", "shr U 0011/111");  -- :1938 control=MAKE_BINARY(COUNT)=111  -> 0000
    r_u4 := shr(cU_0011, cU_1); chk(std_logic_vector(r_u4), "0001", "shr U 0011/1");  -- :1938 control=MAKE_BINARY(COUNT)=1  -> 0001
    r_u4 := shr(cU_1X01, cU_00H); chk(std_logic_vector(r_u4), "01X0", "shr U 1X01/00H");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 01X0
    r_u4 := shr(cU_1X01, cU_0X1); chk(std_logic_vector(r_u4), "XXXX", "shr U 1X01/0X1");  -- :1938 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_u4 := shr(cU_1X01, cU_Z00); chk(std_logic_vector(r_u4), "XXXX", "shr U 1X01/Z00");  -- :1938 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_u4 := shr(cU_H0L1, cU_U); chk(std_logic_vector(r_u4), "XXXX", "shr U H0L1/U");  -- :1938 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXX
    r_u4 := shr(cU_H0L1, cU_0L1); chk(std_logic_vector(r_u4), "0H0L", "shr U H0L1/0L1");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 0H0L
    r_u4 := shr(cU_H0L1, cU_10000); chk(std_logic_vector(r_u4), "0000", "shr U H0L1/10000");  -- :1938 control=MAKE_BINARY(COUNT)=10000  -> 0000
    r_u2 := shr(cU_11, cU_000); chk(std_logic_vector(r_u2), "11", "shr U 11/000");  -- :1938 control=MAKE_BINARY(COUNT)=000  -> 11
    r_u2 := shr(cU_11, cU_001); chk(std_logic_vector(r_u2), "01", "shr U 11/001");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 01
    r_u2 := shr(cU_11, cU_010); chk(std_logic_vector(r_u2), "00", "shr U 11/010");  -- :1938 control=MAKE_BINARY(COUNT)=010  -> 00
    r_u1 := shr(cU_1, cU_011); chk(std_logic_vector(r_u1), "0", "shr U 1/011");  -- :1938 control=MAKE_BINARY(COUNT)=011  -> 0
    r_u1 := shr(cU_1, cU_111); chk(std_logic_vector(r_u1), "0", "shr U 1/111");  -- :1938 control=MAKE_BINARY(COUNT)=111  -> 0
    r_u1 := shr(cU_1, cU_1); chk(std_logic_vector(r_u1), "0", "shr U 1/1");  -- :1938 control=MAKE_BINARY(COUNT)=1  -> 0
    r_u1 := shr(cU_0, cU_00H); chk(std_logic_vector(r_u1), "0", "shr U 0/00H");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 0
    r_u1 := shr(cU_0, cU_0X1); chk(std_logic_vector(r_u1), "X", "shr U 0/0X1");  -- :1938 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_u1 := shr(cU_0, cU_Z00); chk(std_logic_vector(r_u1), "X", "shr U 0/Z00");  -- :1938 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_u5 := shr(cU_01X0Z, cU_U); chk(std_logic_vector(r_u5), "XXXXX", "shr U 01X0Z/U");  -- :1938 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXXX
    r_u5 := shr(cU_01X0Z, cU_0L1); chk(std_logic_vector(r_u5), "001X0", "shr U 01X0Z/0L1");  -- :1938 control=MAKE_BINARY(COUNT)=001  -> 001X0
    r_u5 := shr(cU_01X0Z, cU_10000); chk(std_logic_vector(r_u5), "00000", "shr U 01X0Z/10000");  -- :1938 control=MAKE_BINARY(COUNT)=10000  -> 00000
    r_s8 := shl(cS_10010110, cU_001); chk(std_logic_vector(r_s8), "00101100", "shl S 10010110/001");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 00101100
    r_s8 := shl(cS_10010110, cU_010); chk(std_logic_vector(r_s8), "01011000", "shl S 10010110/010");  -- :1908 control=MAKE_BINARY(COUNT)=010  -> 01011000
    r_s8 := shl(cS_10010110, cU_011); chk(std_logic_vector(r_s8), "10110000", "shl S 10010110/011");  -- :1908 control=MAKE_BINARY(COUNT)=011  -> 10110000
    r_s4 := shl(cS_0011_a, cU_111); chk(std_logic_vector(r_s4), "0000", "shl S 0011/111");  -- :1908 control=MAKE_BINARY(COUNT)=111  -> 0000
    r_s4 := shl(cS_0011, cU_1); chk(std_logic_vector(r_s4), "0110", "shl S 0011/1");  -- :1908 control=MAKE_BINARY(COUNT)=1  -> 0110
    r_s4 := shl(cS_0011, cU_00H); chk(std_logic_vector(r_s4), "0110", "shl S 0011/00H");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 0110
    r_s4 := shl(cS_1X01, cU_0X1); chk(std_logic_vector(r_s4), "XXXX", "shl S 1X01/0X1");  -- :1908 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_s4 := shl(cS_1X01, cU_Z00); chk(std_logic_vector(r_s4), "XXXX", "shl S 1X01/Z00");  -- :1908 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_s4 := shl(cS_1X01, cU_U); chk(std_logic_vector(r_s4), "XXXX", "shl S 1X01/U");  -- :1908 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXX
    r_s4 := shl(cS_L100, cU_0L1); chk(std_logic_vector(r_s4), "1000", "shl S L100/0L1");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 1000
    r_s4 := shl(cS_L100, cU_10000); chk(std_logic_vector(r_s4), "0000", "shl S L100/10000");  -- :1908 control=MAKE_BINARY(COUNT)=10000  -> 0000
    r_s4 := shl(cS_L100, cU_000); chk(std_logic_vector(r_s4), "L100", "shl S L100/000");  -- :1908 control=MAKE_BINARY(COUNT)=000  -> L100
    r_s4 := shl(cS_H011, cU_001); chk(std_logic_vector(r_s4), "0110", "shl S H011/001");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 0110
    r_s4 := shl(cS_H011, cU_010); chk(std_logic_vector(r_s4), "1100", "shl S H011/010");  -- :1908 control=MAKE_BINARY(COUNT)=010  -> 1100
    r_s4 := shl(cS_H011, cU_011); chk(std_logic_vector(r_s4), "1000", "shl S H011/011");  -- :1908 control=MAKE_BINARY(COUNT)=011  -> 1000
    r_s1 := shl(cS_1, cU_111); chk(std_logic_vector(r_s1), "0", "shl S 1/111");  -- :1908 control=MAKE_BINARY(COUNT)=111  -> 0
    r_s1 := shl(cS_1, cU_1); chk(std_logic_vector(r_s1), "0", "shl S 1/1");  -- :1908 control=MAKE_BINARY(COUNT)=1  -> 0
    r_s1 := shl(cS_1, cU_00H); chk(std_logic_vector(r_s1), "0", "shl S 1/00H");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 0
    r_s1 := shl(cS_0, cU_0X1); chk(std_logic_vector(r_s1), "X", "shl S 0/0X1");  -- :1908 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_s1 := shl(cS_0, cU_Z00); chk(std_logic_vector(r_s1), "X", "shl S 0/Z00");  -- :1908 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_s1 := shl(cS_0, cU_U); chk(std_logic_vector(r_s1), "X", "shl S 0/U");  -- :1908 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> X
    r_s5 := shl(cS_01X0Z, cU_0L1); chk(std_logic_vector(r_s5), "1X0Z0", "shl S 01X0Z/0L1");  -- :1908 control=MAKE_BINARY(COUNT)=001  -> 1X0Z0
    r_s5 := shl(cS_01X0Z, cU_10000); chk(std_logic_vector(r_s5), "00000", "shl S 01X0Z/10000");  -- :1908 control=MAKE_BINARY(COUNT)=10000  -> 00000
    r_s5 := shl(cS_01X0Z, cU_000); chk(std_logic_vector(r_s5), "01X0Z", "shl S 01X0Z/000");  -- :1908 control=MAKE_BINARY(COUNT)=000  -> 01X0Z
    r_s8 := shr(cS_10010110, cU_001); chk(std_logic_vector(r_s8), "11001011", "shr S 10010110/001");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> 11001011
    r_s8 := shr(cS_10010110, cU_010); chk(std_logic_vector(r_s8), "11100101", "shr S 10010110/010");  -- :1967 control=MAKE_BINARY(COUNT)=010  -> 11100101
    r_s8 := shr(cS_10010110, cU_011); chk(std_logic_vector(r_s8), "11110010", "shr S 10010110/011");  -- :1967 control=MAKE_BINARY(COUNT)=011  -> 11110010
    r_s4 := shr(cS_0011_a, cU_111); chk(std_logic_vector(r_s4), "0000", "shr S 0011/111");  -- :1967 control=MAKE_BINARY(COUNT)=111  -> 0000
    r_s4 := shr(cS_0011, cU_1); chk(std_logic_vector(r_s4), "0001", "shr S 0011/1");  -- :1967 control=MAKE_BINARY(COUNT)=1  -> 0001
    r_s4 := shr(cS_0011, cU_00H); chk(std_logic_vector(r_s4), "0001", "shr S 0011/00H");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> 0001
    r_s4 := shr(cS_1X01, cU_0X1); chk(std_logic_vector(r_s4), "XXXX", "shr S 1X01/0X1");  -- :1967 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_s4 := shr(cS_1X01, cU_Z00); chk(std_logic_vector(r_s4), "XXXX", "shr S 1X01/Z00");  -- :1967 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> XXXX
    r_s4 := shr(cS_1X01, cU_U); chk(std_logic_vector(r_s4), "XXXX", "shr S 1X01/U");  -- :1967 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> XXXX
    r_s4 := shr(cS_L100, cU_0L1); chk(std_logic_vector(r_s4), "LL10", "shr S L100/0L1");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> LL10
    r_s4 := shr(cS_L100, cU_10000); chk(std_logic_vector(r_s4), "LLLL", "shr S L100/10000");  -- :1967 control=MAKE_BINARY(COUNT)=10000  -> LLLL
    r_s4 := shr(cS_L100, cU_000); chk(std_logic_vector(r_s4), "L100", "shr S L100/000");  -- :1967 control=MAKE_BINARY(COUNT)=000  -> L100
    r_s4 := shr(cS_H011, cU_001); chk(std_logic_vector(r_s4), "HH01", "shr S H011/001");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> HH01
    r_s4 := shr(cS_H011, cU_010); chk(std_logic_vector(r_s4), "HHH0", "shr S H011/010");  -- :1967 control=MAKE_BINARY(COUNT)=010  -> HHH0
    r_s4 := shr(cS_H011, cU_011); chk(std_logic_vector(r_s4), "HHHH", "shr S H011/011");  -- :1967 control=MAKE_BINARY(COUNT)=011  -> HHHH
    r_s1 := shr(cS_1, cU_111); chk(std_logic_vector(r_s1), "1", "shr S 1/111");  -- :1967 control=MAKE_BINARY(COUNT)=111  -> 1
    r_s1 := shr(cS_1, cU_1); chk(std_logic_vector(r_s1), "1", "shr S 1/1");  -- :1967 control=MAKE_BINARY(COUNT)=1  -> 1
    r_s1 := shr(cS_1, cU_00H); chk(std_logic_vector(r_s1), "1", "shr S 1/00H");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> 1
    r_s1 := shr(cS_0, cU_0X1); chk(std_logic_vector(r_s1), "X", "shr S 0/0X1");  -- :1967 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_s1 := shr(cS_0, cU_Z00); chk(std_logic_vector(r_s1), "X", "shr S 0/Z00");  -- :1967 control=MAKE_BINARY(COUNT)=XXX (any metavalue: all X) -> X
    r_s1 := shr(cS_0, cU_U); chk(std_logic_vector(r_s1), "X", "shr S 0/U");  -- :1967 control=MAKE_BINARY(COUNT)=X (any metavalue: all X) -> X
    r_s5 := shr(cS_01X0Z, cU_0L1); chk(std_logic_vector(r_s5), "001X0", "shr S 01X0Z/0L1");  -- :1967 control=MAKE_BINARY(COUNT)=001  -> 001X0
    r_s5 := shr(cS_01X0Z, cU_10000); chk(std_logic_vector(r_s5), "00000", "shr S 01X0Z/10000");  -- :1967 control=MAKE_BINARY(COUNT)=10000  -> 00000
    r_s5 := shr(cS_01X0Z, cU_000); chk(std_logic_vector(r_s5), "01X0Z", "shr S 01X0Z/000");  -- :1967 control=MAKE_BINARY(COUNT)=000  -> 01X0Z
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_arith_12 ====
-- Synopsys STD_LOGIC_ARITH CONV_INTEGER, CONV_UNSIGNED, CONV_SIGNED, CONV_STD_LOGIC_VECTOR, EXT, SXT (third_party/synopsys-ieee/std_logic_arith.vhdl :2001-2391), cases beyond e2_synopsys_arith_conversions:
-- a metavalue element reads as 0 in CONV_INTEGER (:2007-2069, :2071), but the sign element of a SIGNED reads as 0 when it is a metavalue; every CONV_* of a vector with any metavalue is all X (:2118-2243, :2291-2330);
-- INTEGER arguments wrap to SIZE bits (:2093-2203, :2264-2289), also beyond 32 bits; SIZE 1 keeps the low element; scalar arguments land in element 0 (:2160,:2246,:2332).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_12 is end entity;

architecture t of e2_audit_synopsys_arith_12 is
  constant cS_0110 : signed(3 downto 0) := "0110";
  constant cS_1 : signed(0 downto 0) := "1";
  constant cS_1010 : signed(3 downto 0) := "1010";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_1X1 : signed(2 downto 0) := "1X1";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cS_L : signed(0 downto 0) := "L";
  constant cS_L1 : signed(1 downto 0) := "L1";
  constant cS_X01 : signed(2 downto 0) := "X01";
  constant cS_Z0 : signed(1 downto 0) := "Z0";
  constant cU_0110 : unsigned(3 downto 0) := "0110";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_1 : unsigned(0 downto 0) := "1";
  constant cU_10000000 : unsigned(7 downto 0) := "10000000";
  constant cU_1010 : unsigned(3 downto 0) := "1010";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_1X1 : unsigned(2 downto 0) := "1X1";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant cU_Z : unsigned(0 downto 0) := "Z";
  constant cV_01X0 : std_logic_vector(3 downto 0) := "01X0";
  constant cV_1010 : std_logic_vector(3 downto 0) := "1010";
  constant cV_H0L1 : std_logic_vector(3 downto 0) := "H0L1";
  constant cV_Z101 : std_logic_vector(3 downto 0) := "Z101";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
    variable r_s1 : signed(0 downto 0);
    variable r_s3 : signed(2 downto 0);
    variable r_s4 : signed(3 downto 0);
    variable r_s5 : signed(4 downto 0);
    variable r_s9 : signed(8 downto 0);
    variable r_s33 : signed(32 downto 0);
    variable r_s40 : signed(39 downto 0);
    variable r_u1 : unsigned(0 downto 0);
    variable r_u3 : unsigned(2 downto 0);
    variable r_u4 : unsigned(3 downto 0);
    variable r_u5 : unsigned(4 downto 0);
    variable r_u9 : unsigned(8 downto 0);
    variable r_u40 : unsigned(39 downto 0);
    variable r_v1 : std_logic_vector(0 downto 0);
    variable r_v3 : std_logic_vector(2 downto 0);
    variable r_v4 : std_logic_vector(3 downto 0);
    variable r_v5 : std_logic_vector(4 downto 0);
    variable r_v7 : std_logic_vector(6 downto 0);
    variable r_v9 : std_logic_vector(8 downto 0);
    variable r_v33 : std_logic_vector(32 downto 0);
    variable r_v40 : std_logic_vector(39 downto 0);
  begin
    chkb(conv_integer(cU_0110) = 6, true, "conv_integer U 0110");  -- :2007 value 6 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cU_1111) = 15, true, "conv_integer U 1111");  -- :2007 value 15 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cU_1X1) = 5, true, "conv_integer U 1X1");  -- :2007 value 5 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cU_H0L1) = 9, true, "conv_integer U H0L1");  -- :2007 value 9 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cU_Z) = 0, true, "conv_integer U Z");  -- :2007 value 0 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cU_10000000) = 128, true, "conv_integer U 10000000");  -- :2007 value 128 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_0110) = 6, true, "conv_integer S 0110");  -- :2034 value 6 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_1111) = -1, true, "conv_integer S 1111");  -- :2034 value -1 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_1X1) = -3, true, "conv_integer S 1X1");  -- :2034 value -3 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_X01) = 1, true, "conv_integer S X01");  -- :2034 value 1 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_H0L1) = -7, true, "conv_integer S H0L1");  -- :2034 value -7 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_1) = -1, true, "conv_integer S 1");  -- :2034 value -1 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer(cS_L) = 0, true, "conv_integer S L");  -- :2034 value 0 (X/Z/U/W/- elements add 0, warning)
    chkb(conv_integer('0') = 0, true, "conv_integer B 0");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('1') = 1, true, "conv_integer B 1");  -- :2071 tbl_BINARY -> 1 (X-class: 0 with warning)
    chkb(conv_integer('H') = 1, true, "conv_integer B H");  -- :2071 tbl_BINARY -> 1 (X-class: 0 with warning)
    chkb(conv_integer('L') = 0, true, "conv_integer B L");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('X') = 0, true, "conv_integer B X");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('Z') = 0, true, "conv_integer B Z");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('U') = 0, true, "conv_integer B U");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('W') = 0, true, "conv_integer B W");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer('-') = 0, true, "conv_integer B -");  -- :2071 tbl_BINARY -> 0 (X-class: 0 with warning)
    chkb(conv_integer(0) = 0, true, "conv_integer I 0");  -- :2001 returns ARG
    chkb(conv_integer((-7)) = -7, true, "conv_integer I -7");  -- :2001 returns ARG
    chkb(conv_integer(2147483647) = 2147483647, true, "conv_integer I 2147483647");  -- :2001 returns ARG
    r_u1 := conv_unsigned(cU_0110, 1); chk(std_logic_vector(r_u1), "0", "conv_unsigned U 0110 1");  -- :2118 MAKE_BINARY then zero-extend/truncate to 1 -> 0
    r_s1 := conv_signed(cU_0110, 1); chk(std_logic_vector(r_s1), "0", "conv_signed U 0110 1");  -- :2205 MAKE_BINARY then zero-extend/truncate to 1 -> 0
    r_v1 := conv_std_logic_vector(cU_0110, 1); chk(r_v1, "0", "conv_std_logic_vector U 0110 1");  -- :2291 MAKE_BINARY then zero-extend/truncate to 1 -> 0
    r_u1 := conv_unsigned(cU_H0L1, 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned U H0L1 1");  -- :2118 MAKE_BINARY then zero-extend/truncate to 1 -> 1
    r_s1 := conv_signed(cU_H0L1, 1); chk(std_logic_vector(r_s1), "1", "conv_signed U H0L1 1");  -- :2205 MAKE_BINARY then zero-extend/truncate to 1 -> 1
    r_v1 := conv_std_logic_vector(cU_H0L1, 1); chk(r_v1, "1", "conv_std_logic_vector U H0L1 1");  -- :2291 MAKE_BINARY then zero-extend/truncate to 1 -> 1
    r_u1 := conv_unsigned(cU_01X0, 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned U 01X0 1");  -- :2118 MAKE_BINARY then zero-extend/truncate to 1 -> X
    r_s1 := conv_signed(cU_01X0, 1); chk(std_logic_vector(r_s1), "X", "conv_signed U 01X0 1");  -- :2205 MAKE_BINARY then zero-extend/truncate to 1 -> X
    r_v1 := conv_std_logic_vector(cU_01X0, 1); chk(r_v1, "X", "conv_std_logic_vector U 01X0 1");  -- :2291 MAKE_BINARY then zero-extend/truncate to 1 -> X
    r_u1 := conv_unsigned(cS_1010, 1); chk(std_logic_vector(r_u1), "0", "conv_unsigned S 1010 1");  -- :2139 MAKE_BINARY then sign-extend/truncate to 1 -> 0
    r_s1 := conv_signed(cS_1010, 1); chk(std_logic_vector(r_s1), "0", "conv_signed S 1010 1");  -- :2225 MAKE_BINARY then sign-extend/truncate to 1 -> 0
    r_v1 := conv_std_logic_vector(cS_1010, 1); chk(r_v1, "0", "conv_std_logic_vector S 1010 1");  -- :2311 MAKE_BINARY then sign-extend/truncate to 1 -> 0
    r_u1 := conv_unsigned(cS_L1, 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned S L1 1");  -- :2139 MAKE_BINARY then sign-extend/truncate to 1 -> 1
    r_s1 := conv_signed(cS_L1, 1); chk(std_logic_vector(r_s1), "1", "conv_signed S L1 1");  -- :2225 MAKE_BINARY then sign-extend/truncate to 1 -> 1
    r_v1 := conv_std_logic_vector(cS_L1, 1); chk(r_v1, "1", "conv_std_logic_vector S L1 1");  -- :2311 MAKE_BINARY then sign-extend/truncate to 1 -> 1
    r_u1 := conv_unsigned(cS_Z0, 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned S Z0 1");  -- :2139 MAKE_BINARY then sign-extend/truncate to 1 -> X
    r_s1 := conv_signed(cS_Z0, 1); chk(std_logic_vector(r_s1), "X", "conv_signed S Z0 1");  -- :2225 MAKE_BINARY then sign-extend/truncate to 1 -> X
    r_v1 := conv_std_logic_vector(cS_Z0, 1); chk(r_v1, "X", "conv_std_logic_vector S Z0 1");  -- :2311 MAKE_BINARY then sign-extend/truncate to 1 -> X
    r_u3 := conv_unsigned(cU_0110, 3); chk(std_logic_vector(r_u3), "110", "conv_unsigned U 0110 3");  -- :2118 MAKE_BINARY then zero-extend/truncate to 3 -> 110
    r_s3 := conv_signed(cU_0110, 3); chk(std_logic_vector(r_s3), "110", "conv_signed U 0110 3");  -- :2205 MAKE_BINARY then zero-extend/truncate to 3 -> 110
    r_v3 := conv_std_logic_vector(cU_0110, 3); chk(r_v3, "110", "conv_std_logic_vector U 0110 3");  -- :2291 MAKE_BINARY then zero-extend/truncate to 3 -> 110
    r_u3 := conv_unsigned(cU_H0L1, 3); chk(std_logic_vector(r_u3), "001", "conv_unsigned U H0L1 3");  -- :2118 MAKE_BINARY then zero-extend/truncate to 3 -> 001
    r_s3 := conv_signed(cU_H0L1, 3); chk(std_logic_vector(r_s3), "001", "conv_signed U H0L1 3");  -- :2205 MAKE_BINARY then zero-extend/truncate to 3 -> 001
    r_v3 := conv_std_logic_vector(cU_H0L1, 3); chk(r_v3, "001", "conv_std_logic_vector U H0L1 3");  -- :2291 MAKE_BINARY then zero-extend/truncate to 3 -> 001
    r_u3 := conv_unsigned(cU_01X0, 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned U 01X0 3");  -- :2118 MAKE_BINARY then zero-extend/truncate to 3 -> XXX
    r_s3 := conv_signed(cU_01X0, 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed U 01X0 3");  -- :2205 MAKE_BINARY then zero-extend/truncate to 3 -> XXX
    r_v3 := conv_std_logic_vector(cU_01X0, 3); chk(r_v3, "XXX", "conv_std_logic_vector U 01X0 3");  -- :2291 MAKE_BINARY then zero-extend/truncate to 3 -> XXX
    r_u3 := conv_unsigned(cS_1010, 3); chk(std_logic_vector(r_u3), "010", "conv_unsigned S 1010 3");  -- :2139 MAKE_BINARY then sign-extend/truncate to 3 -> 010
    r_s3 := conv_signed(cS_1010, 3); chk(std_logic_vector(r_s3), "010", "conv_signed S 1010 3");  -- :2225 MAKE_BINARY then sign-extend/truncate to 3 -> 010
    r_v3 := conv_std_logic_vector(cS_1010, 3); chk(r_v3, "010", "conv_std_logic_vector S 1010 3");  -- :2311 MAKE_BINARY then sign-extend/truncate to 3 -> 010
    r_u3 := conv_unsigned(cS_L1, 3); chk(std_logic_vector(r_u3), "001", "conv_unsigned S L1 3");  -- :2139 MAKE_BINARY then sign-extend/truncate to 3 -> 001
    r_s3 := conv_signed(cS_L1, 3); chk(std_logic_vector(r_s3), "001", "conv_signed S L1 3");  -- :2225 MAKE_BINARY then sign-extend/truncate to 3 -> 001
    r_v3 := conv_std_logic_vector(cS_L1, 3); chk(r_v3, "001", "conv_std_logic_vector S L1 3");  -- :2311 MAKE_BINARY then sign-extend/truncate to 3 -> 001
    r_u3 := conv_unsigned(cS_Z0, 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned S Z0 3");  -- :2139 MAKE_BINARY then sign-extend/truncate to 3 -> XXX
    r_s3 := conv_signed(cS_Z0, 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed S Z0 3");  -- :2225 MAKE_BINARY then sign-extend/truncate to 3 -> XXX
    r_v3 := conv_std_logic_vector(cS_Z0, 3); chk(r_v3, "XXX", "conv_std_logic_vector S Z0 3");  -- :2311 MAKE_BINARY then sign-extend/truncate to 3 -> XXX
    r_u4 := conv_unsigned(cU_0110, 4); chk(std_logic_vector(r_u4), "0110", "conv_unsigned U 0110 4");  -- :2118 MAKE_BINARY then zero-extend/truncate to 4 -> 0110
    r_s4 := conv_signed(cU_0110, 4); chk(std_logic_vector(r_s4), "0110", "conv_signed U 0110 4");  -- :2205 MAKE_BINARY then zero-extend/truncate to 4 -> 0110
    r_v4 := conv_std_logic_vector(cU_0110, 4); chk(r_v4, "0110", "conv_std_logic_vector U 0110 4");  -- :2291 MAKE_BINARY then zero-extend/truncate to 4 -> 0110
    r_u4 := conv_unsigned(cU_H0L1, 4); chk(std_logic_vector(r_u4), "1001", "conv_unsigned U H0L1 4");  -- :2118 MAKE_BINARY then zero-extend/truncate to 4 -> 1001
    r_s4 := conv_signed(cU_H0L1, 4); chk(std_logic_vector(r_s4), "1001", "conv_signed U H0L1 4");  -- :2205 MAKE_BINARY then zero-extend/truncate to 4 -> 1001
    r_v4 := conv_std_logic_vector(cU_H0L1, 4); chk(r_v4, "1001", "conv_std_logic_vector U H0L1 4");  -- :2291 MAKE_BINARY then zero-extend/truncate to 4 -> 1001
    r_u4 := conv_unsigned(cU_01X0, 4); chk(std_logic_vector(r_u4), "XXXX", "conv_unsigned U 01X0 4");  -- :2118 MAKE_BINARY then zero-extend/truncate to 4 -> XXXX
    r_s4 := conv_signed(cU_01X0, 4); chk(std_logic_vector(r_s4), "XXXX", "conv_signed U 01X0 4");  -- :2205 MAKE_BINARY then zero-extend/truncate to 4 -> XXXX
    r_v4 := conv_std_logic_vector(cU_01X0, 4); chk(r_v4, "XXXX", "conv_std_logic_vector U 01X0 4");  -- :2291 MAKE_BINARY then zero-extend/truncate to 4 -> XXXX
    r_u4 := conv_unsigned(cS_1010, 4); chk(std_logic_vector(r_u4), "1010", "conv_unsigned S 1010 4");  -- :2139 MAKE_BINARY then sign-extend/truncate to 4 -> 1010
    r_s4 := conv_signed(cS_1010, 4); chk(std_logic_vector(r_s4), "1010", "conv_signed S 1010 4");  -- :2225 MAKE_BINARY then sign-extend/truncate to 4 -> 1010
    r_v4 := conv_std_logic_vector(cS_1010, 4); chk(r_v4, "1010", "conv_std_logic_vector S 1010 4");  -- :2311 MAKE_BINARY then sign-extend/truncate to 4 -> 1010
    r_u4 := conv_unsigned(cS_L1, 4); chk(std_logic_vector(r_u4), "0001", "conv_unsigned S L1 4");  -- :2139 MAKE_BINARY then sign-extend/truncate to 4 -> 0001
    r_s4 := conv_signed(cS_L1, 4); chk(std_logic_vector(r_s4), "0001", "conv_signed S L1 4");  -- :2225 MAKE_BINARY then sign-extend/truncate to 4 -> 0001
    r_v4 := conv_std_logic_vector(cS_L1, 4); chk(r_v4, "0001", "conv_std_logic_vector S L1 4");  -- :2311 MAKE_BINARY then sign-extend/truncate to 4 -> 0001
    r_u4 := conv_unsigned(cS_Z0, 4); chk(std_logic_vector(r_u4), "XXXX", "conv_unsigned S Z0 4");  -- :2139 MAKE_BINARY then sign-extend/truncate to 4 -> XXXX
    r_s4 := conv_signed(cS_Z0, 4); chk(std_logic_vector(r_s4), "XXXX", "conv_signed S Z0 4");  -- :2225 MAKE_BINARY then sign-extend/truncate to 4 -> XXXX
    r_v4 := conv_std_logic_vector(cS_Z0, 4); chk(r_v4, "XXXX", "conv_std_logic_vector S Z0 4");  -- :2311 MAKE_BINARY then sign-extend/truncate to 4 -> XXXX
    r_u9 := conv_unsigned(cU_0110, 9); chk(std_logic_vector(r_u9), "000000110", "conv_unsigned U 0110 9");  -- :2118 MAKE_BINARY then zero-extend/truncate to 9 -> 000000110
    r_s9 := conv_signed(cU_0110, 9); chk(std_logic_vector(r_s9), "000000110", "conv_signed U 0110 9");  -- :2205 MAKE_BINARY then zero-extend/truncate to 9 -> 000000110
    r_v9 := conv_std_logic_vector(cU_0110, 9); chk(r_v9, "000000110", "conv_std_logic_vector U 0110 9");  -- :2291 MAKE_BINARY then zero-extend/truncate to 9 -> 000000110
    r_u9 := conv_unsigned(cU_H0L1, 9); chk(std_logic_vector(r_u9), "000001001", "conv_unsigned U H0L1 9");  -- :2118 MAKE_BINARY then zero-extend/truncate to 9 -> 000001001
    r_s9 := conv_signed(cU_H0L1, 9); chk(std_logic_vector(r_s9), "000001001", "conv_signed U H0L1 9");  -- :2205 MAKE_BINARY then zero-extend/truncate to 9 -> 000001001
    r_v9 := conv_std_logic_vector(cU_H0L1, 9); chk(r_v9, "000001001", "conv_std_logic_vector U H0L1 9");  -- :2291 MAKE_BINARY then zero-extend/truncate to 9 -> 000001001
    r_u9 := conv_unsigned(cU_01X0, 9); chk(std_logic_vector(r_u9), "XXXXXXXXX", "conv_unsigned U 01X0 9");  -- :2118 MAKE_BINARY then zero-extend/truncate to 9 -> XXXXXXXXX
    r_s9 := conv_signed(cU_01X0, 9); chk(std_logic_vector(r_s9), "XXXXXXXXX", "conv_signed U 01X0 9");  -- :2205 MAKE_BINARY then zero-extend/truncate to 9 -> XXXXXXXXX
    r_v9 := conv_std_logic_vector(cU_01X0, 9); chk(r_v9, "XXXXXXXXX", "conv_std_logic_vector U 01X0 9");  -- :2291 MAKE_BINARY then zero-extend/truncate to 9 -> XXXXXXXXX
    r_u9 := conv_unsigned(cS_1010, 9); chk(std_logic_vector(r_u9), "111111010", "conv_unsigned S 1010 9");  -- :2139 MAKE_BINARY then sign-extend/truncate to 9 -> 111111010
    r_s9 := conv_signed(cS_1010, 9); chk(std_logic_vector(r_s9), "111111010", "conv_signed S 1010 9");  -- :2225 MAKE_BINARY then sign-extend/truncate to 9 -> 111111010
    r_v9 := conv_std_logic_vector(cS_1010, 9); chk(r_v9, "111111010", "conv_std_logic_vector S 1010 9");  -- :2311 MAKE_BINARY then sign-extend/truncate to 9 -> 111111010
    r_u9 := conv_unsigned(cS_L1, 9); chk(std_logic_vector(r_u9), "000000001", "conv_unsigned S L1 9");  -- :2139 MAKE_BINARY then sign-extend/truncate to 9 -> 000000001
    r_s9 := conv_signed(cS_L1, 9); chk(std_logic_vector(r_s9), "000000001", "conv_signed S L1 9");  -- :2225 MAKE_BINARY then sign-extend/truncate to 9 -> 000000001
    r_v9 := conv_std_logic_vector(cS_L1, 9); chk(r_v9, "000000001", "conv_std_logic_vector S L1 9");  -- :2311 MAKE_BINARY then sign-extend/truncate to 9 -> 000000001
    r_u9 := conv_unsigned(cS_Z0, 9); chk(std_logic_vector(r_u9), "XXXXXXXXX", "conv_unsigned S Z0 9");  -- :2139 MAKE_BINARY then sign-extend/truncate to 9 -> XXXXXXXXX
    r_s9 := conv_signed(cS_Z0, 9); chk(std_logic_vector(r_s9), "XXXXXXXXX", "conv_signed S Z0 9");  -- :2225 MAKE_BINARY then sign-extend/truncate to 9 -> XXXXXXXXX
    r_v9 := conv_std_logic_vector(cS_Z0, 9); chk(r_v9, "XXXXXXXXX", "conv_std_logic_vector S Z0 9");  -- :2311 MAKE_BINARY then sign-extend/truncate to 9 -> XXXXXXXXX
    r_u1 := conv_unsigned(5, 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned I 5 1");  -- :2093 two's complement of 5, 1 bits (ASR loop) -> 1
    r_s1 := conv_signed(5, 1); chk(std_logic_vector(r_s1), "1", "conv_signed I 5 1");  -- :2178 two's complement of 5, 1 bits (ASR loop) -> 1
    r_v1 := conv_std_logic_vector(5, 1); chk(r_v1, "1", "conv_std_logic_vector I 5 1");  -- :2264 two's complement of 5, 1 bits (ASR loop) -> 1
    r_u1 := conv_unsigned((-5), 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned I -5 1");  -- :2093 two's complement of -5, 1 bits (ASR loop) -> 1
    r_s1 := conv_signed((-5), 1); chk(std_logic_vector(r_s1), "1", "conv_signed I -5 1");  -- :2178 two's complement of -5, 1 bits (ASR loop) -> 1
    r_v1 := conv_std_logic_vector((-5), 1); chk(r_v1, "1", "conv_std_logic_vector I -5 1");  -- :2264 two's complement of -5, 1 bits (ASR loop) -> 1
    r_u1 := conv_unsigned((-1), 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned I -1 1");  -- :2093 two's complement of -1, 1 bits (ASR loop) -> 1
    r_s1 := conv_signed((-1), 1); chk(std_logic_vector(r_s1), "1", "conv_signed I -1 1");  -- :2178 two's complement of -1, 1 bits (ASR loop) -> 1
    r_v1 := conv_std_logic_vector((-1), 1); chk(r_v1, "1", "conv_std_logic_vector I -1 1");  -- :2264 two's complement of -1, 1 bits (ASR loop) -> 1
    r_u1 := conv_unsigned(0, 1); chk(std_logic_vector(r_u1), "0", "conv_unsigned I 0 1");  -- :2093 two's complement of 0, 1 bits (ASR loop) -> 0
    r_s1 := conv_signed(0, 1); chk(std_logic_vector(r_s1), "0", "conv_signed I 0 1");  -- :2178 two's complement of 0, 1 bits (ASR loop) -> 0
    r_v1 := conv_std_logic_vector(0, 1); chk(r_v1, "0", "conv_std_logic_vector I 0 1");  -- :2264 two's complement of 0, 1 bits (ASR loop) -> 0
    r_u5 := conv_unsigned(5, 5); chk(std_logic_vector(r_u5), "00101", "conv_unsigned I 5 5");  -- :2093 two's complement of 5, 5 bits (ASR loop) -> 00101
    r_s5 := conv_signed(5, 5); chk(std_logic_vector(r_s5), "00101", "conv_signed I 5 5");  -- :2178 two's complement of 5, 5 bits (ASR loop) -> 00101
    r_v5 := conv_std_logic_vector(5, 5); chk(r_v5, "00101", "conv_std_logic_vector I 5 5");  -- :2264 two's complement of 5, 5 bits (ASR loop) -> 00101
    r_u5 := conv_unsigned((-5), 5); chk(std_logic_vector(r_u5), "11011", "conv_unsigned I -5 5");  -- :2093 two's complement of -5, 5 bits (ASR loop) -> 11011
    r_s5 := conv_signed((-5), 5); chk(std_logic_vector(r_s5), "11011", "conv_signed I -5 5");  -- :2178 two's complement of -5, 5 bits (ASR loop) -> 11011
    r_v5 := conv_std_logic_vector((-5), 5); chk(r_v5, "11011", "conv_std_logic_vector I -5 5");  -- :2264 two's complement of -5, 5 bits (ASR loop) -> 11011
    r_u5 := conv_unsigned((-1), 5); chk(std_logic_vector(r_u5), "11111", "conv_unsigned I -1 5");  -- :2093 two's complement of -1, 5 bits (ASR loop) -> 11111
    r_s5 := conv_signed((-1), 5); chk(std_logic_vector(r_s5), "11111", "conv_signed I -1 5");  -- :2178 two's complement of -1, 5 bits (ASR loop) -> 11111
    r_v5 := conv_std_logic_vector((-1), 5); chk(r_v5, "11111", "conv_std_logic_vector I -1 5");  -- :2264 two's complement of -1, 5 bits (ASR loop) -> 11111
    r_u5 := conv_unsigned(0, 5); chk(std_logic_vector(r_u5), "00000", "conv_unsigned I 0 5");  -- :2093 two's complement of 0, 5 bits (ASR loop) -> 00000
    r_s5 := conv_signed(0, 5); chk(std_logic_vector(r_s5), "00000", "conv_signed I 0 5");  -- :2178 two's complement of 0, 5 bits (ASR loop) -> 00000
    r_v5 := conv_std_logic_vector(0, 5); chk(r_v5, "00000", "conv_std_logic_vector I 0 5");  -- :2264 two's complement of 0, 5 bits (ASR loop) -> 00000
    r_u40 := conv_unsigned(5, 40); chk(std_logic_vector(r_u40), "0000000000000000000000000000000000000101", "conv_unsigned I 5 40");  -- :2093 two's complement of 5, 40 bits (ASR loop) -> 0000000000000000000000000000000000000101
    r_s40 := conv_signed(5, 40); chk(std_logic_vector(r_s40), "0000000000000000000000000000000000000101", "conv_signed I 5 40");  -- :2178 two's complement of 5, 40 bits (ASR loop) -> 0000000000000000000000000000000000000101
    r_v40 := conv_std_logic_vector(5, 40); chk(r_v40, "0000000000000000000000000000000000000101", "conv_std_logic_vector I 5 40");  -- :2264 two's complement of 5, 40 bits (ASR loop) -> 0000000000000000000000000000000000000101
    r_u40 := conv_unsigned((-5), 40); chk(std_logic_vector(r_u40), "1111111111111111111111111111111111111011", "conv_unsigned I -5 40");  -- :2093 two's complement of -5, 40 bits (ASR loop) -> 1111111111111111111111111111111111111011
    r_s40 := conv_signed((-5), 40); chk(std_logic_vector(r_s40), "1111111111111111111111111111111111111011", "conv_signed I -5 40");  -- :2178 two's complement of -5, 40 bits (ASR loop) -> 1111111111111111111111111111111111111011
    r_v40 := conv_std_logic_vector((-5), 40); chk(r_v40, "1111111111111111111111111111111111111011", "conv_std_logic_vector I -5 40");  -- :2264 two's complement of -5, 40 bits (ASR loop) -> 1111111111111111111111111111111111111011
    r_u40 := conv_unsigned((-1), 40); chk(std_logic_vector(r_u40), "1111111111111111111111111111111111111111", "conv_unsigned I -1 40");  -- :2093 two's complement of -1, 40 bits (ASR loop) -> 1111111111111111111111111111111111111111
    r_s40 := conv_signed((-1), 40); chk(std_logic_vector(r_s40), "1111111111111111111111111111111111111111", "conv_signed I -1 40");  -- :2178 two's complement of -1, 40 bits (ASR loop) -> 1111111111111111111111111111111111111111
    r_v40 := conv_std_logic_vector((-1), 40); chk(r_v40, "1111111111111111111111111111111111111111", "conv_std_logic_vector I -1 40");  -- :2264 two's complement of -1, 40 bits (ASR loop) -> 1111111111111111111111111111111111111111
    r_u40 := conv_unsigned(0, 40); chk(std_logic_vector(r_u40), "0000000000000000000000000000000000000000", "conv_unsigned I 0 40");  -- :2093 two's complement of 0, 40 bits (ASR loop) -> 0000000000000000000000000000000000000000
    r_s40 := conv_signed(0, 40); chk(std_logic_vector(r_s40), "0000000000000000000000000000000000000000", "conv_signed I 0 40");  -- :2178 two's complement of 0, 40 bits (ASR loop) -> 0000000000000000000000000000000000000000
    r_v40 := conv_std_logic_vector(0, 40); chk(r_v40, "0000000000000000000000000000000000000000", "conv_std_logic_vector I 0 40");  -- :2264 two's complement of 0, 40 bits (ASR loop) -> 0000000000000000000000000000000000000000
    r_v33 := conv_std_logic_vector(integer'low, 33); chk(r_v33, "110000000000000000000000000000000", "conv_std_logic_vector integer low :2264");  -- :2264-2289 integer'low branch (temp/2 :2283): 31 zeros then ones
    r_s33 := conv_signed(integer'low, 33); chk(std_logic_vector(r_s33), "110000000000000000000000000000000", "conv_signed integer low");  -- :2178-2203 integer'low branch (:2196)
    r_u1 := conv_unsigned('0', 1); chk(std_logic_vector(r_u1), "0", "conv_unsigned B 0 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_s1 := conv_signed('0', 1); chk(std_logic_vector(r_s1), "0", "conv_signed B 0 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_v1 := conv_std_logic_vector('0', 1); chk(r_v1, "0", "conv_std_logic_vector B 0 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_u3 := conv_unsigned('0', 3); chk(std_logic_vector(r_u3), "000", "conv_unsigned B 0 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_s3 := conv_signed('0', 3); chk(std_logic_vector(r_s3), "000", "conv_signed B 0 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_v3 := conv_std_logic_vector('0', 3); chk(r_v3, "000", "conv_std_logic_vector B 0 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_u1 := conv_unsigned('1', 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned B 1 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_s1 := conv_signed('1', 1); chk(std_logic_vector(r_s1), "1", "conv_signed B 1 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_v1 := conv_std_logic_vector('1', 1); chk(r_v1, "1", "conv_std_logic_vector B 1 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_u3 := conv_unsigned('1', 3); chk(std_logic_vector(r_u3), "001", "conv_unsigned B 1 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_s3 := conv_signed('1', 3); chk(std_logic_vector(r_s3), "001", "conv_signed B 1 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_v3 := conv_std_logic_vector('1', 3); chk(r_v3, "001", "conv_std_logic_vector B 1 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_u1 := conv_unsigned('H', 1); chk(std_logic_vector(r_u1), "1", "conv_unsigned B H 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_s1 := conv_signed('H', 1); chk(std_logic_vector(r_s1), "1", "conv_signed B H 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_v1 := conv_std_logic_vector('H', 1); chk(r_v1, "1", "conv_std_logic_vector B H 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 1
    r_u3 := conv_unsigned('H', 3); chk(std_logic_vector(r_u3), "001", "conv_unsigned B H 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_s3 := conv_signed('H', 3); chk(std_logic_vector(r_s3), "001", "conv_signed B H 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_v3 := conv_std_logic_vector('H', 3); chk(r_v3, "001", "conv_std_logic_vector B H 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 001
    r_u1 := conv_unsigned('L', 1); chk(std_logic_vector(r_u1), "0", "conv_unsigned B L 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_s1 := conv_signed('L', 1); chk(std_logic_vector(r_s1), "0", "conv_signed B L 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_v1 := conv_std_logic_vector('L', 1); chk(r_v1, "0", "conv_std_logic_vector B L 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 0
    r_u3 := conv_unsigned('L', 3); chk(std_logic_vector(r_u3), "000", "conv_unsigned B L 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_s3 := conv_signed('L', 3); chk(std_logic_vector(r_s3), "000", "conv_signed B L 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_v3 := conv_std_logic_vector('L', 3); chk(r_v3, "000", "conv_std_logic_vector B L 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> 000
    r_u1 := conv_unsigned('X', 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned B X 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_s1 := conv_signed('X', 1); chk(std_logic_vector(r_s1), "X", "conv_signed B X 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_v1 := conv_std_logic_vector('X', 1); chk(r_v1, "X", "conv_std_logic_vector B X 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_u3 := conv_unsigned('X', 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned B X 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_s3 := conv_signed('X', 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed B X 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v3 := conv_std_logic_vector('X', 3); chk(r_v3, "XXX", "conv_std_logic_vector B X 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_u1 := conv_unsigned('Z', 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned B Z 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_s1 := conv_signed('Z', 1); chk(std_logic_vector(r_s1), "X", "conv_signed B Z 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_v1 := conv_std_logic_vector('Z', 1); chk(r_v1, "X", "conv_std_logic_vector B Z 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_u3 := conv_unsigned('Z', 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned B Z 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_s3 := conv_signed('Z', 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed B Z 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v3 := conv_std_logic_vector('Z', 3); chk(r_v3, "XXX", "conv_std_logic_vector B Z 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_u1 := conv_unsigned('U', 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned B U 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_s1 := conv_signed('U', 1); chk(std_logic_vector(r_s1), "X", "conv_signed B U 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_v1 := conv_std_logic_vector('U', 1); chk(r_v1, "X", "conv_std_logic_vector B U 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_u3 := conv_unsigned('U', 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned B U 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_s3 := conv_signed('U', 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed B U 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v3 := conv_std_logic_vector('U', 3); chk(r_v3, "XXX", "conv_std_logic_vector B U 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_u1 := conv_unsigned('W', 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned B W 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_s1 := conv_signed('W', 1); chk(std_logic_vector(r_s1), "X", "conv_signed B W 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_v1 := conv_std_logic_vector('W', 1); chk(r_v1, "X", "conv_std_logic_vector B W 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_u3 := conv_unsigned('W', 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned B W 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_s3 := conv_signed('W', 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed B W 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v3 := conv_std_logic_vector('W', 3); chk(r_v3, "XXX", "conv_std_logic_vector B W 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_u1 := conv_unsigned('-', 1); chk(std_logic_vector(r_u1), "X", "conv_unsigned B - 1");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_s1 := conv_signed('-', 1); chk(std_logic_vector(r_s1), "X", "conv_signed B - 1");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_v1 := conv_std_logic_vector('-', 1); chk(r_v1, "X", "conv_std_logic_vector B - 1");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> X
    r_u3 := conv_unsigned('-', 3); chk(std_logic_vector(r_u3), "XXX", "conv_unsigned B - 3");  -- :2160 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_s3 := conv_signed('-', 3); chk(std_logic_vector(r_s3), "XXX", "conv_signed B - 3");  -- :2246 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v3 := conv_std_logic_vector('-', 3); chk(r_v3, "XXX", "conv_std_logic_vector B - 3");  -- :2332 element 0 = MAKE_BINARY(ARG), X-class gives all X -> XXX
    r_v1 := ext(cV_1010, 1); chk(r_v1, "0", "ext 1010 1");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 1 -> 0
    r_v1 := sxt(cV_1010, 1); chk(r_v1, "0", "sxt 1010 1");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 1 -> 0
    r_v4 := ext(cV_1010, 4); chk(r_v4, "1010", "ext 1010 4");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 4 -> 1010
    r_v4 := sxt(cV_1010, 4); chk(r_v4, "1010", "sxt 1010 4");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 4 -> 1010
    r_v7 := ext(cV_1010, 7); chk(r_v7, "0001010", "ext 1010 7");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 7 -> 0001010
    r_v7 := sxt(cV_1010, 7); chk(r_v7, "1111010", "sxt 1010 7");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 7 -> 1111010
    r_v1 := ext(cV_H0L1, 1); chk(r_v1, "1", "ext H0L1 1");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 1 -> 1
    r_v1 := sxt(cV_H0L1, 1); chk(r_v1, "1", "sxt H0L1 1");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 1 -> 1
    r_v4 := ext(cV_H0L1, 4); chk(r_v4, "1001", "ext H0L1 4");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 4 -> 1001
    r_v4 := sxt(cV_H0L1, 4); chk(r_v4, "1001", "sxt H0L1 4");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 4 -> 1001
    r_v7 := ext(cV_H0L1, 7); chk(r_v7, "0001001", "ext H0L1 7");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 7 -> 0001001
    r_v7 := sxt(cV_H0L1, 7); chk(r_v7, "1111001", "sxt H0L1 7");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 7 -> 1111001
    r_v1 := ext(cV_01X0, 1); chk(r_v1, "X", "ext 01X0 1");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 1 -> X
    r_v1 := sxt(cV_01X0, 1); chk(r_v1, "X", "sxt 01X0 1");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 1 -> X
    r_v4 := ext(cV_01X0, 4); chk(r_v4, "XXXX", "ext 01X0 4");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 4 -> XXXX
    r_v4 := sxt(cV_01X0, 4); chk(r_v4, "XXXX", "sxt 01X0 4");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 4 -> XXXX
    r_v7 := ext(cV_01X0, 7); chk(r_v7, "XXXXXXX", "ext 01X0 7");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 7 -> XXXXXXX
    r_v7 := sxt(cV_01X0, 7); chk(r_v7, "XXXXXXX", "sxt 01X0 7");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 7 -> XXXXXXX
    r_v1 := ext(cV_Z101, 1); chk(r_v1, "X", "ext Z101 1");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 1 -> X
    r_v1 := sxt(cV_Z101, 1); chk(r_v1, "X", "sxt Z101 1");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 1 -> X
    r_v4 := ext(cV_Z101, 4); chk(r_v4, "XXXX", "ext Z101 4");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 4 -> XXXX
    r_v4 := sxt(cV_Z101, 4); chk(r_v4, "XXXX", "sxt Z101 4");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 4 -> XXXX
    r_v7 := ext(cV_Z101, 7); chk(r_v7, "XXXXXXX", "ext Z101 7");  -- :2348 zero extension of MAKE_BINARY(ARG), SIZE 7 -> XXXXXXX
    r_v7 := sxt(cV_Z101, 7); chk(r_v7, "XXXXXXX", "sxt Z101 7");  -- :2370 sign extension of MAKE_BINARY(ARG), SIZE 7 -> XXXXXXX
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_arith_2 ====
-- Synopsys STD_LOGIC_ARITH "-" (third_party/synopsys-ieee/std_logic_arith.vhdl, the body is the definition):
-- every overload (UNSIGNED/SIGNED/INTEGER/STD_ULOGIC operands, UNSIGNED/SIGNED/STD_LOGIC_VECTOR result), ordinary values, wrap, H/L, metavalues.
-- Expected values: operands convert with CONV_UNSIGNED/CONV_SIGNED (:2093-2260) to the length of the overload, then minus/unsigned_minus (:489-570).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_2 is end entity;

architecture t of e2_audit_synopsys_arith_2 is
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_01111 : unsigned(4 downto 0) := "01111";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_101 : unsigned(2 downto 0) := "101";
  constant cU_101_a : unsigned(0 to 2) := "101";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
    variable r_s3 : signed(2 downto 0);
    variable r_s4 : signed(3 downto 0);
    variable r_s5 : signed(4 downto 0);
    variable r_u3 : unsigned(2 downto 0);
    variable r_u4 : unsigned(3 downto 0);
    variable r_u5 : unsigned(4 downto 0);
    variable r_v3 : std_logic_vector(2 downto 0);
    variable r_v4 : std_logic_vector(3 downto 0);
    variable r_v5 : std_logic_vector(4 downto 0);
  begin
    r_u4 := cU_0011_a - cU_0011; chk(std_logic_vector(r_u4), "0000", "- UU aligned0");  -- :927 len=4 conv 0011,0011 -> 0000
    r_u4 := cU_1111 - cU_1111; chk(std_logic_vector(r_u4), "0000", "- UU aligned1");  -- :927 len=4 conv 1111,1111 -> 0000
    r_u3 := cU_101 - cU_101; chk(std_logic_vector(r_u3), "000", "- UU aligned2");  -- :927 len=3 conv 101,101 -> 000
    r_u4 := cU_0011 - cU_1111; chk(std_logic_vector(r_u4), "0100", "- UU shift0");  -- :927 len=4 conv 0011,1111 -> 0100
    r_u4 := cU_1111 - cU_101_a; chk(std_logic_vector(r_u4), "1010", "- UU shift1");  -- :927 len=4 conv 1111,0101 -> 1010
    r_u5 := cU_101_a - cU_01111; chk(std_logic_vector(r_u5), "10110", "- UU shift2");  -- :927 len=5 conv 00101,01111 -> 10110
    r_u4 := cU_H0L1 - cU_0011; chk(std_logic_vector(r_u4), "0110", "- UU H/L");  -- :927 len=4 conv 1001,0011 -> 0110
    r_u4 := cU_01X0 - cU_1111; chk(std_logic_vector(r_u4), "XXXX", "- UU meta-left");  -- :927 len=4 conv XXXX,1111 -> XXXX
    r_u4 := cU_1111 - cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "- UU meta-right");  -- :927 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cU_0011_a - cU_0011; chk(r_v4, "0000", "- UU>V aligned0");  -- :1053 len=4 conv 0011,0011 -> 0000
    r_v4 := cU_1111 - cU_1111; chk(r_v4, "0000", "- UU>V aligned1");  -- :1053 len=4 conv 1111,1111 -> 0000
    r_v3 := cU_101 - cU_101; chk(r_v3, "000", "- UU>V aligned2");  -- :1053 len=3 conv 101,101 -> 000
    r_v4 := cU_0011 - cU_1111; chk(r_v4, "0100", "- UU>V shift0");  -- :1053 len=4 conv 0011,1111 -> 0100
    r_v4 := cU_1111 - cU_101_a; chk(r_v4, "1010", "- UU>V shift1");  -- :1053 len=4 conv 1111,0101 -> 1010
    r_v5 := cU_101_a - cU_01111; chk(r_v5, "10110", "- UU>V shift2");  -- :1053 len=5 conv 00101,01111 -> 10110
    r_v4 := cU_H0L1 - cU_0011; chk(r_v4, "0110", "- UU>V H/L");  -- :1053 len=4 conv 1001,0011 -> 0110
    r_v4 := cU_01X0 - cU_1111; chk(r_v4, "XXXX", "- UU>V meta-left");  -- :1053 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cU_1111 - cU_01X0; chk(r_v4, "XXXX", "- UU>V meta-right");  -- :1053 len=4 conv 1111,XXXX -> XXXX
    r_s4 := cS_0011_a - cS_0011; chk(std_logic_vector(r_s4), "0000", "- SS aligned0");  -- :937 len=4 conv 0011,0011 -> 0000
    r_s4 := cS_1111 - cS_1111; chk(std_logic_vector(r_s4), "0000", "- SS aligned1");  -- :937 len=4 conv 1111,1111 -> 0000
    r_s3 := cS_110 - cS_110; chk(std_logic_vector(r_s3), "000", "- SS aligned2");  -- :937 len=3 conv 110,110 -> 000
    r_s4 := cS_0011 - cS_1111; chk(std_logic_vector(r_s4), "0100", "- SS shift0");  -- :937 len=4 conv 0011,1111 -> 0100
    r_s4 := cS_1111 - cS_110_a; chk(std_logic_vector(r_s4), "0001", "- SS shift1");  -- :937 len=4 conv 1111,1110 -> 0001
    r_s5 := cS_110_a - cS_00011; chk(std_logic_vector(r_s5), "11011", "- SS shift2");  -- :937 len=5 conv 11110,00011 -> 11011
    r_s4 := cS_H0L1 - cS_0011; chk(std_logic_vector(r_s4), "0110", "- SS H/L");  -- :937 len=4 conv 1001,0011 -> 0110
    r_s4 := cS_0Z10 - cS_1111; chk(std_logic_vector(r_s4), "XXXX", "- SS meta-left");  -- :937 len=4 conv XXXX,1111 -> XXXX
    r_s4 := cS_1111 - cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "- SS meta-right");  -- :937 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cS_0011_a - cS_0011; chk(r_v4, "0000", "- SS>V aligned0");  -- :1064 len=4 conv 0011,0011 -> 0000
    r_v4 := cS_1111 - cS_1111; chk(r_v4, "0000", "- SS>V aligned1");  -- :1064 len=4 conv 1111,1111 -> 0000
    r_v3 := cS_110 - cS_110; chk(r_v3, "000", "- SS>V aligned2");  -- :1064 len=3 conv 110,110 -> 000
    r_v4 := cS_0011 - cS_1111; chk(r_v4, "0100", "- SS>V shift0");  -- :1064 len=4 conv 0011,1111 -> 0100
    r_v4 := cS_1111 - cS_110_a; chk(r_v4, "0001", "- SS>V shift1");  -- :1064 len=4 conv 1111,1110 -> 0001
    r_v5 := cS_110_a - cS_00011; chk(r_v5, "11011", "- SS>V shift2");  -- :1064 len=5 conv 11110,00011 -> 11011
    r_v4 := cS_H0L1 - cS_0011; chk(r_v4, "0110", "- SS>V H/L");  -- :1064 len=4 conv 1001,0011 -> 0110
    r_v4 := cS_0Z10 - cS_1111; chk(r_v4, "XXXX", "- SS>V meta-left");  -- :1064 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cS_1111 - cS_0Z10; chk(r_v4, "XXXX", "- SS>V meta-right");  -- :1064 len=4 conv 1111,XXXX -> XXXX
    r_u4 := cU_0011_a - 3; chk(std_logic_vector(r_u4), "0000", "- UI aligned0");  -- :967 len=5 conv 00011,00011 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 - (-1); chk(std_logic_vector(r_u4), "0000", "- UI aligned1");  -- :967 len=5 conv 01111,11111 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101 - 5; chk(std_logic_vector(r_u3), "000", "- UI aligned2");  -- :967 len=4 conv 0101,0101 -> 000 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_0011 - (-1); chk(std_logic_vector(r_u4), "0100", "- UI shift0");  -- :967 len=5 conv 00011,11111 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 - 5; chk(std_logic_vector(r_u4), "1010", "- UI shift1");  -- :967 len=5 conv 01111,00101 -> 1010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101_a - 6; chk(std_logic_vector(r_u3), "111", "- UI shift2");  -- :967 len=4 conv 0101,0110 -> 111 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_H0L1 - 3; chk(std_logic_vector(r_u4), "0110", "- UI H/L");  -- :967 len=5 conv 01001,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_01X0 - (-1); chk(std_logic_vector(r_u4), "XXXX", "- UI meta-left");  -- :967 len=5 conv XXXXX,11111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_0011_a - 3; chk(r_v4, "0000", "- UI>V aligned0");  -- :1097 len=5 conv 00011,00011 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 - (-1); chk(r_v4, "0000", "- UI>V aligned1");  -- :1097 len=5 conv 01111,11111 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101 - 5; chk(r_v3, "000", "- UI>V aligned2");  -- :1097 len=4 conv 0101,0101 -> 000 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_0011 - (-1); chk(r_v4, "0100", "- UI>V shift0");  -- :1097 len=5 conv 00011,11111 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 - 5; chk(r_v4, "1010", "- UI>V shift1");  -- :1097 len=5 conv 01111,00101 -> 1010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101_a - 6; chk(r_v3, "111", "- UI>V shift2");  -- :1097 len=4 conv 0101,0110 -> 111 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_H0L1 - 3; chk(r_v4, "0110", "- UI>V H/L");  -- :1097 len=5 conv 01001,00011 -> 0110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_01X0 - (-1); chk(r_v4, "XXXX", "- UI>V meta-left");  -- :1097 len=5 conv XXXXX,11111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := 3 - cU_0011; chk(std_logic_vector(r_u4), "0000", "- IU aligned0");  -- :978 len=5 conv 00011,00011 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := (-1) - cU_1111; chk(std_logic_vector(r_u4), "0000", "- IU aligned1");  -- :978 len=5 conv 11111,01111 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := 5 - cU_101; chk(std_logic_vector(r_u3), "000", "- IU aligned2");  -- :978 len=4 conv 0101,0101 -> 000 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := 3 - cU_1111; chk(std_logic_vector(r_u4), "0100", "- IU shift0");  -- :978 len=5 conv 00011,01111 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := (-1) - cU_101_a; chk(std_logic_vector(r_u3), "010", "- IU shift1");  -- :978 len=4 conv 1111,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u5 := 5 - cU_01111; chk(std_logic_vector(r_u5), "10110", "- IU shift2");  -- :978 len=6 conv 000101,001111 -> 10110 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_u4 := 100 - cU_0011; chk(std_logic_vector(r_u4), "0001", "- IU H/L");  -- :978 len=5 conv 00100,00011 -> 0001 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := (-1) - cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "- IU meta-right");  -- :978 len=5 conv 11111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := 3 - cU_0011; chk(r_v4, "0000", "- IU>V aligned0");  -- :1108 len=5 conv 00011,00011 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := (-1) - cU_1111; chk(r_v4, "0000", "- IU>V aligned1");  -- :1108 len=5 conv 11111,01111 -> 0000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := 5 - cU_101; chk(r_v3, "000", "- IU>V aligned2");  -- :1108 len=4 conv 0101,0101 -> 000 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := 3 - cU_1111; chk(r_v4, "0100", "- IU>V shift0");  -- :1108 len=5 conv 00011,01111 -> 0100 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := (-1) - cU_101_a; chk(r_v3, "010", "- IU>V shift1");  -- :1108 len=4 conv 1111,0101 -> 010 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v5 := 5 - cU_01111; chk(r_v5, "10110", "- IU>V shift2");  -- :1108 len=6 conv 000101,001111 -> 10110 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_v4 := 100 - cU_0011; chk(r_v4, "0001", "- IU>V H/L");  -- :1108 len=5 conv 00100,00011 -> 0001 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := (-1) - cU_01X0; chk(r_v4, "XXXX", "- IU>V meta-right");  -- :1108 len=5 conv 11111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_s4 := cS_0011_a - 3; chk(std_logic_vector(r_s4), "0000", "- SI aligned0");  -- :989 len=4 conv 0011,0011 -> 0000
    r_s4 := cS_1111 - (-1); chk(std_logic_vector(r_s4), "0000", "- SI aligned1");  -- :989 len=4 conv 1111,1111 -> 0000
    r_s3 := cS_110 - 5; chk(std_logic_vector(r_s3), "001", "- SI aligned2");  -- :989 len=3 conv 110,101 -> 001
    r_s4 := cS_0011 - (-1); chk(std_logic_vector(r_s4), "0100", "- SI shift0");  -- :989 len=4 conv 0011,1111 -> 0100
    r_s4 := cS_1111 - 5; chk(std_logic_vector(r_s4), "1010", "- SI shift1");  -- :989 len=4 conv 1111,0101 -> 1010
    r_s3 := cS_110_a - 6; chk(std_logic_vector(r_s3), "000", "- SI shift2");  -- :989 len=3 conv 110,110 -> 000
    r_s4 := cS_H0L1 - 3; chk(std_logic_vector(r_s4), "0110", "- SI H/L");  -- :989 len=4 conv 1001,0011 -> 0110
    r_s4 := cS_0Z10 - (-1); chk(std_logic_vector(r_s4), "XXXX", "- SI meta-left");  -- :989 len=4 conv XXXX,1111 -> XXXX
    r_v4 := cS_0011_a - 3; chk(r_v4, "0000", "- SI>V aligned0");  -- :1119 len=4 conv 0011,0011 -> 0000
    r_v4 := cS_1111 - (-1); chk(r_v4, "0000", "- SI>V aligned1");  -- :1119 len=4 conv 1111,1111 -> 0000
    r_v3 := cS_110 - 5; chk(r_v3, "001", "- SI>V aligned2");  -- :1119 len=3 conv 110,101 -> 001
    r_v4 := cS_0011 - (-1); chk(r_v4, "0100", "- SI>V shift0");  -- :1119 len=4 conv 0011,1111 -> 0100
    r_v4 := cS_1111 - 5; chk(r_v4, "1010", "- SI>V shift1");  -- :1119 len=4 conv 1111,0101 -> 1010
    r_v3 := cS_110_a - 6; chk(r_v3, "000", "- SI>V shift2");  -- :1119 len=3 conv 110,110 -> 000
    r_v4 := cS_H0L1 - 3; chk(r_v4, "0110", "- SI>V H/L");  -- :1119 len=4 conv 1001,0011 -> 0110
    r_v4 := cS_0Z10 - (-1); chk(r_v4, "XXXX", "- SI>V meta-left");  -- :1119 len=4 conv XXXX,1111 -> XXXX
    r_s4 := 3 - cS_0011; chk(std_logic_vector(r_s4), "0000", "- IS aligned0");  -- :999 len=4 conv 0011,0011 -> 0000
    r_s4 := (-1) - cS_1111; chk(std_logic_vector(r_s4), "0000", "- IS aligned1");  -- :999 len=4 conv 1111,1111 -> 0000
    r_s3 := 5 - cS_110; chk(std_logic_vector(r_s3), "111", "- IS aligned2");  -- :999 len=3 conv 101,110 -> 111
    r_s4 := 3 - cS_1111; chk(std_logic_vector(r_s4), "0100", "- IS shift0");  -- :999 len=4 conv 0011,1111 -> 0100
    r_s3 := (-1) - cS_110_a; chk(std_logic_vector(r_s3), "001", "- IS shift1");  -- :999 len=3 conv 111,110 -> 001
    r_s5 := 5 - cS_00011; chk(std_logic_vector(r_s5), "00010", "- IS shift2");  -- :999 len=5 conv 00101,00011 -> 00010
    r_s4 := 100 - cS_0011; chk(std_logic_vector(r_s4), "0001", "- IS H/L");  -- :999 len=4 conv 0100,0011 -> 0001
    r_s4 := (-1) - cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "- IS meta-right");  -- :999 len=4 conv 1111,XXXX -> XXXX
    r_v4 := 3 - cS_0011; chk(r_v4, "0000", "- IS>V aligned0");  -- :1130 len=4 conv 0011,0011 -> 0000
    r_v4 := (-1) - cS_1111; chk(r_v4, "0000", "- IS>V aligned1");  -- :1130 len=4 conv 1111,1111 -> 0000
    r_v3 := 5 - cS_110; chk(r_v3, "111", "- IS>V aligned2");  -- :1130 len=3 conv 101,110 -> 111
    r_v4 := 3 - cS_1111; chk(r_v4, "0100", "- IS>V shift0");  -- :1130 len=4 conv 0011,1111 -> 0100
    r_v3 := (-1) - cS_110_a; chk(r_v3, "001", "- IS>V shift1");  -- :1130 len=3 conv 111,110 -> 001
    r_v5 := 5 - cS_00011; chk(r_v5, "00010", "- IS>V shift2");  -- :1130 len=5 conv 00101,00011 -> 00010
    r_v4 := 100 - cS_0011; chk(r_v4, "0001", "- IS>V H/L");  -- :1130 len=4 conv 0100,0011 -> 0001
    r_v4 := (-1) - cS_0Z10; chk(r_v4, "XXXX", "- IS>V meta-right");  -- :1130 len=4 conv 1111,XXXX -> XXXX
    r_u4 := cU_0011_a - '1'; chk(std_logic_vector(r_u4), "0010", "- UB aligned0");  -- :1009 len=5 conv 00011,00001 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 - '0'; chk(std_logic_vector(r_u4), "1111", "- UB aligned1");  -- :1009 len=5 conv 01111,00000 -> 1111 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101 - 'H'; chk(std_logic_vector(r_u3), "100", "- UB aligned2");  -- :1009 len=4 conv 0101,0001 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_0011 - '0'; chk(std_logic_vector(r_u4), "0011", "- UB shift0");  -- :1009 len=5 conv 00011,00000 -> 0011 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 - 'H'; chk(std_logic_vector(r_u4), "1110", "- UB shift1");  -- :1009 len=5 conv 01111,00001 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := cU_101_a - 'L'; chk(std_logic_vector(r_u3), "101", "- UB shift2");  -- :1009 len=4 conv 0101,0000 -> 101 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := cU_H0L1 - '1'; chk(std_logic_vector(r_u4), "1000", "- UB H/L");  -- :1009 len=5 conv 01001,00001 -> 1000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_01X0 - '0'; chk(std_logic_vector(r_u4), "XXXX", "- UB meta-left");  -- :1009 len=5 conv XXXXX,00000 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := cU_1111 - 'W'; chk(std_logic_vector(r_u4), "XXXX", "- UB meta-right");  -- :1009 len=5 conv 01111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_0011_a - '1'; chk(r_v4, "0010", "- UB>V aligned0");  -- :1141 len=5 conv 00011,00001 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 - '0'; chk(r_v4, "1111", "- UB>V aligned1");  -- :1141 len=5 conv 01111,00000 -> 1111 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101 - 'H'; chk(r_v3, "100", "- UB>V aligned2");  -- :1141 len=4 conv 0101,0001 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_0011 - '0'; chk(r_v4, "0011", "- UB>V shift0");  -- :1141 len=5 conv 00011,00000 -> 0011 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 - 'H'; chk(r_v4, "1110", "- UB>V shift1");  -- :1141 len=5 conv 01111,00001 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := cU_101_a - 'L'; chk(r_v3, "101", "- UB>V shift2");  -- :1141 len=4 conv 0101,0000 -> 101 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := cU_H0L1 - '1'; chk(r_v4, "1000", "- UB>V H/L");  -- :1141 len=5 conv 01001,00001 -> 1000 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_01X0 - '0'; chk(r_v4, "XXXX", "- UB>V meta-left");  -- :1141 len=5 conv XXXXX,00000 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := cU_1111 - 'W'; chk(r_v4, "XXXX", "- UB>V meta-right");  -- :1141 len=5 conv 01111,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := '1' - cU_0011; chk(std_logic_vector(r_u4), "1110", "- BU aligned0");  -- :1020 len=5 conv 00001,00011 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := '0' - cU_1111; chk(std_logic_vector(r_u4), "0001", "- BU aligned1");  -- :1020 len=5 conv 00000,01111 -> 0001 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := 'H' - cU_101; chk(std_logic_vector(r_u3), "100", "- BU aligned2");  -- :1020 len=4 conv 0001,0101 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u4 := '1' - cU_1111; chk(std_logic_vector(r_u4), "0010", "- BU shift0");  -- :1020 len=5 conv 00001,01111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u3 := '0' - cU_101_a; chk(std_logic_vector(r_u3), "011", "- BU shift1");  -- :1020 len=4 conv 0000,0101 -> 011 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_u5 := 'H' - cU_01111; chk(std_logic_vector(r_u5), "10010", "- BU shift2");  -- :1020 len=6 conv 000001,001111 -> 10010 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_u4 := 'H' - cU_0011; chk(std_logic_vector(r_u4), "1110", "- BU H/L");  -- :1020 len=5 conv 00001,00011 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := 'U' - cU_1111; chk(std_logic_vector(r_u4), "XXXX", "- BU meta-left");  -- :1020 len=5 conv XXXXX,01111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_u4 := '0' - cU_01X0; chk(std_logic_vector(r_u4), "XXXX", "- BU meta-right");  -- :1020 len=5 conv 00000,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := '1' - cU_0011; chk(r_v4, "1110", "- BU>V aligned0");  -- :1152 len=5 conv 00001,00011 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := '0' - cU_1111; chk(r_v4, "0001", "- BU>V aligned1");  -- :1152 len=5 conv 00000,01111 -> 0001 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := 'H' - cU_101; chk(r_v3, "100", "- BU>V aligned2");  -- :1152 len=4 conv 0001,0101 -> 100 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v4 := '1' - cU_1111; chk(r_v4, "0010", "- BU>V shift0");  -- :1152 len=5 conv 00001,01111 -> 0010 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v3 := '0' - cU_101_a; chk(r_v3, "011", "- BU>V shift1");  -- :1152 len=4 conv 0000,0101 -> 011 (CONV_UNSIGNED(.,len-1) keeps the low 3)
    r_v5 := 'H' - cU_01111; chk(r_v5, "10010", "- BU>V shift2");  -- :1152 len=6 conv 000001,001111 -> 10010 (CONV_UNSIGNED(.,len-1) keeps the low 5)
    r_v4 := 'H' - cU_0011; chk(r_v4, "1110", "- BU>V H/L");  -- :1152 len=5 conv 00001,00011 -> 1110 (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := 'U' - cU_1111; chk(r_v4, "XXXX", "- BU>V meta-left");  -- :1152 len=5 conv XXXXX,01111 -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_v4 := '0' - cU_01X0; chk(r_v4, "XXXX", "- BU>V meta-right");  -- :1152 len=5 conv 00000,XXXXX -> XXXX (CONV_UNSIGNED(.,len-1) keeps the low 4)
    r_s4 := cS_0011_a - '1'; chk(std_logic_vector(r_s4), "0010", "- SB aligned0");  -- :1031 len=4 conv 0011,0001 -> 0010
    r_s4 := cS_1111 - '0'; chk(std_logic_vector(r_s4), "1111", "- SB aligned1");  -- :1031 len=4 conv 1111,0000 -> 1111
    r_s3 := cS_110 - 'H'; chk(std_logic_vector(r_s3), "101", "- SB aligned2");  -- :1031 len=3 conv 110,001 -> 101
    r_s4 := cS_0011 - '0'; chk(std_logic_vector(r_s4), "0011", "- SB shift0");  -- :1031 len=4 conv 0011,0000 -> 0011
    r_s4 := cS_1111 - 'H'; chk(std_logic_vector(r_s4), "1110", "- SB shift1");  -- :1031 len=4 conv 1111,0001 -> 1110
    r_s3 := cS_110_a - 'L'; chk(std_logic_vector(r_s3), "110", "- SB shift2");  -- :1031 len=3 conv 110,000 -> 110
    r_s4 := cS_H0L1 - '1'; chk(std_logic_vector(r_s4), "1000", "- SB H/L");  -- :1031 len=4 conv 1001,0001 -> 1000
    r_s4 := cS_0Z10 - '0'; chk(std_logic_vector(r_s4), "XXXX", "- SB meta-left");  -- :1031 len=4 conv XXXX,0000 -> XXXX
    r_s4 := cS_1111 - 'X'; chk(std_logic_vector(r_s4), "XXXX", "- SB meta-right");  -- :1031 len=4 conv 1111,XXXX -> XXXX
    r_v4 := cS_0011_a - '1'; chk(r_v4, "0010", "- SB>V aligned0");  -- :1163 len=4 conv 0011,0001 -> 0010
    r_v4 := cS_1111 - '0'; chk(r_v4, "1111", "- SB>V aligned1");  -- :1163 len=4 conv 1111,0000 -> 1111
    r_v3 := cS_110 - 'H'; chk(r_v3, "101", "- SB>V aligned2");  -- :1163 len=3 conv 110,001 -> 101
    r_v4 := cS_0011 - '0'; chk(r_v4, "0011", "- SB>V shift0");  -- :1163 len=4 conv 0011,0000 -> 0011
    r_v4 := cS_1111 - 'H'; chk(r_v4, "1110", "- SB>V shift1");  -- :1163 len=4 conv 1111,0001 -> 1110
    r_v3 := cS_110_a - 'L'; chk(r_v3, "110", "- SB>V shift2");  -- :1163 len=3 conv 110,000 -> 110
    r_v4 := cS_H0L1 - '1'; chk(r_v4, "1000", "- SB>V H/L");  -- :1163 len=4 conv 1001,0001 -> 1000
    r_v4 := cS_0Z10 - '0'; chk(r_v4, "XXXX", "- SB>V meta-left");  -- :1163 len=4 conv XXXX,0000 -> XXXX
    r_v4 := cS_1111 - 'X'; chk(r_v4, "XXXX", "- SB>V meta-right");  -- :1163 len=4 conv 1111,XXXX -> XXXX
    r_s4 := '1' - cS_0011; chk(std_logic_vector(r_s4), "1110", "- BS aligned0");  -- :1041 len=4 conv 0001,0011 -> 1110
    r_s4 := '0' - cS_1111; chk(std_logic_vector(r_s4), "0001", "- BS aligned1");  -- :1041 len=4 conv 0000,1111 -> 0001
    r_s3 := 'H' - cS_110; chk(std_logic_vector(r_s3), "011", "- BS aligned2");  -- :1041 len=3 conv 001,110 -> 011
    r_s4 := '1' - cS_1111; chk(std_logic_vector(r_s4), "0010", "- BS shift0");  -- :1041 len=4 conv 0001,1111 -> 0010
    r_s3 := '0' - cS_110_a; chk(std_logic_vector(r_s3), "010", "- BS shift1");  -- :1041 len=3 conv 000,110 -> 010
    r_s5 := 'H' - cS_00011; chk(std_logic_vector(r_s5), "11110", "- BS shift2");  -- :1041 len=5 conv 00001,00011 -> 11110
    r_s4 := 'H' - cS_0011; chk(std_logic_vector(r_s4), "1110", "- BS H/L");  -- :1041 len=4 conv 0001,0011 -> 1110
    r_s4 := '-' - cS_1111; chk(std_logic_vector(r_s4), "XXXX", "- BS meta-left");  -- :1041 len=4 conv XXXX,1111 -> XXXX
    r_s4 := '0' - cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "- BS meta-right");  -- :1041 len=4 conv 0000,XXXX -> XXXX
    r_v4 := '1' - cS_0011; chk(r_v4, "1110", "- BS>V aligned0");  -- :1174 len=4 conv 0001,0011 -> 1110
    r_v4 := '0' - cS_1111; chk(r_v4, "0001", "- BS>V aligned1");  -- :1174 len=4 conv 0000,1111 -> 0001
    r_v3 := 'H' - cS_110; chk(r_v3, "011", "- BS>V aligned2");  -- :1174 len=3 conv 001,110 -> 011
    r_v4 := '1' - cS_1111; chk(r_v4, "0010", "- BS>V shift0");  -- :1174 len=4 conv 0001,1111 -> 0010
    r_v3 := '0' - cS_110_a; chk(r_v3, "010", "- BS>V shift1");  -- :1174 len=3 conv 000,110 -> 010
    r_v5 := 'H' - cS_00011; chk(r_v5, "11110", "- BS>V shift2");  -- :1174 len=5 conv 00001,00011 -> 11110
    r_v4 := 'H' - cS_0011; chk(r_v4, "1110", "- BS>V H/L");  -- :1174 len=4 conv 0001,0011 -> 1110
    r_v4 := '-' - cS_1111; chk(r_v4, "XXXX", "- BS>V meta-left");  -- :1174 len=4 conv XXXX,1111 -> XXXX
    r_v4 := '0' - cS_0Z10; chk(r_v4, "XXXX", "- BS>V meta-right");  -- :1174 len=4 conv 0000,XXXX -> XXXX
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_arith_3 ====
-- Synopsys STD_LOGIC_ARITH "+" and "-" with one UNSIGNED and one SIGNED operand (third_party/synopsys-ieee/std_logic_arith.vhdl, body :691-708,:816-838,:947-966,:1075-1096):
-- the UNSIGNED operand converts with CONV_SIGNED (zero extension, :2205) to max(Ll+1,Rl) / max(Ll,Rl+1) elements, then plus/minus (:489-541); result SIGNED or STD_LOGIC_VECTOR.
-- CHANGED RESULT expected: the projected package rejects these operators (FSIM-ELAB-067).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_3 is end entity;

architecture t of e2_audit_synopsys_arith_3 is
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_01111 : unsigned(4 downto 0) := "01111";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_101 : unsigned(2 downto 0) := "101";
  constant cU_101_a : unsigned(0 to 2) := "101";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
    variable r_s4 : signed(3 downto 0);
    variable r_s5 : signed(4 downto 0);
    variable r_s6 : signed(5 downto 0);
    variable r_v4 : std_logic_vector(3 downto 0);
    variable r_v5 : std_logic_vector(4 downto 0);
    variable r_v6 : std_logic_vector(5 downto 0);
  begin
    r_s5 := cU_0011_a + cS_0011; chk(std_logic_vector(r_s5), "00110", "+ US aligned0");  -- :691 len=5 conv 00011,00011 -> 00110
    r_s5 := cU_1111 + cS_1111; chk(std_logic_vector(r_s5), "01110", "+ US aligned1");  -- :691 len=5 conv 01111,11111 -> 01110
    r_s4 := cU_101 + cS_110; chk(std_logic_vector(r_s4), "0011", "+ US aligned2");  -- :691 len=4 conv 0101,1110 -> 0011
    r_s5 := cU_0011 + cS_1111; chk(std_logic_vector(r_s5), "00010", "+ US shift0");  -- :691 len=5 conv 00011,11111 -> 00010
    r_s5 := cU_1111 + cS_110_a; chk(std_logic_vector(r_s5), "01101", "+ US shift1");  -- :691 len=5 conv 01111,11110 -> 01101
    r_s5 := cU_101_a + cS_00011; chk(std_logic_vector(r_s5), "01000", "+ US shift2");  -- :691 len=5 conv 00101,00011 -> 01000
    r_s5 := cU_H0L1 + cS_0011; chk(std_logic_vector(r_s5), "01100", "+ US H/L");  -- :691 len=5 conv 01001,00011 -> 01100
    r_s5 := cU_01X0 + cS_1111; chk(std_logic_vector(r_s5), "XXXXX", "+ US meta-left");  -- :691 len=5 conv XXXXX,11111 -> XXXXX
    r_s5 := cU_1111 + cS_0Z10; chk(std_logic_vector(r_s5), "XXXXX", "+ US meta-right");  -- :691 len=5 conv 01111,XXXXX -> XXXXX
    r_v5 := cU_0011_a + cS_0011; chk(r_v5, "00110", "+ US>V aligned0");  -- :816 len=5 conv 00011,00011 -> 00110
    r_v5 := cU_1111 + cS_1111; chk(r_v5, "01110", "+ US>V aligned1");  -- :816 len=5 conv 01111,11111 -> 01110
    r_v4 := cU_101 + cS_110; chk(r_v4, "0011", "+ US>V aligned2");  -- :816 len=4 conv 0101,1110 -> 0011
    r_v5 := cU_0011 + cS_1111; chk(r_v5, "00010", "+ US>V shift0");  -- :816 len=5 conv 00011,11111 -> 00010
    r_v5 := cU_1111 + cS_110_a; chk(r_v5, "01101", "+ US>V shift1");  -- :816 len=5 conv 01111,11110 -> 01101
    r_v5 := cU_101_a + cS_00011; chk(r_v5, "01000", "+ US>V shift2");  -- :816 len=5 conv 00101,00011 -> 01000
    r_v5 := cU_H0L1 + cS_0011; chk(r_v5, "01100", "+ US>V H/L");  -- :816 len=5 conv 01001,00011 -> 01100
    r_v5 := cU_01X0 + cS_1111; chk(r_v5, "XXXXX", "+ US>V meta-left");  -- :816 len=5 conv XXXXX,11111 -> XXXXX
    r_v5 := cU_1111 + cS_0Z10; chk(r_v5, "XXXXX", "+ US>V meta-right");  -- :816 len=5 conv 01111,XXXXX -> XXXXX
    r_s5 := cS_0011_a + cU_0011; chk(std_logic_vector(r_s5), "00110", "+ SU aligned0");  -- :701 len=5 conv 00011,00011 -> 00110
    r_s5 := cS_1111 + cU_1111; chk(std_logic_vector(r_s5), "01110", "+ SU aligned1");  -- :701 len=5 conv 11111,01111 -> 01110
    r_s4 := cS_110 + cU_101; chk(std_logic_vector(r_s4), "0011", "+ SU aligned2");  -- :701 len=4 conv 1110,0101 -> 0011
    r_s5 := cS_0011 + cU_1111; chk(std_logic_vector(r_s5), "10010", "+ SU shift0");  -- :701 len=5 conv 00011,01111 -> 10010
    r_s4 := cS_1111 + cU_101_a; chk(std_logic_vector(r_s4), "0100", "+ SU shift1");  -- :701 len=4 conv 1111,0101 -> 0100
    r_s6 := cS_110_a + cU_01111; chk(std_logic_vector(r_s6), "001101", "+ SU shift2");  -- :701 len=6 conv 111110,001111 -> 001101
    r_s5 := cS_H0L1 + cU_0011; chk(std_logic_vector(r_s5), "11100", "+ SU H/L");  -- :701 len=5 conv 11001,00011 -> 11100
    r_s5 := cS_0Z10 + cU_1111; chk(std_logic_vector(r_s5), "XXXXX", "+ SU meta-left");  -- :701 len=5 conv XXXXX,01111 -> XXXXX
    r_s5 := cS_1111 + cU_01X0; chk(std_logic_vector(r_s5), "XXXXX", "+ SU meta-right");  -- :701 len=5 conv 11111,XXXXX -> XXXXX
    r_v5 := cS_0011_a + cU_0011; chk(r_v5, "00110", "+ SU>V aligned0");  -- :827 len=5 conv 00011,00011 -> 00110
    r_v5 := cS_1111 + cU_1111; chk(r_v5, "01110", "+ SU>V aligned1");  -- :827 len=5 conv 11111,01111 -> 01110
    r_v4 := cS_110 + cU_101; chk(r_v4, "0011", "+ SU>V aligned2");  -- :827 len=4 conv 1110,0101 -> 0011
    r_v5 := cS_0011 + cU_1111; chk(r_v5, "10010", "+ SU>V shift0");  -- :827 len=5 conv 00011,01111 -> 10010
    r_v4 := cS_1111 + cU_101_a; chk(r_v4, "0100", "+ SU>V shift1");  -- :827 len=4 conv 1111,0101 -> 0100
    r_v6 := cS_110_a + cU_01111; chk(r_v6, "001101", "+ SU>V shift2");  -- :827 len=6 conv 111110,001111 -> 001101
    r_v5 := cS_H0L1 + cU_0011; chk(r_v5, "11100", "+ SU>V H/L");  -- :827 len=5 conv 11001,00011 -> 11100
    r_v5 := cS_0Z10 + cU_1111; chk(r_v5, "XXXXX", "+ SU>V meta-left");  -- :827 len=5 conv XXXXX,01111 -> XXXXX
    r_v5 := cS_1111 + cU_01X0; chk(r_v5, "XXXXX", "+ SU>V meta-right");  -- :827 len=5 conv 11111,XXXXX -> XXXXX
    r_s5 := cU_0011_a - cS_0011; chk(std_logic_vector(r_s5), "00000", "- US aligned0");  -- :947 len=5 conv 00011,00011 -> 00000
    r_s5 := cU_1111 - cS_1111; chk(std_logic_vector(r_s5), "10000", "- US aligned1");  -- :947 len=5 conv 01111,11111 -> 10000
    r_s4 := cU_101 - cS_110; chk(std_logic_vector(r_s4), "0111", "- US aligned2");  -- :947 len=4 conv 0101,1110 -> 0111
    r_s5 := cU_0011 - cS_1111; chk(std_logic_vector(r_s5), "00100", "- US shift0");  -- :947 len=5 conv 00011,11111 -> 00100
    r_s5 := cU_1111 - cS_110_a; chk(std_logic_vector(r_s5), "10001", "- US shift1");  -- :947 len=5 conv 01111,11110 -> 10001
    r_s5 := cU_101_a - cS_00011; chk(std_logic_vector(r_s5), "00010", "- US shift2");  -- :947 len=5 conv 00101,00011 -> 00010
    r_s5 := cU_H0L1 - cS_0011; chk(std_logic_vector(r_s5), "00110", "- US H/L");  -- :947 len=5 conv 01001,00011 -> 00110
    r_s5 := cU_01X0 - cS_1111; chk(std_logic_vector(r_s5), "XXXXX", "- US meta-left");  -- :947 len=5 conv XXXXX,11111 -> XXXXX
    r_s5 := cU_1111 - cS_0Z10; chk(std_logic_vector(r_s5), "XXXXX", "- US meta-right");  -- :947 len=5 conv 01111,XXXXX -> XXXXX
    r_v5 := cU_0011_a - cS_0011; chk(r_v5, "00000", "- US>V aligned0");  -- :1075 len=5 conv 00011,00011 -> 00000
    r_v5 := cU_1111 - cS_1111; chk(r_v5, "10000", "- US>V aligned1");  -- :1075 len=5 conv 01111,11111 -> 10000
    r_v4 := cU_101 - cS_110; chk(r_v4, "0111", "- US>V aligned2");  -- :1075 len=4 conv 0101,1110 -> 0111
    r_v5 := cU_0011 - cS_1111; chk(r_v5, "00100", "- US>V shift0");  -- :1075 len=5 conv 00011,11111 -> 00100
    r_v5 := cU_1111 - cS_110_a; chk(r_v5, "10001", "- US>V shift1");  -- :1075 len=5 conv 01111,11110 -> 10001
    r_v5 := cU_101_a - cS_00011; chk(r_v5, "00010", "- US>V shift2");  -- :1075 len=5 conv 00101,00011 -> 00010
    r_v5 := cU_H0L1 - cS_0011; chk(r_v5, "00110", "- US>V H/L");  -- :1075 len=5 conv 01001,00011 -> 00110
    r_v5 := cU_01X0 - cS_1111; chk(r_v5, "XXXXX", "- US>V meta-left");  -- :1075 len=5 conv XXXXX,11111 -> XXXXX
    r_v5 := cU_1111 - cS_0Z10; chk(r_v5, "XXXXX", "- US>V meta-right");  -- :1075 len=5 conv 01111,XXXXX -> XXXXX
    r_s5 := cS_0011_a - cU_0011; chk(std_logic_vector(r_s5), "00000", "- SU aligned0");  -- :957 len=5 conv 00011,00011 -> 00000
    r_s5 := cS_1111 - cU_1111; chk(std_logic_vector(r_s5), "10000", "- SU aligned1");  -- :957 len=5 conv 11111,01111 -> 10000
    r_s4 := cS_110 - cU_101; chk(std_logic_vector(r_s4), "1001", "- SU aligned2");  -- :957 len=4 conv 1110,0101 -> 1001
    r_s5 := cS_0011 - cU_1111; chk(std_logic_vector(r_s5), "10100", "- SU shift0");  -- :957 len=5 conv 00011,01111 -> 10100
    r_s4 := cS_1111 - cU_101_a; chk(std_logic_vector(r_s4), "1010", "- SU shift1");  -- :957 len=4 conv 1111,0101 -> 1010
    r_s6 := cS_110_a - cU_01111; chk(std_logic_vector(r_s6), "101111", "- SU shift2");  -- :957 len=6 conv 111110,001111 -> 101111
    r_s5 := cS_H0L1 - cU_0011; chk(std_logic_vector(r_s5), "10110", "- SU H/L");  -- :957 len=5 conv 11001,00011 -> 10110
    r_s5 := cS_0Z10 - cU_1111; chk(std_logic_vector(r_s5), "XXXXX", "- SU meta-left");  -- :957 len=5 conv XXXXX,01111 -> XXXXX
    r_s5 := cS_1111 - cU_01X0; chk(std_logic_vector(r_s5), "XXXXX", "- SU meta-right");  -- :957 len=5 conv 11111,XXXXX -> XXXXX
    r_v5 := cS_0011_a - cU_0011; chk(r_v5, "00000", "- SU>V aligned0");  -- :1086 len=5 conv 00011,00011 -> 00000
    r_v5 := cS_1111 - cU_1111; chk(r_v5, "10000", "- SU>V aligned1");  -- :1086 len=5 conv 11111,01111 -> 10000
    r_v4 := cS_110 - cU_101; chk(r_v4, "1001", "- SU>V aligned2");  -- :1086 len=4 conv 1110,0101 -> 1001
    r_v5 := cS_0011 - cU_1111; chk(r_v5, "10100", "- SU>V shift0");  -- :1086 len=5 conv 00011,01111 -> 10100
    r_v4 := cS_1111 - cU_101_a; chk(r_v4, "1010", "- SU>V shift1");  -- :1086 len=4 conv 1111,0101 -> 1010
    r_v6 := cS_110_a - cU_01111; chk(r_v6, "101111", "- SU>V shift2");  -- :1086 len=6 conv 111110,001111 -> 101111
    r_v5 := cS_H0L1 - cU_0011; chk(r_v5, "10110", "- SU>V H/L");  -- :1086 len=5 conv 11001,00011 -> 10110
    r_v5 := cS_0Z10 - cU_1111; chk(r_v5, "XXXXX", "- SU>V meta-left");  -- :1086 len=5 conv XXXXX,01111 -> XXXXX
    r_v5 := cS_1111 - cU_01X0; chk(r_v5, "XXXXX", "- SU>V meta-right");  -- :1086 len=5 conv 11111,XXXXX -> XXXXX
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_arith_4 ====
-- Synopsys STD_LOGIC_ARITH "*" on UNSIGNED*UNSIGNED and SIGNED*SIGNED (third_party/synopsys-ieee/std_logic_arith.vhdl :601-669, mult :414-486):
-- result length is L'length+R'length (mult(A,B) returns (A'length+B'length-1 downto 0), :428,:458); a metavalue operand gives all X (CONV_* :2118-2243, mult :437,:467); signed mult sign-magnitude :441-455.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_4 is end entity;

architecture t of e2_audit_synopsys_arith_4 is
  constant cS_0000 : signed(3 downto 0) := "0000";
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_1000 : signed(3 downto 0) := "1000";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0000 : unsigned(3 downto 0) := "0000";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_0110 : unsigned(3 downto 0) := "0110";
  constant cU_01111 : unsigned(4 downto 0) := "01111";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_101 : unsigned(2 downto 0) := "101";
  constant cU_101_a : unsigned(0 to 2) := "101";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
    variable r_s6 : signed(5 downto 0);
    variable r_s7 : signed(6 downto 0);
    variable r_s8 : signed(7 downto 0);
    variable r_u6 : unsigned(5 downto 0);
    variable r_u7 : unsigned(6 downto 0);
    variable r_u8 : unsigned(7 downto 0);
    variable r_v6 : std_logic_vector(5 downto 0);
    variable r_v7 : std_logic_vector(6 downto 0);
    variable r_v8 : std_logic_vector(7 downto 0);
  begin
    r_u8 := cU_0011_a * cU_0011; chk(std_logic_vector(r_u8), "00001001", "* UU aligned0");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 00001001
    r_u8 := cU_1111 * cU_1111; chk(std_logic_vector(r_u8), "11100001", "* UU aligned1");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 11100001
    r_u6 := cU_101 * cU_101; chk(std_logic_vector(r_u6), "011001", "* UU aligned2");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 011001
    r_u8 := cU_0011 * cU_1111; chk(std_logic_vector(r_u8), "00101101", "* UU shift0");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 00101101
    r_u7 := cU_1111 * cU_101_a; chk(std_logic_vector(r_u7), "1001011", "* UU shift1");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 1001011
    r_u8 := cU_101_a * cU_01111; chk(std_logic_vector(r_u8), "01001011", "* UU shift2");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 01001011
    r_u8 := cU_H0L1 * cU_0011; chk(std_logic_vector(r_u8), "00011011", "* UU H/L");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 00011011
    r_u8 := cU_01X0 * cU_1111; chk(std_logic_vector(r_u8), "XXXXXXXX", "* UU meta-left");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_u8 := cU_1111 * cU_01X0; chk(std_logic_vector(r_u8), "XXXXXXXX", "* UU meta-right");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_u8 := cU_0000 * cU_1111; chk(std_logic_vector(r_u8), "00000000", "* UU edge-a");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_u8 := cU_1111 * cU_0110; chk(std_logic_vector(r_u8), "01011010", "* UU edge-b");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 01011010
    r_u8 := cU_0110 * cU_0000; chk(std_logic_vector(r_u8), "00000000", "* UU edge-c");  -- :609 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_v8 := cU_0011_a * cU_0011; chk(r_v8, "00001001", "* UU>V aligned0");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 00001001
    r_v8 := cU_1111 * cU_1111; chk(r_v8, "11100001", "* UU>V aligned1");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 11100001
    r_v6 := cU_101 * cU_101; chk(r_v6, "011001", "* UU>V aligned2");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 011001
    r_v8 := cU_0011 * cU_1111; chk(r_v8, "00101101", "* UU>V shift0");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 00101101
    r_v7 := cU_1111 * cU_101_a; chk(r_v7, "1001011", "* UU>V shift1");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 1001011
    r_v8 := cU_101_a * cU_01111; chk(r_v8, "01001011", "* UU>V shift2");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 01001011
    r_v8 := cU_H0L1 * cU_0011; chk(r_v8, "00011011", "* UU>V H/L");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 00011011
    r_v8 := cU_01X0 * cU_1111; chk(r_v8, "XXXXXXXX", "* UU>V meta-left");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_v8 := cU_1111 * cU_01X0; chk(r_v8, "XXXXXXXX", "* UU>V meta-right");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_v8 := cU_0000 * cU_1111; chk(r_v8, "00000000", "* UU>V edge-a");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_v8 := cU_1111 * cU_0110; chk(r_v8, "01011010", "* UU>V edge-b");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 01011010
    r_v8 := cU_0110 * cU_0000; chk(r_v8, "00000000", "* UU>V edge-c");  -- :643 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_s8 := cS_0011_a * cS_0011; chk(std_logic_vector(r_s8), "00001001", "* SS aligned0");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 00001001
    r_s8 := cS_1111 * cS_1111; chk(std_logic_vector(r_s8), "00000001", "* SS aligned1");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 00000001
    r_s6 := cS_110 * cS_110; chk(std_logic_vector(r_s6), "000100", "* SS aligned2");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 000100
    r_s8 := cS_0011 * cS_1111; chk(std_logic_vector(r_s8), "11111101", "* SS shift0");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 11111101
    r_s7 := cS_1111 * cS_110_a; chk(std_logic_vector(r_s7), "0000010", "* SS shift1");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 0000010
    r_s8 := cS_110_a * cS_00011; chk(std_logic_vector(r_s8), "11111010", "* SS shift2");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 11111010
    r_s8 := cS_H0L1 * cS_0011; chk(std_logic_vector(r_s8), "11101011", "* SS H/L");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 11101011
    r_s8 := cS_0Z10 * cS_1111; chk(std_logic_vector(r_s8), "XXXXXXXX", "* SS meta-left");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_s8 := cS_1111 * cS_0Z10; chk(std_logic_vector(r_s8), "XXXXXXXX", "* SS meta-right");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_s8 := cS_1000 * cS_0000; chk(std_logic_vector(r_s8), "00000000", "* SS edge-a");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_s8 := cS_0000 * cS_1111; chk(std_logic_vector(r_s8), "00000000", "* SS edge-b");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_s8 := cS_1111 * cS_1000; chk(std_logic_vector(r_s8), "00001000", "* SS edge-c");  -- :601 mult(CONV(L),CONV(R)) :414-480 -> 00001000
    r_v8 := cS_0011_a * cS_0011; chk(r_v8, "00001001", "* SS>V aligned0");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 00001001
    r_v8 := cS_1111 * cS_1111; chk(r_v8, "00000001", "* SS>V aligned1");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 00000001
    r_v6 := cS_110 * cS_110; chk(r_v6, "000100", "* SS>V aligned2");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 000100
    r_v8 := cS_0011 * cS_1111; chk(r_v8, "11111101", "* SS>V shift0");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 11111101
    r_v7 := cS_1111 * cS_110_a; chk(r_v7, "0000010", "* SS>V shift1");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 0000010
    r_v8 := cS_110_a * cS_00011; chk(r_v8, "11111010", "* SS>V shift2");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 11111010
    r_v8 := cS_H0L1 * cS_0011; chk(r_v8, "11101011", "* SS>V H/L");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 11101011
    r_v8 := cS_0Z10 * cS_1111; chk(r_v8, "XXXXXXXX", "* SS>V meta-left");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_v8 := cS_1111 * cS_0Z10; chk(r_v8, "XXXXXXXX", "* SS>V meta-right");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXX
    r_v8 := cS_1000 * cS_0000; chk(r_v8, "00000000", "* SS>V edge-a");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_v8 := cS_0000 * cS_1111; chk(r_v8, "00000000", "* SS>V edge-b");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 00000000
    r_v8 := cS_1111 * cS_1000; chk(r_v8, "00001000", "* SS>V edge-c");  -- :634 mult(CONV(L),CONV(R)) :414-480 -> 00001000
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_arith_5 ====
-- Synopsys STD_LOGIC_ARITH "*" with one UNSIGNED and one SIGNED operand (:617-632,:652-669): the UNSIGNED operand converts with CONV_SIGNED to length+1 (zero extension), result length L'length+R'length+1.
-- CHANGED RESULT expected: the projected package rejects these operators (FSIM-ELAB-067).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_5 is end entity;

architecture t of e2_audit_synopsys_arith_5 is
  constant cS_0000 : signed(3 downto 0) := "0000";
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_1000 : signed(3 downto 0) := "1000";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0000 : unsigned(3 downto 0) := "0000";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_0110 : unsigned(3 downto 0) := "0110";
  constant cU_01111 : unsigned(4 downto 0) := "01111";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_101 : unsigned(2 downto 0) := "101";
  constant cU_101_a : unsigned(0 to 2) := "101";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
    variable r_s7 : signed(6 downto 0);
    variable r_s8 : signed(7 downto 0);
    variable r_s9 : signed(8 downto 0);
    variable r_v7 : std_logic_vector(6 downto 0);
    variable r_v8 : std_logic_vector(7 downto 0);
    variable r_v9 : std_logic_vector(8 downto 0);
  begin
    r_s9 := cU_0011_a * cS_0011; chk(std_logic_vector(r_s9), "000001001", "* US aligned0");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 000001001
    r_s9 := cU_1111 * cS_1111; chk(std_logic_vector(r_s9), "111110001", "* US aligned1");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_s7 := cU_101 * cS_110; chk(std_logic_vector(r_s7), "1110110", "* US aligned2");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 1110110
    r_s9 := cU_0011 * cS_1111; chk(std_logic_vector(r_s9), "111111101", "* US shift0");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 111111101
    r_s8 := cU_1111 * cS_110_a; chk(std_logic_vector(r_s8), "11100010", "* US shift1");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 11100010
    r_s9 := cU_101_a * cS_00011; chk(std_logic_vector(r_s9), "000001111", "* US shift2");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 000001111
    r_s9 := cU_H0L1 * cS_0011; chk(std_logic_vector(r_s9), "000011011", "* US H/L");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 000011011
    r_s9 := cU_01X0 * cS_1111; chk(std_logic_vector(r_s9), "XXXXXXXXX", "* US meta-left");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_s9 := cU_1111 * cS_0Z10; chk(std_logic_vector(r_s9), "XXXXXXXXX", "* US meta-right");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_s9 := cU_0000 * cS_0000; chk(std_logic_vector(r_s9), "000000000", "* US edge-a");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    r_s9 := cU_1111 * cS_1111; chk(std_logic_vector(r_s9), "111110001", "* US edge-b");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_s9 := cU_0110 * cS_1000; chk(std_logic_vector(r_s9), "111010000", "* US edge-c");  -- :617 mult(CONV(L),CONV(R)) :414-480 -> 111010000
    r_v9 := cU_0011_a * cS_0011; chk(r_v9, "000001001", "* US>V aligned0");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 000001001
    r_v9 := cU_1111 * cS_1111; chk(r_v9, "111110001", "* US>V aligned1");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_v7 := cU_101 * cS_110; chk(r_v7, "1110110", "* US>V aligned2");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 1110110
    r_v9 := cU_0011 * cS_1111; chk(r_v9, "111111101", "* US>V shift0");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 111111101
    r_v8 := cU_1111 * cS_110_a; chk(r_v8, "11100010", "* US>V shift1");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 11100010
    r_v9 := cU_101_a * cS_00011; chk(r_v9, "000001111", "* US>V shift2");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 000001111
    r_v9 := cU_H0L1 * cS_0011; chk(r_v9, "000011011", "* US>V H/L");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 000011011
    r_v9 := cU_01X0 * cS_1111; chk(r_v9, "XXXXXXXXX", "* US>V meta-left");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_v9 := cU_1111 * cS_0Z10; chk(r_v9, "XXXXXXXXX", "* US>V meta-right");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_v9 := cU_0000 * cS_0000; chk(r_v9, "000000000", "* US>V edge-a");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    r_v9 := cU_1111 * cS_1111; chk(r_v9, "111110001", "* US>V edge-b");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_v9 := cU_0110 * cS_1000; chk(r_v9, "111010000", "* US>V edge-c");  -- :652 mult(CONV(L),CONV(R)) :414-480 -> 111010000
    r_s9 := cS_0011_a * cU_0011; chk(std_logic_vector(r_s9), "000001001", "* SU aligned0");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 000001001
    r_s9 := cS_1111 * cU_1111; chk(std_logic_vector(r_s9), "111110001", "* SU aligned1");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_s7 := cS_110 * cU_101; chk(std_logic_vector(r_s7), "1110110", "* SU aligned2");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 1110110
    r_s9 := cS_0011 * cU_1111; chk(std_logic_vector(r_s9), "000101101", "* SU shift0");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 000101101
    r_s8 := cS_1111 * cU_101_a; chk(std_logic_vector(r_s8), "11111011", "* SU shift1");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 11111011
    r_s9 := cS_110_a * cU_01111; chk(std_logic_vector(r_s9), "111100010", "* SU shift2");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 111100010
    r_s9 := cS_H0L1 * cU_0011; chk(std_logic_vector(r_s9), "111101011", "* SU H/L");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 111101011
    r_s9 := cS_0Z10 * cU_1111; chk(std_logic_vector(r_s9), "XXXXXXXXX", "* SU meta-left");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_s9 := cS_1111 * cU_01X0; chk(std_logic_vector(r_s9), "XXXXXXXXX", "* SU meta-right");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_s9 := cS_1000 * cU_1111; chk(std_logic_vector(r_s9), "110001000", "* SU edge-a");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 110001000
    r_s9 := cS_0000 * cU_0110; chk(std_logic_vector(r_s9), "000000000", "* SU edge-b");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    r_s9 := cS_1111 * cU_0000; chk(std_logic_vector(r_s9), "000000000", "* SU edge-c");  -- :625 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    r_v9 := cS_0011_a * cU_0011; chk(r_v9, "000001001", "* SU>V aligned0");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 000001001
    r_v9 := cS_1111 * cU_1111; chk(r_v9, "111110001", "* SU>V aligned1");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 111110001
    r_v7 := cS_110 * cU_101; chk(r_v7, "1110110", "* SU>V aligned2");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 1110110
    r_v9 := cS_0011 * cU_1111; chk(r_v9, "000101101", "* SU>V shift0");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 000101101
    r_v8 := cS_1111 * cU_101_a; chk(r_v8, "11111011", "* SU>V shift1");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 11111011
    r_v9 := cS_110_a * cU_01111; chk(r_v9, "111100010", "* SU>V shift2");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 111100010
    r_v9 := cS_H0L1 * cU_0011; chk(r_v9, "111101011", "* SU>V H/L");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 111101011
    r_v9 := cS_0Z10 * cU_1111; chk(r_v9, "XXXXXXXXX", "* SU>V meta-left");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_v9 := cS_1111 * cU_01X0; chk(r_v9, "XXXXXXXXX", "* SU>V meta-right");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> XXXXXXXXX
    r_v9 := cS_1000 * cU_1111; chk(r_v9, "110001000", "* SU>V edge-a");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 110001000
    r_v9 := cS_0000 * cU_0110; chk(r_v9, "000000000", "* SU>V edge-b");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    r_v9 := cS_1111 * cU_0000; chk(r_v9, "000000000", "* SU>V edge-c");  -- :661 mult(CONV(L),CONV(R)) :414-480 -> 000000000
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_arith_6 ====
-- Synopsys STD_LOGIC_ARITH unary "+", "-" and "ABS" (third_party/synopsys-ieee/std_logic_arith.vhdl :1187-1255):
-- unary + returns its operand unchanged, metavalues included (:1187-1199,:1220-1232); "-" is 0 - L (:1201,:1234); ABS returns L unchanged when L(left) is '0' or 'L' (raw, other elements included) else 0 - L (:1209,:1244).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_6 is end entity;

architecture t of e2_audit_synopsys_arith_6 is
  constant cS_0 : signed(0 downto 0) := "0";
  constant cS_0000 : signed(3 downto 0) := "0000";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0101 : signed(3 downto 0) := "0101";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_1 : signed(0 downto 0) := "1";
  constant cS_1000 : signed(3 downto 0) := "1000";
  constant cS_1011 : signed(3 downto 0) := "1011";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H : signed(0 downto 0) := "H";
  constant cS_H011 : signed(3 downto 0) := "H011";
  constant cS_L : signed(0 downto 0) := "L";
  constant cS_L1X0 : signed(3 downto 0) := "L1X0";
  constant cS_U000 : signed(3 downto 0) := "U000";
  constant cS_X011 : signed(3 downto 0) := "X011";
  constant cU_0110 : unsigned(3 downto 0) := "0110";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant cU_Z : unsigned(0 downto 0) := "Z";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
    variable r_s1 : signed(0 downto 0);
    variable r_s4 : signed(3 downto 0);
    variable r_u1 : unsigned(0 downto 0);
    variable r_u4 : unsigned(3 downto 0);
    variable r_v1 : std_logic_vector(0 downto 0);
    variable r_v4 : std_logic_vector(3 downto 0);
  begin
    r_s4 := - cS_0011; chk(std_logic_vector(r_s4), "1101", "- S 0011");  -- :1201 0 - L: CONV_SIGNED(L,4)=0011 -> 1101
    r_v4 := - cS_0011; chk(r_v4, "1101", "- S>V 0011");  -- :1234 tmp := 0 - L -> 1101
    r_s4 := abs cS_0011; chk(std_logic_vector(r_s4), "0011", "abs S 0011");  -- :1209 sign element 0 is 0/L: returned unchanged
    r_v4 := abs cS_0011; chk(r_v4, "0011", "abs S>V 0011");  -- :1244 sign element 0 is 0/L: returned unchanged
    r_s4 := + cS_0011; chk(std_logic_vector(r_s4), "0011", "+ S 0011");  -- :1194 unchanged
    r_v4 := + cS_0011; chk(r_v4, "0011", "+ S>V 0011");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_1000; chk(std_logic_vector(r_s4), "1000", "- S 1000");  -- :1201 0 - L: CONV_SIGNED(L,4)=1000 -> 1000
    r_v4 := - cS_1000; chk(r_v4, "1000", "- S>V 1000");  -- :1234 tmp := 0 - L -> 1000
    r_s4 := abs cS_1000; chk(std_logic_vector(r_s4), "1000", "abs S 1000");  -- :1209 0 - L = 1000
    r_v4 := abs cS_1000; chk(r_v4, "1000", "abs S>V 1000");  -- :1244 0 - L = 1000
    r_s4 := + cS_1000; chk(std_logic_vector(r_s4), "1000", "+ S 1000");  -- :1194 unchanged
    r_v4 := + cS_1000; chk(r_v4, "1000", "+ S>V 1000");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_0000; chk(std_logic_vector(r_s4), "0000", "- S 0000");  -- :1201 0 - L: CONV_SIGNED(L,4)=0000 -> 0000
    r_v4 := - cS_0000; chk(r_v4, "0000", "- S>V 0000");  -- :1234 tmp := 0 - L -> 0000
    r_s4 := abs cS_0000; chk(std_logic_vector(r_s4), "0000", "abs S 0000");  -- :1209 sign element 0 is 0/L: returned unchanged
    r_v4 := abs cS_0000; chk(r_v4, "0000", "abs S>V 0000");  -- :1244 sign element 0 is 0/L: returned unchanged
    r_s4 := + cS_0000; chk(std_logic_vector(r_s4), "0000", "+ S 0000");  -- :1194 unchanged
    r_v4 := + cS_0000; chk(r_v4, "0000", "+ S>V 0000");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_1111; chk(std_logic_vector(r_s4), "0001", "- S 1111");  -- :1201 0 - L: CONV_SIGNED(L,4)=1111 -> 0001
    r_v4 := - cS_1111; chk(r_v4, "0001", "- S>V 1111");  -- :1234 tmp := 0 - L -> 0001
    r_s4 := abs cS_1111; chk(std_logic_vector(r_s4), "0001", "abs S 1111");  -- :1209 0 - L = 0001
    r_v4 := abs cS_1111; chk(r_v4, "0001", "abs S>V 1111");  -- :1244 0 - L = 0001
    r_s4 := + cS_1111; chk(std_logic_vector(r_s4), "1111", "+ S 1111");  -- :1194 unchanged
    r_v4 := + cS_1111; chk(r_v4, "1111", "+ S>V 1111");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_0101; chk(std_logic_vector(r_s4), "1011", "- S 0101");  -- :1201 0 - L: CONV_SIGNED(L,4)=0101 -> 1011
    r_v4 := - cS_0101; chk(r_v4, "1011", "- S>V 0101");  -- :1234 tmp := 0 - L -> 1011
    r_s4 := abs cS_0101; chk(std_logic_vector(r_s4), "0101", "abs S 0101");  -- :1209 sign element 0 is 0/L: returned unchanged
    r_v4 := abs cS_0101; chk(r_v4, "0101", "abs S>V 0101");  -- :1244 sign element 0 is 0/L: returned unchanged
    r_s4 := + cS_0101; chk(std_logic_vector(r_s4), "0101", "+ S 0101");  -- :1194 unchanged
    r_v4 := + cS_0101; chk(r_v4, "0101", "+ S>V 0101");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_1011; chk(std_logic_vector(r_s4), "0101", "- S 1011");  -- :1201 0 - L: CONV_SIGNED(L,4)=1011 -> 0101
    r_v4 := - cS_1011; chk(r_v4, "0101", "- S>V 1011");  -- :1234 tmp := 0 - L -> 0101
    r_s4 := abs cS_1011; chk(std_logic_vector(r_s4), "0101", "abs S 1011");  -- :1209 0 - L = 0101
    r_v4 := abs cS_1011; chk(r_v4, "0101", "abs S>V 1011");  -- :1244 0 - L = 0101
    r_s4 := + cS_1011; chk(std_logic_vector(r_s4), "1011", "+ S 1011");  -- :1194 unchanged
    r_v4 := + cS_1011; chk(r_v4, "1011", "+ S>V 1011");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_H011; chk(std_logic_vector(r_s4), "0101", "- S H011");  -- :1201 0 - L: CONV_SIGNED(L,4)=1011 -> 0101
    r_v4 := - cS_H011; chk(r_v4, "0101", "- S>V H011");  -- :1234 tmp := 0 - L -> 0101
    r_s4 := abs cS_H011; chk(std_logic_vector(r_s4), "0101", "abs S H011");  -- :1209 0 - L = 0101
    r_v4 := abs cS_H011; chk(r_v4, "0101", "abs S>V H011");  -- :1244 0 - L = 0101
    r_s4 := + cS_H011; chk(std_logic_vector(r_s4), "H011", "+ S H011");  -- :1194 unchanged
    r_v4 := + cS_H011; chk(r_v4, "H011", "+ S>V H011");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_L1X0; chk(std_logic_vector(r_s4), "XXXX", "- S L1X0");  -- :1201 0 - L: CONV_SIGNED(L,4)=XXXX -> XXXX
    r_v4 := - cS_L1X0; chk(r_v4, "XXXX", "- S>V L1X0");  -- :1234 tmp := 0 - L -> XXXX
    r_s4 := abs cS_L1X0; chk(std_logic_vector(r_s4), "L1X0", "abs S L1X0");  -- :1209 sign element L is 0/L: returned unchanged
    r_v4 := abs cS_L1X0; chk(r_v4, "L1X0", "abs S>V L1X0");  -- :1244 sign element L is 0/L: returned unchanged
    r_s4 := + cS_L1X0; chk(std_logic_vector(r_s4), "L1X0", "+ S L1X0");  -- :1194 unchanged
    r_v4 := + cS_L1X0; chk(r_v4, "L1X0", "+ S>V L1X0");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_X011; chk(std_logic_vector(r_s4), "XXXX", "- S X011");  -- :1201 0 - L: CONV_SIGNED(L,4)=XXXX -> XXXX
    r_v4 := - cS_X011; chk(r_v4, "XXXX", "- S>V X011");  -- :1234 tmp := 0 - L -> XXXX
    r_s4 := abs cS_X011; chk(std_logic_vector(r_s4), "XXXX", "abs S X011");  -- :1209 0 - L = XXXX
    r_v4 := abs cS_X011; chk(r_v4, "XXXX", "abs S>V X011");  -- :1244 0 - L = XXXX
    r_s4 := + cS_X011; chk(std_logic_vector(r_s4), "X011", "+ S X011");  -- :1194 unchanged
    r_v4 := + cS_X011; chk(r_v4, "X011", "+ S>V X011");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_0Z10; chk(std_logic_vector(r_s4), "XXXX", "- S 0Z10");  -- :1201 0 - L: CONV_SIGNED(L,4)=XXXX -> XXXX
    r_v4 := - cS_0Z10; chk(r_v4, "XXXX", "- S>V 0Z10");  -- :1234 tmp := 0 - L -> XXXX
    r_s4 := abs cS_0Z10; chk(std_logic_vector(r_s4), "0Z10", "abs S 0Z10");  -- :1209 sign element 0 is 0/L: returned unchanged
    r_v4 := abs cS_0Z10; chk(r_v4, "0Z10", "abs S>V 0Z10");  -- :1244 sign element 0 is 0/L: returned unchanged
    r_s4 := + cS_0Z10; chk(std_logic_vector(r_s4), "0Z10", "+ S 0Z10");  -- :1194 unchanged
    r_v4 := + cS_0Z10; chk(r_v4, "0Z10", "+ S>V 0Z10");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s1 := - cS_1; chk(std_logic_vector(r_s1), "1", "- S 1");  -- :1201 0 - L: CONV_SIGNED(L,1)=1 -> 1
    r_v1 := - cS_1; chk(r_v1, "1", "- S>V 1");  -- :1234 tmp := 0 - L -> 1
    r_s1 := abs cS_1; chk(std_logic_vector(r_s1), "1", "abs S 1");  -- :1209 0 - L = 1
    r_v1 := abs cS_1; chk(r_v1, "1", "abs S>V 1");  -- :1244 0 - L = 1
    r_s1 := + cS_1; chk(std_logic_vector(r_s1), "1", "+ S 1");  -- :1194 unchanged
    r_v1 := + cS_1; chk(r_v1, "1", "+ S>V 1");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s1 := - cS_0; chk(std_logic_vector(r_s1), "0", "- S 0");  -- :1201 0 - L: CONV_SIGNED(L,1)=0 -> 0
    r_v1 := - cS_0; chk(r_v1, "0", "- S>V 0");  -- :1234 tmp := 0 - L -> 0
    r_s1 := abs cS_0; chk(std_logic_vector(r_s1), "0", "abs S 0");  -- :1209 sign element 0 is 0/L: returned unchanged
    r_v1 := abs cS_0; chk(r_v1, "0", "abs S>V 0");  -- :1244 sign element 0 is 0/L: returned unchanged
    r_s1 := + cS_0; chk(std_logic_vector(r_s1), "0", "+ S 0");  -- :1194 unchanged
    r_v1 := + cS_0; chk(r_v1, "0", "+ S>V 0");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s1 := - cS_L; chk(std_logic_vector(r_s1), "0", "- S L");  -- :1201 0 - L: CONV_SIGNED(L,1)=0 -> 0
    r_v1 := - cS_L; chk(r_v1, "0", "- S>V L");  -- :1234 tmp := 0 - L -> 0
    r_s1 := abs cS_L; chk(std_logic_vector(r_s1), "L", "abs S L");  -- :1209 sign element L is 0/L: returned unchanged
    r_v1 := abs cS_L; chk(r_v1, "L", "abs S>V L");  -- :1244 sign element L is 0/L: returned unchanged
    r_s1 := + cS_L; chk(std_logic_vector(r_s1), "L", "+ S L");  -- :1194 unchanged
    r_v1 := + cS_L; chk(r_v1, "L", "+ S>V L");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s1 := - cS_H; chk(std_logic_vector(r_s1), "1", "- S H");  -- :1201 0 - L: CONV_SIGNED(L,1)=1 -> 1
    r_v1 := - cS_H; chk(r_v1, "1", "- S>V H");  -- :1234 tmp := 0 - L -> 1
    r_s1 := abs cS_H; chk(std_logic_vector(r_s1), "1", "abs S H");  -- :1209 0 - L = 1
    r_v1 := abs cS_H; chk(r_v1, "1", "abs S>V H");  -- :1244 0 - L = 1
    r_s1 := + cS_H; chk(std_logic_vector(r_s1), "H", "+ S H");  -- :1194 unchanged
    r_v1 := + cS_H; chk(r_v1, "H", "+ S>V H");  -- :1227 STD_LOGIC_VECTOR(L)
    r_s4 := - cS_U000; chk(std_logic_vector(r_s4), "XXXX", "- S U000");  -- :1201 0 - L: CONV_SIGNED(L,4)=XXXX -> XXXX
    r_v4 := - cS_U000; chk(r_v4, "XXXX", "- S>V U000");  -- :1234 tmp := 0 - L -> XXXX
    r_s4 := abs cS_U000; chk(std_logic_vector(r_s4), "XXXX", "abs S U000");  -- :1209 0 - L = XXXX
    r_v4 := abs cS_U000; chk(r_v4, "XXXX", "abs S>V U000");  -- :1244 0 - L = XXXX
    r_s4 := + cS_U000; chk(std_logic_vector(r_s4), "U000", "+ S U000");  -- :1194 unchanged
    r_v4 := + cS_U000; chk(r_v4, "U000", "+ S>V U000");  -- :1227 STD_LOGIC_VECTOR(L)
    r_u4 := + cU_0110; chk(std_logic_vector(r_u4), "0110", "+ U 0110");  -- :1187 unchanged
    r_v4 := + cU_0110; chk(r_v4, "0110", "+ U>V 0110");  -- :1220 STD_LOGIC_VECTOR(L)
    r_u4 := + cU_1111; chk(std_logic_vector(r_u4), "1111", "+ U 1111");  -- :1187 unchanged
    r_v4 := + cU_1111; chk(r_v4, "1111", "+ U>V 1111");  -- :1220 STD_LOGIC_VECTOR(L)
    r_u4 := + cU_H0L1; chk(std_logic_vector(r_u4), "H0L1", "+ U H0L1");  -- :1187 unchanged
    r_v4 := + cU_H0L1; chk(r_v4, "H0L1", "+ U>V H0L1");  -- :1220 STD_LOGIC_VECTOR(L)
    r_u4 := + cU_01X0; chk(std_logic_vector(r_u4), "01X0", "+ U 01X0");  -- :1187 unchanged
    r_v4 := + cU_01X0; chk(r_v4, "01X0", "+ U>V 01X0");  -- :1220 STD_LOGIC_VECTOR(L)
    r_u1 := + cU_Z; chk(std_logic_vector(r_u1), "Z", "+ U Z");  -- :1187 unchanged
    r_v1 := + cU_Z; chk(r_v1, "Z", "+ U>V Z");  -- :1220 STD_LOGIC_VECTOR(L)
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_arith_7 ====
-- Synopsys STD_LOGIC_ARITH comparison operators (third_party/synopsys-ieee/std_logic_arith.vhdl, the body is the definition): 
-- "<" :1377-1455 and "<=" :1459-1537: both operands convert (CONV_UNSIGNED/CONV_SIGNED :2093-2260) to the overload length, then is_less/is_less_or_equal (:1276-1375).
-- A metavalue makes the converted operand all X, which the compare functions treat as neither 0 nor 1 (a0/b1 false).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_7 is end entity;

architecture t of e2_audit_synopsys_arith_7 is
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_01111 : unsigned(4 downto 0) := "01111";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_101 : unsigned(2 downto 0) := "101";
  constant cU_101_a : unsigned(0 to 2) := "101";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
  begin
    chkb(cU_0011_a < cU_0011, false, "< UU aligned0");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=0011 -> false
    chkb(cU_1111 < cU_1111, false, "< UU aligned1");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_101 < cU_101, false, "< UU aligned2");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=101 CONV_UNSIGNED(R)=101 -> false
    chkb(cU_0011 < cU_1111, true, "< UU shift0");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_1111 < cU_101_a, false, "< UU shift1");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=0101 -> false
    chkb(cU_101_a < cU_01111, true, "< UU shift2");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=00101 CONV_UNSIGNED(R)=01111 -> true
    chkb(cU_H0L1 < cU_0011, false, "< UU H/L");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=1001 CONV_UNSIGNED(R)=0011 -> false
    chkb(cU_01X0 < cU_1111, false, "< UU meta-left");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=XXXX CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 < cU_01X0, false, "< UU meta-right");  -- :1377 unsigned_is_less of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=XXXX -> false
    chkb(cS_0011_a < cS_0011, false, "< SS aligned0");  -- :1387 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb(cS_1111 < cS_1111, false, "< SS aligned1");  -- :1387 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(cS_110 < cS_110, false, "< SS aligned2");  -- :1387 is_less of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> false
    chkb(cS_0011 < cS_1111, false, "< SS shift0");  -- :1387 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 < cS_110_a, false, "< SS shift1");  -- :1387 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1110 -> false
    chkb(cS_110_a < cS_00011, true, "< SS shift2");  -- :1387 is_less of CONV_SIGNED(L)=11110 CONV_SIGNED(R)=00011 -> true
    chkb(cS_H0L1 < cS_0011, true, "< SS H/L");  -- :1387 is_less of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> true
    chkb(cS_0Z10 < cS_1111, false, "< SS meta-left");  -- :1387 is_less of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 < cS_0Z10, true, "< SS meta-right");  -- :1387 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> true
    chkb(cU_0011_a < 3, false, "< UI aligned0");  -- :1417 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cU_1111 < (-1), false, "< UI aligned1");  -- :1417 is_less of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> false
    chkb(cU_101 < 5, false, "< UI aligned2");  -- :1417 is_less of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> false
    chkb(cU_0011 < (-1), false, "< UI shift0");  -- :1417 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 < 5, false, "< UI shift1");  -- :1417 is_less of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=00101 -> false
    chkb(cU_101_a < 6, true, "< UI shift2");  -- :1417 is_less of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0110 -> true
    chkb(cU_H0L1 < 3, false, "< UI H/L");  -- :1417 is_less of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> false
    chkb(cU_01X0 < (-1), false, "< UI meta-left");  -- :1417 is_less of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> false
    chkb(3 < cU_0011, false, "< IU aligned0");  -- :1427 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb((-1) < cU_1111, true, "< IU aligned1");  -- :1427 is_less of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> true
    chkb(5 < cU_101, false, "< IU aligned2");  -- :1427 is_less of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> false
    chkb(3 < cU_1111, true, "< IU shift0");  -- :1427 is_less of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> true
    chkb((-1) < cU_101_a, true, "< IU shift1");  -- :1427 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(5 < cU_01111, true, "< IU shift2");  -- :1427 is_less of CONV_SIGNED(L)=000101 CONV_SIGNED(R)=001111 -> true
    chkb(100 < cU_0011, false, "< IU H/L");  -- :1427 is_less of CONV_SIGNED(L)=00100 CONV_SIGNED(R)=00011 -> false
    chkb((-1) < cU_01X0, true, "< IU meta-right");  -- :1427 is_less of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> true
    chkb(cS_0011_a < 3, false, "< SI aligned0");  -- :1437 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb(cS_1111 < (-1), false, "< SI aligned1");  -- :1437 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(cS_110 < 5, false, "< SI aligned2");  -- :1437 is_less of CONV_SIGNED(L)=110 CONV_SIGNED(R)=101 -> false
    chkb(cS_0011 < (-1), false, "< SI shift0");  -- :1437 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 < 5, true, "< SI shift1");  -- :1437 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(cS_110_a < 6, false, "< SI shift2");  -- :1437 is_less of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> false
    chkb(cS_H0L1 < 3, true, "< SI H/L");  -- :1437 is_less of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> true
    chkb(cS_0Z10 < (-1), false, "< SI meta-left");  -- :1437 is_less of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> false
    chkb(3 < cS_0011, false, "< IS aligned0");  -- :1447 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb((-1) < cS_1111, false, "< IS aligned1");  -- :1447 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(5 < cS_110, true, "< IS aligned2");  -- :1447 is_less of CONV_SIGNED(L)=101 CONV_SIGNED(R)=110 -> true
    chkb(3 < cS_1111, false, "< IS shift0");  -- :1447 is_less of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb((-1) < cS_110_a, false, "< IS shift1");  -- :1447 is_less of CONV_SIGNED(L)=111 CONV_SIGNED(R)=110 -> false
    chkb(5 < cS_00011, false, "< IS shift2");  -- :1447 is_less of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> false
    chkb(100 < cS_0011, false, "< IS H/L");  -- :1447 is_less of CONV_SIGNED(L)=0100 CONV_SIGNED(R)=0011 -> false
    chkb((-1) < cS_0Z10, true, "< IS meta-right");  -- :1447 is_less of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> true
    chkb(cU_0011_a <= cU_0011, true, "<= UU aligned0");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=0011 -> true
    chkb(cU_1111 <= cU_1111, true, "<= UU aligned1");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_101 <= cU_101, true, "<= UU aligned2");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=101 CONV_UNSIGNED(R)=101 -> true
    chkb(cU_0011 <= cU_1111, true, "<= UU shift0");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_1111 <= cU_101_a, false, "<= UU shift1");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=0101 -> false
    chkb(cU_101_a <= cU_01111, true, "<= UU shift2");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=00101 CONV_UNSIGNED(R)=01111 -> true
    chkb(cU_H0L1 <= cU_0011, false, "<= UU H/L");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=1001 CONV_UNSIGNED(R)=0011 -> false
    chkb(cU_01X0 <= cU_1111, true, "<= UU meta-left");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=XXXX CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_1111 <= cU_01X0, false, "<= UU meta-right");  -- :1459 unsigned_is_less_or_equal of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=XXXX -> false
    chkb(cS_0011_a <= cS_0011, true, "<= SS aligned0");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb(cS_1111 <= cS_1111, true, "<= SS aligned1");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(cS_110 <= cS_110, true, "<= SS aligned2");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> true
    chkb(cS_0011 <= cS_1111, false, "<= SS shift0");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 <= cS_110_a, false, "<= SS shift1");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1110 -> false
    chkb(cS_110_a <= cS_00011, true, "<= SS shift2");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=11110 CONV_SIGNED(R)=00011 -> true
    chkb(cS_H0L1 <= cS_0011, true, "<= SS H/L");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> true
    chkb(cS_0Z10 <= cS_1111, false, "<= SS meta-left");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 <= cS_0Z10, true, "<= SS meta-right");  -- :1469 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> true
    chkb(cU_0011_a <= 3, true, "<= UI aligned0");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cU_1111 <= (-1), false, "<= UI aligned1");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> false
    chkb(cU_101 <= 5, true, "<= UI aligned2");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> true
    chkb(cU_0011 <= (-1), false, "<= UI shift0");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 <= 5, false, "<= UI shift1");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=00101 -> false
    chkb(cU_101_a <= 6, true, "<= UI shift2");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0110 -> true
    chkb(cU_H0L1 <= 3, false, "<= UI H/L");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> false
    chkb(cU_01X0 <= (-1), false, "<= UI meta-left");  -- :1499 is_less_or_equal of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> false
    chkb(3 <= cU_0011, true, "<= IU aligned0");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb((-1) <= cU_1111, true, "<= IU aligned1");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> true
    chkb(5 <= cU_101, true, "<= IU aligned2");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> true
    chkb(3 <= cU_1111, true, "<= IU shift0");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> true
    chkb((-1) <= cU_101_a, true, "<= IU shift1");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(5 <= cU_01111, true, "<= IU shift2");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=000101 CONV_SIGNED(R)=001111 -> true
    chkb(100 <= cU_0011, false, "<= IU H/L");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=00100 CONV_SIGNED(R)=00011 -> false
    chkb((-1) <= cU_01X0, true, "<= IU meta-right");  -- :1509 is_less_or_equal of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> true
    chkb(cS_0011_a <= 3, true, "<= SI aligned0");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb(cS_1111 <= (-1), true, "<= SI aligned1");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(cS_110 <= 5, false, "<= SI aligned2");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=110 CONV_SIGNED(R)=101 -> false
    chkb(cS_0011 <= (-1), false, "<= SI shift0");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 <= 5, true, "<= SI shift1");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(cS_110_a <= 6, true, "<= SI shift2");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> true
    chkb(cS_H0L1 <= 3, true, "<= SI H/L");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> true
    chkb(cS_0Z10 <= (-1), false, "<= SI meta-left");  -- :1519 is_less_or_equal of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> false
    chkb(3 <= cS_0011, true, "<= IS aligned0");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb((-1) <= cS_1111, true, "<= IS aligned1");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(5 <= cS_110, true, "<= IS aligned2");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=101 CONV_SIGNED(R)=110 -> true
    chkb(3 <= cS_1111, false, "<= IS shift0");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb((-1) <= cS_110_a, false, "<= IS shift1");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=111 CONV_SIGNED(R)=110 -> false
    chkb(5 <= cS_00011, false, "<= IS shift2");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> false
    chkb(100 <= cS_0011, false, "<= IS H/L");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=0100 CONV_SIGNED(R)=0011 -> false
    chkb((-1) <= cS_0Z10, true, "<= IS meta-right");  -- :1529 is_less_or_equal of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> true
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_arith_8 ====
-- Synopsys STD_LOGIC_ARITH comparison operators (third_party/synopsys-ieee/std_logic_arith.vhdl, the body is the definition): 
-- ">" :1541-1619 and ">=" :1623-1700: is_less / is_less_or_equal with the operands swapped (:1276-1375).
-- A metavalue makes the converted operand all X, which the compare functions treat as neither 0 nor 1 (a0/b1 false).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_8 is end entity;

architecture t of e2_audit_synopsys_arith_8 is
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_01111 : unsigned(4 downto 0) := "01111";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_101 : unsigned(2 downto 0) := "101";
  constant cU_101_a : unsigned(0 to 2) := "101";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
  begin
    chkb(cU_0011_a > cU_0011, false, "> UU aligned0");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=0011 -> false
    chkb(cU_1111 > cU_1111, false, "> UU aligned1");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_101 > cU_101, false, "> UU aligned2");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=101 CONV_UNSIGNED(R)=101 -> false
    chkb(cU_0011 > cU_1111, false, "> UU shift0");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 > cU_101_a, true, "> UU shift1");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=0101 -> true
    chkb(cU_101_a > cU_01111, false, "> UU shift2");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=00101 CONV_UNSIGNED(R)=01111 -> false
    chkb(cU_H0L1 > cU_0011, true, "> UU H/L");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=1001 CONV_UNSIGNED(R)=0011 -> true
    chkb(cU_01X0 > cU_1111, false, "> UU meta-left");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=XXXX CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 > cU_01X0, false, "> UU meta-right");  -- :1541 unsigned_is_less(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=XXXX -> false
    chkb(cS_0011_a > cS_0011, false, "> SS aligned0");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb(cS_1111 > cS_1111, false, "> SS aligned1");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(cS_110 > cS_110, false, "> SS aligned2");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> false
    chkb(cS_0011 > cS_1111, true, "> SS shift0");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 > cS_110_a, true, "> SS shift1");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1110 -> true
    chkb(cS_110_a > cS_00011, false, "> SS shift2");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=11110 CONV_SIGNED(R)=00011 -> false
    chkb(cS_H0L1 > cS_0011, false, "> SS H/L");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> false
    chkb(cS_0Z10 > cS_1111, true, "> SS meta-left");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 > cS_0Z10, false, "> SS meta-right");  -- :1551 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> false
    chkb(cU_0011_a > 3, false, "> UI aligned0");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cU_1111 > (-1), true, "> UI aligned1");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> true
    chkb(cU_101 > 5, false, "> UI aligned2");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> false
    chkb(cU_0011 > (-1), true, "> UI shift0");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 > 5, true, "> UI shift1");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=00101 -> true
    chkb(cU_101_a > 6, false, "> UI shift2");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0110 -> false
    chkb(cU_H0L1 > 3, true, "> UI H/L");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> true
    chkb(cU_01X0 > (-1), true, "> UI meta-left");  -- :1581 is_less(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> true
    chkb(3 > cU_0011, false, "> IU aligned0");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb((-1) > cU_1111, false, "> IU aligned1");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> false
    chkb(5 > cU_101, false, "> IU aligned2");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> false
    chkb(3 > cU_1111, false, "> IU shift0");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> false
    chkb((-1) > cU_101_a, false, "> IU shift1");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(5 > cU_01111, false, "> IU shift2");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=000101 CONV_SIGNED(R)=001111 -> false
    chkb(100 > cU_0011, true, "> IU H/L");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=00100 CONV_SIGNED(R)=00011 -> true
    chkb((-1) > cU_01X0, false, "> IU meta-right");  -- :1591 is_less(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a > 3, false, "> SI aligned0");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb(cS_1111 > (-1), false, "> SI aligned1");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(cS_110 > 5, true, "> SI aligned2");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=101 -> true
    chkb(cS_0011 > (-1), true, "> SI shift0");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 > 5, false, "> SI shift1");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(cS_110_a > 6, false, "> SI shift2");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> false
    chkb(cS_H0L1 > 3, false, "> SI H/L");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> false
    chkb(cS_0Z10 > (-1), true, "> SI meta-left");  -- :1601 is_less(R,L) of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> true
    chkb(3 > cS_0011, false, "> IS aligned0");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb((-1) > cS_1111, false, "> IS aligned1");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(5 > cS_110, false, "> IS aligned2");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=101 CONV_SIGNED(R)=110 -> false
    chkb(3 > cS_1111, true, "> IS shift0");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb((-1) > cS_110_a, true, "> IS shift1");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=111 CONV_SIGNED(R)=110 -> true
    chkb(5 > cS_00011, true, "> IS shift2");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> true
    chkb(100 > cS_0011, true, "> IS H/L");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=0100 CONV_SIGNED(R)=0011 -> true
    chkb((-1) > cS_0Z10, false, "> IS meta-right");  -- :1611 is_less(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> false
    chkb(cU_0011_a >= cU_0011, true, ">= UU aligned0");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=0011 -> true
    chkb(cU_1111 >= cU_1111, true, ">= UU aligned1");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_101 >= cU_101, true, ">= UU aligned2");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=101 CONV_UNSIGNED(R)=101 -> true
    chkb(cU_0011 >= cU_1111, false, ">= UU shift0");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 >= cU_101_a, true, ">= UU shift1");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=0101 -> true
    chkb(cU_101_a >= cU_01111, false, ">= UU shift2");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=00101 CONV_UNSIGNED(R)=01111 -> false
    chkb(cU_H0L1 >= cU_0011, true, ">= UU H/L");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=1001 CONV_UNSIGNED(R)=0011 -> true
    chkb(cU_01X0 >= cU_1111, false, ">= UU meta-left");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=XXXX CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 >= cU_01X0, true, ">= UU meta-right");  -- :1623 unsigned_is_less_or_equal(R,L) of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=XXXX -> true
    chkb(cS_0011_a >= cS_0011, true, ">= SS aligned0");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb(cS_1111 >= cS_1111, true, ">= SS aligned1");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(cS_110 >= cS_110, true, ">= SS aligned2");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> true
    chkb(cS_0011 >= cS_1111, true, ">= SS shift0");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 >= cS_110_a, true, ">= SS shift1");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1110 -> true
    chkb(cS_110_a >= cS_00011, false, ">= SS shift2");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=11110 CONV_SIGNED(R)=00011 -> false
    chkb(cS_H0L1 >= cS_0011, false, ">= SS H/L");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> false
    chkb(cS_0Z10 >= cS_1111, true, ">= SS meta-left");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 >= cS_0Z10, false, ">= SS meta-right");  -- :1633 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> false
    chkb(cU_0011_a >= 3, true, ">= UI aligned0");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cU_1111 >= (-1), true, ">= UI aligned1");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> true
    chkb(cU_101 >= 5, true, ">= UI aligned2");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> true
    chkb(cU_0011 >= (-1), true, ">= UI shift0");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 >= 5, true, ">= UI shift1");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=00101 -> true
    chkb(cU_101_a >= 6, false, ">= UI shift2");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0110 -> false
    chkb(cU_H0L1 >= 3, true, ">= UI H/L");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> true
    chkb(cU_01X0 >= (-1), true, ">= UI meta-left");  -- :1663 is_less_or_equal(R,L) of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> true
    chkb(3 >= cU_0011, true, ">= IU aligned0");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb((-1) >= cU_1111, false, ">= IU aligned1");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> false
    chkb(5 >= cU_101, true, ">= IU aligned2");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> true
    chkb(3 >= cU_1111, false, ">= IU shift0");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> false
    chkb((-1) >= cU_101_a, false, ">= IU shift1");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(5 >= cU_01111, false, ">= IU shift2");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=000101 CONV_SIGNED(R)=001111 -> false
    chkb(100 >= cU_0011, true, ">= IU H/L");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=00100 CONV_SIGNED(R)=00011 -> true
    chkb((-1) >= cU_01X0, false, ">= IU meta-right");  -- :1673 is_less_or_equal(R,L) of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a >= 3, true, ">= SI aligned0");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb(cS_1111 >= (-1), true, ">= SI aligned1");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(cS_110 >= 5, true, ">= SI aligned2");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=101 -> true
    chkb(cS_0011 >= (-1), true, ">= SI shift0");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 >= 5, false, ">= SI shift1");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(cS_110_a >= 6, true, ">= SI shift2");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> true
    chkb(cS_H0L1 >= 3, false, ">= SI H/L");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> false
    chkb(cS_0Z10 >= (-1), true, ">= SI meta-left");  -- :1683 is_less_or_equal(R,L) of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> true
    chkb(3 >= cS_0011, true, ">= IS aligned0");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb((-1) >= cS_1111, true, ">= IS aligned1");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(5 >= cS_110, false, ">= IS aligned2");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=101 CONV_SIGNED(R)=110 -> false
    chkb(3 >= cS_1111, true, ">= IS shift0");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb((-1) >= cS_110_a, true, ">= IS shift1");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=111 CONV_SIGNED(R)=110 -> true
    chkb(5 >= cS_00011, true, ">= IS shift2");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> true
    chkb(100 >= cS_0011, true, ">= IS H/L");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=0100 CONV_SIGNED(R)=0011 -> true
    chkb((-1) >= cS_0Z10, false, ">= IS meta-right");  -- :1693 is_less_or_equal(R,L) of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> false
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_arith_9 ====
-- Synopsys STD_LOGIC_ARITH comparison operators (third_party/synopsys-ieee/std_logic_arith.vhdl, the body is the definition): 
-- "=" :1732-1803 and "/=" :1806-1877: bitwise_eql/bitwise_neq (:1706-1730) of the converted operands: an all-X operand equals another all-X operand.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;

entity e2_audit_synopsys_arith_9 is end entity;

architecture t of e2_audit_synopsys_arith_9 is
  constant cS_00011 : signed(4 downto 0) := "00011";
  constant cS_0011 : signed(3 downto 0) := "0011";
  constant cS_0011_a : signed(0 to 3) := "0011";
  constant cS_0Z10 : signed(3 downto 0) := "0Z10";
  constant cS_110 : signed(2 downto 0) := "110";
  constant cS_110_a : signed(0 to 2) := "110";
  constant cS_1111 : signed(3 downto 0) := "1111";
  constant cS_H0L1 : signed(3 downto 0) := "H0L1";
  constant cU_0011 : unsigned(3 downto 0) := "0011";
  constant cU_0011_a : unsigned(0 to 3) := "0011";
  constant cU_01111 : unsigned(4 downto 0) := "01111";
  constant cU_01X0 : unsigned(3 downto 0) := "01X0";
  constant cU_101 : unsigned(2 downto 0) := "101";
  constant cU_101_a : unsigned(0 to 2) := "101";
  constant cU_1111 : unsigned(3 downto 0) := "1111";
  constant cU_H0L1 : unsigned(3 downto 0) := "H0L1";
  constant lut : string(1 to 9) := "UX01ZWLH-";
  function img(x : std_logic_vector) return string is
    variable r : string(1 to x'length); variable k : integer := 1;
  begin
    for i in x'range loop r(k) := lut(std_logic'pos(x(i)) + 1); k := k + 1; end loop;
    return r;
  end function;
begin
  process
    variable ok : boolean := true;
    procedure chk(got : std_logic_vector; want : string; name : string) is
    begin
      assert img(got) = want report name & " got " & img(got) & " want " & want severity error;
      if img(got) /= want then ok := false; end if;
    end procedure;
    procedure chkb(got : boolean; want : boolean; name : string) is
    begin
      assert got = want report name & " got " & boolean'image(got) severity error;
      if got /= want then ok := false; end if;
    end procedure;
  begin
    chkb(cU_0011_a = cU_0011, true, "= UU aligned0");  -- :1732 bitwise_eql of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=0011 -> true
    chkb(cU_1111 = cU_1111, true, "= UU aligned1");  -- :1732 bitwise_eql of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_101 = cU_101, true, "= UU aligned2");  -- :1732 bitwise_eql of CONV_UNSIGNED(L)=101 CONV_UNSIGNED(R)=101 -> true
    chkb(cU_0011 = cU_1111, false, "= UU shift0");  -- :1732 bitwise_eql of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 = cU_101_a, false, "= UU shift1");  -- :1732 bitwise_eql of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=0101 -> false
    chkb(cU_101_a = cU_01111, false, "= UU shift2");  -- :1732 bitwise_eql of CONV_UNSIGNED(L)=00101 CONV_UNSIGNED(R)=01111 -> false
    chkb(cU_H0L1 = cU_0011, false, "= UU H/L");  -- :1732 bitwise_eql of CONV_UNSIGNED(L)=1001 CONV_UNSIGNED(R)=0011 -> false
    chkb(cU_01X0 = cU_1111, false, "= UU meta-left");  -- :1732 bitwise_eql of CONV_UNSIGNED(L)=XXXX CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_1111 = cU_01X0, false, "= UU meta-right");  -- :1732 bitwise_eql of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=XXXX -> false
    chkb(cS_0011_a = cS_0011, true, "= SS aligned0");  -- :1741 bitwise_eql of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb(cS_1111 = cS_1111, true, "= SS aligned1");  -- :1741 bitwise_eql of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(cS_110 = cS_110, true, "= SS aligned2");  -- :1741 bitwise_eql of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> true
    chkb(cS_0011 = cS_1111, false, "= SS shift0");  -- :1741 bitwise_eql of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 = cS_110_a, false, "= SS shift1");  -- :1741 bitwise_eql of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1110 -> false
    chkb(cS_110_a = cS_00011, false, "= SS shift2");  -- :1741 bitwise_eql of CONV_SIGNED(L)=11110 CONV_SIGNED(R)=00011 -> false
    chkb(cS_H0L1 = cS_0011, false, "= SS H/L");  -- :1741 bitwise_eql of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> false
    chkb(cS_0Z10 = cS_1111, false, "= SS meta-left");  -- :1741 bitwise_eql of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 = cS_0Z10, false, "= SS meta-right");  -- :1741 bitwise_eql of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> false
    chkb(cU_0011_a = 3, true, "= UI aligned0");  -- :1768 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb(cU_1111 = (-1), false, "= UI aligned1");  -- :1768 bitwise_eql of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> false
    chkb(cU_101 = 5, true, "= UI aligned2");  -- :1768 bitwise_eql of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> true
    chkb(cU_0011 = (-1), false, "= UI shift0");  -- :1768 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> false
    chkb(cU_1111 = 5, false, "= UI shift1");  -- :1768 bitwise_eql of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=00101 -> false
    chkb(cU_101_a = 6, false, "= UI shift2");  -- :1768 bitwise_eql of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0110 -> false
    chkb(cU_H0L1 = 3, false, "= UI H/L");  -- :1768 bitwise_eql of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> false
    chkb(cU_01X0 = (-1), false, "= UI meta-left");  -- :1768 bitwise_eql of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> false
    chkb(3 = cU_0011, true, "= IU aligned0");  -- :1777 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> true
    chkb((-1) = cU_1111, false, "= IU aligned1");  -- :1777 bitwise_eql of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> false
    chkb(5 = cU_101, true, "= IU aligned2");  -- :1777 bitwise_eql of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> true
    chkb(3 = cU_1111, false, "= IU shift0");  -- :1777 bitwise_eql of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> false
    chkb((-1) = cU_101_a, false, "= IU shift1");  -- :1777 bitwise_eql of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(5 = cU_01111, false, "= IU shift2");  -- :1777 bitwise_eql of CONV_SIGNED(L)=000101 CONV_SIGNED(R)=001111 -> false
    chkb(100 = cU_0011, false, "= IU H/L");  -- :1777 bitwise_eql of CONV_SIGNED(L)=00100 CONV_SIGNED(R)=00011 -> false
    chkb((-1) = cU_01X0, false, "= IU meta-right");  -- :1777 bitwise_eql of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> false
    chkb(cS_0011_a = 3, true, "= SI aligned0");  -- :1786 bitwise_eql of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb(cS_1111 = (-1), true, "= SI aligned1");  -- :1786 bitwise_eql of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(cS_110 = 5, false, "= SI aligned2");  -- :1786 bitwise_eql of CONV_SIGNED(L)=110 CONV_SIGNED(R)=101 -> false
    chkb(cS_0011 = (-1), false, "= SI shift0");  -- :1786 bitwise_eql of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb(cS_1111 = 5, false, "= SI shift1");  -- :1786 bitwise_eql of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> false
    chkb(cS_110_a = 6, true, "= SI shift2");  -- :1786 bitwise_eql of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> true
    chkb(cS_H0L1 = 3, false, "= SI H/L");  -- :1786 bitwise_eql of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> false
    chkb(cS_0Z10 = (-1), false, "= SI meta-left");  -- :1786 bitwise_eql of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> false
    chkb(3 = cS_0011, true, "= IS aligned0");  -- :1795 bitwise_eql of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> true
    chkb((-1) = cS_1111, true, "= IS aligned1");  -- :1795 bitwise_eql of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> true
    chkb(5 = cS_110, false, "= IS aligned2");  -- :1795 bitwise_eql of CONV_SIGNED(L)=101 CONV_SIGNED(R)=110 -> false
    chkb(3 = cS_1111, false, "= IS shift0");  -- :1795 bitwise_eql of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> false
    chkb((-1) = cS_110_a, false, "= IS shift1");  -- :1795 bitwise_eql of CONV_SIGNED(L)=111 CONV_SIGNED(R)=110 -> false
    chkb(5 = cS_00011, false, "= IS shift2");  -- :1795 bitwise_eql of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> false
    chkb(100 = cS_0011, false, "= IS H/L");  -- :1795 bitwise_eql of CONV_SIGNED(L)=0100 CONV_SIGNED(R)=0011 -> false
    chkb((-1) = cS_0Z10, false, "= IS meta-right");  -- :1795 bitwise_eql of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> false
    chkb(cU_0011_a /= cU_0011, false, "/= UU aligned0");  -- :1806 bitwise_neq of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=0011 -> false
    chkb(cU_1111 /= cU_1111, false, "/= UU aligned1");  -- :1806 bitwise_neq of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=1111 -> false
    chkb(cU_101 /= cU_101, false, "/= UU aligned2");  -- :1806 bitwise_neq of CONV_UNSIGNED(L)=101 CONV_UNSIGNED(R)=101 -> false
    chkb(cU_0011 /= cU_1111, true, "/= UU shift0");  -- :1806 bitwise_neq of CONV_UNSIGNED(L)=0011 CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_1111 /= cU_101_a, true, "/= UU shift1");  -- :1806 bitwise_neq of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=0101 -> true
    chkb(cU_101_a /= cU_01111, true, "/= UU shift2");  -- :1806 bitwise_neq of CONV_UNSIGNED(L)=00101 CONV_UNSIGNED(R)=01111 -> true
    chkb(cU_H0L1 /= cU_0011, true, "/= UU H/L");  -- :1806 bitwise_neq of CONV_UNSIGNED(L)=1001 CONV_UNSIGNED(R)=0011 -> true
    chkb(cU_01X0 /= cU_1111, true, "/= UU meta-left");  -- :1806 bitwise_neq of CONV_UNSIGNED(L)=XXXX CONV_UNSIGNED(R)=1111 -> true
    chkb(cU_1111 /= cU_01X0, true, "/= UU meta-right");  -- :1806 bitwise_neq of CONV_UNSIGNED(L)=1111 CONV_UNSIGNED(R)=XXXX -> true
    chkb(cS_0011_a /= cS_0011, false, "/= SS aligned0");  -- :1815 bitwise_neq of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb(cS_1111 /= cS_1111, false, "/= SS aligned1");  -- :1815 bitwise_neq of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(cS_110 /= cS_110, false, "/= SS aligned2");  -- :1815 bitwise_neq of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> false
    chkb(cS_0011 /= cS_1111, true, "/= SS shift0");  -- :1815 bitwise_neq of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 /= cS_110_a, true, "/= SS shift1");  -- :1815 bitwise_neq of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1110 -> true
    chkb(cS_110_a /= cS_00011, true, "/= SS shift2");  -- :1815 bitwise_neq of CONV_SIGNED(L)=11110 CONV_SIGNED(R)=00011 -> true
    chkb(cS_H0L1 /= cS_0011, true, "/= SS H/L");  -- :1815 bitwise_neq of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> true
    chkb(cS_0Z10 /= cS_1111, true, "/= SS meta-left");  -- :1815 bitwise_neq of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 /= cS_0Z10, true, "/= SS meta-right");  -- :1815 bitwise_neq of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> true
    chkb(cU_0011_a /= 3, false, "/= UI aligned0");  -- :1842 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb(cU_1111 /= (-1), true, "/= UI aligned1");  -- :1842 bitwise_neq of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=11111 -> true
    chkb(cU_101 /= 5, false, "/= UI aligned2");  -- :1842 bitwise_neq of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> false
    chkb(cU_0011 /= (-1), true, "/= UI shift0");  -- :1842 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=11111 -> true
    chkb(cU_1111 /= 5, true, "/= UI shift1");  -- :1842 bitwise_neq of CONV_SIGNED(L)=01111 CONV_SIGNED(R)=00101 -> true
    chkb(cU_101_a /= 6, true, "/= UI shift2");  -- :1842 bitwise_neq of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0110 -> true
    chkb(cU_H0L1 /= 3, true, "/= UI H/L");  -- :1842 bitwise_neq of CONV_SIGNED(L)=01001 CONV_SIGNED(R)=00011 -> true
    chkb(cU_01X0 /= (-1), true, "/= UI meta-left");  -- :1842 bitwise_neq of CONV_SIGNED(L)=XXXXX CONV_SIGNED(R)=11111 -> true
    chkb(3 /= cU_0011, false, "/= IU aligned0");  -- :1851 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=00011 -> false
    chkb((-1) /= cU_1111, true, "/= IU aligned1");  -- :1851 bitwise_neq of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=01111 -> true
    chkb(5 /= cU_101, false, "/= IU aligned2");  -- :1851 bitwise_neq of CONV_SIGNED(L)=0101 CONV_SIGNED(R)=0101 -> false
    chkb(3 /= cU_1111, true, "/= IU shift0");  -- :1851 bitwise_neq of CONV_SIGNED(L)=00011 CONV_SIGNED(R)=01111 -> true
    chkb((-1) /= cU_101_a, true, "/= IU shift1");  -- :1851 bitwise_neq of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(5 /= cU_01111, true, "/= IU shift2");  -- :1851 bitwise_neq of CONV_SIGNED(L)=000101 CONV_SIGNED(R)=001111 -> true
    chkb(100 /= cU_0011, true, "/= IU H/L");  -- :1851 bitwise_neq of CONV_SIGNED(L)=00100 CONV_SIGNED(R)=00011 -> true
    chkb((-1) /= cU_01X0, true, "/= IU meta-right");  -- :1851 bitwise_neq of CONV_SIGNED(L)=11111 CONV_SIGNED(R)=XXXXX -> true
    chkb(cS_0011_a /= 3, false, "/= SI aligned0");  -- :1860 bitwise_neq of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb(cS_1111 /= (-1), false, "/= SI aligned1");  -- :1860 bitwise_neq of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(cS_110 /= 5, true, "/= SI aligned2");  -- :1860 bitwise_neq of CONV_SIGNED(L)=110 CONV_SIGNED(R)=101 -> true
    chkb(cS_0011 /= (-1), true, "/= SI shift0");  -- :1860 bitwise_neq of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb(cS_1111 /= 5, true, "/= SI shift1");  -- :1860 bitwise_neq of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=0101 -> true
    chkb(cS_110_a /= 6, false, "/= SI shift2");  -- :1860 bitwise_neq of CONV_SIGNED(L)=110 CONV_SIGNED(R)=110 -> false
    chkb(cS_H0L1 /= 3, true, "/= SI H/L");  -- :1860 bitwise_neq of CONV_SIGNED(L)=1001 CONV_SIGNED(R)=0011 -> true
    chkb(cS_0Z10 /= (-1), true, "/= SI meta-left");  -- :1860 bitwise_neq of CONV_SIGNED(L)=XXXX CONV_SIGNED(R)=1111 -> true
    chkb(3 /= cS_0011, false, "/= IS aligned0");  -- :1869 bitwise_neq of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=0011 -> false
    chkb((-1) /= cS_1111, false, "/= IS aligned1");  -- :1869 bitwise_neq of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=1111 -> false
    chkb(5 /= cS_110, true, "/= IS aligned2");  -- :1869 bitwise_neq of CONV_SIGNED(L)=101 CONV_SIGNED(R)=110 -> true
    chkb(3 /= cS_1111, true, "/= IS shift0");  -- :1869 bitwise_neq of CONV_SIGNED(L)=0011 CONV_SIGNED(R)=1111 -> true
    chkb((-1) /= cS_110_a, true, "/= IS shift1");  -- :1869 bitwise_neq of CONV_SIGNED(L)=111 CONV_SIGNED(R)=110 -> true
    chkb(5 /= cS_00011, true, "/= IS shift2");  -- :1869 bitwise_neq of CONV_SIGNED(L)=00101 CONV_SIGNED(R)=00011 -> true
    chkb(100 /= cS_0011, true, "/= IS H/L");  -- :1869 bitwise_neq of CONV_SIGNED(L)=0100 CONV_SIGNED(R)=0011 -> true
    chkb((-1) /= cS_0Z10, true, "/= IS meta-right");  -- :1869 bitwise_neq of CONV_SIGNED(L)=1111 CONV_SIGNED(R)=XXXX -> true
    if ok then report "PASS"; end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_misc_1 ====
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_UNSIGNED (vendored
-- third_party/synopsys-ieee/std_logic_unsigned.vhdl, wrappers over the
-- std_logic_arith bodies in std_logic_arith.vhdl).  Audited: + - * unary +,
-- < <= > >= = /= (vector/vector, vector/integer, integer/vector), SHL, SHR,
-- CONV_INTEGER.  Every expected value is derived from the body text; the
-- citations are  U:<line>  = std_logic_unsigned.vhdl  and  A:<line> =
-- std_logic_arith.vhdl.  Metavalue rule (A:259-285, A:2118-2140): any of
-- U X Z W - anywhere in an arithmetic operand makes the converted operand all
-- 'X'; L and H count as 0 and 1 (tbl_BINARY A:216-217).
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;
use ieee.std_logic_unsigned.all;

entity e2_audit_synopsys_misc_1 is
end entity;

architecture test of e2_audit_synopsys_misc_1 is
  shared variable ok : boolean := true;
  function v(s : string) return std_logic_vector is
    variable r : std_logic_vector(s'length - 1 downto 0);
    variable k : integer := s'length - 1;
  begin
    for i in 0 to s'length - 1 loop
      case s(s'low + i) is
        when 'U' => r(k) := 'U'; when 'X' => r(k) := 'X';
        when '0' => r(k) := '0'; when '1' => r(k) := '1';
        when 'Z' => r(k) := 'Z'; when 'W' => r(k) := 'W';
        when 'L' => r(k) := 'L'; when 'H' => r(k) := 'H';
        when others => r(k) := '-';
      end case;
      k := k - 1;
    end loop;
    return r;
  end function;
  procedure cv1(got : std_logic_vector(0 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 1);
  begin
    for i in 0 to 0 loop
      r(i + 1) := t(std_ulogic'pos(got(0 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "unsigned: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv4(got : std_logic_vector(3 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 4);
  begin
    for i in 0 to 3 loop
      r(i + 1) := t(std_ulogic'pos(got(3 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "unsigned: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv7(got : std_logic_vector(6 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 7);
  begin
    for i in 0 to 6 loop
      r(i + 1) := t(std_ulogic'pos(got(6 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "unsigned: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv8(got : std_logic_vector(7 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 8);
  begin
    for i in 0 to 7 loop
      r(i + 1) := t(std_ulogic'pos(got(7 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "unsigned: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv16(got : std_logic_vector(15 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 16);
  begin
    for i in 0 to 15 loop
      r(i + 1) := t(std_ulogic'pos(got(15 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "unsigned: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cb(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "unsigned: " & nm & " got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure ci(got : integer; exp : integer; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "unsigned: " & nm & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
    end if;
  end procedure;
begin
  process
    variable a, b : std_logic_vector(7 downto 0);
    variable w : std_logic_vector(30 downto 0);
  begin
    -- ---- "+" vector,vector (U:100-107; A:794-803 unsigned_plus after zero extension A:2118)
    cv8(v("11001000") + v("01100100"), "00101100", "add 200+100 wraps to 44");
    cv8(v("11111111") + v("0001"), "00000000", "add 255+1 (4-bit rhs, length=max=8, U:101) wraps");
    cv8(v("0001") + v("11111111"), "00000000", "add 1+255 (4-bit lhs)");
    cv4(v("0011") + v("0101"), "1000", "add 4-bit 3+5=8, result length 4");
    cv8(v("00000011") + v("1111"), "00010010", "add 3+15=18 mixed length");
    -- ---- "+" vector,integer (U:109-115; A:838-847: 9-bit signed add, low 8 bits A:2139-2158)
    cv8(v("11111111") + 1, "00000000", "add vec+1 255+1");
    cv8(v("00010000") + (-1), "00001111", "add vec+(-1) 16-1=15");
    cv8(v("00000000") + (-1), "11111111", "add 0+(-1) = 9-bit all ones, low 8");
    cv8(v("11111111") + 256, "11111111", "add vec+256 low 8 bits 255+256=511 -> FF");
    -- ---- "+" integer,vector (U:117-123; A:849-858)
    cv8(5 + v("11111110"), "00000011", "add 5+254 = 259 -> 03");
    -- ---- "+" vector,std_logic (U:125-131; A:882-891 unsigned_plus with CONV_UNSIGNED(sul) A:2160-2171)
    -- ---- "-" (U:141-179; A:927 unsigned_minus; A:1097/1108/1141/1152 9-bit signed minus)
    cv8(v("00000101") - v("00000111"), "11111110", "sub 5-7 wraps to FE");
    cv8(v("0101") - v("00000111"), "11111110", "sub 4-bit lhs 5-7 (length 8)");
    cv8(v("00000000") - 1, "11111111", "sub 0-1");
    cv8(v("00000101") - 3, "00000010", "sub 5-3");
    cv8(3 - v("00000101"), "11111110", "sub 3-5 = 9-bit 1_1111_1110 -> FE");
    cv8(v("00000101") - v("0000000X"), "XXXXXXXX", "sub with X -> all X (A:546-556)");
    -- ---- unary + (U:181-186; A:1220-1225 identity)
    cv8(+v("10100101"), "10100101", "unary plus");
    -- ---- "*" (U:188-194; A:643-650 -> mult A:461-485; width L'length+R'length)
    cv16(v("00001111") * v("00010001"), "0000000011111111", "mult 15*17=255 in 16 bits");
    cv16(v("11111111") * v("11111111"), "1111111000000001", "mult 255*255=65025=FE01");
    cv7(v("1010") * v("110"), "0111100", "mult 10*6=60 in 4+3=7 bits");
    cv16(v("00000000") * v("00000101"), "0000000000000000", "mult 0*5");
    cv16(v("0000000X") * v("00000010"), "XXXXXXXXXXXXXXXX", "mult with X -> all X (A:466-469), 16 bits");
    -- ---- metavalues through + (A:259-285 MAKE_BINARY; A:574-583)
    cv8(v("0000000X") + v("00000001"), "XXXXXXXX", "add X lsb -> all X");
    cv8(v("0000000U") + v("00000001"), "XXXXXXXX", "add U -> all X (not U)");
    cv8(v("0000000Z") + v("00000001"), "XXXXXXXX", "add Z -> all X");
    cv8(v("0000000W") + v("00000001"), "XXXXXXXX", "add W -> all X");
    cv8(v("0000000-") + v("00000001"), "XXXXXXXX", "add - -> all X");
    cv8(v("00000001") + v("0000000X"), "XXXXXXXX", "add rhs X -> all X");
    cv8(v("0000000H") + v("00000001"), "00000010", "add H (=1) + 1");
    cv8(v("0000000L") + v("00000001"), "00000001", "add L (=0) + 1");
    cv8(v("000000HL") + v("00000001"), "00000011", "add 'HL'=2 + 1");
    -- ---- comparisons vector,vector (U:197-297; A:1331-1375 unsigned_is_less/_or_equal, A:1732 bitwise_eql)
    cb(v("10000000") < v("01111111"), false, "lt 128<127");
    cb(v("01111111") < v("10000000"), true, "lt 127<128");
    cb(v("1111") < v("00010000"), true, "lt 15<16 mixed length");
    cb(v("00010000") < v("1111"), false, "lt 16<15 mixed length");
    cb(v("00000101") < v("00000101"), false, "lt equal");
    cb(v("00000101") <= v("00000101"), true, "le equal");
    cb(v("00000110") <= v("00000101"), false, "le 6<=5");
    cb(v("10000000") > v("01111111"), true, "gt 128>127");
    cb(v("00000101") > v("00000101"), false, "gt equal");
    cb(v("00000101") >= v("00000101"), true, "ge equal");
    cb(v("0000") >= v("00000001"), false, "ge 0>=1");
    cb(v("0101") = v("00000101"), true, "eq mixed length (zero extended)");
    cb(v("0101") = v("00000100"), false, "eq different");
    cb(v("0101") /= v("00000101"), false, "ne equal");
    cb(v("0101") /= v("00000100"), true, "ne different");
    -- ---- comparisons vector,integer (A:1417 <, A:1499 <=, A:1581 >, A:1663 >=: 9-bit signed
    --      compare, integer truncated to 9 bits by CONV_SIGNED A:2178-2203)
    cb(v("11111111") < 255, false, "lt vec<255");
    cb(v("11111110") < 255, true, "lt vec 254<255");
    cb(v("11111111") < 256, false, "lt vec<256: 256 truncates to 9-bit -256 (A:2178-2196), is_less A:1276-1283 sign differs -> A(sign)='1' = false");
    cb(v("11111111") > 256, true, "gt vec>256: is_less(-256, 255) -> sign differs, A(sign)='1' -> true (A:1581-1589)");
    cb(v("11111111") < (-1), false, "lt vec<-1: 255 vs -1, sign differs, A(sign)='0' -> false");
    cb(v("00000000") > (-1), true, "gt 0>-1");
    cb(v("11111111") <= 255, true, "le vec<=255");
    cb(v("11111111") >= 255, true, "ge vec>=255");
    cb(v("11111110") >= 255, false, "ge 254>=255");
    cb(v("00000101") = 5, true, "eq vec=5 (U:275; A:1768)");
    cb(v("00000101") = (-5), false, "eq vec=-5");
    cb(v("11111111") = 255, true, "eq vec=255");
    cb(v("00000101") /= 5, false, "ne vec/=5");
    cb(v("00000101") /= 6, true, "ne vec/=6");
    cb(v("0000000X") = 5, false, "eq X vec = 5 (bitwise_eql X /= bit A:1706-1716)");
    cb(v("0000000X") /= 5, true, "ne X vec /= 5 (A:1719-1729)");
    -- ---- comparisons integer,vector (U:210,228,246,264,280,295; A:1427,1509,1591,1673,1777,1851)
    cb((-1) < v("00000000"), true, "int<vec -1<0");
    cb(5 <= v("00000101"), true, "int<=vec 5<=5");
    cb(6 <= v("00000101"), false, "int<=vec 6<=5");
    cb(255 > v("11111110"), true, "int>vec 255>254");
    cb(5 >= v("00000110"), false, "int>=vec 5>=6");
    cb(255 = v("11111111"), true, "int=vec 255");
    cb(255 /= v("11111110"), true, "int/=vec");
    -- ---- comparisons with metavalues (all-X operand: a_is_0 false everywhere)
    cb(v("0000000X") < v("11111111"), false, "lt X vs FF: result starts FALSE, never set (A:1331-1349)");
    cb(v("0000000X") <= v("11111111"), true, "le X vs FF: b_is_1 and result keeps TRUE (A:1354-1373)");
    cb(v("0000000X") <= v("00000000"), false, "le X vs 0: b_is_1 false, a_is_0 false -> FALSE");
    cb(v("0000000X") >= v("00000000"), true, "ge X vs 0: is_less_or_equal(0, X): a_is_0 and result -> TRUE");
    cb(v("0000000X") > v("00000000"), false, "gt X vs 0: is_less(0, X) stays FALSE");
    cb(v("0000000X") = v("0000000U"), true, "eq X vs U: both convert to all X, bitwise_eql TRUE (A:1706)");
    cb(v("0000000X") = v("00000001"), false, "eq X vs 1");
    cb(v("0000000X") /= v("0000000U"), false, "ne X vs U");
    cb(v("0000000X") /= v("00000001"), true, "ne X vs 1");
    -- ---- SHL / SHR (U:306-314 -> A:1879-1905 / A:1938-1964)
    cv8(SHL(v("00000001"), v("011")), "00001000", "shl 1<<3");
    cv8(SHL(v("10000001"), v("1")), "00000010", "shl 81<<1 drops msb");
    cv8(SHR(v("10000001"), v("1")), "01000000", "shr 81>>1 zero fill (unsigned)");
    cv8(SHL(v("11111111"), v("1000")), "00000000", "shl by 8: 2**3 > result_msb -> zeros");
    cv8(SHR(v("11111111"), v("1000")), "00000000", "shr by 8");
    cv8(SHL(v("11111111"), v("0000")), "11111111", "shl by 0");
    cv8(SHL(v("00000001"), v("00H")), "00000010", "shl count H = 1 (MAKE_BINARY)");
    cv8(SHL(v("00000001"), v("00X")), "XXXXXXXX", "shl count X -> all X (A:1888-1892)");
    cv8(SHR(v("00000001"), v("0U1")), "XXXXXXXX", "shr count U -> all X (A:1947-1951)");
    cv8(SHL(v("0000000U"), v("001")), "000000U0", "shl keeps U in arg (no MAKE_BINARY on ARG, A:1893)");
    cv8(SHR(v("U0000000"), v("001")), "0U000000", "shr keeps U in arg");
    cv8(SHL(v("00000011"), v("10")), "00001100", "shl 3<<2");
    cv8(SHR(v("11000000"), v("110")), "00000011", "shr C0>>6");
    -- ---- CONV_INTEGER (U:300-304 -> A:2007-2032: unsigned, metavalue bit counts 0 with warning)
    ci(conv_integer(v("11111111")), 255, "conv_integer FF");
    ci(conv_integer(v("00000000")), 0, "conv_integer 0");
    ci(conv_integer(v("1")), 1, "conv_integer 1-bit");
    ci(conv_integer(v("0000000H")), 1, "conv_integer H=1");
    ci(conv_integer(v("0000000X")), 0, "conv_integer X bit -> 0 + warning (A:2022-2027)");
    ci(conv_integer(v("1000000X")), 128, "conv_integer 1000000X = 128 (X bit 0)");
    ci(conv_integer(v("1U0Z0W0-")), 128, "conv_integer only the leading 1");
    w := (others => '1');
    ci(conv_integer(w), 2147483647, "conv_integer 31 ones (A:2013 length<=31)");
    -- ---- result ranges are (length-1 downto 0) (U:101-102)
    a := v("00000011");
    b := a + a;
    cv8(b, "00000110", "add variables");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_misc_2 ====
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_SIGNED (vendored
-- third_party/synopsys-ieee/std_logic_signed.vhdl, wrappers over the
-- std_logic_arith bodies).  Audited: + - * unary + unary - ABS, < <= > >= = /=
-- (vector/vector, vector/integer, integer/vector), SHL, SHR, CONV_INTEGER.
-- Citations  S:<line>  = std_logic_signed.vhdl,  A:<line> = std_logic_arith.vhdl.
-- Operands are read as SIGNED: CONV_SIGNED(SIGNED,n) sign-extends (A:2225-2243);
-- CONV_SIGNED(INTEGER,n) keeps the low n bits of the two's complement (A:2178-2203),
-- so an integer outside the vector range wraps (comparisons use L'length bits:
-- A:1437-1444, A:1601-1609).  Any of U X Z W - in an arithmetic operand makes the
-- converted operand all 'X' (MAKE_BINARY A:233-243); L and H count as 0 and 1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_arith.all;
use ieee.std_logic_signed.all;
entity e2_audit_synopsys_misc_2 is
end entity;

architecture test of e2_audit_synopsys_misc_2 is
  shared variable ok : boolean := true;
  function v(s : string) return std_logic_vector is
    variable r : std_logic_vector(s'length - 1 downto 0);
    variable k : integer := s'length - 1;
  begin
    for i in 0 to s'length - 1 loop
      case s(s'low + i) is
        when 'U' => r(k) := 'U'; when 'X' => r(k) := 'X';
        when '0' => r(k) := '0'; when '1' => r(k) := '1';
        when 'Z' => r(k) := 'Z'; when 'W' => r(k) := 'W';
        when 'L' => r(k) := 'L'; when 'H' => r(k) := 'H';
        when others => r(k) := '-';
      end case;
      k := k - 1;
    end loop;
    return r;
  end function;
  procedure cv1(got : std_logic_vector(0 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 1);
  begin
    for i in 0 to 0 loop
      r(i + 1) := t(std_ulogic'pos(got(0 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv2(got : std_logic_vector(1 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 2);
  begin
    for i in 0 to 1 loop
      r(i + 1) := t(std_ulogic'pos(got(1 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv3(got : std_logic_vector(2 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 3);
  begin
    for i in 0 to 2 loop
      r(i + 1) := t(std_ulogic'pos(got(2 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv4(got : std_logic_vector(3 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 4);
  begin
    for i in 0 to 3 loop
      r(i + 1) := t(std_ulogic'pos(got(3 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv7(got : std_logic_vector(6 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 7);
  begin
    for i in 0 to 6 loop
      r(i + 1) := t(std_ulogic'pos(got(6 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv8(got : std_logic_vector(7 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 8);
  begin
    for i in 0 to 7 loop
      r(i + 1) := t(std_ulogic'pos(got(7 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv9(got : std_logic_vector(8 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 9);
  begin
    for i in 0 to 8 loop
      r(i + 1) := t(std_ulogic'pos(got(8 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv16(got : std_logic_vector(15 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 16);
  begin
    for i in 0 to 15 loop
      r(i + 1) := t(std_ulogic'pos(got(15 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv32(got : std_logic_vector(31 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 32);
  begin
    for i in 0 to 31 loop
      r(i + 1) := t(std_ulogic'pos(got(31 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cb(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure ci(got : integer; exp : integer; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_2: " & nm & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
    end if;
  end procedure;
begin
  process
  begin

    -- ---- "+" vector,vector (S:104-110 -> A:681-688 plus A:518-540 (CONV_SIGNED(L,len), CONV_SIGNED(R,len)), len = max)
    cv8(v("01100100") + v("01100100"), "11001000", "add 100+100 wraps to -56");
    cv8(v("11111111") + v("11111111"), "11111110", "add -1 + -1 = -2");
    cv8(v("1111") + v("00000001"), "00000000", "add sign-extended 4-bit -1 + 1 (A:2225-2243)");
    cv4(v("0111") + v("0001"), "1000", "add 4-bit 7+1 wraps to -8, length 4");
    cv8(v("10000000") + v("10000000"), "00000000", "add -128 + -128 wraps to 0");
    -- ---- "+" vector,integer (S:113-119 -> A:733-740: length = L'length)
    cv8(v("11111111") + 1, "00000000", "add -1 + 1");
    cv8(v("01111111") + 1, "10000000", "add 127+1 wraps");
    cv8(v("10000000") + (-1), "01111111", "add -128 + -1 wraps");
    cv8(v("00000000") + 300, "00101100", "add 0 + 300: CONV_SIGNED(300,8) = 44 (A:2178-2203)");
    cv8(v("00000000") + (-200), "00111000", "add 0 + -200: CONV_SIGNED(-200,8) = 56");
    -- ---- "+" integer,vector (S:121-127 -> A:742-749)
    cv8(5 + v("11111110"), "00000011", "add 5 + -2 = 3");
    -- ---- "-" (S:145-185 -> A:489-512 minus over CONV_SIGNED operands, A:900-1135 overloads)
    cv8(v("00000101") - v("00000111"), "11111110", "sub 5-7 = -2");
    cv8(v("0101") - v("00000111"), "11111110", "sub sign-extended 4-bit 5 - 7");
    cv8(v("11111000") - v("0011"), "11110101", "sub -8 - 3 = -11");
    cv8(v("00000000") - v("10000000"), "10000000", "sub 0 - (-128) wraps to -128");
    cv8(v("10000000") - 1, "01111111", "sub -128 - 1 wraps to 127");
    cv8(3 - v("00000101"), "11111110", "sub 3-5 = -2");
    cv8(v("00000101") - v("0000000X"), "XXXXXXXX", "sub with X -> all X (A:2225-2243 CONV_SIGNED, A:489-500 minus)");
    -- ---- unary + / unary - (S:186-200 -> A:1193-1199 identity; A:1201-1207 0 - L)
    cv8(+v("10100101"), "10100101", "unary plus");
    cv8(-v("00000001"), "11111111", "neg 1 = -1");
    cv8(-v("11111111"), "00000001", "neg -1 = 1");
    cv8(-v("10000000"), "10000000", "neg -128 wraps to -128");
    cv8(-v("00000000"), "00000000", "neg 0");
    cv8(-v("0000000X"), "XXXXXXXX", "neg with X -> all X");
    -- ---- ABS (S:202-208 -> A:1209-1217: sign '0' or 'L' returns L unchanged, else 0 - L)
    cv8(abs v("11111111"), "00000001", "abs -1");
    cv8(abs v("11111000"), "00001000", "abs -8");
    cv8(abs v("10000000"), "10000000", "abs -128 wraps (0 - L)");
    cv8(abs v("01111111"), "01111111", "abs 127 unchanged");
    cv8(abs v("0000000X"), "0000000X", "abs with sign '0': L returned unchanged, X kept (A:1211-1212)");
    cv8(abs v("L000000X"), "L000000X", "abs with sign 'L': returned unchanged (A:1211-1212)");
    cv8(abs v("X0000001"), "XXXXXXXX", "abs with sign X: 0 - L, CONV_SIGNED makes all X");
    cv8(abs v("H0000000"), "10000000", "abs sign 'H' is not '0'/'L': 0 - (H=1 -> -128) wraps to -128");
    -- ---- "*" (S:209-216 -> A:427-462 mult(SIGNED,SIGNED): width L'length + R'length)
    cv16(v("11111111") * v("11111111"), "0000000000000001", "mult -1 * -1 = 1 in 16 bits");
    cv16(v("01111111") * v("10000000"), "1100000010000000", "mult 127 * -128 = -16256 = C080 (ABS(-128) wraps, '0' & ABS = +128, A:427-462)");
    cv16(v("10000000") * v("10000000"), "0100000000000000", "mult -128 * -128 = 16384");
    cv16(v("00000011") * v("11111110"), "1111111111111010", "mult 3 * -2 = -6");
    cv7(v("1111") * v("011"), "1111101", "mult 4-bit -1 * 3-bit 3 = -3 in 7 bits");
    cv16(v("00000000") * v("00000101"), "0000000000000000", "mult 0 * 5");
    cv16(v("0000000X") * v("00000001"), "XXXXXXXXXXXXXXXX", "mult with X -> all X (A:427-462), 16 bits");
    -- ---- comparisons vector,vector (S:218-300 -> A:1276-1325 is_less / is_less_or_equal, signs first)
    cb(v("11111111") < v("00000000"), true, "lt -1<0");
    cb(v("10000000") < v("01111111"), true, "lt -128<127");
    cb(v("01111111") < v("10000000"), false, "lt 127<-128");
    cb(v("0101") < v("00000110"), true, "lt 4-bit 5<6 (sign-extended)");
    cb(v("1000") < v("00000000"), true, "lt 4-bit -8<0 (sign-extended)");
    cb(v("00000101") < v("00000101"), false, "lt equal");
    cb(v("00000101") <= v("00000101"), true, "le equal");
    cb(v("11111111") <= v("00000000"), true, "le -1<=0");
    cb(v("00000001") > v("11111111"), true, "gt 1>-1");
    cb(v("10000000") > v("01111111"), false, "gt -128>127");
    cb(v("11111111") >= v("00000000"), false, "ge -1>=0");
    cb(v("11111111") >= v("11111111"), true, "ge equal");
    cb(v("1111") = v("11111111"), true, "eq sign-extended -1 (A:1741-1747 CONV_SIGNED to max length)");
    cb(v("1111") = v("00001111"), false, "eq 4-bit -1 vs 15");
    cb(v("1111") /= v("11111111"), false, "ne sign-extended -1");
    cb(v("0101") /= v("00000100"), true, "ne 5 vs 4");
    -- ---- comparisons vector,integer (length = L'length: A:1437-1444 "<", A:1601-1609 ">"; integer wraps to L'length bits)
    cb(v("11111111") < 0, true, "lt -1<0");
    cb(v("00000000") > (-1), true, "gt 0>-1");
    cb(v("01111111") < 200, false, "lt 127<200: CONV_SIGNED(200,8) = -56, signs differ, A(sign)='0' -> false");
    cb(v("01111111") > 200, true, "gt 127>200: is_less(-56,127): A(sign)='1' -> true");
    cb(v("11111111") <= 255, true, "le -1<=255: 255 wraps to -1, equal -> true");
    cb(v("00000100") >= 260, true, "ge 4>=260: 260 wraps to 4, equal -> true");
    cb(v("11111111") = (-1), true, "eq -1");
    cb(v("11111111") = 255, true, "eq vec=255: CONV_SIGNED(255,8) = -1 (A:1786-1792 length = L'length)");
    cb(v("00000101") = 5, true, "eq 5");
    cb(v("00000101") /= 261, false, "ne vec/=261: 261 wraps to 5");
    cb(v("00000101") /= 6, true, "ne 5/=6");
    -- ---- comparisons integer,vector (length = R'length)
    cb((-1) < v("00000000"), true, "int<vec -1<0");
    cb(5 >= v("00000110"), false, "int>=vec 5>=6");
    cb(300 = v("00101100"), true, "int=vec: 300 wraps to 44");
    cb(3 /= v("00000011"), false, "int/=vec equal");
    cb(200 < v("00000000"), true, "int<vec 200<0: CONV_SIGNED(200,8) = -56 < 0");
    -- ---- comparisons with metavalues (is_less A:1276-1301: differing signs give A(sign)='1', X is not '1')
    cb(v("0000000X") < v("00000001"), false, "lt X vs 1: all-X operand, sign X /= 0, A(sign)='1' false");
    cb(v("0000000X") <= v("00000001"), false, "le X vs 1: signs differ, A(sign)='1' false (A:1303-1325)");
    cb(v("00000001") > v("0000000X"), false, "gt 1 > X: is_less(X, 1): A(sign)=X, not '1' -> false");
    cb(v("00000001") >= v("0000000X"), false, "ge 1 >= X: is_less_or_equal(X, 1) false");
    cb(v("0000000X") < v("0000000U"), false, "lt X vs U: both all X, equal signs, no bit is 0/1 -> false");
    cb(v("0000000X") <= v("0000000U"), false, "le X vs U: result recomputed from 0/1 tests -> false");
    cb(v("0000000X") = v("0000000U"), true, "eq X vs U: both all X, bitwise_eql true (A:1741-1747)");
    cb(v("0000000X") /= v("0000000U"), false, "ne X vs U");
    cb(v("0000000X") = v("00000001"), false, "eq X vs 1");
    cb(v("0000000X") = 1, false, "eq X vs integer 1");
    -- ---- SHL / SHR (S:321-331 -> SHL(SIGNED, UNSIGNED(COUNT)) A:1908-1936; SHR A:1967-1995: sign fill)
    cv8(SHL(v("00000001"), v("011")), "00001000", "shl 1<<3");
    cv8(SHL(v("10000001"), v("1")), "00000010", "shl by 1 drops msb, zero fill");
    cv8(SHL(v("00000011"), v("10")), "00001100", "shl 3<<2 (count 10 = 2, UNSIGNED)");
    cv8(SHL(v("11111111"), v("1000")), "00000000", "shl by 8: 2**3 > result_msb -> zeros");
    cv8(SHL(v("11111111"), v("0000")), "11111111", "shl by 0");
    cv8(SHR(v("10000001"), v("1")), "11000000", "shr by 1: sign fill");
    cv8(SHR(v("01000000"), v("11")), "00001000", "shr 64>>3");
    cv8(SHR(v("10000000"), v("110")), "11111110", "shr -128 >> 6 (count 110 = 6, UNSIGNED)");
    cv8(SHR(v("10000001"), v("1000")), "11111111", "shr by 8: all sign bits");
    cv8(SHR(v("01111111"), v("1000")), "00000000", "shr positive by 8");
    cv8(SHL(v("00000001"), v("00H")), "00000010", "shl count H = 1 (MAKE_BINARY A:233-243)");
    cv8(SHL(v("00000001"), v("00X")), "XXXXXXXX", "shl count X -> all X (A:1908-1920)");
    cv8(SHR(v("00000001"), v("0U1")), "XXXXXXXX", "shr count U -> all X (A:1967-1980)");
    cv8(SHL(v("0000000U"), v("001")), "000000U0", "shl keeps U in arg (ARG not made binary)");
    cv8(SHR(v("U0000000"), v("001")), "UU000000", "shr by 1 keeps U and sign-fills with U (sign_bit := ARG(left), A:1967-1983)");
    -- ---- CONV_INTEGER (S:335-341 -> A:2034-2062: two's complement, metavalue bit = 0 with warning)
    ci(conv_integer(v("11111111")), -1, "conv_integer -1");
    ci(conv_integer(v("10000000")), -128, "conv_integer -128");
    ci(conv_integer(v("01111111")), 127, "conv_integer 127");
    ci(conv_integer(v("00000000")), 0, "conv_integer 0");
    ci(conv_integer(v("1")), -1, "conv_integer 1-bit '1' = -1 (result 0 - 2**0, A:2034-2062)");
    ci(conv_integer(v("0")), 0, "conv_integer 1-bit '0'");
    ci(conv_integer(v("0000000X")), 0, "conv_integer X bit -> 0 + warning (A:2034-2062)");
    ci(conv_integer(v("1000000X")), -128, "conv_integer 1000000X = -128 + 0");
    ci(conv_integer(v("X0000001")), 1, "conv_integer X sign element: MAKE_BINARY X is not '1' -> positive 1");
    ci(conv_integer(v("H0000000")), -128, "conv_integer sign H is '1' (A:2034-2062)");
    ci(conv_integer(v("L0000001")), 1, "conv_integer sign L is '0'");
    ci(conv_integer(v("11111111111111111111111111111111")), -1, "conv_integer 32 ones: (result - 2**30) - 2**30 (A:2034-2062)");
    ci(conv_integer(v("10000000000000000000000000000000")), -2147483648, "conv_integer 32-bit min");
    ci(conv_integer(v("01111111111111111111111111111111")), 2147483647, "conv_integer 32-bit max");

    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== e2_audit_synopsys_misc_3 ====
--
-- BD2 E2 D-a2 audit: Synopsys STD_LOGIC_MISC reductions AND_REDUCE NAND_REDUCE
-- OR_REDUCE NOR_REDUCE XOR_REDUCE XNOR_REDUCE on STD_LOGIC_VECTOR and
-- STD_ULOGIC_VECTOR (third_party/synopsys-ieee/std_logic_misc-body.vhdl;
-- M:<line> = that file).  AND/OR/XOR_REDUCE fold the operator of
-- STD_LOGIC_1164 over the elements starting from '1' / '0' / '0' (M:512-521,
-- M:529-538, M:546-555 and the STD_ULOGIC_VECTOR copies M:564-573, M:581-590,
-- M:598-607); NAND/NOR/XNOR are "not" of them (M:523-527, M:540-544, M:557-561).
-- 1164 tables used: and: '0' dominates, else U beats everything, any other
-- metavalue gives X; or: '1' dominates, else U beats; xor: U beats everything,
-- then any metavalue gives X.  L and H act as 0 and 1.  The result of a null
-- array is the fold identity.
library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_misc.all;
entity e2_audit_synopsys_misc_3 is
end entity;

architecture test of e2_audit_synopsys_misc_3 is
  shared variable ok : boolean := true;
  function v(s : string) return std_logic_vector is
    variable r : std_logic_vector(s'length - 1 downto 0);
    variable k : integer := s'length - 1;
  begin
    for i in 0 to s'length - 1 loop
      case s(s'low + i) is
        when 'U' => r(k) := 'U'; when 'X' => r(k) := 'X';
        when '0' => r(k) := '0'; when '1' => r(k) := '1';
        when 'Z' => r(k) := 'Z'; when 'W' => r(k) := 'W';
        when 'L' => r(k) := 'L'; when 'H' => r(k) := 'H';
        when others => r(k) := '-';
      end case;
      k := k - 1;
    end loop;
    return r;
  end function;
  procedure cv1(got : std_logic_vector(0 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 1);
  begin
    for i in 0 to 0 loop
      r(i + 1) := t(std_ulogic'pos(got(0 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv2(got : std_logic_vector(1 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 2);
  begin
    for i in 0 to 1 loop
      r(i + 1) := t(std_ulogic'pos(got(1 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv3(got : std_logic_vector(2 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 3);
  begin
    for i in 0 to 2 loop
      r(i + 1) := t(std_ulogic'pos(got(2 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv4(got : std_logic_vector(3 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 4);
  begin
    for i in 0 to 3 loop
      r(i + 1) := t(std_ulogic'pos(got(3 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv7(got : std_logic_vector(6 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 7);
  begin
    for i in 0 to 6 loop
      r(i + 1) := t(std_ulogic'pos(got(6 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv8(got : std_logic_vector(7 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 8);
  begin
    for i in 0 to 7 loop
      r(i + 1) := t(std_ulogic'pos(got(7 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv9(got : std_logic_vector(8 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 9);
  begin
    for i in 0 to 8 loop
      r(i + 1) := t(std_ulogic'pos(got(8 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv16(got : std_logic_vector(15 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 16);
  begin
    for i in 0 to 15 loop
      r(i + 1) := t(std_ulogic'pos(got(15 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cv32(got : std_logic_vector(31 downto 0); exp : string; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
    variable r : string(1 to 32);
  begin
    for i in 0 to 31 loop
      r(i + 1) := t(std_ulogic'pos(got(31 - i)) + 1);
    end loop;
    if r /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & r & " expected " & exp severity error;
    end if;
  end procedure;
  procedure cb(got : boolean; exp : boolean; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & boolean'image(got) & " expected " & boolean'image(exp) severity error;
    end if;
  end procedure;
  procedure ci(got : integer; exp : integer; nm : string) is
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & integer'image(got) & " expected " & integer'image(exp) severity error;
    end if;
  end procedure;
  function u(s : string) return std_ulogic_vector is
    variable r : std_ulogic_vector(s'length - 1 downto 0);
    variable k : integer := s'length - 1;
  begin
    for i in 0 to s'length - 1 loop
      case s(s'low + i) is
        when 'U' => r(k) := 'U'; when 'X' => r(k) := 'X';
        when '0' => r(k) := '0'; when '1' => r(k) := '1';
        when 'Z' => r(k) := 'Z'; when 'W' => r(k) := 'W';
        when 'L' => r(k) := 'L'; when 'H' => r(k) := 'H';
        when others => r(k) := '-';
      end case;
      k := k - 1;
    end loop;
    return r;
  end function;
  procedure cs(got : std_ulogic; exp : std_ulogic; nm : string) is
    constant t : string(1 to 9) := "UX01ZWLH-";
  begin
    if got /= exp then
      ok := false;
      report "e2_audit_synopsys_misc_3: " & nm & " got " & t(std_ulogic'pos(got) + 1)
        & " expected " & t(std_ulogic'pos(exp) + 1) severity error;
    end if;
  end procedure;
begin
  process
    variable s : std_logic;
    variable nl : std_logic_vector(0 downto 1);
    variable unl : std_ulogic_vector(0 downto 1);
    variable va : std_logic_vector(0 to 3) := "1011";
  begin

    -- ---- STD_LOGIC_VECTOR overloads (M:512-561)
    s := and_reduce(v("1111")); cs(s, '1', "and_reduce 1111 (M:516-519: 1 and 1 ...)");
    s := and_reduce(v("1011")); cs(s, '0', "and_reduce 1011");
    s := and_reduce(v("11X1")); cs(s, 'X', "and_reduce 11X1: 1 and X = X");
    s := and_reduce(v("1U11")); cs(s, 'U', "and_reduce 1U11: 1 and U = U");
    s := and_reduce(v("XU1")); cs(s, 'U', "and_reduce XU1: X and U = U (1164 and table row X col U)");
    s := and_reduce(v("0U11")); cs(s, '0', "and_reduce 0U11: 0 dominates U");
    s := and_reduce(v("U011")); cs(s, '0', "and_reduce U011: U and 0 = 0");
    s := and_reduce(v("1HH1")); cs(s, '1', "and_reduce 1HH1: H acts as 1");
    s := and_reduce(v("1L11")); cs(s, '0', "and_reduce 1L11: L acts as 0");
    s := and_reduce(v("1Z11")); cs(s, 'X', "and_reduce 1Z11: Z gives X");
    s := and_reduce(v("1W11")); cs(s, 'X', "and_reduce 1W11: W gives X");
    s := and_reduce(v("1-11")); cs(s, 'X', "and_reduce 1-11: - gives X");
    s := and_reduce(v("1")); cs(s, '1', "and_reduce single 1");
    s := and_reduce(v("0")); cs(s, '0', "and_reduce single 0");
    s := nand_reduce(v("1111")); cs(s, '0', "nand_reduce 1111 (M:526: not AND_REDUCE)");
    s := nand_reduce(v("1011")); cs(s, '1', "nand_reduce 1011");
    s := nand_reduce(v("11X1")); cs(s, 'X', "nand_reduce 11X1: not X = X");
    s := nand_reduce(v("1U11")); cs(s, 'U', "nand_reduce 1U11: not U = U");
    s := or_reduce(v("0000")); cs(s, '0', "or_reduce 0000 (M:533-536)");
    s := or_reduce(v("0100")); cs(s, '1', "or_reduce 0100");
    s := or_reduce(v("0X00")); cs(s, 'X', "or_reduce 0X00: 0 or X = X");
    s := or_reduce(v("0U00")); cs(s, 'U', "or_reduce 0U00: 0 or U = U");
    s := or_reduce(v("UX1")); cs(s, '1', "or_reduce UX1: 1 dominates");
    s := or_reduce(v("1XU")); cs(s, '1', "or_reduce 1XU: 1 dominates");
    s := or_reduce(v("XU")); cs(s, 'U', "or_reduce XU: X or U = U");
    s := or_reduce(v("LLH")); cs(s, '1', "or_reduce LLH: H acts as 1");
    s := or_reduce(v("LL")); cs(s, '0', "or_reduce LL: L acts as 0");
    s := or_reduce(v("0Z00")); cs(s, 'X', "or_reduce 0Z00: Z gives X");
    s := or_reduce(v("0-00")); cs(s, 'X', "or_reduce 0-00: - gives X");
    s := nor_reduce(v("0000")); cs(s, '1', "nor_reduce 0000 (M:543)");
    s := nor_reduce(v("0100")); cs(s, '0', "nor_reduce 0100");
    s := nor_reduce(v("0W00")); cs(s, 'X', "nor_reduce 0W00: not X = X");
    s := nor_reduce(v("0U00")); cs(s, 'U', "nor_reduce 0U00");
    s := xor_reduce(v("1011")); cs(s, '1', "xor_reduce 1011: three ones (M:550-553)");
    s := xor_reduce(v("1001")); cs(s, '0', "xor_reduce 1001: two ones");
    s := xor_reduce(v("0000")); cs(s, '0', "xor_reduce 0000");
    s := xor_reduce(v("1X1")); cs(s, 'X', "xor_reduce 1X1");
    s := xor_reduce(v("1U")); cs(s, 'U', "xor_reduce 1U");
    s := xor_reduce(v("XU")); cs(s, 'U', "xor_reduce XU: X xor U = U");
    s := xor_reduce(v("LH")); cs(s, '1', "xor_reduce LH: L=0 xor H=1 = 1");
    s := xor_reduce(v("HH")); cs(s, '0', "xor_reduce HH: 1 xor 1 = 0");
    s := xor_reduce(v("1Z1")); cs(s, 'X', "xor_reduce 1Z1");
    s := xnor_reduce(v("1011")); cs(s, '0', "xnor_reduce 1011 (M:560)");
    s := xnor_reduce(v("1001")); cs(s, '1', "xnor_reduce 1001");
    s := xnor_reduce(v("1X1")); cs(s, 'X', "xnor_reduce 1X1");
    s := xnor_reduce(v("1U")); cs(s, 'U', "xnor_reduce 1U");
    -- ---- null arrays: the fold identity ('1' for and, '0' for or and xor)
    s := and_reduce(nl); cs(s, '1', "and_reduce null (M:516,520)");
    s := nand_reduce(nl); cs(s, '0', "nand_reduce null");
    s := or_reduce(nl); cs(s, '0', "or_reduce null (M:533,537)");
    s := nor_reduce(nl); cs(s, '1', "nor_reduce null");
    s := xor_reduce(nl); cs(s, '0', "xor_reduce null (M:550,554)");
    s := xnor_reduce(nl); cs(s, '1', "xnor_reduce null");
    -- ---- ascending range: the fold is range independent
    s := and_reduce(va); cs(s, '0', "and_reduce ascending range 0 to 3 (1,0,1,1)");
    s := or_reduce(va); cs(s, '1', "or_reduce ascending range");
    s := xor_reduce(va); cs(s, '1', "xor_reduce ascending range: three ones");
    -- ---- STD_ULOGIC_VECTOR overloads (M:564-613)
    s := and_reduce(u("1111")); cs(s, '1', "and_reduce ulv 1111 (M:564-573)");
    s := and_reduce(u("1X11")); cs(s, 'X', "and_reduce ulv 1X11");
    s := and_reduce(u("1U11")); cs(s, 'U', "and_reduce ulv 1U11");
    s := and_reduce(u("0U11")); cs(s, '0', "and_reduce ulv 0U11");
    s := nand_reduce(u("1111")); cs(s, '0', "nand_reduce ulv 1111 (M:575-579)");
    s := nand_reduce(u("1011")); cs(s, '1', "nand_reduce ulv 1011");
    s := or_reduce(u("0000")); cs(s, '0', "or_reduce ulv 0000 (M:581-590)");
    s := or_reduce(u("0H00")); cs(s, '1', "or_reduce ulv 0H00");
    s := or_reduce(u("0X00")); cs(s, 'X', "or_reduce ulv 0X00");
    s := nor_reduce(u("0000")); cs(s, '1', "nor_reduce ulv 0000 (M:592-596)");
    s := nor_reduce(u("1000")); cs(s, '0', "nor_reduce ulv 1000");
    s := xor_reduce(u("1011")); cs(s, '1', "xor_reduce ulv 1011 (M:598-607)");
    s := xor_reduce(u("1U")); cs(s, 'U', "xor_reduce ulv 1U");
    s := xnor_reduce(u("1011")); cs(s, '0', "xnor_reduce ulv 1011 (M:609-613)");
    s := xnor_reduce(u("1001")); cs(s, '1', "xnor_reduce ulv 1001");
    s := and_reduce(unl); cs(s, '1', "and_reduce ulv null");
    s := or_reduce(unl); cs(s, '0', "or_reduce ulv null");
    s := xor_reduce(unl); cs(s, '0', "xor_reduce ulv null");
    s := nand_reduce(unl); cs(s, '0', "nand_reduce ulv null");
    s := nor_reduce(unl); cs(s, '1', "nor_reduce ulv null");
    s := xnor_reduce(unl); cs(s, '1', "xnor_reduce ulv null");

    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

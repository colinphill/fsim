-- fsim-expect: FSIM-ELAB-VHAGG-022 std=1993 lines=25-43
-- fsim-expect: FSIM-ELAB-VHARRAYAGG-003 std=1993 lines=46-54
-- fsim-expect: FSIM-ELAB-VHALIAS-004 std=1993 lines=57-65
-- fsim-expect: FSIM-ELAB-VHDLCASE-011 std=1993 lines=68-84
-- fsim-expect: FSIM-ELAB-VHARRAY-006 std=1993 lines=87-101
-- fsim-expect: FSIM-ELAB-VHDLCASE-003 std=1993 lines=104-121
-- fsim-expect: FSIM-ELAB-VHDLCASE-005 std=1993 lines=124-140
-- fsim-expect: FSIM-ELAB-VHDLCASE-004 std=1993 lines=143-158
-- fsim-expect: FSIM-ELAB-091 std=1993 lines=161-172
-- fsim-expect: FSIM-ELAB-VHPHYSICAL-011 std=1993 lines=175-189
-- fsim-expect: FSIM-ELAB-VHAGG-003 std=1993 lines=192-208
-- fsim-expect: FSIM-ELAB-068 std=1993 lines=211-225
-- fsim-expect: FSIM-ELAB-VHPROC-018 std=1993 lines=228-243
-- fsim-expect: FSIM-ELAB-059 std=1993 lines=246-258
-- fsim-expect: FSIM-ELAB-VHBODY-001 std=1993 lines=261-269
-- fsim-expect: FSIM-ELAB-VHPORT-005 std=1993 lines=272-288
-- fsim-expect: FSIM-ELAB-VHRANGE-004 std=1993 lines=291-299
-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 std=1993 lines=302-317
-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=1993 lines=320-340
-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=1993 lines=343-363
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== aggregate_choice_not_locally_static ====
-- IEEE 1076-2008 9.3.3.3: a choice that is not locally static (here a
-- variable's value) is allowed only in an aggregate with a single element
-- association that has a single choice; this aggregate also has an others
-- choice. Its target's index range is known only at run time, so the
-- choice is not checked against a static index range. nvc 1.23.1 reports
-- the same error (1993, 2008); Vivado xsim 2025.2.1 accepts it.
entity aggregate_choice_not_locally_static is
end entity;

architecture a of aggregate_choice_not_locally_static is
begin
  process
    variable n : natural := 3;
    variable v : bit_vector(n + 4 downto 0);
  begin
    v := (n => '1', others => '0');
    wait;
  end process;
end architecture;

-- ==== aggregate_choice_range ====
-- IEEE 1076-2008 9.3.3.3: a named aggregate choice lies in the index range.
entity aggregate_choice_range is
end entity;

architecture a of aggregate_choice_range is
  subtype pair is bit_vector(2 downto 1);
  constant c : pair := (3 => '1', others => '0');
begin
end architecture;

-- ==== alias_of_type ====
-- IEEE 1076-1993 4.3.3: only an object alias has a subtype indication.
entity alias_of_type is
end entity;

architecture a of alias_of_type is
  type x is range 1 to 10;
  alias y : x is x;
begin
end architecture;

-- ==== case_variable_choice ====
-- IEEE 1076-2008 10.9: case choices are locally static, not variables.
entity case_variable_choice is
end entity;

architecture a of case_variable_choice is
begin
  process
    variable k : integer := 1;
    variable p : integer := 5;
  begin
    case p is
      when k => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;

-- ==== d7_array_length_mismatch ====
-- IEEE 1076-2019 10.6.2.1: the value of a variable assignment has the length of its target (both locally static).
entity d7_array_length_mismatch is
end entity;

architecture a of d7_array_length_mismatch is
begin
  process
    type bits is array (integer range <>) of bit;
    variable short : bits(1 to 4);
    variable long : bits(1 to 8);
  begin
    short := long;
    wait;
  end process;
end architecture;

-- ==== d7_case_duplicate_choice ====
-- IEEE 1076-2019 10.9: each value of the selector type is represented once in the choices.
entity d7_case_duplicate_choice is
end entity;

architecture a of d7_case_duplicate_choice is
begin
  process
    type month is (jan, feb, mar);
    variable m : month := jan;
  begin
    case m is
      when jan => null;
      when feb | jan => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;

-- ==== d7_case_missing_value ====
-- IEEE 1076-2019 10.9: without OTHERS the choices cover every value of the selector subtype.
entity d7_case_missing_value is
end entity;

architecture a of d7_case_missing_value is
begin
  process
    type level is (low, mid, high);
    variable l : level := low;
  begin
    case l is
      when low => null;
      when high => null;
    end case;
    wait;
  end process;
end architecture;

-- ==== d7_case_overlapping_ranges ====
-- IEEE 1076-2019 10.9: choices and ranges of one case statement do not overlap.
entity d7_case_overlapping_ranges is
end entity;

architecture a of d7_case_overlapping_ranges is
begin
  process
    variable k : integer range 0 to 9 := 0;
  begin
    case k is
      when 0 to 5 => null;
      when 4 to 9 => null;
    end case;
    wait;
  end process;
end architecture;

-- ==== d7_integer_negative_exponent ====
-- IEEE 1076-2019 9.2.8: an integer left operand of ** takes a nonnegative exponent.
entity d7_integer_negative_exponent is
end entity;

architecture a of d7_integer_negative_exponent is
begin
  process
    variable k : integer := 10 ** (-2);
  begin
    wait;
  end process;
end architecture;

-- ==== d7_physical_real_range ====
-- IEEE 1076-2019 5.2.4.1: the range of a physical type has bounds of an integer type.
entity d7_physical_real_range is
end entity;

architecture a of d7_physical_real_range is
begin
  process
    type weight is range 0.0 to 1000.0
      units
        g;
      end units;
  begin
    wait;
  end process;
end architecture;

-- ==== d7_record_aggregate_unknown_element ====
-- IEEE 1076-2019 9.3.3.2: a named choice of a record aggregate is an element of the record type.
entity d7_record_aggregate_unknown_element is
end entity;

architecture a of d7_record_aggregate_unknown_element is
begin
  process
    type pair is record
      a : integer;
      b : integer;
    end record;
    variable p : pair;
  begin
    p := (a => 1, c => 2);
    wait;
  end process;
end architecture;

-- ==== d7_slice_wrong_direction ====
-- IEEE 1076-2019 8.5: a non-null slice has the direction of its prefix and bounds in its index range.
entity d7_slice_wrong_direction is
end entity;

architecture a of d7_slice_wrong_direction is
begin
  process
    type bits is array (integer range <>) of bit;
    variable b : bits(1 to 8);
    variable c : bits(0 to 2);
  begin
    c := b(4 downto 2);
    wait;
  end process;
end architecture;

-- ==== d7_variable_formal_literal_actual ====
-- IEEE 1076-2019 4.2.2.3, 6.5.7.1: the actual of a formal of class variable is a variable.
entity d7_variable_formal_literal_actual is
end entity;

architecture a of d7_variable_formal_literal_actual is
begin
  process
    procedure bump(variable v : inout integer) is
    begin
      v := v + 1;
    end procedure;
  begin
    bump(6);
    wait;
  end process;
end architecture;

-- ==== d7_wait_on_variable ====
-- IEEE 1076-2019 10.2: each name of a sensitivity list denotes a signal.
entity d7_wait_on_variable is
end entity;

architecture a of d7_wait_on_variable is
begin
  process
    variable v : bit := '0';
  begin
    wait on v;
    wait;
  end process;
end architecture;

-- ==== missing_body ====
-- IEEE 1076-2008 4.2.1: a subprogram declared in an architecture has its
-- body in the same declarative part.
entity missing_body is
end entity;

architecture a of missing_body is
  function twice(value : integer) return integer;
begin
end architecture;

-- ==== nonstatic_port_actual ====
-- IEEE 1076-1993 1.1.1.2: a port actual that is a name is a static name.
entity nonstatic_port_leaf is
  port (f : in bit);
end entity;

architecture a of nonstatic_port_leaf is
begin
end architecture;

entity nonstatic_port_actual is
  port (bits : in bit_vector(1 to 8); index : in integer range 1 to 8);
end entity;

architecture a of nonstatic_port_actual is
begin
  leaf : entity work.nonstatic_port_leaf port map (bits(index));
end architecture;

-- ==== nonstatic_type_range ====
-- IEEE 1076-1993 3.1.2: an integer type definition has a locally static range.
entity nonstatic_type_range is
  generic (low : integer := 0);
end entity;

architecture a of nonstatic_type_range is
  type count is range low to 1000;
begin
end architecture;

-- ==== string_index_range ====
-- IEEE 1076-2008 8.4: a static index of a constrained STRING lies in its
-- index range.
entity string_index_range is
end entity;

architecture a of string_index_range is
begin
  process
    variable text : string(1 to 4) := "abcd";
  begin
    if text(5) = 'e' then
      report "unreachable";
    end if;
    wait;
  end process;
end architecture;

-- ==== vhdl_case_choice_concatenation_1993 ====
-- IEEE 1076-1993 8.8, 7.4.1: a case choice is locally static, and an
-- operator of a locally static expression is an implicitly defined operator
-- whose operands and result are scalar; "0" & "1" concatenates arrays
-- (VHDL-2008 9.4.2 drops the scalar requirement).
entity vhdl_case_choice_concatenation_1993 is
end entity;

architecture a of vhdl_case_choice_concatenation_1993 is
  signal sel : bit_vector(1 downto 0);
begin
  process
  begin
    case sel is
      when "0" & "1" => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;
-- Vivado xsim 2025.2.1 (11-25): xvhdl has no VHDL-1993 mode; under its default standard it accepts
-- the design (analysis, elaboration and run rc=0), so the 1993 rule cannot be checked there.

-- ==== vhdl_case_choice_numeric_std_1993 ====
-- IEEE 1076-1993 8.8, 7.4.1 d): a case choice is locally static, and a
-- function call is a locally static primary only when it calls an implicitly
-- defined operator; NUMERIC_STD.TO_SIGNED is not one (VHDL-2008 9.4.2 e)
-- adds the operations of NUMERIC_STD).
library ieee;
use ieee.numeric_std.all;
entity vhdl_case_choice_numeric_std_1993 is
end entity;

architecture a of vhdl_case_choice_numeric_std_1993 is
  signal sel : signed(7 downto 0);
begin
  process
  begin
    case sel is
      when to_signed(3, 8) => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;

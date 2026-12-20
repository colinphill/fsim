-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=25-46
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=49-61
-- fsim-expect: FSIM-VHDL-TYPE-002 std=1993 lines=64-79
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=82-98
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=101-113
-- fsim-expect: FSIM-VHDL-NAME-010 std=1993 lines=116-133
-- fsim-expect: FSIM-VHDL-NAME-001 std=1993 lines=136-152
-- fsim-expect: FSIM-VHDL-NAME-001 std=1993 lines=155-173
-- fsim-expect: FSIM-VHDL-ASSOC-002 std=1993 lines=176-192
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=195-209
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=212-224
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=227-238
-- fsim-expect: FSIM-VHDL-CONV-002 std=1993 lines=241-259
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=262-278
-- fsim-expect: FSIM-VHDL-RANGE-001 std=1993 lines=281-288
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=291-310
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=313-328
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=331-346
-- fsim-expect: FSIM-VHDL-TYPE-001 std=1993 lines=349-370
-- fsim-expect: FSIM-VHDL-NAME-007 std=1993 lines=373-380
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== access_object_from_designated_record ====
-- A designated record value is not an access value; allocating it requires `new`.
entity access_object_from_designated_record is
end entity;

architecture test of access_object_from_designated_record is
    type cell;
    type link is access cell;
    type cell is record
        value : integer;
        succ : link;
        pred : link;
    end record;
begin
    check : process is
        variable null_link : link := null;
        variable allocated_link : link := new cell'(0, null, null);
        variable copied_link : link := allocated_link;
        variable missing_allocator : link := cell'(0, null, null);
    begin
        wait;
    end process;
end architecture;

-- ==== allocator_to_scalar ====
-- IEEE 1076-2008 9.3.7: an allocator is a value of an access type.
entity allocator_to_scalar is
end entity;

architecture a of allocator_to_scalar is
begin
  process
    variable count : integer;
  begin
    count := new integer;
    wait;
  end process;
end architecture;

-- ==== ambiguous_bit_literals ====
-- IEEE 1076-2008 9.2.3: '0' is both a BIT and a CHARACTER literal, so the
-- type of the comparison operands is ambiguous.
entity ambiguous_bit_literals is
end entity;

architecture a of ambiguous_bit_literals is
begin
  process
    variable k : integer := 0;
  begin
    if '0' = '0' then
      k := 5;
    end if;
    wait;
  end process;
end architecture;

-- ==== call_arity ====
-- IEEE 1076-2008 4.2.2.1: every formal without a default has an actual.
entity call_arity is
end entity;

architecture a of call_arity is
  function sum(left : integer; right : integer) return integer is
  begin
    return left + right;
  end function;
begin
  process
    variable total : integer;
  begin
    total := sum(1);
    wait;
  end process;
end architecture;

-- ==== character_to_bit ====
-- IEEE 1076-2008 10.5.2.1: the CHARACTER literal NUL is not a BIT value.
entity character_to_bit is
end entity;

architecture a of character_to_bit is
  signal k : bit;
begin
  process
  begin
    k <= nul after 10 ns;
    wait;
  end process;
end architecture;

-- ==== d7_function_result_no_element ====
-- IEEE 1076-2019 8.3: a selected name whose prefix is a function call
-- selects an element of the record the function returns.
entity d7_function_result_no_element is
end entity;

architecture a of d7_function_result_no_element is
  function f return boolean is
  begin
    return true;
  end function;
begin
  process
    variable b : boolean;
  begin
    b := f.e;
    wait;
  end process;
end architecture;

-- ==== d7_physical_primary_unit_scaled ====
-- IEEE 1076-2019 5.2.4.1: the primary unit declaration is an identifier alone.
-- Its value names the unit inside its own declaration, where the unit is not
-- yet visible (12.3): name analysis rejects it first.
entity d7_physical_primary_unit_scaled is
end entity;

architecture a of d7_physical_primary_unit_scaled is
begin
  process
    type weight is range 0 to 1000
      units
        g = 1 g;
      end units;
  begin
    wait;
  end process;
end architecture;

-- ==== d7_physical_secondary_unknown_unit ====
-- IEEE 1076-2019 5.2.4.1: a secondary unit is defined by a unit of the same type declared before it.
-- A unit declared after its use is not visible there (12.3): name analysis
-- rejects it first.
entity d7_physical_secondary_unknown_unit is
end entity;

architecture a of d7_physical_secondary_unknown_unit is
begin
  process
    type weight is range 0 to 1000
      units
        g;
        kg = 1000 t;
        t = 1000 kg;
      end units;
  begin
    wait;
  end process;
end architecture;

-- ==== d7_signal_formal_variable_actual ====
-- IEEE 1076-2019 4.2.2.3, 6.5.7.1: the actual of a formal of class signal is a static signal name.
entity d7_signal_formal_variable_actual is
end entity;

architecture a of d7_signal_formal_variable_actual is
begin
  process
    variable v : bit := '0';
    procedure drive(signal s : out bit) is
    begin
      s <= '1';
    end procedure;
  begin
    drive(v);
    wait;
  end process;
end architecture;

-- ==== integer_condition ====
-- IEEE 1076-2008 10.8: an if condition has type BOOLEAN.
entity integer_condition is
end entity;

architecture a of integer_condition is
begin
  process
    variable count : integer := 1;
  begin
    if count then
      count := 0;
    end if;
    wait;
  end process;
end architecture;

-- ==== integer_report ====
-- IEEE 1076-2008 10.3: a report expression has type STRING.
entity integer_report is
end entity;

architecture a of integer_report is
begin
  process
    variable count : integer := 1;
  begin
    report count;
    wait;
  end process;
end architecture;

-- ==== k4_design_unit_primary ====
-- IEEE 1076-1993 7.1, 1076-2019 9.1: the only names that are primaries
-- denote objects or values. The name of the enclosing entity (or
-- architecture) denotes a design unit, so it has no interpretation at
-- compile time (12.5).
entity k4_design_unit_primary is
  type small_int is range 0 to 7;
end entity;

architecture a of k4_design_unit_primary is
  signal s_int : small_int := k4_design_unit_primary;
begin
end architecture;

-- ==== k5_conversion_index_types_1993 ====
-- IEEE 1076-1993 7.3.5: array types are closely related only when their
-- index types at each position are the same or closely related; an
-- enumeration index type and an integer one are neither.
entity k5_conversion_index_types_1993 is
end entity;

architecture a of k5_conversion_index_types_1993 is
  type colour is (red, green);
  type by_colour is array (colour) of bit;
  type by_number is array (0 to 1) of bit;
begin
  process
    variable c : by_colour;
    variable n : by_number;
  begin
    n := by_number(c);
    wait;
  end process;
end architecture;

-- ==== label_as_value ====
-- IEEE 1076-2008 12.3, 12.5: a statement label does not denote a value, so
-- the name has no interpretation at compile time.
entity label_as_value is
end entity;

architecture a of label_as_value is
  signal count : integer := 0;
begin
  driver : count <= 1;

  process
    variable copy : integer;
  begin
    copy := driver;
    wait;
  end process;
end architecture;

-- ==== mixed_range_bounds ====
-- IEEE 1076-2008 5.2.3.1: an integer type definition has integer bounds.
entity mixed_range_bounds is
end entity;

architecture a of mixed_range_bounds is
  type level is range 0 to 7.5;
begin
end architecture;

-- ==== procedure_in_expression ====
-- IEEE 1076-2008 4.2: a procedure call is a statement, never an expression.
entity procedure_in_expression is
end entity;

architecture a of procedure_in_expression is
  procedure bump(variable v : inout integer) is
  begin
    v := v + 1;
  end procedure;
begin
  process
    variable n : integer := 0;
  begin
    case bump(n) is
      when 0 => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;

-- ==== real_loop_bound ====
-- IEEE 1076-2008 10.10: a loop parameter range is discrete; a real
-- conversion or a physical unit is not.
entity real_loop_bound is
end entity;

architecture a of real_loop_bound is
begin
  process
    variable i2 : integer := 11;
  begin
    for c in 1 to real(i2) / 3 loop
      null;
    end loop;
    wait;
  end process;
end architecture;

-- ==== record_addition ====
-- IEEE 1076-2008 9.2.5: no predefined "+" exists for a record type.
entity record_addition is
end entity;

architecture a of record_addition is
  type pair is record
    x, y : integer;
  end record;
begin
  process
    variable p : pair := (1, 2);
  begin
    p := p + p;
    wait;
  end process;
end architecture;

-- ==== scalar_to_record_element ====
-- IEEE 1076-2008 10.6.2.1: an integer is not a value of a record element
-- whose type is a record.
entity scalar_to_record_element is
end entity;

architecture a of scalar_to_record_element is
  type inner is record
    b : bit;
    n : integer;
  end record;
  type outer is record
    flag : bit;
    item : inner;
  end record;
begin
  process
    variable v : outer;
  begin
    v.item := 10;
    wait;
  end process;
end architecture;

-- ==== type_mark_bound ====
-- IEEE 1076-2008 5.2.1: a range bound is an expression, not a type mark.
entity type_mark_bound is
end entity;

architecture a of type_mark_bound is
  type vector is array (positive to 7) of integer;
begin
end architecture;

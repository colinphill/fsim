-- fsim: top=vhdl_access_implicit_dereference_20261013(sim) top=vhdl_access_object_initializer_controls_batch57(test) top=d8_alias_element_slice(test) top=d8_alias_of_enumeration_type(test) top=vhdl_alias_package_variable_index_1993(test) top=aliases_and_array_formals(sim) top=d7_analysis_mode_legal(a) top=d8_array_conversion_discrete_range(test) top=d8_attribute_of_image_call(test) top=vhdl_attributes_and_conversions(sim) top=vhdl_block_boolean_array_static_batch58(sim) top=vhdl_block_boolean_concat_static_batch58(sim) top=vhdl_block_boolean_package_body_batch58(sim) top=vhdl_block_generic_enclosing_scope_batch58(sim) top=d8_boolean_literal_overload(test) top=vhdl_case_choice_attribute_function_1993(sim) top=vhdl_chained_function_result_indexing(sim) top=character_arrays_and_bounds(sim) top=vhdl_character_indexed_array_initializer(sim) top=vhdl_character_subtype_default_20261025(test) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== vhdl_access_implicit_dereference_20261013 ====
package vhdl_access_scalar_aliases_20261013 is
    type scalar_value is range -100 to 100;
    type scalar_pointer is access scalar_value;
    subtype scalar_pointer_alias is scalar_pointer;
end package;

entity vhdl_access_implicit_dereference_20261013 is
end entity;

use work.vhdl_access_scalar_aliases_20261013.all;

architecture sim of vhdl_access_implicit_dereference_20261013 is
begin
    test : process
        type node;
        type node_pointer is access node;
        type node_pointer_vector is array (natural range <>) of node_pointer;
        type node is record
            link : node_pointer;
            marker : integer;
        end record;

        procedure capture_marker(
            variable item : inout node_pointer;
            variable observed : out integer) is
        begin
            observed := item.marker;
        end procedure;

        type first_word_pointer is access bit_vector(0 to 3);
        type second_word_pointer is access bit_vector(0 to 3);
        type byte_word_pointer is access bit_vector(0 to 7);
        type unconstrained_byte_pointer is access bit_vector;

        variable first_node : node_pointer := new node;
        variable second_node : node_pointer := new node;
        variable first_word : first_word_pointer
            := new bit_vector'("1010");
        variable second_word : second_word_pointer
            := new bit_vector'("0110");
        variable byte_word : byte_word_pointer
            := new bit_vector'("00000000");
        variable unconstrained_byte : unconstrained_byte_pointer
            := new bit_vector(0 to 7);
        variable assigned_word : first_word_pointer;
        variable observed_marker : integer := 0;
        variable external_scalar_pointer :
            work.vhdl_access_scalar_aliases_20261013.scalar_pointer_alias
            := new work.vhdl_access_scalar_aliases_20261013.scalar_value'(37);
    begin
        first_node.marker := 17;
        second_node.marker := 29;
        first_node.link := second_node;

        capture_marker(first_node, observed_marker);
        assert observed_marker = 17
            report "access-typed formal lost implicit member dereference"
            severity failure;
        assert external_scalar_pointer.all = 37
            report "cross-package access subtype alias lost explicit .all"
            severity failure;

        assert first_node.marker = 17 and second_node.marker = 29
            report "implicit access-member reads mixed distinct heap objects"
            severity failure;
        assert first_node.all.marker = 17 and second_node.all.marker = 29
            report "explicit dereference member read lost heap root or offset"
            severity failure;
        assert first_node.link = second_node
            report "implicit access-member write lost the stored handle"
            severity failure;

        (first_node, second_node) := node_pointer_vector'(
            second_node, first_node);
        assert first_node.marker = 29 and second_node.marker = 17
            report "aggregate assignment did not snapshot access handles"
            severity failure;

        assert first_word.all = "1010"
            report "allocator did not inherit its bounded access context"
            severity failure;
        assert byte_word.all = "00000000"
            report "same-length BIT_VECTOR access equality failed"
            severity failure;
        assert unconstrained_byte.all = "00000000"
            report "unconstrained BIT_VECTOR access equality failed"
            severity failure;
        assert byte_word.all /= "0000"
            report "BIT_VECTOR access equality missed a length mismatch"
            severity failure;
        assert first_word.all(0 to 1) = "10"
            report "slice selection through an access object failed"
            severity failure;
        assert second_word(2) = '1'
            report "index selection through an access object failed"
            severity failure;

        assigned_word := new bit_vector'("1100");
        assert assigned_word.all = "1100"
            report "assignment allocator did not inherit access context"
            severity failure;

        deallocate(first_node);
        deallocate(second_node);
        deallocate(first_word);
        deallocate(second_word);
        deallocate(byte_word);
        deallocate(unconstrained_byte);
        deallocate(assigned_word);
        deallocate(external_scalar_pointer);
        assert first_node = null and second_node = null
            and first_word = null and second_word = null
            and byte_word = null and unconstrained_byte = null
            and assigned_word = null
            and external_scalar_pointer = null
            report "deallocation did not null every access object"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_access_object_initializer_controls_batch57 ====
-- Legal access initial values: null, allocation, and copying preserve sharing.
entity vhdl_access_object_initializer_controls_batch57 is
end entity;

architecture test of vhdl_access_object_initializer_controls_batch57 is
    type node;
    type node_ptr is access node;
    type node is record
        payload : integer;
        next_node : node_ptr;
    end record;
begin
    exercise : process is
        variable empty_ptr : node_ptr := null;
        variable allocated_ptr : node_ptr := new node'(
            payload => 7, next_node => null);
        variable copied_ptr : node_ptr := allocated_ptr;
    begin
        assert empty_ptr = null
            report "null access initialization changed value"
            severity failure;
        assert allocated_ptr /= null and copied_ptr = allocated_ptr
            report "allocator or access-copy initialization failed"
            severity failure;
        assert allocated_ptr.all.payload = 7
            report "allocated designated record payload is wrong"
            severity failure;
        copied_ptr.all := (payload => 19, next_node => null);
        assert allocated_ptr.all.payload = 19
            report "copied access value does not share its designated record"
            severity failure;
        empty_ptr := copied_ptr;
        assert empty_ptr = allocated_ptr
            report "access assignment did not preserve pointer identity"
            severity failure;
        empty_ptr := null;
        assert empty_ptr = null and allocated_ptr /= null
                and copied_ptr.all.payload = 19
            report "null assignment changed another access value"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_alias_element_slice ====
-- IEEE 1076-1993 4.3.3.1 / 1076-2019 6.6.2: an object alias without a subtype
-- indication denotes the named object, which may be an element, a slice or a
-- field; its type is that of the named part, not of the whole prefix.
entity d8_alias_element_slice is
end entity;

architecture test of d8_alias_element_slice is
    type rec is record
        q : integer;
        w : bit_vector(3 downto 0);
    end record;
    signal x : bit_vector(7 downto 0) := "10000011";
    signal r : rec := (q => 5, w => "0110");
    alias top : bit is x(7);
    alias low : bit_vector(1 downto 0) is x(1 downto 0);
    alias sq is r.q;
    alias rw is r.w;
begin
    process
    begin
        assert top = '1' severity failure;
        assert low = "11" severity failure;
        assert sq = 5 severity failure;
        assert rw(2) = '1' severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_alias_of_enumeration_type ====
-- IEEE 1076-1993 4.3.3: an alias of an enumeration type name also declares
-- the enumeration literals of that type.
package d8_alias_types is
    type system_status is (idle, active, overloaded);
end package;

entity d8_alias_of_enumeration_type is
end entity;

architecture test of d8_alias_of_enumeration_type is
    alias status_type is work.d8_alias_types.system_status;
begin
    p1 : process is
        variable status : status_type := idle;
    begin
        assert status = work.d8_alias_types.idle severity failure;
        status := active;
        assert status = work.d8_alias_types.active severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_alias_package_variable_index_1993 ====
-- IEEE 1076-1993 4.3.3.1, 6.3, 6.4: an object alias of an expanded name of a
-- package shared variable (`alias a is pkg.v`) denotes that whole variable,
-- so an indexed name through the alias writes the element of the package's
-- variable. Expected values from the LRM; also run on Vivado xsim 2025.2.1
-- (prints PASS).
package vhdl_alias_package_variable_index_1993_pkg is
    shared variable v : bit_vector(3 downto 0) := "0000";
end package;

use work.vhdl_alias_package_variable_index_1993_pkg;

entity vhdl_alias_package_variable_index_1993 is
end entity;

architecture test of vhdl_alias_package_variable_index_1993 is
begin
    process
        alias a is vhdl_alias_package_variable_index_1993_pkg.v;
    begin
        a(2) := '1';
        assert vhdl_alias_package_variable_index_1993_pkg.v = "0100" severity failure;
        assert a(2) = '1' severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_aliases_and_array_formals ====
-- IEEE 1076-1993 4.3.3.1: object aliases of slices and elements, with the
-- alias subtype's own index range; 2.1.1.1 and 3.2.1.1: subprogram formals of
-- unconstrained array types (STRING, arrays of INTEGER) take the index range
-- of their actuals, and functions return such arrays; 13.4.1: integer
-- literals with an exponent.
entity aliases_and_array_formals is
end entity;

architecture sim of aliases_and_array_formals is
  type int_array is array (natural range <>) of integer;
  type distance is range 0 to 2E9
    units
      mil;
      inch = 1000 mil;
      ft = 12 inch;
    end units;

  function count_of(s : string; c : character) return natural is
    variable n : natural := 0;
  begin
    for i in s'range loop
      if s(i) = c then
        n := n + 1;
      end if;
    end loop;
    return n;
  end function;

  function sum_all(v : int_array) return integer is
    variable s : integer := 0;
  begin
    for i in v'range loop
      s := s + v(i);
    end loop;
    return s;
  end function;

  function doubled(v : int_array) return int_array is
    variable r : int_array(v'range);
  begin
    for i in v'range loop
      r(i) := 2 * v(i);
    end loop;
    return r;
  end function;

  procedure increment(v : inout int_array) is
  begin
    for i in v'range loop
      v(i) := v(i) + 1;
    end loop;
  end procedure;
begin
  process
    variable word : string(1 to 5) := "Hello";
    alias head : string(4 downto 1) is word(1 to 4);
    alias third : character is word(3);
    variable bits : bit_vector(0 to 7) := "00110101";
    alias middle : bit_vector(1 to 2) is bits(2 to 3);
    variable x : int_array(1 to 3) := (1, 2, 3);
    variable y : int_array(1 to 3);
    variable d : distance := 2 ft;
    variable failures : natural := 0;
  begin
    if head /= "Hell" or head(4) /= 'H' or head(1) /= 'l' or third /= 'l' then
      failures := failures + 1;
    end if;
    if middle /= "11" or middle(1) /= '1' then
      failures := failures + 1;
    end if;
    if count_of(word, 'l') /= 2 or count_of("banana", 'a') /= 3 then
      failures := failures + 1;
    end if;
    if sum_all(x) /= 6 then
      failures := failures + 1;
    end if;
    y := doubled(x);
    if y(1) /= 2 or y(3) /= 6 then
      failures := failures + 1;
    end if;
    increment(x);
    if x(1) /= 2 or x(3) /= 4 then
      failures := failures + 1;
    end if;
    if d /= 24000 mil then
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== d7_analysis_mode_legal ====
-- Legal designs that compile-time analysis (gate BD D7) must accept:
-- rules decided by a generic's value or an actual belong to elaboration
-- (IEEE 1076-2019 9.4.3: generics are globally static), and STANDARD type
-- marks, attributes and enumeration literals are locally static (9.4.2).
entity d7_sized is
  generic (n : positive := 3; pattern : bit_vector);
  port (done : out boolean);
end entity;

architecture a of d7_sized is
  type cells is array (0 to n - 1) of bit;
  signal q : cells := ('1', '0', '1', '1');
begin
  process
    variable count : natural := 0;
  begin
    for i in pattern'range loop
      if pattern(i) = q(i - pattern'low) then
        count := count + 1;
      end if;
    end loop;
    done <= count = pattern'length;
    wait;
  end process;
end architecture;

entity d7_analysis_mode_legal is
end entity;

architecture a of d7_analysis_mode_legal is
  type by_character is array (character range 'a' to 'c') of bit;
  type by_level is array (severity_level) of bit;
  signal sized_done : boolean;
begin
  sized : entity work.d7_sized
    generic map (n => 4, pattern => "1011")
    port map (done => sized_done);

  process
    variable c : by_character;
    variable l : by_level;
    variable b : bit := '1';
    variable hits : natural := 0;
  begin
    c := (character'('a') => '1', 'b' to by_character'high => '0');
    l := (note => '1', warning => '0', error => '0', failure => '1');
    case b is
      when bit'('0') => null;
      when bit'('1') => hits := hits + 1;
    end case;
    wait for 1 ns;
    if c('a') = '1' and c('c') = '0' and l(failure) = '1' and hits = 1
        and sized_done then
      report "PASS";
    else
      report "FAIL" severity failure;
    end if;
    wait;
  end process;
end architecture;


-- ==== d8_array_conversion_discrete_range ====
-- IEEE 1076-1993 7.3.5: array types with the same element type and index
-- types that are the same or closely related are closely related; an index
-- written as a discrete range has the type of its bounds (3.2.1).
entity d8_array_conversion_discrete_range is
end entity;

architecture test of d8_array_conversion_discrete_range is
    type a_t is array (1 to 3) of integer;
    type b_t is array (1 to 3) of integer;
begin
    p1 : process is
        variable a : a_t := (1, 2, 3);
        variable b : b_t;
    begin
        b := b_t(a);
        assert b(2) = 2 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_attribute_of_image_call ====
-- IEEE 1076-1993 14.1, 16.1: the prefix of an attribute name may be a
-- function call; T'IMAGE(X) is a function whose value is an array.
entity d8_attribute_of_image_call is
end entity;

architecture test of d8_attribute_of_image_call is
begin
    p1 : process is
        variable i : integer := 12345;
        variable n : natural;
    begin
        n := integer'image(i)'length;
        assert n = 5 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_attributes_and_conversions ====
-- IEEE 1076-2008 6.7 and 7.2: user-defined attribute values; 6.5.7.1:
-- conversion functions in the formal part of an output port association;
-- 9.4: static REAL and CHARACTER array initial values; 9.2: a user-defined
-- "abs" is called rather than folded as the predefined operator.
entity conversion_source is
  port (
    o : out integer := 4
  );
end entity;

architecture rtl of conversion_source is
begin
  process
  begin
    wait for 1 ns;
    o <= 9;
    wait;
  end process;
end architecture;

entity vhdl_attributes_and_conversions is
end entity;

architecture sim of vhdl_attributes_and_conversions is
  type real_pair is array (1 to 2) of real;
  type char_grid is array (1 to 2, 1 to 3) of character;
  type level is (low, middle, high);

  constant scale : real := 2.5;
  constant halves : real_pair := (others => scale * 2.0);
  constant letters : char_grid := (others => (others => 'q'));

  function to_pair(value : integer) return real_pair is
  begin
    return (real(value), real(value) / 2.0);
  end function;

  function "abs" (value : integer) return level is
  begin
    if value < 0 then
      return low;
    elsif value = 0 then
      return middle;
    else
      return high;
    end if;
  end function;

  attribute width : integer;
  attribute width of halves : constant is 2;

  component conversion_source
    port (
      o : out integer
    );
  end component;

  signal converted : real_pair;
  signal initial : real_pair := halves;
  signal grid : char_grid := letters;
begin
  source : conversion_source
    port map (
      to_pair(o) => converted
    );

  process
    variable failures : natural := 0;
    variable sign : level;
  begin
    if halves'width /= 2 then failures := failures + 1; end if;
    if initial(1) /= 5.0 or initial(2) /= 5.0 then failures := failures + 1; end if;
    if grid(2, 3) /= 'q' then failures := failures + 1; end if;
    sign := abs 7;
    if sign /= high then failures := failures + 1; end if;
    wait for 2 ns;
    if converted(1) /= 9.0 or converted(2) /= 4.5 then
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_block_boolean_array_static_batch58 ====
-- Static Boolean-array values preserve nominal type, range direction, and null bounds.
entity vhdl_block_boolean_array_static_batch58 is
end entity;

architecture sim of vhdl_block_boolean_array_static_batch58 is
  subtype up_index is integer range 0 to 31;
  subtype down_index is integer range 31 downto 0;
  type up_boolean_v is array (up_index range <>) of boolean;
  type down_boolean_v is array (down_index range <>) of boolean;

  subtype up_four is up_boolean_v(4 downto 1);
  subtype up_eight is up_boolean_v(8 to 15);
  subtype down_four is down_boolean_v(7 downto 4);

  constant up_left : up_four := (true, false, true, false);
  constant up_right : up_boolean_v(12 to 15) :=
    (false, false, true, true);
  constant down_left : down_boolean_v(3 to 6) :=
    (true, false, true, false);
  constant down_right : down_boolean_v(20 downto 17) :=
    (false, true, false, true);
  constant up_single_desc : up_boolean_v(0 downto 0) := (others => true);
  constant up_single_asc : up_boolean_v(1 to 1) := (others => false);
  constant down_single_asc : down_boolean_v(31 to 31) := (others => true);
  constant down_single_desc : down_boolean_v(30 downto 30) := (others => false);
  constant null_up_asc : up_boolean_v(3 to 2) := (others => false);
  constant null_up_desc : up_boolean_v(6 downto 7) := (others => true);
  constant up_positional : up_boolean_v := (true, false, true);

  function return_down return down_four is
    constant value : down_four := (true, false, true, false);
  begin
    return value;
  end function;
begin
  ascending_base_range : block
    generic (info : up_boolean_v);
    generic map (up_left & up_right);
  begin
    assert info'left = 0 and info'right = 7 and info'ascending
      report "ascending concatenation did not use the base index subtype"
      severity failure;
    assert info = (true, false, true, false, false, false, true, true)
      report "ascending concatenation changed element order"
      severity failure;
  end block;

  constrained_reindex : block
    generic (info : up_eight);
    generic map (up_left & up_right);
  begin
    assert info'left = 8 and info'right = 15 and info'ascending
      report "constrained target did not slide the array positionally"
      severity failure;
    assert info = (true, false, true, false, false, false, true, true)
      report "constrained target changed Boolean elements"
      severity failure;
    assert info(8) and not info(9) and info(10) and not info(11)
      and not info(12) and not info(13) and info(14) and info(15)
      report "constrained generic array element reads changed values"
      severity failure;
  end block;

  descending_base_range : block
    generic (info : down_boolean_v);
    generic map (return_down & down_right);
  begin
    assert info'left = 31 and info'right = 24 and not info'ascending
      report "descending concatenation did not use the base index subtype"
      severity failure;
    assert info = (true, false, true, false, false, true, false, true)
      report "function-result concatenation changed element order"
      severity failure;
  end block;

  single_direction_concat : block
    generic (info : up_boolean_v);
    generic map (up_single_desc & up_single_asc);
  begin
    assert info'left = 0 and info'right = 1 and info'ascending
      report "single-element operand direction overrode the base subtype"
      severity failure;
    assert info(0) and not info(1)
      report "single-element concatenation changed element order"
      severity failure;
  end block;

  one_element_ascending : block
    generic (info : up_boolean_v);
    generic map (up_single_asc);
  begin
    assert info'left = 1 and info'right = 1 and info'ascending
      report "ascending one-element range lost its direction"
      severity failure;
    assert not info(1)
      report "ascending one-element value changed"
      severity failure;
  end block;

  one_element_descending : block
    generic (info : up_boolean_v);
    generic map (up_single_desc);
  begin
    assert info'left = 0 and info'right = 0 and not info'ascending
      report "descending one-element range lost its direction"
      severity failure;
    assert info(0)
      report "descending one-element value changed"
      severity failure;
  end block;

  descending_one_element_concat : block
    generic (info : down_boolean_v);
    generic map (down_single_asc & down_single_desc);
  begin
    assert info'left = 31 and info'right = 30 and not info'ascending
      report "descending base range was not retained for one-element operands"
      severity failure;
    assert info(31) and not info(30)
      report "descending one-element concatenation changed element order"
      severity failure;
  end block;

  unconstrained_positional_constant : block
    generic (info : up_boolean_v);
    generic map (up_positional);
  begin
    assert info'left = 0 and info'right = 2 and info'ascending
      report "unconstrained positional aggregate used incorrect bounds"
      severity failure;
    assert info = (true, false, true)
      report "unconstrained positional aggregate changed elements"
      severity failure;
  end block;

  null_left_operand : block
    generic (info : up_boolean_v);
    generic map (null_up_asc & up_right);
  begin
    assert info'left = 0 and info'right = 3 and info'ascending
      and info'length = 4
      report "left-null concatenation produced incorrect bounds"
      severity failure;
    assert info = (false, false, true, true)
      report "left-null concatenation changed the right operand"
      severity failure;
  end block;

  null_right_operand : block
    generic (info : up_boolean_v);
    generic map (up_left & null_up_asc);
  begin
    assert info'left = 0 and info'right = 3 and info'ascending
      and info'length = 4
      report "right-null concatenation produced incorrect bounds"
      severity failure;
    assert info = (true, false, true, false)
      report "right-null concatenation changed the left operand"
      severity failure;
  end block;

  both_null_operands : block
    generic (info : up_boolean_v);
    generic map (null_up_asc & null_up_desc);
  begin
    assert info'left = 6 and info'right = 7 and not info'ascending
      and info'length = 0
      report "both-null concatenation did not return the right operand"
      severity failure;
  end block;

  done : process
  begin
    wait for 1 ns;
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== vhdl_block_boolean_concat_static_batch58 ====
-- Constrained Boolean-array generic actuals accept pure-function and constant concatenation.
entity vhdl_block_boolean_concat_static_batch58 is
end entity;

architecture sim of vhdl_block_boolean_concat_static_batch58 is
    type boolean_v is array (integer range <>) of boolean;
    subtype boolean_4 is boolean_v(1 to 4);
    subtype boolean_8 is boolean_v(1 to 8);

    constant left_value : boolean_4 := (true, false, true, false);
    constant right_value : boolean_4 := (false, false, true, true);

    function return_array return boolean_4 is
        constant value : boolean_4 := (true, false, true, false);
    begin
        return value;
    end function;
begin
    function_concat : block
        generic (info : boolean_8);
        generic map (return_array & return_array);
    begin
        assert info = (true, false, true, false, true, false, true, false)
            report "pure-function Boolean-array concatenation changed value"
            severity failure;
    end block;

    constant_concat : block
        generic (info : boolean_8);
        generic map (left_value & right_value);
    begin
        assert info = (true, false, true, false, false, false, true, true)
            report "constant Boolean-array concatenation changed value"
            severity failure;
    end block;

    done : process
    begin
        wait for 1 ns;
        report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== vhdl_block_boolean_package_body_batch58 ====
-- A package-declared pure function with a separate body supplies a constrained block generic.
package b58_boolean_package_function is
    type boolean_v is array (integer range <>) of boolean;
    subtype boolean_4 is boolean_v(1 to 4);
    subtype boolean_8 is boolean_v(1 to 8);

    function package_value return boolean_4;
end package;

package body b58_boolean_package_function is
    function package_value return boolean_4 is
    begin
        return (true, false, true, false);
    end function;
end package body;

use work.b58_boolean_package_function.all;
entity vhdl_block_boolean_package_body_batch58 is
end entity;

use work.b58_boolean_package_function.all;
architecture sim of vhdl_block_boolean_package_body_batch58 is
begin
    package_body_concat : block
        generic (info : boolean_8);
        generic map (package_value & package_value);
    begin
        assert info = (true, false, true, false, true, false, true, false)
            report "separate package function body concatenation changed value"
            severity failure;
    end block;

    done : process
    begin
        wait for 1 ns;
        report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== vhdl_block_generic_enclosing_scope_batch58 ====
-- Block generic actuals use the enclosing declarative region.
entity vhdl_block_generic_enclosing_scope_batch58 is
end entity;

architecture sim of vhdl_block_generic_enclosing_scope_batch58 is
  constant size : integer := 3;
  constant outer_size : integer := 5;
begin
  same_name: block is
    generic (size : integer);
    generic map (size => size);
  begin
    assert size = 3
      report "same-name block generic actual did not use outer constant"
      severity failure;
  end block same_name;

  compound: block is
    generic (size : integer);
    generic map (size => size + 1);
  begin
    assert size = 4
      report "compound block generic actual did not use outer constant"
      severity failure;
  end block compound;

  distinct_name: block is
    generic (size : integer);
    generic map (size => outer_size);
  begin
    assert size = 5
      report "distinct enclosing name was not imported"
      severity failure;
  end block distinct_name;
  completion : process is
  begin
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== d8_boolean_literal_overload ====
-- IEEE 1076-1993 4.3.1.1 / 3.1.1 and 10.3: TRUE and FALSE are enumeration
-- literals of BOOLEAN; a local enumeration type may declare literals of the
-- same designators, which overload them (10.3).
entity d8_boolean_literal_overload is
end entity;

architecture test of d8_boolean_literal_overload is
    type enum2 is (true, false);
    subtype btrue is boolean range true to true;
begin
    process
    begin
        assert enum2'pos(true) = 0 and enum2'pos(false) = 1 severity failure;
        assert boolean'pos(true) = 1 severity failure;
        assert btrue'left = true severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_case_choice_attribute_function_1993 ====
-- IEEE 1076-1993 8.8, 7.4.1 e (2008 10.9, 9.4.2 f): a predefined attribute
-- that is a function, whose prefix is a locally static subtype and whose
-- actual parameter is locally static, is locally static, so T'POS(X),
-- T'VAL(X), T'SUCC(X), T'PRED(X), T'LEFTOF(X) and T'RIGHTOF(X) of an
-- enumeration or integer type with a literal actual are case choices.
-- Expected values from the LRM; not verified on a commercial simulator.
entity vhdl_case_choice_attribute_function_1993 is
end entity;

architecture sim of vhdl_case_choice_attribute_function_1993 is
  type colour is (red, green, blue);
  subtype small is integer range 0 to 9;

  function by_pos(i : natural) return colour is
  begin
    case i is
      when colour'pos(red) => return red;
      when colour'pos(green) => return green;
      when colour'pos(blue) => return blue;
      when others => return red;
    end case;
  end function;

  function by_val(c : colour) return natural is
  begin
    case c is
      when colour'val(0) => return 10;
      when colour'succ(red) => return 11;
      when colour'rightof(green) => return 12;
    end case;
  end function;

  function by_small(i : integer) return natural is
  begin
    case i is
      when small'pred(3) => return 2;
      when small'leftof(5) => return 4;
      when small'val(7) => return 7;
      when others => return 0;
    end case;
  end function;
begin
  process is
  begin
    assert by_pos(0) = red severity failure;
    assert by_pos(2) = blue severity failure;
    assert by_val(red) = 10 severity failure;
    assert by_val(green) = 11 severity failure;
    assert by_val(blue) = 12 severity failure;
    assert by_small(2) = 2 severity failure;
    assert by_small(4) = 4 severity failure;
    assert by_small(7) = 7 severity failure;
    assert by_small(5) = 0 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_chained_function_result_indexing ====
-- IEEE 1076-1993 6.1: a function result may be followed by an indexed name;
-- each index selects one dimension of the returned array.
entity vhdl_chained_function_result_indexing is
end entity;

architecture sim of vhdl_chained_function_result_indexing is
  type matrix_t is array (1 to 2, 1 to 3) of integer;
  constant matrix_value : matrix_t := ((1, 2, 3), (4, 5, 6));

  function F2(A : integer) return matrix_t is
  begin
    return matrix_value;
  end function;
begin
  process
  begin
    if F2(0)(2, 3) /= 6 then
      report "FAIL chained function result indexing" severity error;
    else
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_character_arrays_and_bounds ====
-- IEEE 1076-1993 7.3.1: a string literal of a one-dimensional array of
-- CHARACTER; 14.1: 'LEFT, 'LOW and 'HIGH of the predefined REAL and TIME
-- types; 14.1: 'LAST_EVENT of a signal without an event is TIME'HIGH;
-- 6.4: an indexed name of an object whose subtype is a named subtype of a
-- predefined vector, with a loop parameter index.
entity character_arrays_and_bounds is
end entity;

architecture sim of character_arrays_and_bounds is
  type chars is array (integer range <>) of character;
  subtype five_chars is chars(1 to 5);
  subtype byte is bit_vector(0 to 7);
  signal quiet : bit;

  function same(a : five_chars) return five_chars is
  begin
    return a;
  end function;
begin
  process
    variable k : five_chars;
    variable r : real;
    variable t : time;
    variable b : byte := "00010000";
    variable ones : natural := 0;
    variable failures : natural := 0;
  begin
    k := same("ab7cd");
    if k /= "ab7cd" or k(3) /= '7' then
      failures := failures + 1;
    end if;
    r := real'high;
    if r <= 1.0e300 or real'low >= -1.0e300 or real'high <= real'low then
      failures := failures + 1;
    end if;
    t := time'high;
    if t <= 1 hr or quiet'last_event /= time'high then
      failures := failures + 1;
    end if;
    for i in 0 to 7 loop
      if b(i) = '1' then
        ones := ones + 1;
      end if;
    end loop;
    if ones /= 1 or b(3) /= '1' then
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_character_indexed_array_initializer_20261013 ====
-- Test CHARACTER positions above BIT ordinals and a user enumeration with
-- identical character spellings but its own selected ordinal context.
entity vhdl_character_indexed_array_initializer is
end entity;

architecture sim of vhdl_character_indexed_array_initializer is
  type integer_by_character is array (character range <>) of integer;
  subtype digit_characters is integer_by_character('0' to '9');
  signal character_digits : digit_characters
    := (0, 1, 2, 3, 4, 5, 6, 7, 8, 9);
begin
  process
  begin
    assert character_digits('0') = 0 and character_digits('9') = 9
      report "CHARACTER range did not use CHARACTER positions"
      severity failure;
    report "PASS";
    wait;
  end process;

  enum_control : entity work.vhdl_character_enum_index_control(sim);
end architecture;

entity vhdl_character_enum_index_control is
end entity;

architecture sim of vhdl_character_enum_index_control is
  type digit_index is ('0', '1', '2', '3', '4', '5', '6', '7', '8', '9');
  type integer_by_digit is array (digit_index range <>) of integer;
  subtype digit_ordinals is integer_by_digit('0' to '9');
  signal enum_digits : digit_ordinals
    := (10, 11, 12, 13, 14, 15, 16, 17, 18, 19);
begin
  process
  begin
    assert enum_digits('0') = 10 and enum_digits('9') = 19
      report "user enumeration range did not use its literal ordinals"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_character_subtype_default_20261025 ====
-- An object of a CHARACTER subtype without an initial value starts at the
-- subtype's leftmost value (IEEE 1076-2008 6.4.2.3), the position of its
-- range's left character literal in CHARACTER (16.3).
entity vhdl_character_subtype_default_20261025 is
end entity;

architecture test of vhdl_character_subtype_default_20261025 is
    subtype upper is character range 'A' to 'Z';
    subtype tail is upper range 'C' to 'Z';
    subtype falling is character range 'z' downto 'a';
    signal s : upper;
begin
    process
        variable v : upper;
        variable t : tail;
        variable f : falling;
        variable c : character;
    begin
        assert v = 'A' and v = upper'left
            report "variable of a CHARACTER subtype did not start at 'A'"
            severity failure;
        assert t = 'C' report "nested CHARACTER subtype did not start at 'C'"
            severity failure;
        assert f = 'z' report "descending CHARACTER subtype did not start at 'z'"
            severity failure;
        assert s = 'A' report "signal of a CHARACTER subtype did not start at 'A'"
            severity failure;
        assert c = nul report "CHARACTER did not start at NUL"
            severity failure;
        report "PASS" severity note;
        wait;
    end process;
end architecture;

-- fsim: top=be_v28_entity_view_array_parts(t) top=k4_entity_generic_subprograms(test) top=d8_env_call_path_range(test) top=d8_file_open_literals_2019(test) top=d8_generic_access_deallocate(test) top=e5_generic_subprogram_completion(test) top=k3_generic_type_pos_instance(a) top=k4_generic_subprogram_instances(test) top=vhdl_generic_subprogram_declaration_body_instance(test) top=be_r5_vhdl_getenv_line_null(sim) top=integer_vectors_2019(sim) top=k4_interface_type_classes(a) top=k3_loop_range_type(a) top=vhdl2019_loop_parameter_64bit(sim) top=bf_vhdl2019_mirror_text_values top=bf_vhdl_mirror_method_attribute_operands(a) top=bf_vhdl_mirror_method_chains top=bf_vhdl_mirror_type_class_position top=k3_mode_view_element_positions_tb(a) top=k3_mode_view_name_visibility_tb(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== be_v28_entity_view_array_parts ====
-- IEEE 1076-2019 6.5.2, 6.5.6.3, 6.5.7.1: an entity's mode-view port of an
-- unconstrained array of records whose element `data` is unconstrained,
-- associated element by element, takes the element's constraint and its
-- index range from its actuals, both (gate BE R4 V28). Vivado xsim
-- 2025.2.1 prints PASS.
package be_v28_entity_view_array_parts_pkg is
  type axis_t is record data : bit_vector; end record;
  type axis_arr_t is array (natural range <>) of axis_t;
  view s_axis_v of axis_t is
    data : out;
  end view;
end package;
use work.be_v28_entity_view_array_parts_pkg.all;
entity be_v28_entity_view_array_parts_c is
  port (s_axis : view (s_axis_v) of axis_arr_t);
end entity;
architecture a of be_v28_entity_view_array_parts_c is
begin
  process begin
    assert s_axis'length = 2 and s_axis(1).data'length = 2
      report "lengths" severity failure;
    s_axis(1).data <= "10";
    s_axis(0).data <= "01";
    wait;
  end process;
end architecture;
use work.be_v28_entity_view_array_parts_pkg.all;
entity be_v28_entity_view_array_parts is end entity;
architecture t of be_v28_entity_view_array_parts is
  signal s : axis_arr_t(0 to 1)(data(1 downto 0));
begin
  u : entity work.be_v28_entity_view_array_parts_c
    port map (s_axis(0) => s(0), s_axis(1) => s(1));
  process begin
    wait for 1 ns;
    assert s(1).data = "10" and s(0).data = "01" report "s" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_entity_generic_subprograms ====
-- IEEE 1076-2019 6.5.6.2, 6.5.7.2: the actual of a formal generic subprogram
-- of an entity or component is decided at the instantiation. Covered: an
-- operator-symbol actual denoting a STANDARD operator ("*"), a predefined
-- function named by its identifier (MINIMUM), a user function and a user
-- procedure, a box default of an operator ("+" is <>: the STANDARD operator
-- of the actual type) and of an identifier (scale is <>: the function visible
-- at the instantiation), and the same through a component instantiation
-- under the default binding (7.3.3).
package k4_entity_generic_ops is
    function twice (x : integer) return integer;
    procedure bump (variable x : inout integer);
end package;

package body k4_entity_generic_ops is
    function twice (x : integer) return integer is
    begin
        return 2 * x;
    end function;

    procedure bump (variable x : inout integer) is
    begin
        x := x + 100;
    end procedure;
end package body;

entity k4_entity_generic_child is
    generic (
        type t;
        function combine (l, r : t) return t;
        function least (l, r : t) return t;
        function "+" (l, r : t) return t is <>;
        function scale (x : t) return t is <>;
        function apply (x : t) return t;
        procedure adjust (variable x : inout t);
        seed : t;
        expected : t
    );
end entity;

architecture rtl of k4_entity_generic_child is
begin
    process
        variable v : t;
    begin
        v := combine(seed, seed);       -- seed * seed
        v := v + seed;                  -- STANDARD "+" (box default)
        v := least(v, scale(v));        -- MINIMUM, scale = the visible one
        v := apply(v);
        adjust(v);
        assert v = expected report "generic subprogram actuals" severity failure;
        wait;
    end process;
end architecture;

use work.k4_entity_generic_ops.all;

entity k4_entity_generic_subprograms is
end entity;

architecture test of k4_entity_generic_subprograms is
    function scale (x : integer) return integer is
    begin
        return x + 1;
    end function;

    component k4_entity_generic_child is
        generic (
            type t;
            function combine (l, r : t) return t;
            function least (l, r : t) return t;
            function "+" (l, r : t) return t is <>;
            function scale (x : t) return t is <>;
            function apply (x : t) return t;
            procedure adjust (variable x : inout t);
            seed : t;
            expected : t
        );
    end component;
begin
    -- 3 * 3 = 9; 9 + 3 = 12; minimum(12, 13) = 12; twice = 24; bump = 124.
    direct : entity work.k4_entity_generic_child
        generic map (t => integer, combine => "*", least => minimum,
            apply => twice, adjust => bump, seed => 3, expected => 124);
    -- 4 * 4 = 16; 16 + 4 = 20; minimum(20, 21) = 20; twice = 40; bump = 140.
    through_component : k4_entity_generic_child
        generic map (t => integer, combine => "*", least => minimum,
            apply => twice, adjust => bump, seed => 4, expected => 140);

    process
    begin
        wait for 1 ns;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_env_call_path_range ====
-- IEEE 1076-2019 16.5.6.2, 10.10: `for i in p'range` over the CALL_PATH_VECTOR
-- an access value of STD.ENV designates (indexed upwards from 0) iterates its
-- elements; the access value is a STD.ENV container, not a shaped array.
entity d8_env_call_path_range is
end entity;

architecture test of d8_env_call_path_range is
    use std.env.all;
begin
    process
        variable p : call_path_vector_ptr;
        variable n : integer := 0;
    begin
        p := get_call_path;
        for idx in p'range loop
            n := n + 1;
        end loop;
        assert n >= 1 report "FAIL: call path is empty" severity failure;
        assert n = p'length report "FAIL: count" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_file_open_literals_2019 ====
-- IEEE 1076-2019 16.3, 5.5.2: FILE_OPEN_KIND has READ_WRITE_MODE and
-- FILE_OPEN_STATE has STATE_OPEN and STATE_CLOSED (FILE_STATE, FILE_MODE).
entity d8_file_open_literals_2019 is
end entity;

architecture test of d8_file_open_literals_2019 is
    type char_file is file of character;
    file f : char_file;
begin
    p1 : process is
        variable c : character;
        variable ok : boolean := true;
    begin
        file_open(f, "d8_file_open_literals_2019.txt", WRITE_MODE);
        write(f, 'x');
        file_close(f);
        ok := ok and file_state(f) = STATE_CLOSED;
        ok := ok and file_open(f, "d8_file_open_literals_2019.txt",
                               READ_WRITE_MODE) = OPEN_OK;
        ok := ok and file_state(f) = STATE_OPEN;
        ok := ok and file_mode(f) = READ_WRITE_MODE;
        read(f, c);
        ok := ok and c = 'x';
        file_close(f);
        assert ok severity failure;
        if ok then
            report "PASS";
        end if;
        wait;
    end process;
end architecture;


-- ==== d8_generic_access_deallocate ====
-- IEEE 1076-2019 6.5.3, 5.4.3: an interface access type has the operations
-- of an access type, among them DEALLOCATE.
package d8_gp is
    generic ( type dt; type access_type is access dt );
    procedure free ( p : inout access_type );
end package;

package body d8_gp is
    procedure free ( p : inout access_type ) is
    begin
        deallocate(p);
    end procedure;
end package body;

entity d8_generic_access_deallocate is
end entity;

architecture test of d8_generic_access_deallocate is
    type int_ptr is access integer;
    package i is new work.d8_gp generic map ( dt => integer, access_type => int_ptr );
begin
    p1 : process is
        variable v : int_ptr := new integer'(3);
    begin
        i.free(v);
        assert v = null severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== e5_generic_subprogram_completion ====
-- IEEE 1076-2019 4.2.1, 4.8, 4.10, 12.3: each uninstantiated subprogram
-- declaration is completed by the generic subprogram body of its
-- declarative part (or of its package body) whose generic list and
-- specification conform, as analysis links them: a package's template and
-- its package body's, a package body's own declaration and body, two
-- overloaded templates of an architecture declared ahead of their bodies,
-- and a template of a package declared in the architecture.
-- Vivado xsim 2025.2.1 analyzes it without error (xvhdl); xelab does not
-- elaborate generic subprograms (XSIM 43-4187), so the printed values are
-- derived from the LRM: count + inner.one = 4.
package e5_generic_subprogram_completion_pkg is
  function pick generic (type tt) parameter (x : tt) return tt;
  function count return integer;
end package;

package body e5_generic_subprogram_completion_pkg is
  procedure put generic (type tt) parameter (x : tt; variable y : out tt);
  procedure put generic (type tt) parameter (x : tt; variable y : out tt) is
  begin
    y := x;
  end procedure;
  function pick generic (type tt) parameter (x : tt) return tt is
  begin
    return x;
  end function;
  function count return integer is
  begin
    return 3;
  end function;
end package body;

use work.e5_generic_subprogram_completion_pkg.all;

entity e5_generic_subprogram_completion is
end entity;

architecture test of e5_generic_subprogram_completion is
  function pick generic (type tt) parameter (x : tt) return tt;
  function pick generic (type tt) parameter (x, y : tt) return tt;
  function pick generic (type tt) parameter (x, y : tt) return tt is
  begin
    return y;
  end function;
  function pick generic (type tt) parameter (x : tt) return tt is
  begin
    return x;
  end function;
  package inner is
    function twice generic (type tt) parameter (x : tt) return tt;
    function one return integer;
  end package;
  package body inner is
    function twice generic (type tt) parameter (x : tt) return tt is
    begin
      return x;
    end function;
    function one return integer is
    begin
      return 1;
    end function;
  end package body;
begin
  process
  begin
    report "count + inner.one = " & integer'image(count + inner.one);
    assert count + inner.one = 4 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k3_generic_type_pos_instance ====
-- IEEE 1076-2019 6.5.3, 5.8.4, 16.2.2, 4.9: a formal generic type of the
-- discrete class `type t is (<>)` is a type mark, so T'HIGH and T'POS(X)
-- are predefined attributes of it. A generic-mapped package denotes the
-- actual: T'POS(T'HIGH) is 1 for BIT ('0', '1') and 3 for SEVERITY_LEVEL
-- (NOTE, WARNING, ERROR, FAILURE), 16.3.
package k3_generic_type_pos_pkg is
  generic (type t is (<>));
  constant last : integer := t'pos(t'high);
  constant first : integer := t'pos(t'low);
end package;

entity k3_generic_type_pos_instance is
end entity;

architecture a of k3_generic_type_pos_instance is
  package bits is new work.k3_generic_type_pos_pkg generic map (t => bit);
  package levels is new work.k3_generic_type_pos_pkg
    generic map (t => severity_level);
begin
  process
  begin
    assert bits.last = 1
      report "bit'pos(bit'high) " & integer'image(bits.last) severity failure;
    assert bits.first = 0
      report "bit'pos(bit'low) " & integer'image(bits.first) severity failure;
    assert levels.last = 3
      report "severity_level'pos(severity_level'high) "
        & integer'image(levels.last) severity failure;
    assert levels.first = 0
      report "severity_level'pos(severity_level'low) "
        & integer'image(levels.first) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k4_generic_subprogram_instances ====
-- IEEE 1076-2019 4.4, 6.5.7.2, 9.3.4: a subprogram instantiation is the
-- generic-mapped copy of its uninstantiated subprogram. Covered: a template
-- declared in a package and completed in the package body (the body copy is
-- made for the instance), templates with their bodies in an architecture,
-- instances used as actuals of formal generic subprograms (overloaded
-- instances chosen by profile, 6.5.7.2), and the implicit instance of a call
-- with a generic map whose type actual is O'SUBTYPE (16.2.2).
package k4_templates is
    function pick generic (type t) parameter (sel : boolean; a, b : t) return t;
end package;

package body k4_templates is
    function pick generic (type t) parameter (sel : boolean; a, b : t) return t is
    begin
        if sel then
            return a;
        else
            return b;
        end if;
    end function;
end package body;

use work.k4_templates.all;

entity k4_generic_subprogram_instances is
end entity;

architecture test of k4_generic_subprogram_instances is
    function pick_int is new pick generic map (t => integer);
    function pick_bit is new pick generic map (t => bit);

    procedure get generic (type t; n : t) parameter (x : out t) is
    begin
        x := n;
    end procedure;
    procedure get_one is new get generic map (t => integer, n => 1);
    procedure get_one is new get generic map (t => real, n => 1.5);

    procedure apply generic (
        procedure pint (value : out integer);
        procedure preal (value : out real)
    ) parameter (i : out integer; r : out real) is
    begin
        pint(i);
        preal(r);
    end procedure;
    procedure apply_one is new apply generic map (get_one, get_one);
begin
    process
        variable i : integer;
        variable r : real;
        variable v : bit_vector(3 downto 0) := "1010";
        variable w : bit_vector(3 downto 0);
    begin
        assert pick_int(true, 3, 4) = 3 report "pick_int" severity failure;
        assert pick_bit(false, '1', '0') = '0' report "pick_bit" severity failure;
        apply_one(i, r);
        assert i = 1 report "apply_one integer actual" severity failure;
        assert r = 1.5 report "apply_one real actual" severity failure;
        w := pick generic map (v'subtype) (false, "0000", v);
        assert w = "1010" report "implicit instance" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_generic_subprogram_declaration_body_instance ====
-- IEEE 1076-2019 4.2.1, 4.4, 4.10: an uninstantiated subprogram declared
-- and then given its body in the same declarative part (of an architecture,
-- of a package body) is one uninstantiated subprogram, which a subprogram
-- instantiation after the body names. Vivado xsim 2025.2.1 analyzes it
-- without error (xvhdl); xelab does not elaborate generic subprograms
-- (XSIM 43-4187), so the printed values are derived from the LRM and not
-- verified on a commercial simulator: pick_int(9) = 9, f = 4.
package vhdl_generic_subprogram_declaration_body_instance_pkg is
    function f return integer;
end package;

package body vhdl_generic_subprogram_declaration_body_instance_pkg is
    function pick generic (type tt) parameter (x : tt) return tt;
    function pick generic (type tt) parameter (x : tt) return tt is
    begin
        return x;
    end function;
    function pick_int is new pick generic map (tt => integer);
    function f return integer is
    begin
        return pick_int(4);
    end function;
end package body;

use work.vhdl_generic_subprogram_declaration_body_instance_pkg.all;

entity vhdl_generic_subprogram_declaration_body_instance is
end entity;

architecture test of vhdl_generic_subprogram_declaration_body_instance is
    function pick generic (type tt) parameter (x : tt) return tt;
    function pick generic (type tt) parameter (x : tt) return tt is
    begin
        return x;
    end function;
    function pick_int is new pick generic map (tt => integer);
begin
    process
    begin
        report "pick_int(9) = " & integer'image(pick_int(9)) & ", f = " & integer'image(f);
        assert pick_int(9) = 9 and f = 4 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== be_r5_vhdl_getenv_line_null ====
-- IEEE 1076-2019 16.5.6, 5.4: GETENV returning LINE gives null when the
-- variable is not defined, and otherwise an access value designating a new
-- object holding the value; a conditional analysis identifier (24.2) is
-- defined and takes precedence over the environment. A LINE is an access
-- value (gate BE R5): the undefined form compares equal to null, so the
-- VHDL-2019 compliance test LCS-2016-006e line 30 holds. nvc 1.23.1 prints
-- PASS.
use std.env.all;
use std.textio.all;

entity be_r5_vhdl_getenv_line_null is
end entity;

architecture sim of be_r5_vhdl_getenv_line_null is
begin
  process
    variable value, other : line;
  begin
    value := getenv("FSIM_BE_R5_GETENV_NEVER_DEFINED_VARIABLE");
    assert value = null report "FAIL undefined not null" severity failure;
    assert getenv("FSIM_BE_R5_GETENV_NEVER_DEFINED_VARIABLE") = ""
      report "FAIL undefined string" severity failure;
    value := getenv("VHDL_VERSION");
    assert value /= null report "FAIL defined is null" severity failure;
    assert value.all = VHDL_VERSION
      report "FAIL defined value " & value.all severity failure;
    other := getenv("VHDL_VERSION");
    assert other /= value report "FAIL not a new object" severity failure;
    deallocate(value);
    assert value = null report "FAIL deallocate" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl2019_integer_vectors ====
-- IEEE 1076-2019 5.2.3.1: INTEGER covers at least the 64-bit range, and
-- the elements of INTEGER_VECTOR (16.3) are INTEGER values.
entity integer_vectors_2019 is
end entity;

architecture sim of integer_vectors_2019 is
  constant big : integer := 2**40;
  signal pair : integer_vector(0 to 1) := (others => 0);
  signal initial : integer_vector(0 to 1);
begin
  check : process
    variable values : integer_vector(0 to 1);
    variable failures : natural := 0;
  begin
    pair <= (big, -big);
    values := (big + 1, 3);
    wait for 1 ns;
    if pair(0) /= big or pair(1) /= -big then
      failures := failures + 1;
    end if;
    if values(0) /= big + 1 or values(1) /= 3 then
      failures := failures + 1;
    end if;
    if initial(0) /= integer'low then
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


-- ==== k4_interface_type_classes ====
-- Array and access interface types (IEEE 1076-2019 6.5.3, 5.8.8, 5.8.9):
-- the index, element and designated parts of a classified generic type are
-- typed in the template; an instance binds them to the actual's parts.
package k4_vector_ops is
    generic (type vec is array (natural range <>) of type is (<>));
    function count_equal (v : vec; x : vec'element) return natural;
    function smaller (l, r : vec) return boolean;
    function joined (l, r : vec) return vec;
end package;

package body k4_vector_ops is
    function count_equal (v : vec; x : vec'element) return natural is
        variable n : natural := 0;
    begin
        for i in v'range loop
            if v(i) = x then
                n := n + 1;
            end if;
        end loop;
        return n;
    end function;

    function smaller (l, r : vec) return boolean is
    begin
        return l < r;
    end function;

    function joined (l, r : vec) return vec is
    begin
        return l & r;
    end function;
end package body;

package k4_pointer_ops is
    generic (type item is private; type ptr is access item);
    -- An interface constant is never of an access type, a formal access
    -- type included (IEEE 1076-2019 6.5.2): the formal is a variable of an
    -- impure function (4.2.2.1).
    impure function get (variable p : in ptr) return item;
end package;

package body k4_pointer_ops is
    impure function get (variable p : in ptr) return item is
    begin
        return p.all;
    end function;
end package body;

package k4_pointer_types is
    type int_ptr is access integer;
end package;

use work.k4_pointer_types.all;

entity k4_interface_type_classes is
end entity;

architecture a of k4_interface_type_classes is
    package ints is new work.k4_vector_ops generic map (vec => integer_vector);
    package ptrs is new work.k4_pointer_ops generic map (item => integer, ptr => int_ptr);
begin
    process
        constant v : integer_vector(0 to 3) := (1, 2, 1, 3);
        constant l : integer_vector(0 to 1) := (1, 2);
        constant r : integer_vector(0 to 1) := (3, 4);
        variable p : int_ptr;
    begin
        assert ints.count_equal(v, 1) = 2 report "count_equal" severity failure;
        assert ints.smaller((1, 2), (1, 3)) report "smaller" severity failure;
        assert not ints.smaller((1, 3), (1, 2)) report "not smaller" severity failure;
        -- Lexicographic order from the leftmost element, a proper prefix
        -- being the lesser (IEEE 1076-2019 9.2.3).
        assert ints.smaller((1, 5), (0 => 2)) report "smaller first element" severity failure;
        assert not ints.smaller((0 => 2), (1, 5)) report "not smaller first element" severity failure;
        assert not ints.smaller((1, 2, 0), (1, 2)) report "prefix is lesser" severity failure;
        assert ints.smaller((1, 2), (1, 2, 0)) report "proper prefix" severity failure;
        assert ints.joined(l, r) = (1, 2, 3, 4) report "joined" severity failure;
        assert ints.joined((1, 2), (3, 4)) = (1, 2, 3, 4) report "joined aggregates" severity failure;
        p := new integer'(42);
        assert ptrs.get(p) = 42 report "get" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== k3_loop_range_type ====
-- A for loop over `T range L to R` declares its parameter of type T (IEEE
-- 1076-2019 10.10, 5.3.2.2): the parameter is assigned to an object of T,
-- and its image is an image of T.
entity k3_loop_range_type is end;
architecture a of k3_loop_range_type is
  type index is range 0 to 9;
  type color is (red, green, blue, white);
begin
  process
    variable v : index := 0;
    variable sum : integer := 0;
    variable c : color := red;
    variable n : natural := 0;
  begin
    for i in index range 0 to 5 loop
      v := i;
      sum := sum + index'pos(v);
    end loop;
    assert v = 5 report "last index " & index'image(v) severity failure;
    assert sum = 15 report "index sum " & integer'image(sum) severity failure;
    for i in index range 4 downto 2 loop
      v := i;
    end loop;
    assert v = 2 report "descending index " & index'image(v) severity failure;
    for k in color range green to blue loop
      c := k;
      n := n + 1;
    end loop;
    assert c = blue and n = 2 report "color loop" severity failure;
    for k in natural range 1 to 3 loop
      n := n + k;
    end loop;
    assert n = 8 report "natural loop " & integer'image(n) severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== vhdl2019_loop_parameter_64bit ====
-- IEEE 1076-2019 5.2.3.1, 10.10: INTEGER is 64-bit in VHDL-2019, and a loop
-- parameter takes the type of its discrete range: a range beyond 32 bits
-- iterates over its own values (it was truncated to 32 bits).
entity vhdl2019_loop_parameter_64bit is
end entity;

architecture sim of vhdl2019_loop_parameter_64bit is
begin
  check : process
    variable count : natural := 0;
  begin
    for i in 2**40 to 2**40 + 1 loop
      assert i = 2**40 + count
        report "loop parameter value " & integer'image(i) & " was truncated"
        severity failure;
      count := count + 1;
    end loop;
    assert count = 2 report "the loop iterated " & integer'image(count) & " times"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl2019_mirror_text_values ====
-- The text a mirror's method returns is a STRING with the index range 1 to its
-- length (IEEE 1076-2019 16.12): its slices, their attributes, and formals and
-- objects that take it.

use std.reflection.all;

entity bf_vhdl2019_mirror_text_values is
end entity;

architecture test of bf_vhdl2019_mirror_text_values is
  type table is array (1 to 3) of integer;

  procedure five(s : string(1 to 5)) is
  begin
    assert s = "table" and s(1) = 't' and s'left = 1 and s'right = 5
      report "constrained formal " & s severity failure;
  end procedure;

  procedure other_five(s : string(15 downto 11)) is
  begin
    assert s = "table" and s(15) = 't' and s'left = 15
      report "descending formal " & s severity failure;
  end procedure;

  procedure any(s : string) is
  begin
    assert s = "table" and s'left = 1 and s'right = 5 and s'ascending
      report "open formal " & s severity failure;
  end procedure;
begin
  process
    variable mirror : subtype_mirror;
    variable copy   : string(11 to 15);
    variable count  : natural := 0;
  begin
    mirror := table'reflect;
    five(mirror.simple_name);
    other_five(mirror.simple_name);
    any(mirror.simple_name);
    copy := mirror.simple_name;
    assert copy = "table" report "copy" severity failure;
    assert mirror.simple_name(2 to 4) = "abl" report "slice" severity failure;
    assert mirror.simple_name(2 to 4)'length = 3 report "length of the slice" severity failure;
    assert mirror.simple_name(2 to 4)'left = 2 and mirror.simple_name(2 to 4)'high = 4
      report "bounds of the slice" severity failure;
    assert mirror.simple_name'length(1) = 5 and mirror.simple_name'left(1) = 1
      report "first dimension" severity failure;
    for i in mirror.simple_name'range loop
      count := count + i;
    end loop;
    assert count = 15 report "range" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_mirror_method_attribute_operands ====
-- IEEE 1076-2019 5.7, 9.2.3, 9.3.4, 16.12: a mirror's method called without
-- actuals is a function call where it is the operand of TO_STRING, 'IMAGE or
-- 'LENGTH too; the type of the mirror its name begins with is not the
-- operand's. The text one returns is indexed from 1. So is a method of a user's protected type (5.6.2).
use std.reflection.all;

entity bf_vhdl_mirror_method_attribute_operands is
end entity;

architecture a of bf_vhdl_mirror_method_attribute_operands is
  type arr_t is array (1 to 3) of integer;
  type counter_t is protected
    impure function get return integer;
    impure function txt return string;
  end protected;
  type counter_t is protected body
    impure function get return integer is
    begin
      return 7;
    end function;
    impure function txt return string is
    begin
      return "abcde";
    end function;
  end protected body;
  shared variable c : counter_t;
begin
  process
    variable st  : subtype_mirror;
    variable asm : array_subtype_mirror;
    variable n   : natural;
  begin
    st := arr_t'reflect;
    asm := st.to_array;
    assert to_string(st.get_type_class) = "class_array" report "left" severity failure;
    assert "class_array" = to_string(st.get_type_class) report "right" severity failure;
    assert to_string(st.get_type_class) /= "class_record" report "other" severity failure;
    assert to_string(st.get_type_class) < "class_b" report "less" severity failure;
    assert type_class'image(st.get_type_class) = "class_array" report "image" severity failure;
    assert to_string(asm.length) = "3" report "number" severity failure;
    assert asm.simple_name'length = 5 report "name length" severity failure;
    n := st.simple_name'length;
    assert n = 5 report "mirror name length" severity failure;
    assert asm.simple_name'left = 1 and asm.simple_name'right = 5
      report "name bounds" severity failure;
    assert asm.simple_name'low = 1 and asm.simple_name'high = 5
      report "name low and high" severity failure;
    assert asm.simple_name'ascending report "name direction" severity failure;
    assert to_string(c.get) = "7" report "method" severity failure;
    assert integer'image(c.get) = "7" report "method image" severity failure;
    assert c.txt'length = 5 and c.txt = "abcde" report "method text" severity failure;
    report "PASS" severity note;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_mirror_method_chains ====
-- IEEE 1076-2019 8.3, 9.3.4, 16.12: a name may call one method of a mirror after another; each is called on the
-- mirror the one before it returns. A record may have elements of a mirror type.
use std.reflection.all;

entity bf_vhdl_mirror_method_chains is
end entity;

architecture sim of bf_vhdl_mirror_method_chains is
  type color is (red, green, blue);
  type pair is record a : integer; b : color; end record;
  type colors is array (2 to 5) of color;
  type holder is record k : integer; m : value_mirror; end record;
  signal seen : type_class := class_file;
begin
  process
    variable c : color := blue;
    variable i : integer := 7;
    variable x : real := 1.5;
    variable r : pair := (7, green);
    variable a : colors := (red, blue, green, red);
    variable mc : value_mirror := c'reflect;
    variable mi : value_mirror := i'reflect;
    variable mx : value_mirror := x'reflect;
    variable mr : value_mirror := r'reflect;
    variable ma : value_mirror := a'reflect;
    variable h : holder;
    variable t : type_class;
    function code(t : type_class) return natural is
    begin
      case t is
        when class_enumeration => return 1;
        when class_record => return 2;
        when others => return 3;
      end case;
    end function;
  begin
    for pass in 1 to 2 loop
      t := mc.get_subtype_mirror.get_type_class;
      assert t = class_enumeration report "enumeration" severity failure;
      t := mr.get_subtype_mirror.all.get_type_class;
      assert t = class_record report "record" severity failure;
      assert mx.get_subtype_mirror.get_type_class = class_floating report "floating" severity failure;
      assert type_class'image(mi.get_subtype_mirror.get_type_class) = "class_integer"
        report type_class'image(mi.get_subtype_mirror.get_type_class) severity failure;
      assert mc.get_subtype_mirror.simple_name = "COLOR" or mc.get_subtype_mirror.simple_name = "color"
        report mc.get_subtype_mirror.simple_name severity failure;
      assert mr.get_subtype_mirror.to_record.length = 2 report "length" severity failure;
      assert ma.get_subtype_mirror.to_array.left = 2 report "left" severity failure;
      assert ma.get_subtype_mirror.to_array.right(1) = 5 report "right" severity failure;
      assert ma.get_subtype_mirror.to_array.element_subtype.get_type_class = class_enumeration
        report "element" severity failure;
      assert mc.to_enumeration.pos = 2 report "position" severity failure;
      assert mc.to_enumeration.image = "blue" report mc.to_enumeration.image severity failure;
      assert mi.to_integer.value = 7 report "value" severity failure;
      assert code(mr.get_subtype_mirror.get_type_class) = 2 report "case" severity failure;
      seen <= ma.get_subtype_mirror.get_type_class;
      h.k := pass;
      wait for 1 ns;
      assert seen = class_array report "signal" severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_mirror_type_class_position ====
-- IEEE 1076-2019 16.2.2, 16.12: the position of the class a mirror's method
-- returns is an integer, however the call is written.
use std.reflection.all;

entity bf_vhdl_mirror_type_class_position is
end entity;

architecture sim of bf_vhdl_mirror_type_class_position is
begin
  process
    variable i : integer := 7;
    variable m : value_mirror := i'reflect;
    variable st : subtype_mirror := m.get_subtype_mirror;
    variable c : type_class;
  begin
    c := st.get_type_class;
    assert integer'image(type_class'pos(st.get_type_class)) = integer'image(type_class'pos(c))
      report "image " & integer'image(type_class'pos(st.get_type_class)) severity failure;
    assert integer'image(type_class'pos(st.get_type_class)) = "1" report "position" severity failure;
    assert to_string(type_class'pos(st.get_type_class)) = "1" report "to_string" severity failure;
    assert integer'image(type_class'pos(m.get_value_class) + 1) = "2" report "sum" severity failure;
    assert type_class'succ(st.get_type_class) = type_class'val(2) report "successor" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k3_mode_view_element_positions ====
-- IEEE 1076-2019 6.5.2: each element designator of a mode view denotes an
-- element of the view's record type, by that type (an element simple name,
-- 15.4: any letter case), in whatever order the view lists them. Nested
-- record and array element views apply to the elements they name.
package k3_mode_view_element_positions_pack is
  type lane_t is record
    Valid : bit;
    data  : bit_vector(3 downto 0);
    ready : bit;
  end record;
  type lanes_t is array (0 to 1) of lane_t;
  type bus_t is record
    lanes : lanes_t;
    one   : lane_t;
    ack   : bit;
  end record;
  view producer of lane_t is
    ready : in;
    DATA, valid : out;
  end view;
  view bus_v of bus_t is
    ack : in;
    one : view producer;
    lanes : view (producer);
  end view;
end package;

use work.k3_mode_view_element_positions_pack.all;
entity k3_mode_view_element_positions_sub is
  port (b : view bus_v);
end entity;

architecture a of k3_mode_view_element_positions_sub is
begin
  b.one.valid <= b.ack;
  b.one.data <= "1010" when b.one.ready = '1' else "0000";
  b.lanes(0).data <= "0011";
  b.lanes(1).valid <= '1';
end architecture;

use work.k3_mode_view_element_positions_pack.all;
entity k3_mode_view_element_positions_tb is
end entity;

architecture a of k3_mode_view_element_positions_tb is
  signal s : bus_t;
begin
  u : entity work.k3_mode_view_element_positions_sub port map (b => s);

  process
  begin
    s.ack <= '1';
    s.one.ready <= '1';
    wait for 1 ns;
    assert s.one.valid = '1' severity failure;
    assert s.one.data = "1010" severity failure;
    assert s.lanes(0).data = "0011" severity failure;
    assert s.lanes(1).valid = '1' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== k3_mode_view_name_visibility ====
-- IEEE 1076-2019 6.5.2, 12.3, 12.4, 13.4: the mode view name of a
-- view-based interface denotes the mode view visible at the interface. An
-- architecture's component sees the views its entity's use clause makes
-- visible (the context clause of the primary unit applies to the secondary
-- unit), and a mode view declared in the architecture hides a homograph a
-- use clause makes potentially visible there.
package k3_mode_view_name_visibility_pack is
  type lane_t is record
    valid : bit;
    ready : bit;
  end record;
  view producer of lane_t is
    valid : out;
    ready : in;
  end view;
end package;

use work.k3_mode_view_name_visibility_pack.all;
entity k3_mode_view_name_visibility_sub is
  port (b : view producer);
end entity;

architecture a of k3_mode_view_name_visibility_sub is
begin
  b.valid <= b.ready;
end architecture;

use work.k3_mode_view_name_visibility_pack.all;
entity k3_mode_view_name_visibility_tb is
end entity;

architecture a of k3_mode_view_name_visibility_tb is
  -- PRODUCER through the entity's use clause.
  component k3_mode_view_name_visibility_sub is
    port (b : view producer);
  end component;
  signal s : lane_t;
begin
  u : component k3_mode_view_name_visibility_sub port map (b => s);

  local : block
    -- A mode view PRODUCER declared here hides the package's (12.4).
    type local_lane_t is record
      ready : bit;
      valid : bit;
    end record;
    view producer of local_lane_t is
      ready : out;
      valid : in;
    end view;
    component k3_mode_view_name_visibility_local is
      port (b : view producer);
    end component;
  begin
  end block;

  process
  begin
    s.ready <= '1';
    wait for 1 ns;
    assert s.valid = '1' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

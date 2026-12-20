-- fsim: top=q07_func_call(t) top=bf_vhdl_function_composite_logic_result_values(sim) top=bf_vhdl_function_local_package_elaborated_ranges(sim) top=m40_function_signal_record_element_actual(a) top=m41_function_name_and_text_slice_attributes(test) top=vhdl_function_file_formal_actuals(test) top=vhdl_function_integer_indexed_result_shape_batch59(test) top=vhdl_function_result_array_attribute(test) top=vhdl_function_signal_attributes_batch59(sim) top=vhdl_function_signal_indexed_actual_batch59(sim) top=be_r5_vhdl_generate_alternative_path_names(a) top=bf_vhdl_generate_constant_bounds_in_concurrent_statements(sim) top=bf_vhdl_generate_parameter_through_local_constants(sim) top=m43_generate_std_ulogic_literal_values(sim) top=m43_generate_string_boolean_vector_elements(sim) top=vhdl_generate_composite_constant_wide_resolved_20261024(sim) top=vhdl_generate_condition_generic_element_20261126(sim) top=generate_configuration_cfg top=q05_generic_default(t) top=s08_generic_formals(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== be_h6_q07_func_call ====
-- IEEE 1076-2008 15.4.3, 9.3.4: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): function calls through extended function names. Gate BE H6 LRM-risk probe q07_func_call. Vivado xsim 2025.2.1 passes.
package \Pf.x\ is
  function \Fn.c\(x : integer) return integer;
end package;
package body \Pf.x\ is
  function \Fn.c\(x : integer) return integer is begin return x + 1; end function;
end package body;
entity q07_func_call is end entity;
architecture t of q07_func_call is
  function \Lf.q\(x : integer) return integer is begin return x * 3; end function;
begin
  process begin
    if \Lf.q\(2) = 6 and work.\Pf.x\.\Fn.c\(4) = 5 then report "PASS"; else report "FAIL"; end if; wait;
  end process;
end architecture;


-- ==== bf_vhdl_function_composite_logic_result_values ====
-- A function returning an array of STD_LOGIC_VECTOR, or a record of
-- STD_ULOGIC elements, returns its value (IEEE 1076-2008 4.2.1, 10.13):
-- all nine STD_ULOGIC values survive the call and the assignment of its
-- result, as they do a copy of a variable.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_function_composite_logic_result_values is
end entity;

architecture sim of bf_vhdl_function_composite_logic_result_values is
  subtype e4 is std_logic_vector(3 downto 0);
  type sv is array (natural range <>) of e4;
  type rec is record
    a : std_ulogic;
    b : e4;
  end record;
  function mk(n : natural; v : e4) return sv is
    variable r : sv(0 to n - 1);
  begin
    for i in r'range loop r(i) := v; end loop;
    return r;
  end function;
  function mks(v : e4) return sv is
    variable r : sv(0 to 2);
  begin
    for i in r'range loop r(i) := v; end loop;
    return r;
  end function;
  function id(x : sv) return sv is begin return x; end function;
  function mr(a : std_ulogic; b : e4) return rec is begin return (a, b); end function;
begin
  process
    variable w, c1, c2, c3 : sv(2 to 4);
    variable u : sv(0 to 2);
    variable r : rec;
    variable h : e4 := "UXLH";
  begin
    w := (others => h);
    c1 := mk(3, h);
    c2 := mks("ZW-0");
    c3 := id(w);
    u := mk(3, "HLWZ");
    r := mr('W', "-UXL");
    assert to_string(c1(3)) = "UXLH" report "mk: " & to_string(c1(3)) severity failure;
    assert to_string(c2(4)) = "ZW-0" report "mks: " & to_string(c2(4)) severity failure;
    assert to_string(c3(2)) = "UXLH" report "id: " & to_string(c3(2)) severity failure;
    assert to_string(u(2)) = "HLWZ" report "same range: " & to_string(u(2)) severity failure;
    assert r.a = 'W' and to_string(r.b) = "-UXL"
      report "record: " & std_ulogic'image(r.a) & to_string(r.b) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_function_local_package_elaborated_ranges ====
-- A package declared in a function is elaborated with each call's
-- declarative part (IEEE 1076-2008 4.7, 14.4.2): a range of its subtypes,
-- record element subtypes and procedure formals that names the function's
-- formal is that call's, and gives the implicit initial value of objects of
-- the subtype (6.4.2.3) and of an unassigned out formal (14.6 b) 5)).
entity bf_vhdl_function_local_package_elaborated_ranges is
end entity;

architecture sim of bf_vhdl_function_local_package_elaborated_ranges is
  function f(n : integer) return string is
    variable w : integer := -1;
    package lp is
      subtype st is integer range n + 1 to 100;
      constant c : integer := n * 3;
      type rt is record
        e : integer range n + 2 to 100;
      end record;
      procedure pq(o : out integer range n + 4 to 100);
    end package;
    package body lp is
      procedure pq(o : out integer range n + 4 to 100) is
      begin
      end procedure;
    end package body;
    variable s : lp.st;
    variable r : lp.rt;
  begin
    lp.pq(w);
    return integer'image(s) & " " & integer'image(r.e) & " " & integer'image(w)
      & " " & integer'image(lp.c);
  end function;
begin
  process
  begin
    assert f(10) = "11 12 14 30" report "f(10) = " & f(10) severity failure;
    assert f(-10) = "-9 -8 -6 -30" report "f(-10) = " & f(-10) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
-- nvc 1.x (12-19) does not parse a package declared in a subprogram; Vivado xsim 2025.2.1
-- (12-19): "Package Declaration inside Procedure or Function is not supported yet for
-- simulation". The expected values follow IEEE 1076-2008 14.4.2 and 14.6.


-- ==== m40_function_signal_record_element_actual ====
-- A selected name of a record element of a signal (`r.clk`, IEEE
-- 1076-2008 8.3) is a signal, so it is an actual for a formal signal
-- parameter of a function (4.2.2.2, 6.5.7.1); the function reads that
-- element's value, and 'EVENT of the formal is the element's event.
library ieee;
use ieee.std_logic_1164.all;
entity m40_function_signal_record_element_actual is end;
architecture a of m40_function_signal_record_element_actual is
  type rec_t is record
    d : integer;
    clk : std_logic;
  end record;
  signal r : rec_t := (5, '0');
  function hi(signal s : std_logic) return boolean is
  begin
    return s = '1';
  end function;
  function edge(signal s : std_logic) return boolean is
  begin
    return s'event and s = '1';
  end function;
  function val(signal s : integer) return integer is
  begin
    return s;
  end function;
begin
  process
    variable ok : boolean := true;
    variable saw_edge : boolean := false;
  begin
    if hi(r.clk) then
      ok := false;
      report "hi(r.clk) before the edge" severity warning;
    end if;
    r.clk <= '1' after 1 ns;
    r.d <= 9 after 1 ns;
    wait on r;
    saw_edge := edge(r.clk);
    if not hi(r.clk) or not saw_edge or val(r.d) /= 9 then
      ok := false;
      report "after the edge: hi=" & boolean'image(hi(r.clk)) & " edge="
        & boolean'image(saw_edge) & " d=" & integer'image(val(r.d))
        severity warning;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end;


-- ==== m41_function_name_and_text_slice_attributes ====
-- IEEE 1076-2008 9.3.4, 16.2.3, 8.5: the name of a function without
-- actuals is a call, so g'LENGTH and k'LEFT are attributes of the returned
-- value with its own index range; a slice with a bound known only at run
-- time (u(1 to i)) has the slice's range.
-- Values verified on Vivado xsim 2025.2.1.
entity m41_function_name_and_text_slice_attributes is
end entity;

architecture test of m41_function_name_and_text_slice_attributes is
    constant g0 : string := "hello";
    function mk(n : integer) return string is
        variable r : string(5 to 4 + n);
    begin
        for i in r'range loop
            r(i) := character'val(96 + i);
        end loop;
        return r;
    end function;
    function g return string is
    begin
        return g0(2 to 4);
    end function;
    function k return string is
    begin
        return mk(3);
    end function;
begin
    process
        variable n1, n2, n3, n4 : integer;
        variable u : string(1 to 6) := "abcdef";
        variable bv : bit_vector(1 to 6) := "101010";
        variable i : integer := 4;
    begin
        n1 := g'length;
        n2 := g'right;
        n3 := k'left;
        assert n1 = 3 and n2 = 4 report "g" severity failure;
        assert n3 = 5 and k'length = 3 report "k" severity failure;
        assert g = "ell" and k = "efg" report "values" severity failure;
        n1 := u(1 to i)'length;
        n2 := u(2 to i)'left;
        n3 := bv(1 to i)'length;
        n4 := bv(2 to i)'right;
        assert n1 = 4 and n2 = 2 and n3 = 4 and n4 = 4 report "slices" severity failure;
        report "G " & integer'image(g'length) & " " & integer'image(k'left) & " "
            & integer'image(n1) & " " & integer'image(n2);
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_function_file_formal_actuals ====
-- IEEE 1076-2008 4.2.2.1, 6.5.2, 6.5.7.1: a formal of class file of a
-- function denotes the file object its actual denotes, as for a procedure:
-- an architecture's file object is written and read through function calls
-- (its FILE_CLOSE and FILE_OPEN in the process reach the same object), one
-- only a function call writes is opened by its declaration (14.4.2.5), and
-- STD.TEXTIO.OUTPUT (16.4) is written through a function returning INTEGER
-- and one returning STRING. Values verified on Vivado xsim 2025.2.1.
use std.textio.all;

entity vhdl_function_file_formal_actuals is
end entity;

architecture test of vhdl_function_file_formal_actuals is
  file data : text open write_mode is "vhdl_function_file_formal_actuals.txt";
  file log : text open write_mode is "vhdl_function_file_formal_actuals.log";

  impure function put(file f : text; v : integer) return integer is
    variable l : line;
  begin
    write(l, v);
    writeline(f, l);
    return v;
  end function;

  impure function next_int(file f : text) return integer is
    variable l : line;
    variable v : integer;
  begin
    if endfile(f) then
      return -1;
    end if;
    readline(f, l);
    read(l, v);
    return v;
  end function;

  impure function say(file f : text; s : string) return string is
    variable l : line;
  begin
    write(l, s);
    writeline(f, l);
    return s;
  end function;
begin
  process
    variable a, b, c : integer;
  begin
    a := put(data, 11);
    b := put(data, 22);
    file_close(data);
    file_open(data, "vhdl_function_file_formal_actuals.txt", read_mode);
    a := next_int(data);
    b := next_int(data);
    c := next_int(data);
    assert a = 11 and b = 22 and c = -1
      report "read back " & integer'image(a) & " " & integer'image(b) & " "
        & integer'image(c)
      severity failure;
    assert put(log, 44) = 44 severity failure;
    assert put(output, 33) = 33 severity failure;
    assert say(output, "to output") = "to output" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_function_integer_indexed_result_shape_batch59 ====
-- Function-result bounds follow the declared discrete index subtype.
entity vhdl_function_integer_indexed_result_shape_batch59 is
end entity;

architecture test of vhdl_function_integer_indexed_result_shape_batch59 is
    type integer_array_t is array (integer range <>) of integer;
    type descending_index_t is range 9 downto 1;
    type descending_array_t is array (descending_index_t range <>) of integer;

    function get_integer_array return integer_array_t is
    begin
        return (11, -22, 33);
    end function;

    function get_descending_array return descending_array_t is
    begin
        return (7, 8, 9);
    end function;

    function make_dynamic_array(seed : integer) return integer_array_t is
    begin
        return (seed, seed + 1, seed + 2);
    end function;

    constant integer_values : integer_array_t := get_integer_array;
    constant descending_values : descending_array_t := get_descending_array;
begin
    check : process
        variable mutable_seed : integer := 10;
    begin
        assert integer_values'length = 3
            and integer_values'left = integer'left
            and integer_values'right = integer'left + 2
            and integer_values'ascending
            and integer_values(integer'left) = 11
            and integer_values(integer'left + 1) = -22
            and integer_values(integer'left + 2) = 33
            report "INTEGER-indexed function result lost positional bounds"
            severity failure;

        assert descending_values'length = 3
            and descending_values'left = 9
            and descending_values'right = 7
            and not descending_values'ascending
            and descending_values(9) = 7
            and descending_values(8) = 8
            and descending_values(7) = 9
            report "declared descending index subtype bounds were not preserved"
            severity failure;

        mutable_seed := 30;
        assert make_dynamic_array(mutable_seed)'left = integer'left
            and make_dynamic_array(mutable_seed)'right = integer'left + 2
            and make_dynamic_array(mutable_seed)'length = 3
            report "aggregate result bounds depended on a mutable actual value"
            severity failure;

        report "PASS" severity note;
        wait;
    end process;
end architecture;


-- ==== vhdl_function_result_array_attribute ====
-- The prefix of an array attribute may be a function call: the attribute
-- applies to the array value the call returns (IEEE 1076-2008 16.2.3,
-- 8.1). A parameterless call written as a simple name is such a prefix in
-- a constant initializer and in an index constraint as well as in a
-- process.
entity vhdl_function_result_array_attribute is
end entity;

architecture test of vhdl_function_result_array_attribute is
  function f return bit_vector is
  begin
    return "10110";
  end function;
  constant c : integer := f'length;
  constant h : integer := f'high;
  signal s : bit_vector(1 to f'length);
begin
  process
  begin
    assert c = 5 report "f'length in a constant" severity failure;
    assert h = 4 report "f'high in a constant" severity failure;
    assert s'length = 5 report "f'length in an index constraint"
      severity failure;
    assert f'length = 5 and f'left = 0 report "f'length in a process"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_function_signal_attributes_batch59 ====
-- Signal-class function formals retain the identity and bounds of each actual.
entity vhdl_function_signal_attributes_batch59 is
end entity;

architecture sim of vhdl_function_signal_attributes_batch59 is
  signal first_value : bit_vector(0 to 2) := "000";
  signal second_value : bit_vector(0 to 2) := "000";
  signal descending_value : bit_vector(3 downto 1) := "000";

  function event_now(signal value : in bit_vector) return boolean is
  begin
    return value'event;
  end function;

  function previous_value(signal value : in bit_vector) return bit_vector is
  begin
    return value'last_value;
  end function;

  function left_bound(signal value : in bit_vector) return integer is
  begin
    return value'left;
  end function;

  function right_bound(signal value : in bit_vector) return integer is
  begin
    return value'right;
  end function;
begin
  first_value <= "101" after 1 ns;
  second_value <= "011" after 1 ns, "110" after 2 ns;
  descending_value <= "111" after 1 ns;

  check : process
    variable failures : natural := 0;
  begin
    wait for 1 ns;
    if not event_now(first_value)
      or not event_now(second_value)
      or not event_now(descending_value) then
      failures := failures + 1;
    end if;
    if previous_value(first_value) /= "000"
      or previous_value(second_value) /= "000"
      or previous_value(descending_value) /= "000" then
      failures := failures + 1;
    end if;
    if left_bound(first_value) /= 0
      or right_bound(first_value) /= 2
      or left_bound(descending_value) /= 3
      or right_bound(descending_value) /= 1 then
      failures := failures + 1;
    end if;

    wait for 1 ns;
    if event_now(first_value)
      or not event_now(second_value)
      or event_now(descending_value) then
      failures := failures + 1;
    end if;
    -- The two ascending actuals have the same width and range. Their
    -- different histories prove that the cached function frame names each
    -- exact signal, while the descending actual checks range transfer.
    if previous_value(first_value) /= "000"
      or previous_value(second_value) /= "011"
      or previous_value(descending_value) /= "000" then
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


-- ==== vhdl_function_signal_indexed_actual_batch59 ====
-- An indexed signal name is a legal actual for a scalar signal formal.
entity vhdl_function_signal_indexed_actual_batch59 is
end entity;

architecture sim of vhdl_function_signal_indexed_actual_batch59 is
  signal packed_value : bit_vector(0 to 3) := "1010";
  signal sampled_value : bit := '0';

  function selected_value(signal value : in bit) return bit is
  begin
    return value;
  end function;
begin
  check : process
  begin
    assert selected_value(packed_value(0)) = '1'
       and selected_value(packed_value(1)) = '0'
      report "indexed signal actual selected the wrong scalar value"
      severity failure;

    sampled_value <= selected_value(packed_value(1));
    wait for 0 ns;
    assert sampled_value = '0'
      report "indexed signal actual result was not retained"
      severity failure;

    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_r5_vhdl_generate_alternative_path_names ====
-- IEEE 1076-2008 14.5.3, 16.2.5: the block an if or case generate statement
-- elaborates to is labeled with the generate statement's label, whichever
-- alternative (if, elsif, else or a case alternative, labeled or not) is
-- chosen; an alternative label is declared inside that block and is no
-- path element (gate BE R5, F-BE-H6-ALTLABEL). nvc 1.23.1 names the block
-- by the alternative label (:..:w1:q) and Vivado xsim 2025.2.1 leaves the
-- generate level out (:..:q); both differ from 14.5.3.
entity be_r5_vhdl_generate_alternative_path_names is end entity;
architecture a of be_r5_vhdl_generate_alternative_path_names is
  constant c : integer := 3;
  signal done : bit_vector(1 to 5) := (others => '0');
begin
  g1 : if a1 : c = 1 generate
  elsif a2 : c = 3 generate
    signal s1 : bit;
  begin
    process begin
      assert s1'path_name = ":be_r5_vhdl_generate_alternative_path_names:g1:s1"
        report "elsif " & s1'path_name severity error;
      done(1) <= '1'; wait;
    end process;
  end a2;
  else a3 : generate
  end generate g1;
  g2 : if c = 1 generate
  else generate
    signal s2 : bit;
  begin
    process begin
      assert s2'path_name = ":be_r5_vhdl_generate_alternative_path_names:g2:s2"
        report "else " & s2'path_name severity error;
      done(2) <= '1'; wait;
    end process;
  end generate g2;
  g3 : case c generate
    when w1 : 3 =>
      signal s3 : bit;
    begin
      process begin
        assert s3'path_name = ":be_r5_vhdl_generate_alternative_path_names:g3:s3"
          report "case " & s3'path_name severity error;
        assert s3'instance_name
            = ":be_r5_vhdl_generate_alternative_path_names(a):g3:s3"
          report "case instance " & s3'instance_name severity error;
        done(3) <= '1'; wait;
      end process;
    end w1;
    when others =>
  end generate g3;
  g4 : case c generate
    when 3 =>
      signal s4 : bit;
    begin
      process begin
        assert s4'path_name = ":be_r5_vhdl_generate_alternative_path_names:g4:s4"
          report "case unlabeled " & s4'path_name severity error;
        done(4) <= '1'; wait;
      end process;
    when others =>
  end generate g4;
  g5 : if t1 : c = 3 generate
    signal s5 : bit;
  begin
    process begin
      assert s5'path_name = ":be_r5_vhdl_generate_alternative_path_names:g5:s5"
        report "if " & s5'path_name severity error;
      done(5) <= '1'; wait;
    end process;
  end t1;
  end generate g5;
  process begin
    wait for 1 ns;
    if done = "11111" then report "PASS"; else report "FAIL" severity error; end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_generate_constant_bounds_in_concurrent_statements ====
-- A signal declared in a for generate body with bounds from a constant of
-- the body has the bounds of its own iteration (IEEE 1076-2008 11.8,
-- 14.5.3): aggregates, slices and port maps of concurrent statements use
-- that iteration's length, ascending or descending.
entity bf_vhdl_generate_constant_bounds_child is
  port (p : in bit_vector; q : out bit_vector);
end;
architecture sim of bf_vhdl_generate_constant_bounds_child is
begin
  q <= not p;
end;

entity bf_vhdl_generate_constant_bounds_in_concurrent_statements is end;
architecture sim of bf_vhdl_generate_constant_bounds_in_concurrent_statements is
  signal s : bit_vector(15 downto 0) := x"8421";
  signal lengths, ones, slices, mapped : bit_vector(2 to 5);
begin
  gg : for g in 2 to 5 generate
    constant k : integer := g + 1;
    signal o : bit_vector(0 to k);
    signal o2 : bit_vector(k downto 0);
    signal o3 : bit_vector(0 to k);
  begin
    o <= (others => '1');
    o2 <= s(k downto 0);
    u : entity work.bf_vhdl_generate_constant_bounds_child
      port map (p => o, q => o3);
    lengths(g) <= '1' when o'length = g + 2 and o2'length = g + 2 else '0';
    ones(g) <= '1' when o = (0 to k => '1') else '0';
    slices(g) <= '1' when o2 = s(k downto 0) else '0';
    mapped(g) <= '1' when o3 = (0 to k => '0') else '0';
  end generate;

  process
  begin
    wait for 1 ns;
    assert lengths = "1111"
      report "lengths " & to_string(lengths) severity failure;
    assert ones = "1111" report "ones " & to_string(ones) severity failure;
    assert slices = "1111"
      report "slices " & to_string(slices) severity failure;
    assert mapped = "1111"
      report "mapped " & to_string(mapped) severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== bf_vhdl_generate_parameter_through_local_constants ====
-- Each iteration of a for generate has its own value of the generate
-- parameter (IEEE 1076-2008 11.8, 14.5.3), and so its own value of every
-- constant, subtype and function result computed from it in a process or
-- a subprogram declared in the body: no iteration takes another's.
entity bf_vhdl_generate_parameter_through_local_constants is end;
architecture sim of bf_vhdl_generate_parameter_through_local_constants is
  signal s : bit_vector(7 downto 0) := "10010110";
  signal by_function, by_literal, by_process, by_subtype, by_nested,
    by_operator : bit_vector(2 to 5);
  signal by_inner : bit_vector(0 to 7);
begin
  gg : for g in 2 to 5 generate
    function at_next(v : bit_vector(7 downto 0)) return bit is
      constant c : integer := g + 1;
    begin
      return v(c);
    end;
    -- An operator symbol designates a function like any name (4.5.2).
    function "-"(l, r : bit) return integer is
    begin
      return g;
    end;
    function width return natural is
      constant w : natural := g - 1;
    begin
      return w;
    end;
  begin
    by_function(g) <= at_next(s);
    by_literal(g) <= at_next("10010110");
    process (s)
      constant c : integer := g + 1;
    begin
      by_process(g) <= s(c);
    end process;
    process (s)
      subtype narrow is integer range 0 to g;
      variable count : natural := 0;
    begin
      count := 0;
      for i in narrow loop
        count := count + 1;
      end loop;
      by_subtype(g) <= '1' when count = g + 1 and narrow'high = g else '0';
    end process;
    process (s)
      function twice return integer is
        constant d : integer := 2 * width;
      begin
        return d;
      end;
    begin
      by_nested(g) <= '1' when twice = 2 * (g - 1) else '0';
    end process;
    process (s)
      constant k : integer := '1' - '0';
    begin
      by_operator(g) <= '1' when k = g else '0';
    end process;
    inner : for h in 0 to 1 generate
      process (s)
        constant c : integer := 2 * (g - 2) + h;
      begin
        by_inner(c) <= s((c + 1) mod 8);
      end process;
    end generate;
  end generate;

  process
  begin
    wait for 1 ns;
    assert by_function = "0100"
      report "by_function " & to_string(by_function) severity failure;
    assert by_literal = "0100"
      report "by_literal " & to_string(by_literal) severity failure;
    assert by_process = "0100"
      report "by_process " & to_string(by_process) severity failure;
    assert by_subtype = "1111"
      report "by_subtype " & to_string(by_subtype) severity failure;
    assert by_nested = "1111"
      report "by_nested " & to_string(by_nested) severity failure;
    assert by_operator = "1111"
      report "by_operator " & to_string(by_operator) severity failure;
    assert by_inner = "11010010"
      report "by_inner " & to_string(by_inner) severity failure;
    report "PASS";
    wait;
  end process;
end;


-- ==== m43_generate_std_ulogic_literal_values ====
-- IEEE 1076-2019 9.3.2, 9.3.3.3, 9.2.3, 16.7: the elements of a string
-- literal or positional aggregate of an array of STD_ULOGIC are any of its
-- nine literals, and the predefined "=" of two such arrays compares them
-- element by element ('H' = 'H', 'X' = 'X'). A generic of
-- STD_LOGIC_VECTOR takes such an actual's elements, so its elements and
-- its comparison with a literal or an aggregate select if-generate
-- branches; a process reads the same values.
-- Values from the LRM, confirmed on Vivado xsim 2025.2.1, except one: xsim
-- elaborates `if g /= "0110" generate` with g = "0H10" as FALSE (reading
-- 'H' as '1') while its own process reads g /= "0110" as TRUE; 'H' and '1'
-- are distinct STD_ULOGIC values (16.7), so the branch is taken (u4).
library ieee;
use ieee.std_logic_1164.all;

entity m43_generate_std_ulogic_literal_values_cell is
  generic (g : std_logic_vector(3 downto 0);
           e_eq : boolean;
           e_h : boolean);
end entity;

architecture sim of m43_generate_std_ulogic_literal_values_cell is
  signal h_lit, h_agg, h_elem, h_ne : boolean := false;
begin
  g_lit : if g = "0HX0" generate
    h_lit <= true;
  end generate;
  g_agg : if g = ('0', 'H', 'X', '0') generate
    h_agg <= true;
  end generate;
  g_elem : if g(2) = 'H' and g(1) = 'X' generate
    h_elem <= true;
  end generate;
  g_ne : if g /= "0110" generate
    h_ne <= true;
  end generate;
  process
  begin
    wait for 1 ns;
    assert h_lit = e_eq and h_agg = e_eq and h_elem = e_h
      and h_ne = (g /= "0110") and (g = "0HX0") = e_eq
      and (g(2) = 'H' and g(1) = 'X') = e_h
      report "FAIL cell " & to_string(g) & " h=" & boolean'image(h_lit)
        & boolean'image(h_agg) & boolean'image(h_elem)
        & boolean'image(h_ne)
      severity failure;
    wait;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity m43_generate_std_ulogic_literal_values is
end entity;

architecture sim of m43_generate_std_ulogic_literal_values is
  constant k : std_logic_vector(0 to 3) := ('0', '1', '1', '0');
  signal t1, t2 : boolean := false;
begin
  g1 : if k = ('0', '1', '1', '0') generate
    t1 <= true;
  end generate;
  g2 : if k = "0110" and k(1) = '1' and k(3) = '0' generate
    t2 <= true;
  end generate;
  u1 : entity work.m43_generate_std_ulogic_literal_values_cell
    generic map (g => "0HX0", e_eq => true, e_h => true);
  u2 : entity work.m43_generate_std_ulogic_literal_values_cell
    generic map (g => ('0', 'H', 'X', '0'), e_eq => true, e_h => true);
  u3 : entity work.m43_generate_std_ulogic_literal_values_cell
    generic map (g => "0110", e_eq => false, e_h => false);
  u4 : entity work.m43_generate_std_ulogic_literal_values_cell
    generic map (g => ('0', 'H', '1', '0'), e_eq => false, e_h => false);
  process
  begin
    wait for 2 ns;
    assert t1 and t2
      report "FAIL top " & boolean'image(t1) & boolean'image(t2)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m43_generate_string_boolean_vector_elements ====
-- IEEE 1076-2019 11.8, 8.4, 16.3, 6.5.6.2: an element of a STRING or
-- BOOLEAN_VECTOR constant or generic constant is globally static, so it
-- selects an if-generate branch. A STRING element is the CHARACTER at its
-- index's offset in the object's index range (ascending or descending); a
-- generic takes its actual's value (a provided constant, an aggregate) or
-- its default, and an unconstrained formal its actual's bounds. A process
-- reads the same values.
-- Values from the LRM, confirmed on Vivado xsim 2025.2.1.
entity m43_generate_string_boolean_vector_elements_cell is
  generic (bo : boolean_vector(1 to 2) := (false, true);
           sc : string(1 to 3) := "abc";
           su : string;
           e_bo : boolean;
           e_sc : boolean;
           e_su : boolean);
end entity;

architecture sim of m43_generate_string_boolean_vector_elements_cell is
  signal h_bo, h_sc, h_su : boolean := false;
begin
  g_bo : if bo(2) and not bo(1) generate
    h_bo <= true;
  end generate;
  g_sc : if sc(2) = 'b' generate
    h_sc <= true;
  end generate;
  g_su : if su(6) = 'y' generate
    h_su <= true;
  end generate;
  process
  begin
    wait for 1 ns;
    assert h_bo = e_bo and h_sc = e_sc and h_su = e_su
      and (bo(2) and not bo(1)) = e_bo and (sc(2) = 'b') = e_sc
      and (su(6) = 'y') = e_su
      report "FAIL cell " & sc & " " & su & " bo=" & boolean'image(bo(1))
        & boolean'image(bo(2)) & " h=" & boolean'image(h_bo)
        & boolean'image(h_sc) & boolean'image(h_su)
      severity failure;
    wait;
  end process;
end architecture;

entity m43_generate_string_boolean_vector_elements is
end entity;

architecture sim of m43_generate_string_boolean_vector_elements is
  constant s : string(1 to 3) := "xyz";
  constant sd : string(3 downto 1) := "xyz";
  constant k : boolean_vector(1 to 2) := (false, true);
  constant kx : boolean_vector(1 to 2) := (true, true);
  constant w1 : string(5 to 7) := "xyz";
  constant w2 : string(5 to 7) := "xqz";
  signal t1, t2, t3, t4, t5 : boolean := false;
begin
  g1 : if s(2) = 'y' generate
    t1 <= true;
  end generate;
  g2 : if s(3) = 'y' generate
    t2 <= true;
  end generate;
  g3 : if sd(3) = 'x' and sd(1) = 'z' generate
    t3 <= true;
  end generate;
  g4 : if s(1) /= 'q' generate
    t4 <= true;
  end generate;
  g5 : if k(2) and not k(1) generate
    t5 <= true;
  end generate;
  u1 : entity work.m43_generate_string_boolean_vector_elements_cell
    generic map (su => w1, e_bo => true, e_sc => true, e_su => true);
  u2 : entity work.m43_generate_string_boolean_vector_elements_cell
    generic map (bo => kx, sc => "pqr", su => w2,
                 e_bo => false, e_sc => false, e_su => false);
  u3 : entity work.m43_generate_string_boolean_vector_elements_cell
    generic map (bo => k, sc => "xbz", su => w1,
                 e_bo => true, e_sc => true, e_su => true);
  u4 : entity work.m43_generate_string_boolean_vector_elements_cell
    generic map (bo => (true, false), su => w1,
                 e_bo => false, e_sc => true, e_su => true);
  process
  begin
    wait for 2 ns;
    assert t1 and not t2 and t3 and t4 and t5
      report "FAIL top " & boolean'image(t1) & boolean'image(t2)
        & boolean'image(t3) & boolean'image(t4) & boolean'image(t5)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_generate_composite_constant_wide_resolved_20261024 ====
-- A composite constant of a generate body whose initializer is a function
-- call elaborates for every instance (IEEE 1076-2019 14.4.2.1): after an
-- earlier instance associated a type conversion with a port, and when the
-- array is wider than the integral and packed-array folding paths represent.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vhdl_generate_composite_constant_rom_20261024 is
    generic (N : integer; M : integer; ENABLE : integer);
    port (idx : in std_logic_vector(10 downto 0);
          q : out std_logic_vector(M - 1 downto 0));
end entity;

architecture rtl of vhdl_generate_composite_constant_rom_20261024 is
begin
    g_rom : if ENABLE /= 0 generate
        type rom_t is array (0 to N) of std_logic_vector(M - 1 downto 0);
        function build return rom_t is
            variable r : rom_t;
        begin
            for e in 0 to N loop
                r(e) := std_logic_vector(to_unsigned(e + 1, M));
            end loop;
            return r;
        end function;
        constant rom : rom_t := build;
    begin
        q <= rom(to_integer(unsigned(idx)));
    end generate;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vhdl_generate_composite_constant_wide_resolved_20261024 is
end entity;

architecture sim of vhdl_generate_composite_constant_wide_resolved_20261024 is
    signal i3, i5, i11 : unsigned(10 downto 0) := (others => '0');
    signal q3 : std_logic_vector(2 downto 0);
    signal q5 : std_logic_vector(4 downto 0);
    signal q11 : std_logic_vector(10 downto 0);
begin
    u3 : entity work.vhdl_generate_composite_constant_rom_20261024
        generic map (N => 6, M => 3, ENABLE => 1) port map (std_logic_vector(i3), q3);
    u5 : entity work.vhdl_generate_composite_constant_rom_20261024
        generic map (N => 12, M => 5, ENABLE => 1) port map (std_logic_vector(i5), q5);
    u11 : entity work.vhdl_generate_composite_constant_rom_20261024
        generic map (N => 2047, M => 11, ENABLE => 1) port map (std_logic_vector(i11), q11);

    check : process
    begin
        i3 <= to_unsigned(4, 11);
        i5 <= to_unsigned(9, 11);
        i11 <= to_unsigned(2000, 11);
        wait for 1 ns;
        assert q3 = "101" report "q3" severity failure;
        assert q5 = "01010" report "q5" severity failure;
        assert q11 = "11111010001" report "q11" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_generate_condition_generic_element_20261126 ====
-- IEEE 1076-2008 11.8, 9.4.3, 6.5.6.2: the condition of an if-generate is a
-- globally static expression; an element `g(11)` of a generic constant of a
-- constrained array subtype is one, its value the element of the value the
-- actual gives (x"F0F0": g(11) = '0', g(12) = '1'), for a STD_LOGIC_VECTOR
-- and a BIT_VECTOR generic alike.
-- Verified on Vivado xsim 2025.2.1 (gl0, gl1, gb0 elaborated, no other).
library ieee;
use ieee.std_logic_1164.all;
entity vgcge_cell is
  generic (
    g : std_logic_vector(15 downto 0) := x"0000";
    h : bit_vector(15 downto 0) := x"0000");
  port (count : out natural);
end entity;

architecture a of vgcge_cell is
  signal c0, c1, c2, c3 : natural := 0;
begin
  gl0 : if g(11) = '0' generate
    c0 <= 1;
  end generate;
  gl1 : if g(12) = '1' generate
    c1 <= 10;
  end generate;
  gb0 : if h(11) = '0' generate
    c2 <= 100;
  end generate;
  gb1 : if h(11) = '1' generate
    c3 <= 1000;
  end generate;
  count <= c0 + c1 + c2 + c3;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
entity vhdl_generate_condition_generic_element_20261126 is
end entity;

architecture sim of vhdl_generate_condition_generic_element_20261126 is
  signal count : natural;
begin
  u : entity work.vgcge_cell
    generic map (g => x"F0F0", h => x"F0F0")
    port map (count => count);

  check : process
  begin
    wait for 1 ns;
    assert count = 111
      report "FAIL: count = " & integer'image(count) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_generate_configuration ====
-- IEEE 1076-2008 3.4.2: a block configuration of a for-generate selects a
-- static discrete range of parameter values, with bounds given by package
-- constants and scalar attributes; 12.3: a component declaration in a block
-- hides the architecture's homograph; 5.2.2: SEVERITY_LEVEL ports and 'VAL.
package generate_configuration_pkg is
  constant zero : integer := 0;
  subtype index_t is integer range 0 to 3;
end package;

entity generate_configuration_cell is
  port (
    level_in  : in severity_level;
    level_out : out severity_level;
    tag_out   : out character
  );
end entity;

architecture plain of generate_configuration_cell is
begin
  level_out <= level_in;
  tag_out <= 'p';
end architecture;

architecture marked of generate_configuration_cell is
begin
  level_out <= severity_level'val(severity_level'pos(level_in) + 1);
  tag_out <= 'm';
end architecture;

use work.generate_configuration_pkg.all;
entity generate_configuration is
end entity;

architecture sim of generate_configuration is
  type levels_t is array (0 to 3) of severity_level;
  type tags_t is array (0 to 3) of character;
  signal levels : levels_t;
  signal results : levels_t;
  signal tags : tags_t;

  component generate_configuration_cell
    port (
      level_in  : in integer;
      level_out : out integer;
      tag_out   : out character
    );
  end component;
begin
  inner : block
    component generate_configuration_cell
      port (
        level_in  : in severity_level;
        level_out : out severity_level;
        tag_out   : out character
      );
    end component;
  begin
    g : for i in index_t generate
      cell : generate_configuration_cell
        port map (levels(i), results(i), tags(i));
    end generate;
  end block;

  process
  begin
    levels <= (note, warning, note, warning);
    wait for 1 ns;
    if tags = ('m', 'm', 'p', 'p')
      and results = (warning, error, note, warning) then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture;

use work.generate_configuration_pkg.all;
configuration generate_configuration_cfg of generate_configuration is
  for sim
    for inner
      for g(zero to index_t'low + 1)
        for cell : generate_configuration_cell
          use entity work.generate_configuration_cell(marked);
        end for;
      end for;
      for g(2 to index_t'high)
        for cell : generate_configuration_cell
          use entity work.generate_configuration_cell(plain);
        end for;
      end for;
    end for;
  end for;
end configuration;


-- ==== be_h6_q05_generic_default ====
-- IEEE 1076-2008 15.4.3, 6.5.6.2: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a generic subprogram default `is \F.d\`. Gate BE H6 LRM-risk probe q05_generic_default. Vivado xsim 2025.2.1 cannot simulate a package declared in an architecture (XSIM 43-4187); the LRM value is asserted.
entity q05_generic_default is end entity;
architecture t of q05_generic_default is
  function \F.d\ return integer is begin return 11; end function;
  package gp is
    generic (function f return integer is \F.d\);
    function g return integer;
  end package;
  package body gp is function g return integer is begin return f; end function; end package body;
  package ip is new gp;
begin
  process begin if ip.g = 11 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;


-- ==== be_h6_s08_generic_formals ====
-- IEEE 1076-2008 15.4.3, 6.5.7.2, 4.4: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): named generic-map formals of a subprogram instantiation, extended. Gate BE H6 LRM-risk probe s08_generic_formals. Vivado xsim 2025.2.1 cannot simulate subprogram instantiation (XSIM 43-4187); the LRM value is asserted.
entity s08_generic_formals is end entity;
architecture t of s08_generic_formals is
  function \G.f\ generic (constant \K.g\ : integer) parameter (\X.a\ : integer; y : integer) return integer is
  begin
    return \X.a\ * 10 + y + \K.g\;
  end function;
  function inst is new \G.f\ generic map (\K.g\ => 100);
  procedure \P.r\(\O.u\ : out integer; i : in integer) is begin \O.u\ := i + 1; end procedure;
begin
  process
    variable r : integer;
  begin
    \P.r\(\O.u\ => r, i => 4);
    if inst(\X.a\ => 2, y => 3) = 123 and inst(y => 1, \X.a\ => 1) = 111 and r = 5 then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;

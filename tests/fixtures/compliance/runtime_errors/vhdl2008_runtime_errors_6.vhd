-- fsim-expect-run: top=vhdl_conversion_index_range_runtime_slice std=2008
-- fsim-expect-text: VHDL array index range is outside its index subtype
-- fsim-expect-run: top=vhdl_conversion_element_subtype_runtime std=2008
-- fsim-expect-text: VHDL value outside of the INTEGER subtype range 0 to 2147483647 (value -2)
-- fsim-expect-run: top=vhdl_access_qualified_allocator_dynamic_bounds_20261126 std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- fsim-expect-run: top=vhdl_access_subtype_allocator_assignment std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- fsim-expect-run: top=vhdl_access_subtype_copy_back_20261126 std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- fsim-expect-run: top=vhdl_access_subtype_function_result_20261126 std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- fsim-expect-run: top=vhdl_access_subtype_initializer std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- fsim-expect-run: top=vhdl_access_subtype_value_assignment std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- fsim-expect-run: top=vhdl_access_subtype_variable_formal_20261126 std=2008
-- fsim-expect-text: does not satisfy its access subtype
-- fsim-expect-run: top=vhdl_array_length_formal_runtime std=2008
-- fsim-expect-text: does not match its target's length
-- fsim-expect-run: top=vhdl_dynamic_slice_length_20261128 std=2008
-- fsim-expect-text: does not match its target's length
-- fsim-expect-run: top=vhdl_inline_dynamic_constraint_assignment_20261127 std=2008
-- fsim-expect-text: value outside of the INTEGER subtype range of y
-- fsim-expect-run: top=vhdl_integer_dynamic_subtype_assignment std=2008
-- fsim-expect-text: value outside of the INTEGER subtype range of v
-- fsim-expect-run: top=vhdl_literal_actual_subtype_check_20261127 std=2008
-- fsim-expect-text: value outside of the INTEGER subtype range
-- fsim-expect-run: top=vhdl_null_array_dynamic_index_20261126 std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=vhdl_null_array_dynamic_index_write_20261127 std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=vhdl_null_range_val_runtime std=2008
-- fsim-expect-text: value outside of the INTEGER subtype range
-- fsim-expect-run: top=vhdl_process_late_static_slice_20261126 std=2008
-- fsim-expect-text: VHDL slice bounds lie outside the index range of its prefix
-- fsim-expect-run: top=vhdl_real_dynamic_subtype_assignment std=2008
-- fsim-expect-text: value outside of the REAL subtype range of v
-- fsim-expect-run: top=vhdl_slice_index_outside_dynamic_slice_range std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=vhdl_slice_index_outside_slice_range std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=bf_vhdl_null_slice_direction_in_concatenation std=2008
-- fsim-expect-text: VHDL slice direction differs
-- fsim-expect-run: top=unsigned_package_zero_divisor std=2008
-- fsim-expect-text: VHDL array index 4 is outside the index range 3 downto 0
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 23 run-time error designs, each run as its own case (run_runtime_error.cmake).

-- ==== vhdl_access_qualified_allocator_dynamic_bounds_20261126 ====
-- IEEE 1076-2008 9.3.5, 9.3.7, 5.4.1, 5.3.2.2: `new SD'(v)` creates an
-- object with the index range of SD, here N - 1 downto 0 with N a
-- parameter whose actual is a variable, so the range is known only when
-- the allocator is evaluated. Into the unconstrained UAP the object keeps
-- 3 downto 0 (G); into AP, whose designated subtype is BIT_VECTOR(3 downto
-- 0), the access value with N = 4 belongs to AP and the one with N = 5
-- does not: an error when that allocator runs. Expected values from the
-- LRM; Vivado xsim 2025.2.1 rejects the design at elaboration (xelab VRFC
-- 10-666 for the N = 5 call, although N is a variable), so it was not
-- confirmed there.
entity vhdl_access_qualified_allocator_dynamic_bounds_20261126 is
end entity;

architecture test of vhdl_access_qualified_allocator_dynamic_bounds_20261126 is
    type ap is access bit_vector(3 downto 0);
    type uap is access bit_vector;
    function f(n : natural; v : bit_vector) return ap is
        subtype sd is bit_vector(n - 1 downto 0);
    begin
        return new sd'(v);
    end function;
    function g(n : natural; v : bit_vector) return uap is
        subtype sd is bit_vector(n - 1 downto 0);
    begin
        return new sd'(v);
    end function;
begin
    process
        variable p : ap;
        variable u : uap;
        variable n : natural := 4;
        variable v4 : bit_vector(3 downto 0) := "1010";
    begin
        u := g(n, "0110");
        assert u.all'left = 3 and u.all'right = 0 and u(1) = '1'
            severity failure;
        p := f(n, v4);
        assert p.all'left = 3 and p(3) = '1' and p(0) = '0'
            severity failure;
        wait for 1 ns;
        n := 5;
        p := f(n, v4);
        report "PASS";
        wait;
    end process;
end architecture;

-- ==== vhdl_access_subtype_allocator_assignment ====
-- IEEE 1076-2008 5.4.1, 5.3.2.2, 9.3.7: an access value belongs to an access
-- subtype only if it is null or its designated object satisfies the
-- subtype's index constraint, which an array object does only with the same
-- index range. Assigning an access value designating a BIT_VECTOR(7 downto 0)
-- object to a variable of an access subtype constrained (3 downto 0) is an
-- error. Vivado xsim 2025.2.1 also fails at run time.
entity vhdl_access_subtype_allocator_assignment is
end entity;

architecture test of vhdl_access_subtype_allocator_assignment is
    type ptr is access bit_vector;
    subtype ptr4 is ptr(3 downto 0);
begin
    process
        variable p : ptr4;
    begin
        p := new bit_vector(7 downto 0);
        report "PASS";
        wait;
    end process;
end architecture;

-- ==== vhdl_access_subtype_copy_back_20261126 ====
-- IEEE 1076-2008 4.2.2.2, 5.4.1, 10.6.2.1: the value of an out formal is
-- copied back to the actual, which keeps the subtype of its declaration.
-- Y designates an object of bounds 0 to 3, which an access value of SAP
-- (UAP(3 downto 0)) cannot designate, so the copy back is an error when
-- the call returns. Expected values from the LRM; Vivado xsim 2025.2.1
-- performs no access subtype check and prints the report.
entity vhdl_access_subtype_copy_back_20261126 is
end entity;

architecture test of vhdl_access_subtype_copy_back_20261126 is
    type uap is access bit_vector;
    subtype sap is uap(3 downto 0);
    procedure p(variable y : out uap) is
    begin
        y := new bit_vector'("1010");
    end procedure;
begin
    process
        variable u : sap;
    begin
        p(u);
        report "PASS";
        wait;
    end process;
end architecture;

-- ==== vhdl_access_subtype_function_result_20261126 ====
-- IEEE 1076-2008 10.13, 5.4.1, 5.3.2.2: the value of a return statement's
-- expression belongs to the function's return subtype. U designates an
-- object of bounds 0 to 3, which an access value of SAP (UAP(3 downto 0))
-- cannot designate, so the return is an error when it runs. Expected
-- values from the LRM; Vivado xsim 2025.2.1 performs no access subtype
-- check and prints the report.
entity vhdl_access_subtype_function_result_20261126 is
end entity;

architecture test of vhdl_access_subtype_function_result_20261126 is
    type uap is access bit_vector;
    subtype sap is uap(3 downto 0);
    function f return sap is
        variable u : uap := new bit_vector'("1010");
    begin
        return u;
    end function;
begin
    process
        variable u : uap;
    begin
        u := f;
        report "PASS";
        wait;
    end process;
end architecture;

-- ==== vhdl_access_subtype_initializer ====
-- IEEE 1076-2008 5.4.1, 5.3.2.2, 6.4.2.3: the initial value of a variable
-- must belong to its subtype. A variable of an access subtype constrained
-- (3 downto 0), initialized with an access value designating a
-- BIT_VECTOR(0 to 3) object (same length, other index range), is an error.
-- Vivado xsim 2025.2.1 also fails at run time.
entity vhdl_access_subtype_initializer is
end entity;

architecture test of vhdl_access_subtype_initializer is
    type ptr is access bit_vector;
    subtype ptr4 is ptr(3 downto 0);
begin
    process
        variable p : ptr4 := new bit_vector'("1010");
    begin
        report "PASS";
        wait;
    end process;
end architecture;

-- ==== vhdl_access_subtype_value_assignment ====
-- IEEE 1076-2008 5.4.1, 5.3.2.2: an access value belongs to an access
-- subtype only if it is null or its designated object satisfies the
-- subtype's index constraint. Assigning a value of subtype PTR8 (an object
-- of index range 7 downto 0) to a variable of subtype PTR4 (3 downto 0) is
-- an error. Vivado xsim 2025.2.1 also fails at run time.
entity vhdl_access_subtype_value_assignment is
end entity;

architecture test of vhdl_access_subtype_value_assignment is
    type ptr is access bit_vector;
    subtype ptr4 is ptr(3 downto 0);
    subtype ptr8 is ptr(7 downto 0);
begin
    process
        variable p : ptr4;
        variable q : ptr8 := new bit_vector(7 downto 0);
    begin
        p := q;
        report "PASS";
        wait;
    end process;
end architecture;

-- ==== vhdl_access_subtype_variable_formal_20261126 ====
-- IEEE 1076-2008 4.2.2.2, 5.4.1, 5.3.2.2: the value of an actual of a
-- variable parameter of mode in belongs to the formal's subtype. U
-- designates an object of bounds 0 to 3, which an access value of SAP
-- (UAP(3 downto 0)) cannot designate, so the call is an error when it runs.
-- Expected values from the LRM; Vivado xsim 2025.2.1 performs no access
-- subtype check and prints the report.
entity vhdl_access_subtype_variable_formal_20261126 is
end entity;

architecture test of vhdl_access_subtype_variable_formal_20261126 is
    type uap is access bit_vector;
    subtype sap is uap(3 downto 0);
    procedure p(variable y : in sap) is
    begin
        report "PASS";
    end procedure;
begin
    process
        variable u : uap;
    begin
        u := new bit_vector'("1010");
        p(u);
        wait;
    end process;
end architecture;

-- ==== vhdl_array_length_formal_runtime ====
-- IEEE 1076-2008 9.4.3, 10.6.2.1: the length of an unconstrained formal is
-- not static, so the assignment of the 3-element actual to the
-- BIT_VECTOR(3 downto 0) variable fails when the statement runs, never
-- resized. Vivado xsim 2025.2.1 rejects this design at elaboration instead
-- (VRFC 10-666: it propagates the static actual into the procedure), and
-- accepts it when the assignment is guarded by `if now > 1 ms`.
entity vhdl_array_length_formal_runtime is
end entity;

architecture sim of vhdl_array_length_formal_runtime is
  procedure copy(x : bit_vector) is
    variable v : bit_vector(3 downto 0);
  begin
    v := x;
    report "v=" & to_string(v);
  end procedure;
begin
  p : process is
  begin
    copy("101");
    wait;
  end process;
end architecture;

-- ==== vhdl_dynamic_slice_length_20261128 ====
-- IEEE 1076-2008 8.5, 10.6.2.1: the slice v(n downto 0) with the variable
-- n = 5 has 6 elements, the target w 4: a length mismatch, reported as one
-- when the assignment runs (n is no static expression, 9.4). Vivado xsim
-- 2025.2.1 rejects the design at elaboration instead (VRFC 10-666
-- expression has 6 elements; expected 4: it propagates the variable's
-- initial value).
entity vhdl_dynamic_slice_length_20261128 is
end entity;

architecture sim of vhdl_dynamic_slice_length_20261128 is
begin
  process is
    variable v : bit_vector(7 downto 0) := (others => '0');
    variable w : bit_vector(3 downto 0);
    variable n : integer := 5;
  begin
    w := v(n downto 0);
    report to_string(w);
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_inline_dynamic_constraint_assignment_20261127 ====
-- IEEE 1076-2008 6.3, 14.4.2.1, 10.6.2.1: the range constraint of the subtype
-- indication of y (integer range 0 to h) is evaluated when the declaration
-- of y is elaborated, from the variable h; the execution of a variable
-- assignment checks that the value belongs to that subtype. y := 2 fits
-- 0 to 3; y := x (4) does not: an error when that assignment is executed,
-- after the report "inside" (the constraint used to be left unchecked and
-- y took 4). Vivado xsim 2025.2.1 folds the variables' initial values and
-- reports "value 4 is out of target constraint range 0 to 3" at elaboration.
entity vhdl_inline_dynamic_constraint_assignment_20261127 is
end entity;

architecture test of vhdl_inline_dynamic_constraint_assignment_20261127 is
begin
  process
    variable h : integer := 3;
    variable x : integer := 4;
    variable y : integer range 0 to h := 0;
  begin
    y := 2;
    assert y = 2 report "wrong value " & integer'image(y) severity failure;
    report "inside";
    y := x;
    report "after: " & integer'image(y);
    wait;
  end process;
end architecture;

-- ==== vhdl_integer_dynamic_subtype_assignment ====
-- IEEE 1076-2008 14.4.2.1, 5.2.1, 10.6.2.1: the bounds of the subtype b are
-- evaluated when its declaration is elaborated, from the formal hi; the
-- execution of a variable assignment checks that the value belongs to the
-- subtype of the variable. The call with val = 2 fits 0 to 3; the call
-- with val = 4 does not, an error when that assignment is executed (after
-- the report "inside"). Vivado xsim 2025.2.1 reports this error only when it
-- folds the call's actuals at elaboration (literal actuals: "value 4 is
-- out of target constraint range 0 to 3"); with these variable actuals it
-- runs on and prints "after", against 10.6.2.1.
entity vhdl_integer_dynamic_subtype_assignment is
end entity;

architecture test of vhdl_integer_dynamic_subtype_assignment is
  function g(hi : integer; val : integer) return integer is
    subtype b is integer range 0 to hi;
    variable v : b := 0;
  begin
    v := val;
    return v;
  end function;
begin
  process
    variable hi : integer := 3;
    variable val : integer := 2;
    variable r : integer;
  begin
    r := g(hi, val);
    assert r = 2 report "wrong value " & integer'image(r) severity failure;
    report "inside";
    val := val + 2;
    r := g(hi, val);
    report "after: " & integer'image(r);
    wait;
  end process;
end architecture;

-- ==== vhdl_literal_actual_subtype_check_20261127 ====
-- IEEE 1076-2008 14.4.2.1, 5.2.1, 10.6.2.1: the bounds of the subtype b are
-- evaluated when its declaration is elaborated, from the formal hi; the
-- execution of a variable assignment checks that the value belongs to the
-- subtype of the variable, whatever form the call's actuals have. The call
-- g(3, 2) fits 0 to 3; the call g(3, 4), with literal actuals, does not: an
-- error when its assignment is executed, after the report "inside" (a call
-- with literal actuals used to be folded without the check and returned 4).
-- Vivado xsim 2025.2.1 folds this call at elaboration and reports "value 4
-- is out of target constraint range 0 to 3" there.
entity vhdl_literal_actual_subtype_check_20261127 is
end entity;

architecture test of vhdl_literal_actual_subtype_check_20261127 is
  function g(hi : integer; val : integer) return integer is
    subtype b is integer range 0 to hi;
    variable v : b := 0;
  begin
    v := val;
    return v;
  end function;
begin
  process
    variable r : integer;
  begin
    r := g(3, 2);
    assert r = 2 report "wrong value " & integer'image(r) severity failure;
    report "inside";
    r := g(3, 4);
    report "after: " & integer'image(r);
    wait;
  end process;
end architecture;

-- ==== vhdl_null_array_dynamic_index_20261126 ====
-- IEEE 1076-2008 5.3.2.2, 8.4, 5.2.1: the index range 5 to 2 of v is a
-- null range, to which no value belongs, so the index value 3 of v(i) is an
-- error when the indexed name is evaluated: at run time, after the report
-- "before" (the index is a variable's value). The value 3 lies between the
-- bounds, which a check by the bounds' minimum and maximum would accept.
-- Vivado xsim 2025.2.1 reports every index of a null array at elaboration
-- (VRFC 10-9239), whatever its value; the index is not a static expression
-- here, so the error is the run-time one (owner rule V69 option B).
entity vhdl_null_array_dynamic_index_20261126 is
end entity;

architecture test of vhdl_null_array_dynamic_index_20261126 is
begin
  process
    variable v : bit_vector(5 to 2);
    variable i : integer := 3;
    variable b : bit;
  begin
    report "before";
    b := v(i);
    report "after b=" & bit'image(b);
    wait;
  end process;
end architecture;

-- ==== vhdl_null_array_dynamic_index_write_20261127 ====
-- IEEE 1076-2008 5.3.2.2, 8.4, 10.6.2.1: the index range 5 to 2 of v is a
-- null range, to which no value belongs, so the index value 3 of the target
-- v(i) is an error when the target is evaluated: at run time, after the
-- report "before" (the index is a variable's value). The assignment used to
-- be the elaboration error FSIM-ELAB-HIR-001. Vivado xsim 2025.2.1 reports
-- every index of a null array at elaboration (VRFC 10-9239), whatever its
-- value; the index is not a static expression here, so the error is the
-- run-time one (owner rule V69 option B).
entity vhdl_null_array_dynamic_index_write_20261127 is
end entity;

architecture test of vhdl_null_array_dynamic_index_write_20261127 is
begin
  process
    variable v : bit_vector(5 to 2);
    variable i : integer := 3;
  begin
    report "before";
    v(i) := '1';
    report "after";
    wait;
  end process;
end architecture;

-- ==== vhdl_null_range_val_runtime ====
-- IEEE 1076-2008 16.2.2: T'VAL(X) is an error when its result does not
-- belong to the range T'LOW to T'HIGH; for the null range 5 to 2 ('LOW 5,
-- 'HIGH 2) no value does, so nsub'VAL(3) fails when it is evaluated: at run
-- time, after the report "before" (the argument is a variable). Before, the
-- range check took the bounds' minimum and maximum and accepted 3. The
-- expected failure is from the LRM: Vivado xsim 2025.2.1 performs no T'VAL
-- range check at all (it prints 3 here, and for (1 to 2)'VAL(3) as well).
entity vhdl_null_range_val_runtime is
end entity;

architecture test of vhdl_null_range_val_runtime is
  subtype nsub is integer range 5 to 2;
begin
  process
    variable x : integer := 3;
    variable y : integer;
  begin
    report "before";
    y := nsub'val(x);
    report "after " & integer'image(y);
    wait;
  end process;
end architecture;

-- ==== vhdl_process_late_static_slice_20261126 ====
-- IEEE 1076-2008 8.5: "It is an error if either of the bounds of the
-- discrete range does not belong to the index range of the prefixing
-- array, unless the slice is a null slice", a condition of the evaluation
-- of the slice name. The slice v(5 to 6) of BIT_VECTOR(0 to 3) follows the
-- process's first wait statement, so it is evaluated only when the process
-- resumes (10.2, 14.7.5): a run-time error after the report "before", not
-- an elaboration error (owner decision 11-26: only expressions evaluated by
-- elaboration or by a process before its first wait, if, case, loop or
-- call statement are reported before the run). Vivado xsim 2025.2.1
-- reports it at elaboration (VRFC 10-975), a data-flow analysis beyond the
-- LRM's evaluation order.
entity vhdl_process_late_static_slice_20261126 is
end entity;

architecture sim of vhdl_process_late_static_slice_20261126 is
begin
  process is
    variable v : bit_vector(0 to 3) := "1010";
    variable w : bit_vector(0 to 1);
  begin
    report "before";
    wait for 1 ns;
    w := v(5 to 6);
    report "after";
    wait;
  end process;
end architecture;

-- ==== vhdl_real_dynamic_subtype_assignment ====
-- IEEE 1076-2008 14.4.2.1, 5.2.1, 10.6.2.1: the bounds of the subtype b are
-- evaluated when its declaration is elaborated, from the formal hi; the
-- execution of a variable assignment checks that the value belongs to the
-- subtype of the variable. The call with val = 2.5 fits 0.0 to 3.0; the call
-- with val = 4.5 does not, an error when that assignment is executed (after
-- the report "inside"). Vivado xsim 2025.2.1 reports this error only when it
-- folds the call's actuals at elaboration (literal actuals: "value 4.5 is
-- out of target constraint range 0.0 to 3.0"); with these variable actuals it
-- runs on and prints "after", against 10.6.2.1.
entity vhdl_real_dynamic_subtype_assignment is
end entity;

architecture test of vhdl_real_dynamic_subtype_assignment is
  function f(hi : real; val : real) return real is
    subtype b is real range 0.0 to hi;
    variable v : b := 0.0;
  begin
    v := val;
    return v;
  end function;
begin
  process
    variable hi : real := 3.0;
    variable val : real := 2.5;
    variable r : real;
  begin
    r := f(hi, val);
    assert r = 2.5 report "wrong value " & real'image(r) severity failure;
    report "inside";
    val := val + 2.0;
    r := f(hi, val);
    report "after: " & real'image(r);
    wait;
  end process;
end architecture;

-- ==== vhdl_slice_index_outside_dynamic_slice_range ====
-- IEEE 1076-2008 8.4, 8.5, 10.6.2.1: the target v(0 to j)(i) indexes the
-- slice v(0 to j), whose index range is 0 to 1 when the assignment runs
-- (j = 1); the index value 2 lies in the index range of v but not in the
-- slice's, an error when the target is evaluated (at run time, after the
-- report "before"). Vivado xsim 2025.2.1 reports the same error.
entity vhdl_slice_index_outside_dynamic_slice_range is
end entity;

architecture test of vhdl_slice_index_outside_dynamic_slice_range is
begin
  process
    variable i : integer := 2;
    variable j : integer := 1;
    variable v : bit_vector(0 to 3) := "0000";
  begin
    report "before";
    v(0 to j)(i) := '1';
    report "after: " & to_string(v);
    wait;
  end process;
end architecture;

-- ==== vhdl_slice_index_outside_slice_range ====
-- IEEE 1076-2008 8.4, 8.5: the prefix of v(3 downto 0)(i) is the slice
-- v(3 downto 0), whose index range is 3 downto 0; the index value 5 lies in
-- the index range of v but not in the slice's, an error when the indexed
-- name is evaluated (at run time, after the report "before"; owner
-- decision 11-26). Vivado xsim 2025.2.1 reports the same index error ("index
-- value <5> is out of range [3:0]") at elaboration (VRFC 10-922), folding the
-- variable's value: a data-flow analysis beyond the LRM's static
-- expressions (9.4).
entity vhdl_slice_index_outside_slice_range is
end entity;

architecture test of vhdl_slice_index_outside_slice_range is
begin
  process
    variable i : integer := 5;
    variable v : bit_vector(7 downto 0) := x"20";
    variable b : bit;
  begin
    report "before";
    b := v(3 downto 0)(i);
    report "after: " & bit'image(b);
    wait;
  end process;
end architecture;

-- ==== vhdl_conversion_index_range_runtime_slice ====
-- IEEE 1076-2008 9.3.6, 5.3.2.2: the bounds of a converted slice known only
-- at run time belong to the index subtype of the target type; those of a
-- null slice need not.
entity vhdl_conversion_index_range_runtime_slice is
end entity;

architecture test of vhdl_conversion_index_range_runtime_slice is
  type integers is array (integer range <>) of integer;
  type naturals is array (natural range <>) of natural;
  function leftmost(v : naturals) return integer is
  begin
    return v'left;
  end function;
begin
  process
    variable v : integers(-2 to 3) := (others => 1);
    variable z : integer := 0;
  begin
    if leftmost(naturals(v(z to 2))) = 0 and leftmost(naturals(v(z - 1 to z - 2))) = -1 then
      report integer'image(leftmost(naturals(v(z - 1 to 2))));
    end if;
    wait;
  end process;
end architecture;

-- ==== vhdl_conversion_element_subtype_runtime ====
-- IEEE 1076-2008 9.3.6: each element of a converted array belongs to the
-- element subtype of the target type.
entity vhdl_conversion_element_subtype_runtime is
end entity;

architecture test of vhdl_conversion_element_subtype_runtime is
  type integers is array (natural range <>) of integer;
  type naturals is array (natural range <>) of natural;
begin
  process
    variable v : integers(0 to 2) := (1, -2, 3);
    procedure show(x : naturals) is
    begin
      report integer'image(x(1));
    end procedure;
  begin
    wait for 1 ns;
    show(naturals(v));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_null_slice_direction_in_concatenation ====
-- A slice of a call's result that runs against its prefix's direction is an
-- error, a null one too (IEEE 1076-2008 8.5), also as an operand of `&`
-- whose value has no elements.
entity bf_vhdl_null_slice_direction_in_concatenation is
end entity;

architecture sim of bf_vhdl_null_slice_direction_in_concatenation is
begin
  process
    function same(v : bit_vector) return bit_vector is
    begin
      return v;
    end function;
    variable v : bit_vector(5 downto 0) := "101011";
    variable r : bit_vector(0 to 0);
  begin
    r := same(v)(2 to 1) & '1';
    report "unexpected: no error";
    wait;
  end process;
end architecture;

-- ==== unsigned_package_zero_divisor ====
-- IEEE 1076-2008 16.8.5.1: "rem" of IEEE.NUMERIC_STD_UNSIGNED is
-- NUMERIC_STD's of the same elements, whose DIVMOD reports a zero divisor
-- (severity error) and then assigns QUOT(NUM'LENGTH), an index outside
-- QUOT's range (8.4): an error that stops the run (it used to give 'X's
-- without a report).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std_unsigned.all;

entity unsigned_package_zero_divisor is
end entity;

architecture t of unsigned_package_zero_divisor is
  signal d : std_logic_vector(3 downto 0) := "0011";
begin
  process
    variable a : std_logic_vector(3 downto 0) := "1001";
  begin
    report "first remainder " & to_string(a rem d);
    d <= "0000";
    wait for 1 ns;
    report "after the division: " & to_string(a rem d);
    wait;
  end process;
end architecture t;

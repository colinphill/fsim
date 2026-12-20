-- fsim-expect-run: top=bf_vhdl_view_index_outside std=2008
-- fsim-expect-text: index outside of the index range of a STRING
-- fsim-expect-run: top=bf_vhdl_wide_element_index_check_position std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_4.vhd:85:7: fatal[FSIM-RUN-CHECK]: VHDL
-- fsim-expect-run: top=e5_eval_guarded_executed_index std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=e5_eval_package_procedure_index std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=e5_eval_process_dynamic_index std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=e5_package_body_divide_by_zero_tb std=2008
-- fsim-expect-text: VHDL integer division by zero
-- fsim-expect-run: top=e5_package_body_slice_direction_tb std=2008
-- fsim-expect-text: VHDL slice bounds lie outside the index range of its prefix
-- fsim-expect-run: top=e5_package_instance_body_index std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=e5_package_local_instance_body_index std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=e5_protected_body_index_out_of_range_tb std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=m40_access_slice_element_bounds std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=m40_slice_element_prefix_bounds std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=m40_string_slice_bounds std=2008
-- fsim-expect-text: VHDL slice bounds lie outside the index range of its prefix
-- fsim-expect-run: top=m41_text_slice_direction std=2008
-- fsim-expect-text: VHDL slice direction differs from the direction of the index range of its prefix
-- fsim-expect-run: top=m44_numeric_zero_divisor_runtime_sized std=2008
-- fsim-expect-text: VHDL array index 4 is outside the index range 3 downto 0
-- fsim-expect-run: top=m44_numeric_zero_divisor_static std=2008
-- fsim-expect-text: VHDL array index 4 is outside the index range 3 downto 0
-- fsim-expect-run: top=m45_dynamic_index_static_prefix_range std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- fsim-expect-run: top=m45_numeric_natural_zero_divisor std=2008
-- fsim-expect-text: VHDL array index 4 is outside the index range 3 downto 0
-- fsim-expect-run: top=m45_run_check_division_by_zero std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_4.vhd:663:5: fatal[FSIM-RUN-CHECK]: VHDL integer division by zero; process 'm45_run_check_division_by_zero.p'
-- fsim-expect-run: top=m45_run_check_function_aggregate_length std=2008
-- fsim-expect-text: vhdl2008_runtime_errors_4.vhd:699:5: fatal[FSIM-RUN-CHECK]
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 run-time error designs, each run as its own case (run_runtime_error.cmake).

-- ==== bf_vhdl_view_index_outside ====
-- IEEE 1076-2008 8.4: the index of an indexed name shall belong to the
-- prefix's index range; an alias with a subtype indication has its own
-- (6.6.2). Index 7 of a view `string(6 downto 1)` of an actual whose own
-- range holds 7 (7 downto 2) is an error.
entity bf_vhdl_view_index_outside is
end entity;

architecture t of bf_vhdl_view_index_outside is
  function at(v : string; i : integer) return character is
    alias a : string(v'length downto 1) is v;
  begin
    return a(i);
  end;
begin
  process
    variable d : string(7 downto 2) := "abc;de";
    variable c : character;
  begin
    c := at(d, 7);
    report "index 7 was read: " & c;
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_wide_element_index_check_position ====
-- IEEE 1076-2008 8.4: a(n) with n = 97 outside the actual's index range
-- -3 to 96 is an error, reported at the statement that reads it: a
-- package function whose unconstrained array formal of more than 64
-- integer elements a program copy holds as a packed register read by
-- element (audit r25 F3: the copy's appended check reported at the
-- function's return).
package bf_vhdl_wide_element_index_check_position_p is
  type int_arr is array (integer range <>) of integer;
  function nth(a : int_arr; n : integer) return integer;
end package;
package body bf_vhdl_wide_element_index_check_position_p is
  function nth(a : int_arr; n : integer) return integer is
    variable r : integer := 0;
  begin
    for k in 1 to 2 loop
      r := r + a(n); -- the read
    end loop;
    return r;
  end;
end package body;
use work.bf_vhdl_wide_element_index_check_position_p.all;
entity bf_vhdl_wide_element_index_check_position is end;
architecture sim of bf_vhdl_wide_element_index_check_position is
begin
  process
    variable ia : int_arr(-3 to 96);
    variable x : integer;
  begin
    for i in ia'range loop ia(i) := i; end loop;
    x := nth(ia, -3); report "ok " & integer'image(x);
    x := nth(ia, 97);
    report "unreachable " & integer'image(x);
    wait;
  end process;
end;

-- ==== e5_eval_guarded_executed_index ====
-- IEEE 1076-2008 8.4, 10.8, 14.7.5.2: with N => 1 the index 3 of a(3) does
-- not belong to the index range 1 downto 0 of a. The indexed name is in an
-- if statement of the process, which elaboration does not evaluate: the
-- error occurs when the assignment is executed, at run time after the
-- report "before" (owner decision 11-26: only expressions elaboration
-- evaluates and statements before a process's first wait, if, case or
-- loop statement are checked before the run). Vivado xsim 2025.2.1
-- evaluates the condition N >= 1 and reports the index at elaboration
-- (VRFC 10-923), a data-flow analysis beyond the LRM.
entity e5_eval_guarded_executed_index_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_guarded_executed_index_child is
begin
  process
    variable a : bit_vector(N downto 0);
    variable x : bit;
  begin
    report "before";
    if N >= 1 then
      x := a(3);
    end if;
    report "after";
    wait;
  end process;
end architecture;

entity e5_eval_guarded_executed_index is
end entity;

architecture test of e5_eval_guarded_executed_index is
begin
  u : entity work.e5_eval_guarded_executed_index_child generic map (N => 1);
end architecture;

-- ==== e5_eval_package_procedure_index ====
-- IEEE 1076-2008 4.9, 8.4, 14.6: in the generic-mapped package (N => 1)
-- the procedure RUN indexes BIT_VECTOR(1 downto 0) with its parameter; the
-- call run(3) evaluates a(3), an error when the call executes, at run time
-- after the report "before". A subprogram body is not evaluated by
-- elaboration (14.4.2.2). Vivado xsim 2025.2.1 folds the call's actual
-- into the body and reports it at elaboration (VRFC 10-923), a data-flow
-- analysis beyond the LRM.
package e5_eval_package_procedure_index_g is
  generic (N : integer := 2);
  procedure run(i : integer);
end package;

package body e5_eval_package_procedure_index_g is
  procedure run(i : integer) is
    variable a : bit_vector(N downto 0);
    variable x : bit;
  begin
    report "before";
    x := a(i);
    report "after";
  end procedure;
end package body;

package e5_eval_package_procedure_index_i is
  new work.e5_eval_package_procedure_index_g generic map (N => 1);

entity e5_eval_package_procedure_index is
end entity;

architecture test of e5_eval_package_procedure_index is
begin
  process
  begin
    work.e5_eval_package_procedure_index_i.run(3);
    wait;
  end process;
end architecture;

-- ==== e5_eval_process_dynamic_index ====
-- IEEE 1076-2008 8.4: the index value 3 of a(i) does not belong to the
-- index range 1 downto 0 of a (N => 1), an error when the indexed name is
-- evaluated: at run time, after the report "before". The index is the
-- value of a variable, not a static expression; nothing is reported before
-- the run (owner decision 11-26). Vivado xsim 2025.2.1 folds the variable's
-- value and reports it at elaboration (VRFC 10-923), a data-flow analysis
-- beyond the LRM's static expressions (9.4).
entity e5_eval_process_dynamic_index_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_process_dynamic_index_child is
begin
  process
    variable a : bit_vector(N downto 0);
    variable x : bit;
    variable i : integer := 3;
  begin
    report "before";
    x := a(i);
    report "after";
    wait;
  end process;
end architecture;

entity e5_eval_process_dynamic_index is
end entity;

architecture test of e5_eval_process_dynamic_index is
begin
  u : entity work.e5_eval_process_dynamic_index_child generic map (N => 1);
end architecture;

-- ==== e5_package_body_divide_by_zero ====
-- IEEE 1076-2008 9.2.7, 5.2.3.1: 1 / 0 in the package body procedure is an
-- error of the evaluation of the division, when the procedure executes
-- (run, at run time). A subprogram body is not evaluated by elaboration
-- (14.4.2.2) and 9.4.1 makes no error of the analysis; owner decision
-- 11-26 (before: rejected at compile, FSIM-ELAB-VHOPER-002). Vivado xsim
-- 2025.2.1 folds the call and reports it at elaboration (VRFC 10-346), a
-- data-flow analysis beyond the LRM.
package e5_package_body_divide_by_zero is
  procedure run;
end package;

package body e5_package_body_divide_by_zero is
  procedure run is
    variable v : integer;
  begin
    v := 1 / 0;
  end procedure;
end package body;

entity e5_package_body_divide_by_zero_tb is
end entity;

architecture a of e5_package_body_divide_by_zero_tb is
begin
  process
  begin
    work.e5_package_body_divide_by_zero.run;
    wait;
  end process;
end architecture;

-- ==== e5_package_body_slice_direction ====
-- IEEE 1076-2008 8.5: it is an error if the direction of the discrete range
-- of a slice is not that of the prefix's index range; a(0 to 1) of
-- a : BIT_VECTOR(3 downto 0) is evaluated when the package body procedure
-- executes (run, at run time). A subprogram body is not evaluated by
-- elaboration (14.4.2.2) and 9.4.1 makes no error of the analysis; owner
-- decision 11-26 (before: rejected at compile, FSIM-ELAB-VHARRAYSEL-004).
-- Vivado xsim 2025.2.1 folds the call and reports it at elaboration
-- (VRFC 10-1378), a data-flow analysis beyond the LRM.
package e5_package_body_slice_direction is
  procedure run;
end package;

package body e5_package_body_slice_direction is
  procedure run is
    variable a : bit_vector(3 downto 0);
    variable b : bit_vector(1 downto 0);
  begin
    b := a(0 to 1);
  end procedure;
end package body;

entity e5_package_body_slice_direction_tb is
end entity;

architecture a of e5_package_body_slice_direction_tb is
begin
  process
  begin
    work.e5_package_body_slice_direction.run;
    wait;
  end process;
end architecture;

-- ==== e5_package_instance_body_index ====
-- IEEE 1076-2008 4.9, 14.2, 14.4.1, 8.4: the generic-mapped package of a
-- package instantiation is elaborated with its actuals; in the copy of the
-- package body, N is 1, so the variable is BIT_VECTOR(1 downto 0) and the
-- index 3 does not belong to its index range. The indexed name is in a
-- procedure body, which elaboration does not evaluate (14.4.2.2): the error
-- occurs when the procedure executes, at run time (owner decision 11-26;
-- before: FSIM-ELAB-VHARRAYSEL-003 at elaboration). Vivado xsim 2025.2.1
-- folds the call and reports it at elaboration (VRFC 10-923), a data-flow
-- analysis beyond the LRM.
package e5_package_instance_body_index_g is
  generic (N : integer := 2);
  procedure run;
end package;

package body e5_package_instance_body_index_g is
  procedure run is
    variable a : bit_vector(N downto 0);
    variable x : bit;
  begin
    x := a(3);
  end procedure;
end package body;

package e5_package_instance_body_index_i is
  new work.e5_package_instance_body_index_g generic map (N => 1);

entity e5_package_instance_body_index is
end entity;

architecture test of e5_package_instance_body_index is
begin
  process
  begin
    work.e5_package_instance_body_index_i.run;
    wait;
  end process;
end architecture;

-- ==== e5_package_local_instance_body_index ====
-- IEEE 1076-2008 4.9, 14.2, 14.4.1, 8.4: a package instantiation declared in
-- a package declaration (a local instance, 4.7) is elaborated with the
-- package that declares it; in the copy of the uninstantiated package's
-- body, N is 1, so the index 3 does not belong to the index range 1 downto 0
-- of the variable. The indexed name is in a procedure body, which
-- elaboration does not evaluate (14.4.2.2): the error occurs when the
-- procedure executes, at run time (owner decision 11-26; before:
-- FSIM-ELAB-VHARRAYSEL-003 at elaboration). Vivado xsim 2025.2.1 folds the
-- call and reports it at elaboration (VRFC 10-923), a data-flow analysis
-- beyond the LRM.
package e5_package_local_instance_body_index_g is
  generic (N : integer := 2);
  procedure run;
end package;

package body e5_package_local_instance_body_index_g is
  procedure run is
    variable a : bit_vector(N downto 0);
    variable x : bit;
  begin
    x := a(3);
  end procedure;
end package body;

package e5_package_local_instance_body_index_outer is
  package inner is new work.e5_package_local_instance_body_index_g
    generic map (N => 1);
end package;

use work.e5_package_local_instance_body_index_outer.all;

entity e5_package_local_instance_body_index is
end entity;

architecture test of e5_package_local_instance_body_index is
begin
  process
  begin
    inner.run;
    wait;
  end process;
end architecture;

-- ==== e5_protected_body_index_out_of_range ====
-- IEEE 1076-2008 8.4: an index value belongs to the index range; the index 7
-- of a : BIT_VECTOR(3 downto 0) in a method of a protected type body is an
-- error of the evaluation of the indexed name, when the method executes
-- (o.run, at run time). A subprogram body is not evaluated by elaboration
-- (14.4.2.2) and 9.4.1's "can be evaluated during analysis" makes no error
-- of the analysis; owner decision 11-26 (before: rejected at compile,
-- FSIM-ELAB-VHARRAYSEL-003). Vivado xsim 2025.2.1 folds the call and
-- reports it at elaboration (VRFC 10-923), a data-flow analysis beyond the
-- LRM.
package e5_protected_body_index_out_of_range is
  type pt is protected
    procedure run;
  end protected;
end package;

package body e5_protected_body_index_out_of_range is
  type pt is protected body

    procedure run is
      variable a : bit_vector(3 downto 0);
      variable x : bit;
    begin
      x := a(7);
    end procedure;
  end protected body;
end package body;

entity e5_protected_body_index_out_of_range_tb is
end entity;

architecture a of e5_protected_body_index_out_of_range_tb is
begin
  process
    variable o : work.e5_protected_body_index_out_of_range.pt;
  begin
    o.run;
    wait;
  end process;
end architecture;

-- ==== m40_access_slice_element_bounds ====
-- IEEE 1076-2008 8.5: it is an error if a bound of the discrete range of a
-- slice that is not null does not belong to the index range of its prefix.
-- u(j to j + 1)(0) with j = -1 names an index (0) of the slice, but the
-- slice's left bound -1 lies outside 0 to 3, the index range of the object
-- the access value designates (8.3): an error when the name is evaluated,
-- at run time, after the report "before".
entity m40_access_slice_element_bounds is
end entity;

architecture test of m40_access_slice_element_bounds is
    type int_array is array (natural range <>) of integer;
    type int_array_ptr is access int_array;
    signal start : integer := 0;
begin
    start <= -1 after 1 ns;
    process
        variable u : int_array_ptr := new int_array'(10, 20, 30, 40);
        variable j : integer;
    begin
        wait for 2 ns;
        j := start;
        report "before";
        report "value " & integer'image(u(j to j + 1)(0));
        report "after";
        wait;
    end process;
end architecture;

-- ==== m40_slice_element_prefix_bounds ====
-- IEEE 1076-2008 8.4, 8.5: v(j to 3)(i) with j = -1 and i = 2 names the
-- index 2 of the slice, which lies in -1 to 3, but the slice is not null
-- and its left bound -1 does not belong to 0 to 3, the index range of v:
-- an error when the name is evaluated, at run time, after the report
-- "before".
entity m40_slice_element_prefix_bounds is
end entity;

architecture test of m40_slice_element_prefix_bounds is
    type int_array is array (natural range <>) of integer;
    signal start : integer := 0;
begin
    start <= -1 after 1 ns;
    process
        variable v : int_array(0 to 3) := (5, 6, 7, 8);
        variable i : integer := 2;
        variable j : integer;
    begin
        wait for 2 ns;
        j := start;
        report "before";
        report "value " & integer'image(v(j to 3)(i));
        report "after";
        wait;
    end process;
end architecture;

-- ==== m40_string_slice_bounds ====
-- IEEE 1076-2008 8.5: it is an error if a bound of the discrete range of a
-- slice that is not null does not belong to the index range of its prefix.
-- s(j to j + 1) with j = 0 is not null, and its left bound 0 lies outside
-- 1 to 5, the index range of the STRING variable s: an error when the name
-- is evaluated, at run time, after the report "before".
entity m40_string_slice_bounds is
end entity;

architecture test of m40_string_slice_bounds is
    signal start : integer := 1;
begin
    start <= 0 after 1 ns;
    process
        variable s : string(1 to 5) := "hello";
        variable j : integer;
    begin
        wait for 2 ns;
        j := start;
        report "before";
        report "value " & s(j to j + 1);
        report "after";
        wait;
    end process;
end architecture;

-- ==== m41_text_slice_direction ====
-- IEEE 1076-2008 8.5: a slice that is not a null slice has the direction
-- of its prefix's index range. l.all is "abcdef" with the ascending range
-- 1 to 6; l(i downto 2) with i = 4 is not null and descending: an error
-- when the name is evaluated, at run time (after the process's first wait
-- statement, owner rule V69 B), after the report "before". Vivado xsim
-- 2025.2.1 reports the same error (VRFC 10-1378) before the run.
use std.textio.all;

entity m41_text_slice_direction is
end entity;

architecture test of m41_text_slice_direction is
begin
    process
        variable l : line;
        variable i : integer := 4;
        variable s : string(1 to 3);
    begin
        wait for 1 ns;
        l := new string'("abcdef");
        s := l(2 to i);
        assert s = "bcd" report "ascending slice" severity failure;
        report "before";
        s := l(i downto 2);
        report "after " & s;
        wait;
    end process;
end architecture;

-- ==== m44_numeric_zero_divisor_runtime_sized ====
-- IEEE 1076-2008 16.8.5 and G.2: "/" of IEEE.NUMERIC_STD by a zero UNSIGNED
-- divisor no longer than the dividend, both sized by the length of a
-- STRING argument (14.4.2.5). The body's DIVMOD reports "DIV, MOD, or REM
-- by zero" (severity error) and then assigns QUOT(NUM'LENGTH), an index
-- outside QUOT's range (8.4): an error that stops the run. Vivado xsim
-- 2025.2.1 evaluates the call at elaboration and stops with the same index
-- failure (index 4 is out of array constraint 3 downto 0, numeric_std
-- body line 178).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m44_numeric_zero_divisor_runtime_sized is
end entity m44_numeric_zero_divisor_runtime_sized;

architecture t of m44_numeric_zero_divisor_runtime_sized is
begin
  process
    procedure divide(s : string) is
      variable a : unsigned(s'length - 1 downto 0) := to_unsigned(9, s'length);
      variable z : unsigned(s'length - 1 downto 0) := (others => '0');
      variable q : unsigned(s'length - 1 downto 0);
    begin
      q := a / z;
      report "after the division: " & to_string(q);
    end procedure;
  begin
    report "before";
    divide("abcd");
    wait;
  end process;
end architecture t;

-- ==== m44_numeric_zero_divisor_static ====
-- IEEE 1076-2008 16.8.5 and G.2: "rem" of IEEE.NUMERIC_STD of static
-- UNSIGNED operands by a zero divisor known only when the statement runs.
-- The body's DIVMOD reports "DIV, MOD, or REM by zero" (severity error) and
-- then assigns QUOT(NUM'LENGTH), an index outside QUOT's range (8.4): an
-- error that stops the run (the static result used to be all 'X' with no
-- report). Vivado xsim 2025.2.1 also stops at that division (its kernel
-- ends the run with a fatal error).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m44_numeric_zero_divisor_static is
end entity m44_numeric_zero_divisor_static;

architecture t of m44_numeric_zero_divisor_static is
  signal d : unsigned(3 downto 0) := "0011";
begin
  process
    variable a : unsigned(3 downto 0) := "1001";
    variable r : unsigned(3 downto 0);
  begin
    r := a rem d;
    report "first remainder " & to_string(r);
    d <= "0000";
    wait for 1 ns;
    r := a rem d;
    report "after the division: " & to_string(r);
    wait;
  end process;
end architecture t;

-- ==== m45_dynamic_index_static_prefix_range ====
-- IEEE 1076-2008 8.4, 8.5: the index value 5 of s(3 downto 0)(i) does not
-- belong to the index range 3 downto 0 of the slice, an error when the
-- target is evaluated at run time, although 5 belongs to the range of s.
-- The statement drives s(3 downto 0) only (14.7.2), so the other process
-- may drive s(7 downto 4). Vivado xsim 2025.2.1 reports "Index 5 out of
-- bound 3 downto 0" when s has no other driver; with the driver of
-- s(7 downto 4) it skips the check and reaches the next statement, a
-- deviation from 8.4 that fsim does not follow.
entity m45_dynamic_index_static_prefix_range is
end entity m45_dynamic_index_static_prefix_range;

architecture t of m45_dynamic_index_static_prefix_range is
  signal s : bit_vector(7 downto 0);
  signal i : integer := 5;
begin
  low : process
  begin
    report "before";
    s(3 downto 0)(i) <= '1';
    report "not reached" severity failure;
    wait;
  end process;
  high : process begin s(7 downto 4) <= "1010"; wait; end process;
end architecture t;

-- ==== m45_numeric_natural_zero_divisor ====
-- IEEE 1076-2008 16.8.5 and G.2: "/"(UNSIGNED, NATURAL) of IEEE.NUMERIC_STD
-- converts the NATURAL divisor with TO_UNSIGNED and divides in DIVMOD,
-- which reports "DIV, MOD, or REM by zero" (severity error) and then
-- assigns QUOT(NUM'LENGTH), an index outside QUOT's range (8.4): an error
-- that stops the run. The divisor is a signal of a subtype narrower than
-- NATURAL, zero only when the statement runs (F-K-V164: not reproduced on
-- m45 main; this pins the NATURAL-divisor path). Vivado xsim 2025.2.1
-- reports the zero divisor and stops.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m45_numeric_natural_zero_divisor is
end entity m45_numeric_natural_zero_divisor;

architecture t of m45_numeric_natural_zero_divisor is
  subtype small is natural range 0 to 7;
  signal d : small := 3;
begin
  d <= 0 after 1 ns;
  process
    variable u : unsigned(3 downto 0) := "1001";
    variable r : unsigned(3 downto 0);
  begin
    r := u / d;
    report "first quotient " & to_string(r);
    wait for 2 ns;
    r := u / d;
    report "after the division: " & to_string(r);
    wait;
  end process;
end architecture t;

-- ==== m45_run_check_division_by_zero ====
-- IEEE 1076-2008 9.2.7: division of an integer by zero is an error.
-- F-K-V174: one FSIM-RUN-CHECK diagnostic (it was FSIM-RUN-0001). The
-- divisor comes from a signal, so no tool folds it. Vivado xsim 2025.2.1
-- (xelab --rangecheck): reaches PASS without a
-- report (with a static divisor it reports "attempt to divide by 0" at
-- elaboration), a deviation from 9.2.7 that fsim does not follow.
entity m45_run_check_division_by_zero is
end entity;
architecture a of m45_run_check_division_by_zero is
  signal zero : integer := 1;
begin
  zero <= 0 after 1 ns;
  p : process
    variable n : integer := 7;
    variable r : integer;
  begin
    wait for 2 ns;
    r := n / zero;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== m45_run_check_function_aggregate_length ====
-- IEEE 1076-2008 10.6.2.1: f returns an aggregate whose one choice is a range (9.3.3.3) of x + 1 elements: 5 elements, and the
-- target v has 4, an error when the assignment executes. FSIM-RUN-CHECK
-- names the assignment that makes the call, not `return` (F-K-V178).
-- The length comes from a signal, so no tool folds it. Vivado xsim
-- 2025.2.1 (xelab --rangecheck): "Array sizes do not match, left array
-- has 4 elements, right array has 5 elements".
entity m45_run_check_function_aggregate_length is
end entity;
architecture a of m45_run_check_function_aggregate_length is
  type word is array (natural range <>) of bit;
  type bits is array (natural range <>) of bit;
  signal four : integer := 0;
  function g(x : integer) return word is
    variable c : word(1 to x + 1);
  begin
    return c;
  end function;
  function f(x : integer) return word is
    variable b : word(1 to x + 1);
    variable u : bits(1 to x + 1);
  begin
    return (1 to x + 1 => '1');
  end function;
begin
  four <= 4 after 1 ns;
  p : process
    variable v : word(3 downto 0);
  begin
    wait for 2 ns;
    v := f(four);
    report "PASS";
    wait;
  end process;
end architecture;

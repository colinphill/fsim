-- fsim-expect: FSIM-ELAB-BIND-020 top=bf_r5_equal_instances_second_port_width std=2008 only
-- fsim-expect-text: vhdl2008_elaboration_errors.vhd:69:15: error[FSIM-ELAB-BIND-020]: width mismatch on 'bf_r5_equal_instances_second_port_width.u1.d'
-- fsim-expect: FSIM-ELAB-BIND-031 top=bf_record_element_port_length_mismatch std=2008
-- fsim-expect: FSIM-ELAB-VHRESOLVE-005 top=bf_vhdl_guarded_signal_unresolved std=2008
-- fsim-expect-text: guarded signal 's' must be of a resolved subtype
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=bf_vhdl_matrix_actual_shape std=2008
-- fsim-expect-text: does not have the formal's length
-- fsim-expect: FSIM-ELAB-VHLEGAL-010 top=bf_vhdl_pure_function_alias std=2008
-- fsim-expect-text: references variable 'total' declared outside it
-- fsim-expect: FSIM-ELAB-VHLEGAL-011 top=bf_vhdl_pure_function_impure_call std=2008
-- fsim-expect-text: pure VHDL function 'constant_like' calls impure function 'counted'
-- fsim-expect: FSIM-ELAB-VHLEGAL-010 top=bf_vhdl_pure_function_initial std=2008
-- fsim-expect-text: references variable 'total' declared outside it
-- fsim-expect: FSIM-ELAB-VHLEGAL-010 top=bf_vhdl_pure_function_nested_procedure std=2008
-- fsim-expect-text: references variable 'total' declared outside it
-- fsim-expect: FSIM-ELAB-VHLEGAL-010 top=bf_vhdl_pure_function_outer_variable std=2008
-- fsim-expect-text: references variable 'total' declared outside it
-- fsim-expect: FSIM-ELAB-VHLEGAL-010 top=bf_vhdl_pure_function_parent_formal std=2008
-- fsim-expect-text: references variable 'sum' declared outside it
-- fsim-expect: FSIM-ELAB-VHOPER-002 top=e5_eval_constant_division std=2008
-- fsim-expect-text: a VHDL division by the static value zero
-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=e5_eval_declaration_index std=2008
-- fsim-expect-text: VHDL array index is outside its selected source dimension
-- fsim-expect: FSIM-ELAB-VHOPER-002 top=e5_eval_process_constant_division std=2008
-- fsim-expect-text: a VHDL division by the static value zero
-- fsim-expect: FSIM-ELAB-VHOPER-002 top=e5_eval_process_statement_division std=2008
-- fsim-expect-text: a VHDL division by the static value zero
-- fsim-expect: FSIM-ELAB-VHOPER-002 top=e5_eval_unread_constant_division std=2008
-- fsim-expect-text: a VHDL division by the static value zero
-- fsim-expect: FSIM-ELAB-VHRANGE-003 top=e5_package_instance_constant_range std=2008
-- fsim-expect-text: the initial value of VHDL object 'k' is outside its subtype's range
-- fsim-expect: FSIM-ELAB-VHOPER-002 top=e5_package_instance_division std=2008
-- fsim-expect-text: a VHDL division by the static value zero
-- fsim-expect: FSIM-ELAB-VHPKG-008 top=k3_interface_package_generic_map_mismatch std=2008
-- fsim-expect-text: package instance actual 'p5' does not conform to the interface package generic map for 'api'
-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=m45_generate_guarded_target_index_outside std=2008 only
-- fsim-expect-text: outside its selected source dimension
-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=m45_generate_target_index_outside std=2008 only
-- fsim-expect-text: outside its selected source dimension
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 elaboration error designs, each its own case (run_elaboration_error.cmake).

-- ==== bf_r5_equal_instances_second_port_width ====
-- Two instances of one entity with equal generic actuals written in
-- different associations share their specialization's resolutions (gate BF
-- R5 S1); only the second port map is erroneous (IEEE 1076-2008 6.5.6.3,
-- 14.3.5: a port and its actual have matching elements), and the error
-- names that instance and its own association, never the first's.
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity bf_r5_equal_instances_second_port_width_leaf is
  generic (W : positive := 8);
  port (d : in unsigned(W-1 downto 0); q : out unsigned(W-1 downto 0));
end entity;
architecture rtl of bf_r5_equal_instances_second_port_width_leaf is
begin
  q <= d;
end architecture;
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity bf_r5_equal_instances_second_port_width is end entity;
architecture tb of bf_r5_equal_instances_second_port_width is
  signal d0, q0, q1 : unsigned(7 downto 0);
  signal d1 : unsigned(3 downto 0);
begin
  u0 : entity work.bf_r5_equal_instances_second_port_width_leaf
    generic map (W => 8)
    port map (d => d0, q => q0);
  u1 : entity work.bf_r5_equal_instances_second_port_width_leaf
    generic map (W => 8)
    port map (d => d1, q => q1);
end architecture;

-- ==== bf_record_element_port_length_mismatch ====
-- IEEE 1076-2019 6.5.7.1, 14.3.5: an actual's length must match its
-- formal's. The actual is an element of a record signal whose constraint
-- uses the parent's generic (8 bits); the formal is one bit wider
-- (nvc 1.23.1: "actual length 8 does not match formal length 9").
library ieee;
use ieee.std_logic_1164.all;

package bf_record_element_port_length_mismatch_pkg is
  type t_bus is record
    addr : std_logic_vector;
  end record;
end package;

library ieee;
use ieee.std_logic_1164.all;

entity bf_record_element_port_length_mismatch_dut is
  generic (W : integer := 32);
  port (addr : in std_logic_vector(W - 1 downto 0));
end entity;

architecture rtl of bf_record_element_port_length_mismatch_dut is
begin
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_record_element_port_length_mismatch_pkg.all;

entity bf_record_element_port_length_mismatch is
  generic (GC_W : integer := 8);
end entity;

architecture test of bf_record_element_port_length_mismatch is
  signal bus_if : t_bus(addr(GC_W - 1 downto 0));
begin
  i_dut : entity work.bf_record_element_port_length_mismatch_dut
    generic map (W => GC_W + 1)
    port map (addr => bus_if.addr);
end architecture;

-- ==== bf_vhdl_guarded_signal_unresolved ====
-- IEEE 1076-2008 6.4.2.3: a guarded signal of a scalar type is a resolved signal.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_guarded_signal_unresolved is
end entity;

architecture sim of bf_vhdl_guarded_signal_unresolved is
  signal enable : boolean;
  signal s : std_ulogic bus;
begin
  drivers : block (enable) is
  begin
    s <= guarded '1';
  end block;
end architecture;

-- ==== bf_vhdl_matrix_actual_shape ====
-- An actual has the length of the formal in each dimension, not only as many
-- elements (IEEE 1076-2008 4.2.2.1, 9.3.6).
entity bf_vhdl_matrix_actual_shape is
end entity;

architecture test of bf_vhdl_matrix_actual_shape is
  type grid is array (natural range <>, natural range <>) of integer;
  subtype two_by_three is grid(0 to 1, 0 to 2);
  subtype three_by_two is grid(0 to 2, 0 to 1);
  procedure read (value : two_by_three) is
  begin
    report integer'image(value(1, 2));
  end procedure;
begin
  process
    variable source : three_by_two := ((1, 2), (3, 4), (5, 6));
    variable target : two_by_three;
    variable run : boolean := true;
  begin
    if run then
      read(source);
    end if;
    report integer'image(target(1, 2));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_pure_function_alias ====
-- IEEE 1076-2008 4.3: an alias of a variable declared outside the function is a reference to that variable.
entity bf_vhdl_pure_function_alias is
end entity;

architecture sim of bf_vhdl_pure_function_alias is
begin
  process
    variable total : integer := 5;
    alias other : integer is total;
    function f(x : integer) return integer is
    begin
      return x + other;
    end function;
  begin
    report integer'image(f(1));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_pure_function_impure_call ====
-- A pure function is not the parent of an impure function (IEEE 1076-2008 4.3).
entity bf_vhdl_pure_function_impure_call is
end entity;

architecture test of bf_vhdl_pure_function_impure_call is
begin
  process
    variable calls : integer := 0;
    impure function counted return integer is
    begin
      calls := calls + 1;
      return calls;
    end function;
    function constant_like return integer is
      constant first : integer := counted;
    begin
      return first;
    end function;
  begin
    report integer'image(constant_like);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_pure_function_initial ====
-- IEEE 1076-2008 4.3: the initial value of a local declaration is part of the function.
entity bf_vhdl_pure_function_initial is
end entity;

architecture sim of bf_vhdl_pure_function_initial is
begin
  process
    variable total : integer := 5;
    function f(x : integer) return integer is
      variable t : integer := total;
    begin
      return x + t;
    end function;
  begin
    report integer'image(f(1));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_pure_function_nested_procedure ====
-- IEEE 1076-2008 4.3: a pure function is the parent of a procedure it declares and calls.
entity bf_vhdl_pure_function_nested_procedure is
end entity;

architecture sim of bf_vhdl_pure_function_nested_procedure is
begin
  process
    variable total : integer := 5;
    function f(x : integer) return integer is
      procedure set is
      begin
        total := 3;
      end procedure;
    begin
      set;
      return x;
    end function;
  begin
    report integer'image(f(1));
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_pure_function_outer_variable ====
-- IEEE 1076-2008 4.3: a pure function references no variable of the process that declares it.
entity bf_vhdl_pure_function_outer_variable is
end entity;

architecture sim of bf_vhdl_pure_function_outer_variable is
begin
  process
    variable total : bit_vector(3 downto 0);
    function first return bit is
      variable own : bit;
    begin
      own := total(0);
      return own;
    end function;
  begin
    report bit'image(first);
    wait;
  end process;
end architecture;

-- ==== bf_vhdl_pure_function_parent_formal ====
-- IEEE 1076-2008 4.3: a pure function references no variable formal of the procedure that declares it.
entity bf_vhdl_pure_function_parent_formal is
end entity;

architecture sim of bf_vhdl_pure_function_parent_formal is
  procedure add(variable sum : inout integer; n : in integer) is
    function next_sum return integer is
    begin
      return sum + n;
    end function;
  begin
    sum := next_sum;
  end procedure;
begin
  process
    variable s : integer := 1;
  begin
    add(s, 2);
    report integer'image(s);
    wait;
  end process;
end architecture;

-- ==== e5_eval_constant_division ====
-- IEEE 1076-2008 14.4.1, 14.4.2.5 b), 9.2.7, 5.2.3.1: the elaboration of
-- the constant declaration of the architecture evaluates 10 / N; with
-- N => 0 the division cannot deliver a result, an error. The architecture
-- is legal when analyzed (N is not known); the error is reported when the
-- design is elaborated. Before, fsim failed only when the process read K
-- (FSIM-RUN-0001). Vivado xsim 2025.2.1: xelab reports the division by zero.
entity e5_eval_constant_division_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_constant_division_child is
  constant k : integer := 10 / N;
begin
  process
  begin
    report integer'image(k);
    wait;
  end process;
end architecture;

entity e5_eval_constant_division is
end entity;

architecture test of e5_eval_constant_division is
begin
  u : entity work.e5_eval_constant_division_child generic map (N => 0);
end architecture;

-- ==== e5_eval_declaration_index ====
-- IEEE 1076-2008 14.4.1, 14.4.2.5 b), 8.4: the elaboration of the constant
-- declaration of the architecture evaluates its initial value; with N => 1
-- the index 3 does not belong to the index range 1 downto 0 of a, which is
-- an error. The architecture is legal when analyzed (N is not known). The
-- error is reported when the design is elaborated, before the process runs.
-- Vivado xsim 2025.2.1: xvhdl accepts it, xelab reports VRFC 10-923.
entity e5_eval_declaration_index_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_declaration_index_child is
  constant a : bit_vector(N downto 0) := (others => '0');
  constant k : bit := a(3);
begin
  process
  begin
    report "ran";
    wait;
  end process;
end architecture;

entity e5_eval_declaration_index is
end entity;

architecture test of e5_eval_declaration_index is
begin
  u : entity work.e5_eval_declaration_index_child generic map (N => 1);
end architecture;

-- ==== e5_eval_process_constant_division ====
-- IEEE 1076-2008 14.5.5 a), 14.4.2.5 b), 9.2.7, 5.2.3.1: a process
-- declarative part is elaborated with the process statement, before
-- simulation starts (14.7.5.2); with N => 0 the initial value 10 / N of the
-- process constant K is an error of the elaboration. Before, fsim ran the
-- other process first and failed at run time (FSIM-RUN-0001). Vivado xsim
-- 2025.2.1: xelab reports the division by zero.
entity e5_eval_process_constant_division_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_process_constant_division_child is
begin
  process
    constant k : integer := 10 / N;
  begin
    report integer'image(k);
    wait;
  end process;
end architecture;

entity e5_eval_process_constant_division is
end entity;

architecture test of e5_eval_process_constant_division is
begin
  process
  begin
    report "other";
    wait;
  end process;
  u : entity work.e5_eval_process_constant_division_child generic map (N => 0);
end architecture;

-- ==== e5_eval_process_statement_division ====
-- IEEE 1076-2008 14.7.5.2, 9.2.7, 5.2.3.1: at the initialization of the
-- simulation every process runs until it suspends, so the first statement
-- of the process statement part, before any wait, if, case or loop
-- statement, is certainly evaluated; with N => 0 the division 10 / N in it
-- is an error, reported when the design is elaborated. Before, fsim failed
-- at run time (FSIM-RUN-0001). Vivado xsim 2025.2.1: xelab reports the
-- division by zero.
entity e5_eval_process_statement_division_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_process_statement_division_child is
begin
  process
    variable k : integer;
  begin
    k := 10 / N;
    report "ran";
    wait;
  end process;
end architecture;

entity e5_eval_process_statement_division is
end entity;

architecture test of e5_eval_process_statement_division is
begin
  u : entity work.e5_eval_process_statement_division_child generic map (N => 0);
end architecture;

-- ==== e5_eval_unread_constant_division ====
-- IEEE 1076-2008 14.4.1, 14.4.2.5 b), 9.2.7, 5.2.3.1: the elaboration of
-- the constant declaration evaluates its initial value whether or not the
-- constant is read; with N => 0, 10 / N is an error of the elaboration.
-- Before, fsim never evaluated the unread constant and ran the design to
-- completion. Vivado xsim 2025.2.1: xelab reports the division by zero.
entity e5_eval_unread_constant_division_child is
  generic (N : integer := 2);
end entity;

architecture test of e5_eval_unread_constant_division_child is
  constant k : integer := 10 / N;
begin
  process
  begin
    report "ran";
    wait;
  end process;
end architecture;

entity e5_eval_unread_constant_division is
end entity;

architecture test of e5_eval_unread_constant_division is
begin
  u : entity work.e5_eval_unread_constant_division_child generic map (N => 0);
end architecture;

-- ==== e5_package_instance_constant_range ====
-- IEEE 1076-2008 4.9, 14.4.2.5, 5.2.1: the constant K of the generic-mapped
-- package is elaborated with N => 1; its value N - 2 = -1 does not belong to
-- NATURAL. The uninstantiated package is legal (N is not known when it is
-- analyzed); the error is reported when the design is elaborated, as for the
-- same constant in an architecture whose entity has the generic N. The
-- architecture names K through a use clause (the expanded name
-- work.<instance>.k alone does not make fsim load the instance; see the
-- E5 W3 report).
-- Vivado xsim 2025.2.1: xvhdl accepts it, xelab reports VRFC 10-1537
-- (value -1 is out of target constraint range 0 to 2147483647).
package e5_package_instance_constant_range_g is
  generic (N : integer := 2);
  constant k : natural := N - 2;
end package;

package e5_package_instance_constant_range_i is
  new work.e5_package_instance_constant_range_g generic map (N => 1);

use work.e5_package_instance_constant_range_i.all;

entity e5_package_instance_constant_range is
end entity;

architecture test of e5_package_instance_constant_range is
begin
  process
  begin
    report integer'image(k);
    wait;
  end process;
end architecture;

-- ==== e5_package_instance_division ====
-- IEEE 1076-2008 4.9, 14.4.2.5, 9.2.7: the constant K of the generic-mapped
-- package is elaborated with N => 0, the actual written in the generic map;
-- the division 10 / 0 is an error. The uninstantiated package is legal (N
-- is not known when it is analyzed); the error is reported when the design
-- is elaborated.
-- Vivado xsim 2025.2.1: xvhdl accepts it, xelab reports VRFC 10-346
-- (attempt to divide by 0).
package e5_package_instance_division_g is
  generic (N : integer := 2);
  constant k : integer := 10 / N;
end package;

package e5_package_instance_division_i is
  new work.e5_package_instance_division_g generic map (N => 0);

entity e5_package_instance_division is
end entity;

architecture test of e5_package_instance_division is
begin
  process
  begin
    report integer'image(work.e5_package_instance_division_i.k);
    wait;
  end process;
end architecture;

-- ==== k3_interface_package_generic_map_mismatch ====
-- IEEE 1076-2008 6.5.5, 6.5.7.2: an interface package declared with a
-- generic map that associates actuals (`generic map (bias => 3)`) accepts
-- only an instance whose generics have those actuals. p3 and p5 are
-- instances of the one template; p5 (bias 5) does not conform and is an
-- error, while p3 (bias 3) passed to another instance of the same entity
-- is accepted (the compliance fixture k3_interface_package_generic_map).
package k3_ipgmm_math is
  generic (bias : integer := 1);
  constant offset : integer := bias;
end package;

entity k3_ipgmm_leaf is
  generic (package api is new work.k3_ipgmm_math generic map (bias => 3));
  port (o : out integer);
end entity;

architecture rtl of k3_ipgmm_leaf is
begin
  o <= api.offset;
end architecture;

entity k3_interface_package_generic_map_mismatch is
end entity;

architecture rtl of k3_interface_package_generic_map_mismatch is
  package p3 is new work.k3_ipgmm_math generic map (bias => 3);
  package p5 is new work.k3_ipgmm_math generic map (bias => 5);
  signal r3, r5 : integer := 0;
begin
  u3: entity work.k3_ipgmm_leaf generic map (api => p3) port map (o => r3);
  u5: entity work.k3_ipgmm_leaf generic map (api => p5) port map (o => r5);
end architecture;

-- ==== m45_generate_guarded_target_index_outside ====
-- IEEE 1076-2019 14.5.5, 14.7.2, 8.4: the driver of a signal assignment
-- is created at elaboration from the longest static prefix of its target,
-- whether or not the statement ever executes; s(4) of the last generate
-- iteration selects outside 3 downto 0 (F-K-V175). Verified on Vivado
-- xsim 2025.2.1: xelab rejects it.
entity m45_generate_guarded_target_index_outside is
end entity;

architecture a of m45_generate_guarded_target_index_outside is
  signal s : bit_vector(3 downto 0);
begin
  g : for i in 0 to 4 generate
    process
    begin
      if i < 4 then
        s(i) <= '1';
      end if;
      wait;
    end process;
  end generate;
end architecture;

-- ==== m45_generate_target_index_outside ====
-- IEEE 1076-2019 14.5.5, 14.7.2, 8.4: elaboration evaluates the longest
-- static prefix of each signal assignment target to create the drivers;
-- in the last generate iteration s(4) selects outside 3 downto 0. It used
-- to fall back to a write of the whole signal and report multiple sources
-- (F-K-V175). Verified on Vivado xsim 2025.2.1: xvhdl rejects it.
entity m45_generate_target_index_outside is
end entity;

architecture a of m45_generate_target_index_outside is
  signal s : bit_vector(3 downto 0);
begin
  g : for i in 0 to 4 generate
    s(i) <= '1';
  end generate;
end architecture;

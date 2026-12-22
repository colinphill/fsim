-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=m45_generate_target_matrix_index_outside std=2008 only
-- fsim-expect-text: outside its selected source dimension
-- fsim-expect: FSIM-ELAB-VHARRAYSEL-003 top=m45_generate_target_slice_outside std=2008 only
-- fsim-expect-text: outside its selected source dimension
-- fsim-expect: FSIM-ELAB-GENERIC-008 top=m45_generic_concatenation_actual_length std=2008 only
-- fsim-expect-text: does not have the length of the formal's constrained array subtype
-- fsim-expect: FSIM-ELAB-GENERIC-008 top=generic_null_actual_ascending_formal std=2008 only
-- fsim-expect-text: does not have the length of the formal's constrained array subtype
-- fsim-expect: FSIM-ELAB-GENERIC-008 top=generic_null_actual_descending_formal std=2008 only
-- fsim-expect-text: does not have the length of the formal's constrained array subtype
-- fsim-expect: FSIM-ELAB-GENERIC-008 top=m45_generic_qualified_actual_length std=2008 only
-- fsim-expect-text: does not have the length of the formal's constrained array subtype
-- fsim-expect: FSIM-ELAB-GENERIC-008 top=m45_generic_string_actual_length std=2008 only
-- fsim-expect-text: does not have the length of the formal's constrained array subtype
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=m45_port_aggregate_actual_length std=2008 only
-- fsim-expect-text: does not have the formal's length
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=m45_port_concatenation_actual_length std=2008 only
-- fsim-expect-text: does not have the formal's length
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=m45_port_constant_actual_length std=2008 only
-- fsim-expect-text: does not have the formal's length
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=m45_port_expression_actual_length std=2008 only
-- fsim-expect-text: does not have the formal's length
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=m45_port_named_aggregate_actual_length std=2008 only
-- fsim-expect-text: does not have the formal's length
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=m45_port_qualified_actual_length std=2008 only
-- fsim-expect-text: does not have the formal's length
-- fsim-expect: FSIM-ELAB-VHACCESS-023 top=vhdl_access_designated_qualified_allocator std=2008
-- fsim-expect-text: does not satisfy the fixed access-subtype bounds
-- fsim-expect: FSIM-ELAB-VHACCESS-023 top=vhdl_access_qualified_allocator_bounds_20261126 std=2008
-- fsim-expect-text: does not satisfy the fixed access-subtype bounds
-- fsim-expect: FSIM-ELAB-VHACCESS-023 top=vhdl_access_qualified_allocator_length_20261126 std=2008
-- fsim-expect-text: does not have the length of its type mark's subtype
-- fsim-expect: FSIM-ELAB-VHACCESS-023 top=vhdl_access_qualified_allocator_type_mark_20261126 std=2008
-- fsim-expect-text: explicit VHDL allocator bounds do not match the designated subtype
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_logic_variable std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_logical_operator std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_object_variable std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_operator_result std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- fsim-expect: FSIM-ELAB-VHARRAY-006 top=vhdl_array_length_signal_assignment std=2008
-- fsim-expect-text: VHDL array assignment requires compatible nominal type and bounds
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 elaboration error designs, each its own case (run_elaboration_error.cmake).

-- ==== m45_generate_target_matrix_index_outside ====
-- IEEE 1076-2019 14.5.5, 14.7.2, 8.4: an index of a multidimensional
-- target known at elaboration and outside its dimension (m(2, 0), the
-- first dimension 0 to 1) is an error of the evaluation of the longest
-- static prefix, not a write of the whole signal (F-K-V175, two-dimensional
-- form). Verified on Vivado xsim 2025.2.1: xvhdl rejects it (index 2 out of
-- range 0 to 1).
entity m45_generate_target_matrix_index_outside is
end entity;

architecture a of m45_generate_target_matrix_index_outside is
  type grid is array (0 to 1, 0 to 1) of bit;
  signal m : grid;
begin
  g : for i in 0 to 2 generate
    m(i, 0) <= '1';
  end generate;
end architecture;

-- ==== m45_generate_target_slice_outside ====
-- IEEE 1076-2019 14.5.5, 14.7.2, 8.5: elaboration evaluates the longest
-- static prefix of each signal assignment target; in the last generate
-- iteration the non-null slice s(5 downto 4) has its bounds outside 3 downto 0
-- (the other iterations' slices are disjoint).
-- It used to fall back to a write of the whole signal and report multiple
-- sources (F-K-V175, slice form). Verified on Vivado xsim 2025.2.1: xvhdl
-- rejects it (left bound 5 of slice out of range).
entity m45_generate_target_slice_outside is
end entity;

architecture a of m45_generate_target_slice_outside is
  signal s : bit_vector(3 downto 0);
begin
  g : for i in 0 to 2 generate
    s(2 * i + 1 downto 2 * i) <= "11";
  end generate;
end architecture;

-- ==== m45_generic_concatenation_actual_length ====
-- IEEE 1076-2019 9.2.5, 14.3.3.2: a concatenation has the sum of its operands' lengths; three elements do not belong to the 4-element generic subtype.
-- It used to be accepted with the value read as an integer and padded
-- (F-K-V172). Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_generic_concatenation_actual_length_sub is
  generic (g : bit_vector(3 downto 0) := "0000");
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_generic_concatenation_actual_length_sub is
begin
end architecture;

entity m45_generic_concatenation_actual_length is
end entity;

architecture a of m45_generic_concatenation_actual_length is
begin
  u : entity work.m45_generic_concatenation_actual_length_sub generic map (g => "10" & "1") port map (p => "0000");
end architecture;

-- ==== m45_generic_qualified_actual_length ====
-- IEEE 1076-2019 9.3.5, 14.3.3.2: a qualified expression has its operand's length; three elements do not belong to the 4-element generic subtype.
-- It used to be accepted with the value read as an integer and padded
-- (F-K-V172). Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_generic_qualified_actual_length_sub is
  generic (g : bit_vector(3 downto 0) := "0000");
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_generic_qualified_actual_length_sub is
begin
end architecture;

entity m45_generic_qualified_actual_length is
end entity;

architecture a of m45_generic_qualified_actual_length is
begin
  u : entity work.m45_generic_qualified_actual_length_sub generic map (g => bit_vector'("101")) port map (p => "0000");
end architecture;

-- ==== m45_generic_string_actual_length ====
-- IEEE 1076-2019 14.3.3.2, 6.5.6.2: a generic actual is converted to the
-- formal's subtype; the 3-element string literal does not belong to the
-- 4-element generic subtype. It used to be accepted silently (F-K-V172).
-- Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_generic_string_actual_length_sub is
  generic (g : bit_vector(3 downto 0));
end entity;

architecture a of m45_generic_string_actual_length_sub is
begin
end architecture;

entity m45_generic_string_actual_length is
end entity;

architecture a of m45_generic_string_actual_length is
begin
  u : entity work.m45_generic_string_actual_length_sub generic map (g => "101");
end architecture;

-- ==== m45_port_aggregate_actual_length ====
-- IEEE 1076-2019 9.3.3.3, 6.5.6.3: a positional aggregate without others has
-- as many elements as associations; five do not belong to the 4-element port
-- subtype (F-K-V172). Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_port_aggregate_actual_length_sub is
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_port_aggregate_actual_length_sub is
begin
end architecture;

entity m45_port_aggregate_actual_length is
end entity;

architecture a of m45_port_aggregate_actual_length is
begin
  u : entity work.m45_port_aggregate_actual_length_sub
    port map (p => ('1', '0', '1', '0', '1'));
end architecture;

-- ==== m45_port_concatenation_actual_length ====
-- IEEE 1076-2019 9.2.5, 6.5.6.3: a concatenation has the sum of its operands' lengths; three elements do not belong to the 4-element port subtype.
-- It used to be accepted with the value read as an integer and padded
-- (F-K-V172). Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_port_concatenation_actual_length_sub is
  generic (g : bit_vector(3 downto 0) := "0000");
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_port_concatenation_actual_length_sub is
begin
end architecture;

entity m45_port_concatenation_actual_length is
end entity;

architecture a of m45_port_concatenation_actual_length is
begin
  u : entity work.m45_port_concatenation_actual_length_sub port map (p => "10" & "1");
end architecture;

-- ==== m45_port_constant_actual_length ====
-- IEEE 1076-2019 6.5.6.3, 14.3.x: a constant actual keeps its declared
-- subtype; three elements do not belong to the 4-element port subtype
-- (F-K-V172): a constant is an expression actual, not a signal. Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_port_constant_actual_length_sub is
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_port_constant_actual_length_sub is
begin
end architecture;

entity m45_port_constant_actual_length is
end entity;

architecture a of m45_port_constant_actual_length is
  constant c : bit_vector(2 downto 0) := "101";
begin
  u : entity work.m45_port_constant_actual_length_sub port map (p => c);
end architecture;

-- ==== m45_port_expression_actual_length ====
-- IEEE 1076-2019 6.5.6.3, 14.3.x: the value of an expression actual is
-- converted to the formal's subtype; the 3-element string literal does not
-- belong to the 4-element port subtype. It used to be accepted, and p read
-- "1101" (the literal sign-extended as an integer) (F-K-V172). Verified on
-- Vivado xsim 2025.2.1: xelab rejects it (VRFC 10-9565 expression has 3
-- elements; formal 'p' expects 4).
entity m45_port_expression_actual_length_sub is
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_port_expression_actual_length_sub is
begin
end architecture;

entity m45_port_expression_actual_length is
end entity;

architecture a of m45_port_expression_actual_length is
begin
  u : entity work.m45_port_expression_actual_length_sub port map (p => "101");
end architecture;

-- ==== m45_port_named_aggregate_actual_length ====
-- IEEE 1076-2019 9.3.3.3, 6.5.6.3: a named aggregate without others has one element per choice; three do not belong to the 4-element port subtype. It used to give VHARRAYAGG-002 followed by an internal HIR-001.
-- It used to be accepted with the value read as an integer and padded
-- (F-K-V172). Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_port_named_aggregate_actual_length_sub is
  generic (g : bit_vector(3 downto 0) := "0000");
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_port_named_aggregate_actual_length_sub is
begin
end architecture;

entity m45_port_named_aggregate_actual_length is
end entity;

architecture a of m45_port_named_aggregate_actual_length is
begin
  u : entity work.m45_port_named_aggregate_actual_length_sub port map (p => (0 => '1', 1 => '0', 2 => '1'));
end architecture;

-- ==== m45_port_qualified_actual_length ====
-- IEEE 1076-2019 9.3.5, 6.5.6.3: a qualified expression has its operand's length; three elements do not belong to the 4-element port subtype.
-- It used to be accepted with the value read as an integer and padded
-- (F-K-V172). Verified on Vivado xsim 2025.2.1: xelab rejects it.
entity m45_port_qualified_actual_length_sub is
  generic (g : bit_vector(3 downto 0) := "0000");
  port (p : in bit_vector(3 downto 0));
end entity;

architecture a of m45_port_qualified_actual_length_sub is
begin
end architecture;

entity m45_port_qualified_actual_length is
end entity;

architecture a of m45_port_qualified_actual_length is
begin
  u : entity work.m45_port_qualified_actual_length_sub port map (p => bit_vector'("101"));
end architecture;

-- ==== vhdl_access_designated_qualified_allocator ====
-- IEEE 1076-2008 9.3.7, 5.4.1, 5.3.2.2: an allocator with a qualified
-- expression creates an object constrained by the bounds of its initial
-- value (here 0 to 7); no implicit subtype conversion applies. The access
-- value does not belong to PTR, whose designated subtype is
-- BIT_VECTOR(3 downto 0). The bounds are static, so the design is in error
-- at elaboration (gate BD2 V54, owner decision 11-26; it used to fail when
-- the assignment ran). Vivado xsim 2025.2.1 rejects it at elaboration too
-- (xelab VRFC 10-666: expression has 8 elements; expected 4).
entity vhdl_access_designated_qualified_allocator is
end entity;

architecture test of vhdl_access_designated_qualified_allocator is
    type ptr is access bit_vector(3 downto 0);
begin
    process
        variable p : ptr;
    begin
        p := new bit_vector'("10101010");
        report "PASS";
        wait;
    end process;
end architecture;

-- ==== vhdl_access_qualified_allocator_bounds_20261126 ====
-- IEEE 1076-2008 9.3.7, 9.3.2, 5.4.1, 5.3.2.2: the qualified expression
-- BIT_VECTOR'("1010") has the bounds 0 to 3 (NATURAL'LEFT upward); the
-- allocator creates an object of those bounds, and an access value of PTR
-- designates objects of BIT_VECTOR(3 downto 0) only. The bounds are static:
-- an error at elaboration. Vivado xsim 2025.2.1 accepts the design and
-- gives the object the designated bounds 0 to 3 relabelled (b(1) = '0');
-- that implicit conversion is not in the LRM, so this expectation is
-- LRM-derived.
entity vhdl_access_qualified_allocator_bounds_20261126 is
end entity;

architecture test of vhdl_access_qualified_allocator_bounds_20261126 is
    type ptr is access bit_vector(3 downto 0);
begin
    process
        variable p : ptr;
    begin
        p := new bit_vector'("1010");
        report "PASS";
        wait;
    end process;
end architecture;

-- ==== vhdl_access_qualified_allocator_length_20261126 ====
-- IEEE 1076-2008 9.3.5, 9.3.7: the qualified expression S30'(V5) converts
-- a five-element value to S30 = BIT_VECTOR(3 downto 0), which has four
-- elements; an array is never resized, and both lengths are static, so the
-- design is in error at elaboration, also for an access type whose
-- designated subtype is unconstrained. Vivado xsim 2025.2.1 rejects it at
-- elaboration too (xelab VRFC 10-666: expression has 5 elements; expected
-- 4).
entity vhdl_access_qualified_allocator_length_20261126 is
end entity;

architecture test of vhdl_access_qualified_allocator_length_20261126 is
    type uap is access bit_vector;
    subtype s30 is bit_vector(3 downto 0);
begin
    process
        variable u : uap;
        variable v5 : bit_vector(4 downto 0) := "10101";
    begin
        u := new s30'(v5);
        report "PASS";
        wait;
    end process;
end architecture;

-- ==== vhdl_access_qualified_allocator_type_mark_20261126 ====
-- IEEE 1076-2008 9.3.5, 9.3.7, 5.4.1: the qualified expression S14'("1010")
-- converts its operand to S14 = BIT_VECTOR(1 to 4), so the allocator
-- creates an object of bounds 1 to 4, which an access value of PTR
-- (designated subtype BIT_VECTOR(3 downto 0)) cannot designate. The bounds
-- are static: an error at elaboration. Vivado xsim 2025.2.1 accepts the
-- design and keeps the bounds 1 to 4 for the object (not in the LRM), so
-- this expectation is LRM-derived.
entity vhdl_access_qualified_allocator_type_mark_20261126 is
end entity;

architecture test of vhdl_access_qualified_allocator_type_mark_20261126 is
    type ptr is access bit_vector(3 downto 0);
    subtype s14 is bit_vector(1 to 4);
begin
    process
        variable p : ptr;
    begin
        p := new s14'("1010");
        report "PASS";
        wait;
    end process;
end architecture;

-- ==== vhdl_array_length_logic_variable ====
-- IEEE 1076-2008 10.6.2.1: as vhdl_array_length_string_variable, with a
-- STD_LOGIC_VECTOR(3 downto 0) target (never padded with '0').
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
library ieee; use ieee.std_logic_1164.all;
entity vhdl_array_length_logic_variable is
end entity;

architecture sim of vhdl_array_length_logic_variable is
begin
  p : process is
    variable l : std_logic_vector(3 downto 0);
  begin
    l := "101";
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_array_length_logical_operator ====
-- IEEE 1076-2008 9.2.2, 10.6.2.1: the predefined "and" of two
-- BIT_VECTOR(2 downto 0) values has 3 elements, not the 4 of the target;
-- the value is never resized. Verified on Vivado xsim 2025.2.1: xvhdl
-- accepts, xelab rejects it (VRFC 10-666 expression has 3 elements;
-- expected 4).
entity vhdl_array_length_logical_operator is
end entity;

architecture sim of vhdl_array_length_logical_operator is
begin
  p : process is
    variable w3 : bit_vector(2 downto 0) := "101";
    variable v : bit_vector(3 downto 0);
  begin
    v := w3 and "011";
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_array_length_object_variable ====
-- IEEE 1076-2008 10.6.2.1: the value of a variable of the statically
-- constrained subtype BIT_VECTOR(2 downto 0) does not have the length of the
-- BIT_VECTOR(3 downto 0) target.
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_array_length_object_variable is
end entity;

architecture sim of vhdl_array_length_object_variable is
begin
  p : process is
    variable w : bit_vector(2 downto 0) := "101";
    variable v : bit_vector(3 downto 0);
  begin
    v := w;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_array_length_operator_result ====
-- IEEE 1076-2008 10.6.2.1, 16.8.5.2 (NUMERIC_BIT "+"): the sum of an
-- UNSIGNED(2 downto 0) and a NATURAL has 3 elements, not the 4 of the
-- target; the value is never resized. Verified on Vivado xsim 2025.2.1:
-- xvhdl accepts, xelab rejects it (VRFC 10-666 expression has 3 elements;
-- expected 4).
library ieee; use ieee.numeric_bit.all;
entity vhdl_array_length_operator_result is
end entity;

architecture sim of vhdl_array_length_operator_result is
begin
  p : process is
    variable u3 : unsigned(2 downto 0) := "101";
    variable u4 : unsigned(3 downto 0);
  begin
    u4 := u3 + 1;
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== vhdl_array_length_signal_assignment ====
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1: the waveform value of a signal
-- assignment to an array signal has the signal's length.
-- Verified on Vivado xsim 2025.2.1: xvhdl accepts, xelab rejects it (VRFC 10-666
-- expression has 3 elements; expected 4).
entity vhdl_array_length_signal_assignment is
end entity;

architecture sim of vhdl_array_length_signal_assignment is
  signal s : bit_vector(3 downto 0);
begin
  p : process is
  begin
    s <= "101";
    report "PASS";
    wait;
  end process;
end architecture;

-- ==== generic_null_actual_ascending_formal ====
-- IEEE 1076-2008 5.3.2.2, 9.3.6: a null slice has no element for each of the four
-- of the formal.
entity generic_null_actual_ascending_formal_sub is
  generic (g : bit_vector(0 to 3));
end entity;

architecture a of generic_null_actual_ascending_formal_sub is
begin
end architecture;

entity generic_null_actual_ascending_formal is
end entity;

architecture sim of generic_null_actual_ascending_formal is
  constant c : bit_vector(0 to 7) := "11111111";
  function same(x : bit_vector) return bit_vector is
  begin
    return x;
  end function;
begin
  u : entity work.generic_null_actual_ascending_formal_sub generic map (g => c(5 to 2));
end architecture;

-- ==== generic_null_actual_descending_formal ====
-- IEEE 1076-2008 5.3.2.2, 9.3.6: the null value a function returns has no element
-- for each of the four of the formal.
entity generic_null_actual_descending_formal_sub is
  generic (g : bit_vector(3 downto 0));
end entity;

architecture a of generic_null_actual_descending_formal_sub is
begin
end architecture;

entity generic_null_actual_descending_formal is
end entity;

architecture sim of generic_null_actual_descending_formal is
  constant c : bit_vector(0 to 7) := "11111111";
  function same(x : bit_vector) return bit_vector is
  begin
    return x;
  end function;
begin
  u : entity work.generic_null_actual_descending_formal_sub generic map (g => same(c(5 to 2)));
end architecture;

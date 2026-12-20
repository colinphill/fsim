-- fsim: top=bf_vhdl_access_string_range(sim) top=e5_access_variable_formals(test) top=m41_access_type_operator_chain(test) top=vhdl_access_dynamic_slice_index_20261126(test) top=vhdl_access_part_writes_20261126(sim) top=vhdl_access_qualified_allocator_subtype_20261126(test) top=vhdl_access_slice_element_relation_20261126(sim) top=vhdl_access_slice_element_value_20261126(sim) top=vhdl_access_subtype_index_constraint(test) top=vhdl_access_subtype_satisfied(test) top=d8_aggregate_unconstrained_rows(test) top=m45_aggregate_string_slice_named_array(t) top=vhdl_aggregate_assignment_targets(sim) top=vhdl_aggregate_bounded_element_layout(sim) top=vhdl_aggregate_index_subtype_effects(sim) top=vhdl_aggregate_self_sizing_context(sim) top=q04_alias(t) top=bf_vhdl_alias_range_attribute_slice_read(sim) top=bf_vhdl_alias_static_names(sim) top=bf_vhdl_alias_subprogram_constant_index_warning(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

-- ==== bf_vhdl_access_string_range ====
-- IEEE 1076-2008 5.4.1, 8.3, 16.2.3: P'RANGE and P'REVERSE_RANGE of an access
-- value P (and of P.all) designating a STRING are the designated object's
-- index range, which its allocator gave it at run time; objects declared
-- with them have that range, and an aggregate of OTHERS fills them.
entity bf_vhdl_access_string_range is
end entity;

architecture sim of bf_vhdl_access_string_range is
  type sp is access string;

  function b(s : string) return string is
  begin
    return integer'image(s'left) & ":" & integer'image(s'right) & ":"
      & boolean'image(s'ascending) & ":" & s;
  end function;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & " want " & want severity failure;
  end procedure;

  procedure t(variable p : inout sp; want_v, want_w, want_a, want_c : string) is
    variable v : string(p'range);
    variable w : string(p'reverse_range) := (others => 'r');
    variable a : string(p.all'range) := (others => 'a');
    variable c : string(p.all'reverse_range);
  begin
    v := p.all;
    c := (others => 'c');
    check(b(v), want_v);
    check(b(w), want_w);
    check(b(a), want_a);
    check(b(c), want_c);
  end procedure;
begin
  process
    variable p : sp;
  begin
    p := new string(9 downto 6);
    p.all := "wxyz";
    t(p, "9:6:false:wxyz", "6:9:true:rrrr", "9:6:false:aaaa", "6:9:true:cccc");
    p := new string'("abc");
    t(p, "1:3:true:abc", "3:1:false:rrr", "1:3:true:aaa", "3:1:false:ccc");
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== e5_access_variable_formals ====
-- IEEE 1076-2008 4.2.2.1, 6.5.2: a formal parameter of an access type is an
-- interface variable: written with the class variable, or of mode inout or
-- out with no class (variable is assumed). Only an interface constant or
-- signal may not be of an access type. Vivado xsim 2025.2.1 accepts it and
-- prints:
--   PASS 2
--   PASS
entity e5_access_variable_formals is
end entity;

architecture test of e5_access_variable_formals is
  type uap is access bit_vector;
  procedure p1(y : inout uap) is begin end procedure;
  procedure p2(variable y : uap) is begin end procedure;
  procedure p3(y : out uap) is begin y := null; end procedure;
  procedure p4(variable y : in uap) is begin end procedure;
begin
  process
    variable v : uap := new bit_vector'("10");
    variable w : uap;
  begin
    p1(v); p2(v); p4(v); p3(w);
    assert w = null and v /= null report "wrong access values" severity failure;
    report "PASS " & integer'image(v'length);
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== m41_access_type_operator_chain ====
-- IEEE 1076-2008 9.2.2, 5.4.1: an access type declared in the design does
-- not change the type or subtype of an expression that names no access
-- value; a chain of sixteen "and" operations of STD_LOGIC_VECTOR and
-- BIT_VECTOR operands elaborates and evaluates like any other expression.
-- Values verified on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;

entity m41_access_type_operator_chain is
end entity;

architecture test of m41_access_type_operator_chain is
    type int_ptr is access integer;
begin
    process
        variable x : std_logic_vector(7 downto 0) := x"5a";
        variable y : bit_vector(7 downto 0) := x"5a";
        variable z : std_logic_vector(7 downto 0) := x"f0";
        variable r : std_logic_vector(7 downto 0);
        variable q : bit_vector(7 downto 0);
        variable p : int_ptr;
    begin
        p := new integer'(3);
        r := x and x and x and x and x and x and x and x
            and x and x and x and x and x and x and x and z;
        q := y and y and y and y and y and y and y and y
            and y and y and y and y and y and y and y and y;
        assert r = x"50" report "r" severity failure;
        assert q = x"5a" report "q" severity failure;
        assert p.all = 3 report "p" severity failure;
        report "A " & to_string(r) & " " & to_string(q) & " " & integer'image(p.all);
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_access_dynamic_slice_index_20261126 ====
-- IEEE 1076-2008 8.3, 8.4, 8.5: p(1 to i)(i) indexes a slice, with bounds
-- known only at run time, of the array an access value designates; the
-- index selects within the designated object and lies in the slice's index
-- range; so does p.all(1 to j)(j). Values verified on Vivado xsim 2025.2.1.
package vhdl_access_dynamic_slice_index_20261126_pkg is
  type a4 is array (0 to 3) of integer;
  type pa4 is access a4;
end package;

use work.vhdl_access_dynamic_slice_index_20261126_pkg.all;

entity vhdl_access_dynamic_slice_index_20261126 is
end entity;

architecture test of vhdl_access_dynamic_slice_index_20261126 is
begin
  process
    variable p : pa4 := new a4'(1, 2, 3, 4);
    variable i : integer := 2;
    variable j : integer := 3;
    variable x : integer;
  begin
    x := p(1 to i)(i);
    report "p(1 to i)(i)=" & integer'image(x);
    assert x = 3 report "wrong element of a dynamic access slice" severity failure;
    x := p(1 to j)(2) + p(i to j)(j);
    report "sum=" & integer'image(x);
    assert x = 7 report "wrong elements of dynamic access slices" severity failure;
    x := p.all(1 to j)(j);
    report "p.all(1 to j)(j)=" & integer'image(x);
    assert x = 4 report "wrong element of an explicit dereference slice"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_access_part_writes_20261126 ====
-- IEEE 1076-2008 10.6.2.1 with 8.3, 8.4 and 8.5: a variable assignment
-- writes an element, a slice or a record element, at any depth, of an
-- object an access value designates (an implicit dereference of the prefix,
-- 8.1, or an explicit `.all`), with constant and run-time indices and slice
-- bounds, of constrained array and record types. Expected values verified
-- on Vivado xsim 2025.2.1.
package vhdl_access_part_writes_20261126_types is
    type a4 is array (0 to 3) of integer;
    type pa4 is access a4;
    type r3 is record
        f : integer;
        arr : a4;
    end record;
    type pr3 is access r3;
    type pbs is access bit_vector(3 downto 0);
    type rarr is record
        a : bit_vector(3 downto 0);
        b : integer;
    end record;
    type prarr is access rarr;
    type rec is record
        f : integer;
        g : integer;
    end record;
    type arr_rec is array (0 to 1) of rec;
    type parr_rec is access arr_rec;
    type m2 is array (0 to 1, 0 to 2) of integer;
    type pm2 is access m2;
end package;

use work.vhdl_access_part_writes_20261126_types.all;

entity vhdl_access_part_writes_20261126 is
end entity;

architecture sim of vhdl_access_part_writes_20261126 is
begin
    test : process
        variable p : pa4 := new a4'(1, 2, 3, 4);
        variable r : pr3 := new r3'(9, (5, 6, 7, 8));
        -- An allocator with a qualified expression would take the bounds
        -- of its value (9.3.7); the subtype indication gives 3 downto 0.
        variable b : pbs := new bit_vector(3 downto 0);
        variable q : prarr := new rarr'(a => "0000", b => 1);
        variable z : parr_rec := new arr_rec'((1, 2), (3, 4));
        variable m : pm2 := new m2'((1, 2, 3), (4, 5, 6));
        variable i : integer := 1;
        variable j : integer := 1;
    begin
        -- Elements of a constrained array object: run-time and constant
        -- indices (8.4).
        p(i) := 5;
        p(3) := 9;
        assert p.all = (1, 5, 3, 9)
            report "p(i) / p(3) wrote " & to_string(p(0)) & " "
                & to_string(p(1)) & " " & to_string(p(2)) & " "
                & to_string(p(3))
            severity failure;
        -- Slices, through the implicit and the explicit dereference, with
        -- constant and run-time bounds (8.5).
        p(1 to 2) := (7, 8);
        p.all(2 to 3) := (20, 30);
        p.all(0) := 11;
        assert p.all = (11, 7, 20, 30)
            report "static slices wrote " & to_string(p(0)) & " "
                & to_string(p(1)) & " " & to_string(p(2)) & " "
                & to_string(p(3))
            severity failure;
        p(j to j + 1) := (40, 41);
        assert p.all = (11, 40, 41, 30)
            report "run-time slice wrote " & to_string(p(0)) & " "
                & to_string(p(1)) & " " & to_string(p(2)) & " "
                & to_string(p(3))
            severity failure;
        -- Elements and a slice of an array element of a designated record.
        r.arr(1) := 50;
        r.arr(i + 1) := 60;
        assert r.arr = (5, 50, 60, 8) and r.f = 9
            report "r.arr elements wrote " & to_string(r.arr(0)) & " "
                & to_string(r.arr(1)) & " " & to_string(r.arr(2)) & " "
                & to_string(r.arr(3)) & " f " & to_string(r.f)
            severity failure;
        r.arr(2 to 3) := (70, 80);
        assert r.arr = (5, 50, 70, 80) and r.f = 9
            report "r.arr slice wrote " & to_string(r.arr(0)) & " "
                & to_string(r.arr(1)) & " " & to_string(r.arr(2)) & " "
                & to_string(r.arr(3)) & " f " & to_string(r.f)
            severity failure;
        -- An access to a constrained BIT_VECTOR subtype.
        b.all := "1010";
        b(0) := '1';
        b(i + 1) := '1';
        b(3) := '0';
        assert b.all = "0111"
            report "b elements wrote " & to_string(b.all) severity failure;
        b(2 downto 1) := "00";
        assert b.all = "0001"
            report "b slice wrote " & to_string(b.all) severity failure;
        -- Elements and slices of an array element of a designated record.
        q.a(1) := '1';
        q.a(3 downto 2) := "11";
        assert q.a = "1110" and q.b = 1
            report "q.a wrote " & to_string(q.a) & " b " & to_string(q.b)
            severity failure;
        q.a(i - 1) := '1';
        q.a(i + 2) := '0';
        assert q.a = "0111" and q.b = 1
            report "q.a run-time index wrote " & to_string(q.a)
            severity failure;
        -- Record elements of elements of a designated array.
        z(0).f := 7;
        z(i).g := 8;
        assert z(0).f = 7 and z(0).g = 2 and z(1).f = 3 and z(1).g = 8
            report "z(k).e wrote " & to_string(z(0).f) & " "
                & to_string(z(0).g) & " " & to_string(z(1).f) & " "
                & to_string(z(1).g)
            severity failure;
        -- Elements of a two-dimensional designated array.
        m(1, i) := 55;
        m(0, 2) := 66;
        assert m.all = ((1, 2, 66), (4, 55, 6))
            report "m(r, c) wrote " & to_string(m(0, 2)) & " "
                & to_string(m(1, 1))
            severity failure;
        deallocate(p);
        deallocate(r);
        deallocate(b);
        deallocate(q);
        deallocate(z);
        deallocate(m);
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_access_qualified_allocator_subtype_20261126 ====
-- IEEE 1076-2008 9.3.5, 9.3.7: the qualified expression of an allocator
-- converts its operand to the subtype its type mark denotes, so `new
-- S30'("1010")` with S30 = BIT_VECTOR(3 downto 0) creates an object of
-- bounds 3 downto 0, whether the designated subtype is constrained or not;
-- an unconstrained type mark leaves the value's own bounds (NATURAL'LEFT
-- upward for a string literal, 9.3.2). The type of an allocator is the one
-- its context gives it (9.3.7): a function result of one of two access
-- types designating BIT_VECTOR. Expected values from the LRM; also run on
-- Vivado xsim 2025.2.1 (prints PASS).
entity vhdl_access_qualified_allocator_subtype_20261126 is
end entity;

architecture test of vhdl_access_qualified_allocator_subtype_20261126 is
    type uap is access bit_vector;
    type ap is access bit_vector(3 downto 0);
    subtype s30 is bit_vector(3 downto 0);
    type bv is array (natural range <>) of bit;
    subtype b30 is bv(3 downto 0);
    type bvp is access bv;
    function f return uap is
    begin
        return new bit_vector'("1010");
    end function;
    function g return ap is
    begin
        return new s30'("0110");
    end function;
begin
    process
        variable c : ap := new s30'("1010");
        variable u : uap := new s30'("1010");
        variable n : uap := new bit_vector'("1010");
        variable b : bvp := new b30'("1100");
        variable v : s30 := "1100";
        variable w : uap;
        variable x : ap;
    begin
        assert c.all'left = 3 and c.all'right = 0 and c(3) = '1'
            and c(0) = '0' severity failure;
        assert u.all'left = 3 and u.all'right = 0 and u(3) = '1'
            and u(0) = '0' severity failure;
        assert n.all'left = 0 and n.all'right = 3 and n(0) = '1'
            and n(3) = '0' severity failure;
        assert b.all'left = 3 and b.all'right = 0 and b(3) = '1'
            and b(0) = '0' severity failure;
        w := new s30'(v);
        assert w.all'left = 3 and w(3) = '1' and w(0) = '0'
            severity failure;
        w := f;
        assert w.all'left = 0 and w.all'right = 3 and w(0) = '1'
            severity failure;
        x := g;
        assert x.all'left = 3 and x(3) = '0' and x(0) = '0' and x(1) = '1'
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_access_slice_element_relation_20261126 ====
-- IEEE 1076-2008 8.4, 8.5, 8.3, 9.2.3: an indexed name whose prefix is a
-- slice of the array an access value designates (`p(1 to 2)(2)`, an
-- implicit dereference) is a value of the element subtype INTEGER, so the
-- predefined relational operators of INTEGER order it as an integer:
-- -3 < 0 and -3 <= -1 are TRUE, -3 > 0 is FALSE. Expected values verified
-- on Vivado xsim 2025.2.1.
entity vhdl_access_slice_element_relation_20261126 is
end entity;

architecture sim of vhdl_access_slice_element_relation_20261126 is
  type a4 is array (0 to 3) of integer;
  type pa4 is access a4;
begin
  process is
    variable p : pa4 := new a4'(1, -2, -3, 4);
    variable ok : boolean := true;
  begin
    if not (p(1 to 2)(2) < 0) then
      report "p(1 to 2)(2) < 0 is FALSE" severity error;
      ok := false;
    end if;
    if not (p(1 to 2)(2) <= -1) then
      report "p(1 to 2)(2) <= -1 is FALSE" severity error;
      ok := false;
    end if;
    if p(1 to 2)(2) > 0 then
      report "p(1 to 2)(2) > 0 is TRUE" severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_access_slice_element_value_20261126 ====
-- IEEE 1076-2008 8.4, 8.5, 8.3: an indexed name whose prefix is a slice of
-- the array an access value designates (`p(1 to 2)(2)`, an implicit
-- dereference) denotes an element of that array, a value of its element
-- subtype INTEGER: its image is a decimal integer (16.2.2 'IMAGE, 5.7
-- TO_STRING) and its division is the integer operation (9.2.7:
-- -3 / 2 = -1). The same holds through `p.all` and through
-- an access to an unconstrained array type, and as the value of an
-- assignment. Expected values verified on Vivado xsim 2025.2.1.
entity vhdl_access_slice_element_value_20261126 is
end entity;

architecture sim of vhdl_access_slice_element_value_20261126 is
  type a4 is array (0 to 3) of integer;
  type pa4 is access a4;
  type ua is array (natural range <>) of integer;
  type pua is access ua;
begin
  process is
    variable p : pa4 := new a4'(1, -2, -3, 4);
    variable q : pua := new ua'(10, -20, 30, 40);
    variable x : integer;
    variable ok : boolean := true;
  begin
    if integer'image(p(1 to 2)(2)) /= "-3" then
      report "p(1 to 2)(2)'image " & integer'image(p(1 to 2)(2))
        severity error;
      ok := false;
    end if;
    if integer'image(p.all(1 to 2)(1)) /= "-2" then
      report "p.all(1 to 2)(1)'image " & integer'image(p.all(1 to 2)(1))
        severity error;
      ok := false;
    end if;
    if integer'image(q(1 to 2)(1)) /= "-20" then
      report "q(1 to 2)(1)'image " & integer'image(q(1 to 2)(1))
        severity error;
      ok := false;
    end if;
    if to_string(p(1 to 2)(2)) /= "-3" then
      report "to_string " & to_string(p(1 to 2)(2)) severity error;
      ok := false;
    end if;
    if (p(1 to 2)(2) / 2) + 0 /= -1 then
      report "(p(1 to 2)(2) / 2) + 0 = "
        & integer'image((p(1 to 2)(2) / 2) + 0) severity error;
      ok := false;
    end if;
    x := p(1 to 2)(2);
    if x /= -3 then
      report "x = " & integer'image(x) severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_access_subtype_index_constraint ====
-- IEEE 1076-2008 5.4.1, 6.3: an index constraint after the type mark of an
-- access type whose designated subtype is an unconstrained array subtype
-- constrains the designated subtype; the allocator creates an object of
-- those bounds. Expected values from the LRM; also run on Vivado xsim
-- 2025.2.1 (prints PASS).
entity vhdl_access_subtype_index_constraint is
end entity;

architecture test of vhdl_access_subtype_index_constraint is
    type ptr is access bit_vector;
    subtype p4 is ptr(3 downto 0);
begin
    process
        variable p : p4;
        variable q : ptr(0 to 1);
    begin
        p := new bit_vector(3 downto 0);
        p.all := "1010";
        q := new bit_vector(0 to 1);
        q.all := "01";
        assert p'length = 4 and p(3) = '1' and p(0) = '0' severity failure;
        assert q'length = 2 and q(1) = '1' severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== vhdl_access_subtype_satisfied ====
-- IEEE 1076-2008 5.4.1, 5.3.2.2, 9.3.7: an access value belongs to an access
-- subtype when it is null or its designated object has the subtype's index
-- range; assignments and initial values that satisfy the constraint run.
-- The allocator of fixed_ptr qualifies its range-choice aggregate with the
-- constrained subtype bv4, so the aggregate is 3 downto 0 (9.3.3.3 i));
-- qualified by bit_vector it would be 0 to 3 and not belong to the
-- designated subtype (9.3.7). Expected values from the LRM; also run on
-- Vivado xsim 2025.2.1 (prints PASS).
entity vhdl_access_subtype_satisfied is
end entity;

architecture test of vhdl_access_subtype_satisfied is
    type ptr is access bit_vector;
    subtype ptr4 is ptr(3 downto 0);
    subtype ptr4a is ptr(0 to 3);
    type fixed_ptr is access bit_vector(3 downto 0);
    subtype bv4 is bit_vector(3 downto 0);
begin
    process
        variable p : ptr4;
        variable a : ptr4a := new bit_vector'("1010");
        variable q : ptr := new bit_vector(3 downto 0);
        variable n : ptr4 := null;
        variable f : fixed_ptr;
    begin
        assert p = null and n = null severity failure;
        q.all := "0110";
        p := q;
        assert p.all = "0110" and p'left = 3 and p.all'right = 0 severity failure;
        p := new bit_vector(3 downto 0);
        p.all := "1111";
        assert p.all = "1111" and p'right = 0 severity failure;
        p := null;
        assert p = null severity failure;
        assert a.all = "1010" and a'left = 0 severity failure;
        f := new bv4'(3 downto 0 => '1');
        assert f.all = "1111" severity failure;
        f := new bit_vector(3 downto 0);
        assert f.all = "0000" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== d8_aggregate_unconstrained_rows ====
-- IEEE 1076-2008 9.3.3.3: the element subtype of an array aggregate whose
-- element type is unconstrained is taken from its element values; the rows
-- of one aggregate are the subtype of the first row. 5.3.2.1: a width held
-- by an unconstrained subtype mark is its layout, not the mark's placeholder.
library ieee;
use ieee.std_logic_1164.all;

entity d8_aggregate_unconstrained_rows is
end entity;

architecture test of d8_aggregate_unconstrained_rows is
    type Indices_t is array (natural range <>) of std_logic_vector;
    subtype MemoryBaseType is integer_vector;
    type MemBlockType is array (integer range <>) of MemoryBaseType;

    function total(x : Indices_t) return integer is
    begin
        return x'length * x(x'left)'length;
    end function;

    function InitBase(Size : integer) return integer_vector is
        constant BaseU : integer_vector(0 to Size - 1) := (others => -1);
    begin
        return BaseU;
    end function;

    function InitBlock(BlockWidth, BaseWidth : integer) return MemBlockType is
        constant BaseU : MemoryBaseType(BaseWidth - 1 downto 0)
            := InitBase(BaseWidth);
    begin
        return MemBlockType'(0 to 2 ** BlockWidth - 1 => BaseU);
    end function;

    signal s : MemBlockType(1 to 16)(1 to 3) := InitBlock(4, 3);
    signal n : integer := 0;
begin
    p : process is
    begin
        n <= total((0 => std_logic_vector'(x"00"),
                    1 => std_logic_vector'(x"01")));
        wait for 1 ns;
        assert n = 16 report "total /= 16" severity failure;
        for i in s'range loop
            for j in s'element'range loop
                assert s(i)(j) = -1 report "element /= -1" severity failure;
            end loop;
        end loop;
        report "PASS";
        wait;
    end process;
end architecture;


-- ==== m45_aggregate_string_slice_named_array ====
-- IEEE 1076-2008 9.3.2, 9.3.3.3: in an aggregate of an array type whose
-- elements are scalars, the value of a range choice that is a string
-- literal is a slice of the aggregate's type (a string literal is never a
-- scalar value), whatever the array type is named: a constrained array
-- type of BIT, an unconstrained one of STD_ULOGIC, an enumeration of
-- character literals. F-K-V151. Vivado xsim 2025.2.1 passes every check.
library ieee;
use ieee.std_logic_1164.all;

entity m45_aggregate_string_slice_named_array is
end entity m45_aggregate_string_slice_named_array;

architecture t of m45_aggregate_string_slice_named_array is
  type bv8 is array (7 downto 0) of bit;
  type ul_vec is array (natural range <>) of std_ulogic;
  type tri is ('0', '1', 'Z');
  type tri_vec is array (0 to 5) of tri;
  constant c1 : bv8 := (7 downto 4 => "1100", others => '1');
  constant c2 : bv8 := (7 downto 4 => "1100", 3 downto 0 => "0101");
  constant c3 : ul_vec(3 downto 0) := (3 downto 2 => "ZX", 1 downto 0 => "01");
  constant c4 : tri_vec := (0 to 2 => "Z10", others => 'Z');
  signal s : bv8;
begin
  process
    variable v : bv8;
  begin
    v := (7 downto 6 => "01", 5 downto 0 => "110011");
    s <= (7 downto 2 => "101010", 1 downto 0 => "11");
    wait for 1 ns;
    assert c1 = "11001111" report "FAIL: c1" severity failure;
    assert c2 = "11000101" report "FAIL: c2" severity failure;
    assert c3 = "ZX01" report "FAIL: c3" severity failure;
    assert c4 = ('Z', '1', '0', 'Z', 'Z', 'Z') report "FAIL: c4" severity failure;
    assert v = "01110011" report "FAIL: v" severity failure;
    assert s = "10101011" report "FAIL: s" severity failure;
    report "PASS";
    wait;
  end process;
end architecture t;


-- ==== vhdl_aggregate_assignment_targets_20261013 ====
-- IEEE 1076-2008 8.4 and 8.5: positional and named aggregate targets
-- distribute one record or array-valued right-hand side to their elements.
entity vhdl_aggregate_assignment_targets is
end entity;

architecture sim of vhdl_aggregate_assignment_targets is
  type pair_t is record
    first : bit;
    second : bit;
  end record;
  subtype word_t is bit_vector(1 downto 0);
  subtype char_pair_t is string(1 to 2);
  signal output_word : word_t := "00";
  constant static_index : integer := 0;
  signal constant_index_word : bit_vector(0 to 1) := "00";
  constant descending_input : bit_vector(9 downto 7) := "110";
  constant ascending_input : bit_vector(4 to 6) := "100";

  function split_descending(value : bit_vector) return bit is
    variable prefix : bit_vector(9 downto 8);
    variable final_bit : bit;
  begin
    (prefix, final_bit) := value;
    assert prefix = "11" and final_bit = '0'
      report "FAIL descending mixed-width aggregate target" severity failure;
    return final_bit;
  end function;

  function split_ascending(value : bit_vector) return bit is
    variable prefix : bit_vector(8 to 9);
    variable final_bit : bit;
  begin
    (prefix, final_bit) := value;
    assert prefix = "10" and final_bit = '0'
      report "FAIL ascending mixed-width aggregate target" severity failure;
    return final_bit;
  end function;

  function split_aliased_target return bit is
    variable value : bit_vector(5 downto 3) := "110";
  begin
    (value(4 downto 3), value(5)) := value;
    assert value = "011"
      report "FAIL mixed-width aggregate target snapshots aliased RHS"
      severity failure;
    return value(5);
  end function;
begin
  process
    variable calls : natural := 0;
    variable first_value, second_value : bit := '0';
    variable first_character, second_character : character := ' ';
    variable pair_value : pair_t;
    impure function next_pair return pair_t is
    begin
      calls := calls + 1;
      return pair_t'('1', '0');
    end function;
    impure function next_word return word_t is
    begin
      calls := calls + 1;
      return word_t'("10");
    end function;
  begin
    assert split_descending(descending_input) = '0'
      report "FAIL descending mixed-width aggregate result" severity error;
    assert split_ascending(ascending_input) = '0'
      report "FAIL ascending mixed-width aggregate result" severity error;
    assert split_aliased_target = '0'
      report "FAIL mixed-width aggregate target alias result" severity error;

    (first_value, second_value) := word_t'('0', '1');
    assert first_value = '0' and second_value = '1'
      report "FAIL qualified positional tuple" severity error;
    (first_value, second_value) := bit_vector'("10");
    assert first_value = '1' and second_value = '0'
      report "FAIL qualified string tuple" severity error;
    (first_character, second_character) := char_pair_t'('c', 'c');
    assert first_character = 'c' and second_character = 'c'
      report "FAIL qualified constrained STRING tuple" severity error;
    (first_value, second_value) := next_pair;
    if first_value /= '1' or second_value /= '0' or calls /= 1 then
      report "FAIL positional record target" severity error;
    end if;

    pair_value := pair_t'('0', '1');
    (pair_value.second, pair_value.first) := pair_value;
    if pair_value.first /= '1' or pair_value.second /= '0' or calls /= 1 then
      report "FAIL positional aggregate target overlap snapshot" severity error;
    end if;

    pair_value := pair_t'('0', '1');
    (first => pair_value.second, second => pair_value.first) := pair_value;
    if pair_value.first /= '1' or pair_value.second /= '0' or calls /= 1 then
      report "FAIL named aggregate target overlap snapshot" severity error;
    end if;

    (pair_value.second, pair_value.first) := next_pair;
    if pair_value.first /= '0' or pair_value.second /= '1' or calls /= 2 then
      report "FAIL record member target" severity error;
    end if;

    (second => first_value, first => second_value) := next_pair;
    if first_value /= '0' or second_value /= '1' or calls /= 3 then
      report "FAIL named record target" severity error;
    end if;

    (constant_index_word(static_index), constant_index_word(1)) <= bit_vector'("10")
      after 1 ns;
    (output_word(1), output_word(0)) <= next_word after 1 ns;
    wait for 2 ns;
    if output_word /= "10" or constant_index_word /= "10"
      or calls /= 4 then
      report "FAIL array signal target" severity error;
    else
      report "PASS";
    end if;
    wait;
  end process;
end architecture;


-- ==== vhdl_aggregate_bounded_element_layout_20261013 ====
-- A positional array aggregate counts each bounded array or record element
-- once, even when the element value itself is written as an aggregate.
entity vhdl_aggregate_bounded_element_layout is
end entity;

architecture sim of vhdl_aggregate_bounded_element_layout is
  subtype str16 is string(1 to 16);
  type string_table is array (1 to 5) of str16;
  subtype byte is bit_vector(7 downto 0);
  type byte_table is array (1 to 3) of byte;
  type byte_vector is array (natural range <>) of byte;
  type pair is record
    first, second : integer;
  end record;
  type pair_table is array (1 to 2) of pair;
  type pair_vector is array (natural range <>) of pair;
  type int_matrix is array (natural range <>, natural range <>) of integer;

  function matrix_shape(value : int_matrix) return boolean is
  begin
    return value'left(1) = 0 and value'right(1) = 1
      and value'left(2) = 0 and value'right(2) = 1
      and value(0, 0) = 1 and value(1, 1) = 4;
  end function;

  constant strings : string_table := (
    "This is string 1",
    "__Hello  World__",
    "This is string " & "3",
    "_Bird is a word_",
    "_Goodbye (ciao)_");
  constant bytes : byte_table := (X"01", X"02", X"03");
  constant pairs : pair_table := ((1, 2), (3, 4));
  constant byte_values : byte_vector(1 to 3)
    := (X"01", X"02", X"03");
  constant text_value : string(1 to 3) := "abc";
  constant pair_values : pair_vector(1 to 3) := ((1, 2), (3, 4), (5, 6));
begin
  process
  begin
    assert strings = (
      "This is string 1",
      "__Hello  World__",
      "This is string " & "3",
      "_Bird is a word_",
      "_Goodbye (ciao)_");
    assert bytes = (X"01", X"02", X"03");
    assert pairs = ((1, 2), (3, 4));
    assert byte_values /= (X"01", X"02");
    assert text_value /= ('a', 'b');
    assert pair_values /= ((1, 2), (3, 4));
    assert matrix_shape(((1, 2), (3, 4)));
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_aggregate_index_subtype_effects_20261013 ====
-- IEEE 1076-2008: unconstrained array aggregate bounds follow the left
-- bound and direction of the index subtype; unequal-length comparisons still
-- evaluate both an impure aggregate element and an impure array operand.
entity vhdl_aggregate_index_subtype_effects is
end entity;

architecture sim of vhdl_aggregate_index_subtype_effects is
  subtype reverse_index is integer range 3 downto 0;
  type reverse_vector is array (reverse_index range <>) of integer;

  function reverse_shape(value : reverse_vector) return boolean is
  begin
    return value'left = 3 and value'right = 2 and not value'ascending
      and value(3) = 21 and value(2) = 22;
  end function;
begin
  process
    variable scalar_calls : natural := 0;
    variable array_calls : natural := 0;
    impure function next_scalar return integer is
    begin
      scalar_calls := scalar_calls + 1;
      return 31;
    end function;
    impure function next_vector return reverse_vector is
      variable result : reverse_vector(3 downto 3);
    begin
      array_calls := array_calls + 1;
      result(3) := 31;
      return result;
    end function;
  begin
    assert reverse_shape((21, 22))
      report "descending index subtype aggregate bounds were incorrect"
      severity failure;
    assert (next_scalar, 32) /= next_vector
      report "different-length arrays compared equal"
      severity failure;
    assert scalar_calls = 1 and array_calls = 1
      report "array comparison skipped an impure operand"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== vhdl_aggregate_self_sizing_context_20261013 ====
-- IEEE 1076-2008 9.3.3.3: positional array aggregates take bounds from
-- the index subtype in unconstrained call and comparison contexts.
entity vhdl_aggregate_self_sizing_context is
end entity;

architecture sim of vhdl_aggregate_self_sizing_context is
  type int_vector is array (natural range <>) of integer;
  type int_matrix is array (natural range <>, natural range <>) of integer;

  function vector_shape(value : int_vector) return boolean is
  begin
    return value'left = 0 and value'right = 2 and value'length = 3
      and value(0) = 7 and value(2) = 9;
  end function;

  function matrix_shape(value : int_matrix) return boolean is
  begin
    return value'left(1) = 0 and value'right(1) = 1
      and value'left(2) = 0 and value'right(2) = 1
      and value(0, 0) = 1 and value(1, 1) = 4;
  end function;

  constant reference : int_vector(4 to 6) := (10, 20, 30);
begin
  process
    variable empty_left : int_vector(1 to 0);
    variable empty_right : int_vector(4 downto 5);
    variable singleton : int_vector(7 to 7);
  begin
    singleton(7) := 11;
    assert vector_shape((7, 8, 9))
      report "one-dimensional aggregate bounds were not self-sized"
      severity failure;
    assert matrix_shape(((1, 2), (3, 4)))
      report "multidimensional aggregate shape was not self-sized"
      severity failure;
    assert reference = (10, 20, 30)
      report "same-length positional aggregate comparison failed"
      severity failure;
    assert reference /= (10, 20)
      report "different-length positional aggregate comparison failed"
      severity failure;
    assert empty_left = empty_right
      report "two null arrays did not compare equal"
      severity failure;
    assert empty_left /= singleton
      report "null and non-null arrays compared equal"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== be_h6_q04_alias ====
-- IEEE 1076-2008 15.4.3, 6.6: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): aliases of an extended object and of an expanded name ending in an extended package. Gate BE H6 LRM-risk probe q04_alias. Vivado xsim 2025.2.1 passes.
package \Pk.a\ is
  signal s : integer := 5;
  constant k : integer := 6;
end package;
entity q04_alias is end entity;
architecture t of q04_alias is
  signal \S.x\ : integer := 3;
  alias a1 is \S.x\;
  alias a2 is work.\Pk.a\.k;
  alias a3 : integer is work.\Pk.a\.s;
begin
  process begin wait for 1 ns; if a1 = 3 and a2 = 6 and a3 = 5 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;


-- ==== bf_vhdl_alias_range_attribute_slice_read ====
-- A slice by another object's 'RANGE of an alias declared without a subtype
-- indication has the aliased object's index range (6.6.2, 8.5): an
-- in-range slice reads its elements.
entity bf_vhdl_alias_range_attribute_slice_read is
end entity;

architecture sim of bf_vhdl_alias_range_attribute_slice_read is
begin
  process
    variable vb : bit_vector(1 to 8) := "10110100";
    variable vs : string(1 to 8) := "abcdefgh";
    variable x24 : bit_vector(2 to 4);
    variable r3 : bit_vector(1 to 3);
    alias au : bit_vector is vb;
    alias asu : string is vs;
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check(au(x24'range) = "011", "alias slice relation");
    r3 := au(x24'range);
    check(r3 = "011", "alias slice assignment");
    check(asu(x24'range) = "bcd", "string alias slice");
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_alias_static_names ====
-- IEEE 1076-2008 6.6.2 c), 8.1, 9.4: static names an object alias may
-- alias. Each index is a static expression: a generic (9.4.3 c)), an
-- attribute of a signal of static subtype (9.4.3 k)), a constant of a
-- process (9.4.3 e), whatever its value), a call of a pure function with
-- static actuals (9.4.3 i)), a literal; in a subprogram, a constant of it
-- that is locally static (9.4.2 e)), a selected element of a formal (8.3).
-- nvc 1.16 and Vivado xsim 2025.2.1 accept each.
entity bf_vhdl_alias_static_names is
  generic (g : integer := 2);
end entity;

architecture sim of bf_vhdl_alias_static_names is
  signal s : bit_vector(1 to 4) := "0110";
  type rec is record
    f : integer;
  end record;
  pure function pf(x : integer) return integer is
  begin
    return x;
  end function;
  procedure p(constant v : in string; constant r : in rec) is
    constant lk : integer := 2;
    alias e1 : character is v(1);
    alias e2 : character is v(lk);
    alias e3 : character is v(pf(3));
    alias ef : integer is r.f;
  begin
    assert e1 = 'a' and e2 = 'b' and e3 = 'c' and ef = 7 severity failure;
  end procedure;
  alias sg : bit is s(g);
  alias sl : bit is s(s'left);
begin
  process
    constant pc : integer := pf(3);
    alias sp : bit is s(pc);
    alias sf : bit is s(pf(4));
  begin
    p("abcd", (f => 7));
    assert sg = '1' and sl = '0' and sp = '1' and sf = '0' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;


-- ==== bf_vhdl_alias_subprogram_constant_index_warning ====
-- An element alias whose index is a constant of the subprogram initialized
-- from a generic, a deferred constant or a pure function call: not a static
-- name (IEEE 1076-2008 9.4.3: the constant is elaborated with each call),
-- accepted with FSIM-ELAB-VHALIAS-006 as other simulators accept it.
package bf_vhdl_alias_subprogram_constant_index_warning_pkg is
  constant deferred : integer;
  function id(x : integer) return integer;
end package;
package body bf_vhdl_alias_subprogram_constant_index_warning_pkg is
  constant deferred : integer := 1;
  function id(x : integer) return integer is begin return x; end;
end package body;

use work.bf_vhdl_alias_subprogram_constant_index_warning_pkg.all;
entity bf_vhdl_alias_subprogram_constant_index_warning is
  generic (G : integer := 3);
end;
architecture sim of bf_vhdl_alias_subprogram_constant_index_warning is
  constant from_generic : integer := G + 1;
  function by_generic(v : bit_vector(7 downto 0)) return bit is
    constant c : integer := G;
    alias x : bit is v(c);
  begin
    return x;
  end function;
  function by_deferred(v : bit_vector(7 downto 0)) return bit is
    constant c : integer := deferred;
    alias x : bit is v(c);
  begin
    return x;
  end function;
  function by_architecture(v : bit_vector(7 downto 0)) return bit is
    constant c : integer := from_generic;
    alias x : bit is v(c);
  begin
    return x;
  end function;
  -- A constant initialized from another such constant (9.4.3).
  function by_chain(v : bit_vector(7 downto 0)) return bit is
    constant c0 : integer := G;
    constant c : integer := c0 + 1;
    alias x : bit is v(c);
  begin
    return x;
  end function;
  function by_call(v : bit_vector(7 downto 0)) return bit is
    constant c : integer := id(7);
    alias x : bit is v(c);
  begin
    return x;
  end function;
begin
  process
    variable v : bit_vector(7 downto 0) := "10010110";
  begin
    assert by_generic(v) = '0' report "by_generic" severity failure;
    assert by_deferred(v) = '1' report "by_deferred" severity failure;
    assert by_architecture(v) = '1' report "by_architecture" severity failure;
    assert by_call(v) = '1' report "by_call" severity failure;
    assert by_chain(v) = '1' report "by_chain" severity failure;
    report "PASS";
    wait;
  end process;
end;

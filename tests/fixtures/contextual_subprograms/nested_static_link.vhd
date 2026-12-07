-- SPDX-License-Identifier: Apache-2.0
--
-- Nested subprograms reading and writing the objects of the subprograms
-- that enclose them (IEEE 1076-2008 4.3: a subprogram body is a declarative
-- region; 12.1, 12.3: a nested subprogram sees the enclosing declarations;
-- 4.2.2.1: each call creates its own objects). Values: nvc 1.23.1 and Vivado
-- xsim 2025.2.1.
--
-- Cases: a nested procedure updating the enclosing procedure's integer,
-- string, array and record variables; a nested function reading them; a
-- sibling calling a sibling; a nested procedure inside a nested procedure
-- (depth 2) writing both enclosing frames and reading both enclosing
-- subprograms' formals; a recursive enclosing function
-- whose nested function reads the activation it belongs to (not the
-- innermost one); the same subprograms called from two processes.
package nested_static_link_pkg is
  type pair_t is record
    a : integer;
    b : integer;
  end record;
  type int_vec is array (natural range <>) of integer;
  procedure accumulate(n : in integer; total : out integer; text : out string;
                       sum : out integer; rec : out pair_t);
  impure function depth_sum(n : integer) return integer;
  procedure two_levels(seed : in integer; outer_out : out integer;
                       inner_out : out integer);
end package;

package body nested_static_link_pkg is
  procedure accumulate(n : in integer; total : out integer; text : out string;
                       sum : out integer; rec : out pair_t) is
    variable count : integer := 0;
    variable tag : string(1 to 4) := "....";
    variable cells : int_vec(0 to 3) := (others => 0);
    variable both : pair_t := (a => 0, b => 0);
    procedure bump(k : integer) is
    begin
      count := count + k;
      tag(1 + (k mod 4)) := character'val(character'pos('a') + k);
      cells(k mod 4) := cells(k mod 4) + k;
      both.a := both.a + 1;
      both.b := both.b + k;
    end procedure;
    impure function cells_sum return integer is
      variable s : integer := 0;
    begin
      for i in cells'range loop
        s := s + cells(i);
      end loop;
      return s;
    end function;
    procedure bump_twice(k : integer) is
    begin
      bump(k);
      bump(k + 1);
    end procedure;
  begin
    for i in 1 to n loop
      bump_twice(i);
    end loop;
    total := count;
    text := tag;
    sum := cells_sum;
    rec := both;
  end procedure;

  impure function depth_sum(n : integer) return integer is
    variable mine : integer := n * 10;
    impure function peek return integer is
    begin
      return mine;
    end function;
    variable below : integer := 0;
  begin
    if n > 0 then
      below := depth_sum(n - 1);
    end if;
    -- peek reads this activation's mine, after the deeper calls returned.
    return peek + below;
  end function;

  procedure two_levels(seed : in integer; outer_out : out integer;
                       inner_out : out integer) is
    variable outer_v : integer := seed;
    procedure middle(m : integer) is
      variable middle_v : integer := m;
      procedure inner is
      begin
        outer_v := outer_v * 2 + (seed mod 2);
        middle_v := middle_v + outer_v + m;
      end procedure;
    begin
      inner;
      inner;
      inner_out := middle_v;
    end procedure;
  begin
    middle(seed + 1);
    outer_out := outer_v;
  end procedure;
end package body;

use work.nested_static_link_pkg.all;
entity nested_static_link is
end entity;

-- Reports are "ctx <name>=<decimal digits>" (the runner's form): the string
-- as a weighted sum of its character codes, the record by field.
architecture test of nested_static_link is
  function code(s : string) return integer is
    variable r : integer := 0;
  begin
    for i in s'range loop
      r := r + i * character'pos(s(i));
    end loop;
    return r;
  end function;
begin
  first : process
    variable total, sum, o, i : integer;
    variable text : string(1 to 4);
    variable rec : pair_t;
  begin
    accumulate(3, total, text, sum, rec);
    report "ctx p1total=" & integer'image(total);
    report "ctx p1text=" & integer'image(code(text));
    report "ctx p1sum=" & integer'image(sum);
    report "ctx p1reca=" & integer'image(rec.a);
    report "ctx p1recb=" & integer'image(rec.b);
    report "ctx p1depth=" & integer'image(depth_sum(3));
    two_levels(3, o, i);
    report "ctx p1outer=" & integer'image(o);
    report "ctx p1inner=" & integer'image(i);
    wait;
  end process;

  second : process
    variable total, sum, o, i : integer;
    variable text : string(1 to 4);
    variable rec : pair_t;
  begin
    wait for 1 ns;
    accumulate(5, total, text, sum, rec);
    report "ctx p2total=" & integer'image(total);
    report "ctx p2text=" & integer'image(code(text));
    report "ctx p2sum=" & integer'image(sum);
    report "ctx p2reca=" & integer'image(rec.a);
    report "ctx p2recb=" & integer'image(rec.b);
    report "ctx p2depth=" & integer'image(depth_sum(1));
    two_levels(5, o, i);
    report "ctx p2outer=" & integer'image(o);
    report "ctx p2inner=" & integer'image(i);
    wait;
  end process;
end architecture;

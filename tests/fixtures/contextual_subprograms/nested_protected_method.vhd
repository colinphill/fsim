-- SPDX-License-Identifier: Apache-2.0
--
-- Subprograms nested in the methods of a protected type, reading and writing
-- the private variables of the object the method runs on (IEEE 1076-2008
-- 5.6.2) and the enclosing method's own variables and formals (12.1, 12.3),
-- for two objects of the type from two processes; a nested function reading
-- and deallocating the enclosing method's LINE (as UVVM func_cov_pkg's
-- return_and_deallocate), and a nested procedure writing the enclosing
-- procedure's inout LINE formal (16.4, 5.4.3); a nested procedure writing a
-- private variable and then calling a method of the same object that reads
-- it (the write is the object's state, 5.6.2); nested functions of a method
-- of an object holding a private protected object, one calling it (5.6.2).
-- Values: nvc 1.23.1 and Vivado
-- xsim 2025.2.1.
use std.textio.all;

package nested_protected_method_pkg is
  type int_vec is array (natural range <>) of integer;
  type tally_t is protected
    procedure bump(k : integer);
    impure function total return integer;
    impure function spread return integer;
    impure function describe return string;
  end protected;
  procedure append_pair(l : inout line; n : integer);
  -- A nested procedure writing a private variable, then calling another
  -- method of the same object, which reads it.
  type stepper_t is protected
    procedure step(k : integer);
    impure function get return integer;
  end protected;
  -- An object with a private variable of another protected type, and a
  -- method whose nested functions leave that object alone or call it.
  type counter_t is protected
    impure function next_value return integer;
  end protected;
  type owner_t is protected
    impure function twice return integer;
  end protected;
end package;

package body nested_protected_method_pkg is
  type tally_t is protected body
    variable count : integer := 0;
    variable hist : int_vec(0 to 3) := (others => 0);

    procedure bump(k : integer) is
      variable step : integer := k * 2;
      procedure note(i : integer) is
      begin
        hist(i mod 4) := hist(i mod 4) + step;
        count := count + 1;
      end procedure;
      impure function weight return integer is
      begin
        return count * 10 + step + k;
      end function;
    begin
      note(k);
      note(k + 1);
      step := weight;
      note(k + 2);
    end procedure;

    impure function total return integer is
      variable acc : integer := 0;
      impure function at(i : integer) return integer is
      begin
        return hist(i) * (i + 1);
      end function;
    begin
      for i in 0 to 3 loop
        acc := acc + at(i);
      end loop;
      return acc + count;
    end function;

    impure function spread return integer is
      impure function hi return integer is
        variable m : integer := hist(0);
      begin
        for i in 1 to 3 loop
          if hist(i) > m then
            m := hist(i);
          end if;
        end loop;
        return m;
      end function;
    begin
      return hi - hist(0);
    end function;

    impure function describe return string is
      variable v_line : line;
      impure function return_and_deallocate return string is
        constant C_RET : string := v_line.all;
      begin
        deallocate(v_line);
        return C_RET;
      end function;
    begin
      for i in 0 to 3 loop
        write(v_line, hist(i));
        if i < 3 then
          write(v_line, ',');
        end if;
      end loop;
      return return_and_deallocate;
    end function;
  end protected body;

  type stepper_t is protected body
    variable v : integer := 0;
    impure function get return integer is
    begin
      return v;
    end function;
    procedure step(k : integer) is
      variable seen : integer := 0;
      procedure bump_then_read is
      begin
        v := v + k;
        seen := get;
      end procedure;
    begin
      bump_then_read;
      v := v + seen * 100;
    end procedure;
  end protected body;

  type counter_t is protected body
    variable n : integer := 0;
    impure function next_value return integer is
    begin
      n := n + 1;
      return n;
    end function;
  end protected body;

  type owner_t is protected body
    variable c : counter_t;
    variable base : integer := 40;
    impure function twice return integer is
      variable acc : integer := 0;
      impure function plus(k : integer) return integer is
      begin
        return base + k;
      end function;
      impure function pull return integer is
      begin
        return c.next_value * 7;
      end function;
    begin
      acc := plus(1) + pull;
      acc := acc + plus(pull);
      base := base + acc;
      return acc;
    end function;
  end protected body;

  procedure append_pair(l : inout line; n : integer) is
    procedure add(k : integer) is
    begin
      write(l, k);
      write(l, ';');
    end procedure;
  begin
    add(n);
    add(n * 11);
  end procedure;
end package body;

use std.textio.all;
use work.nested_protected_method_pkg.all;

entity nested_protected_method is
end entity;

-- Reports are "ctx <name>=<decimal digits>" (the runner's form): a string
-- is reported as its length and a position-weighted character sum.
architecture sim of nested_protected_method is
  shared variable a : tally_t;
  shared variable b : tally_t;
  shared variable s : stepper_t;
  shared variable w : owner_t;
  function code(s : string) return integer is
    variable acc : integer := s'length * 1000;
  begin
    for i in s'range loop
      acc := acc + character'pos(s(i)) * (i - s'low + 1);
    end loop;
    return acc;
  end function;
begin
  first : process
  begin
    a.bump(1);
    a.bump(3);
    report "ctx atotal=" & integer'image(a.total);
    report "ctx aspread=" & integer'image(a.spread);
    report "ctx adesc=" & integer'image(code(a.describe));
    wait;
  end process;

  second : process
  begin
    wait for 1 ns;
    b.bump(2);
    report "ctx btotal=" & integer'image(b.total);
    report "ctx bspread=" & integer'image(b.spread);
    a.bump(5);
    report "ctx a2total=" & integer'image(a.total);
    report "ctx bdesc=" & integer'image(code(b.describe));
    wait;
  end process;
  third : process
    variable l : line;
  begin
    append_pair(l, 4);
    append_pair(l, 9);
    report "ctx pair=" & integer'image(code(l.all));
    s.step(3);
    s.step(5);
    report "ctx stepv=" & integer'image(s.get);
    report "ctx owner1=" & integer'image(w.twice);
    report "ctx owner2=" & integer'image(w.twice);
    deallocate(l);
    wait;
  end process;
end architecture;

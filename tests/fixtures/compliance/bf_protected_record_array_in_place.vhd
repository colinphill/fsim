-- fsim: top=bf_protected_record_array_in_place(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- A protected object's private array of records whose methods read and
-- write single fields of single elements (the kernel reads and writes them
-- in the object in place), with a nested method call on the same object
-- between two field writes, field writes of a string element, and methods
-- that copy whole elements and read the whole array. A plain array in the
-- process does the same work; the two must agree throughout.

entity bf_protected_record_array_in_place is
end entity;

architecture sim of bf_protected_record_array_in_place is
  type t_item is record
    name  : string(1 to 6);
    count : integer;
    flag  : boolean;
  end record;
  type t_items is array (0 to 63) of t_item;
  constant C_ITEM : t_item := (name => "......", count => 0, flag => false);

  type t_counts is protected
    procedure add(constant i : in natural; constant v : in integer);
    procedure bump_twice(constant i : in natural);
    procedure rename(constant i : in natural; constant c : in character);
    procedure swap(constant i : in natural; constant j : in natural);
    impure function count(constant i : in natural) return integer;
    impure function flag(constant i : in natural) return boolean;
    impure function tag(constant i : in natural) return character;
    impure function total return integer;
  end protected;

  type t_counts is protected body
    variable items : t_items := (others => C_ITEM);

    procedure add(constant i : in natural; constant v : in integer) is
    begin
      items(i).count := items(i).count + v;
      items(i).flag := items(i).count > 10;
    end procedure;

    procedure bump_twice(constant i : in natural) is
    begin
      items(i).count := items(i).count + 1;
      -- The same object's method between two field writes.
      add(i, 2);
      items(i).count := items(i).count * 2;
    end procedure;

    procedure rename(constant i : in natural; constant c : in character) is
    begin
      items(i).name(1) := c;
      items(i).name(6) := c;
    end procedure;

    procedure swap(constant i : in natural; constant j : in natural) is
      variable held : t_item;
    begin
      held := items(i);
      items(i) := items(j);
      items(j) := held;
    end procedure;

    impure function count(constant i : in natural) return integer is
    begin
      return items(i).count;
    end function;

    impure function flag(constant i : in natural) return boolean is
    begin
      return items(i).flag;
    end function;

    impure function tag(constant i : in natural) return character is
    begin
      return items(i).name(1);
    end function;

    impure function total return integer is
      variable sum : integer := 0;
    begin
      for k in items'range loop
        sum := sum + items(k).count;
      end loop;
      return sum;
    end function;
  end protected body;

  shared variable counts : t_counts;
begin
  process
    variable model : t_items := (others => C_ITEM);
    variable held  : t_item;
    variable sum   : integer;
    variable bad   : natural := 0;
    variable i, j  : natural;
  begin
    for round in 1 to 3000 loop
      i := (round * 7) mod 64;
      j := (round * 13 + 5) mod 64;
      case round mod 5 is
        when 0 =>
          counts.add(i, round mod 9 - 4);
          model(i).count := model(i).count + (round mod 9 - 4);
          model(i).flag := model(i).count > 10;
        when 1 =>
          counts.bump_twice(i);
          model(i).count := model(i).count + 1;
          model(i).count := model(i).count + 2;
          model(i).flag := model(i).count > 10;
          model(i).count := model(i).count * 2;
        when 2 =>
          counts.rename(i, character'val(65 + round mod 26));
          model(i).name(1) := character'val(65 + round mod 26);
          model(i).name(6) := character'val(65 + round mod 26);
        when 3 =>
          counts.swap(i, j);
          held := model(i);
          model(i) := model(j);
          model(j) := held;
        when others =>
          counts.add(j, -(round mod 3));
          model(j).count := model(j).count - (round mod 3);
          model(j).flag := model(j).count > 10;
      end case;
      -- Keep the counts small (the doubling).
      if model(i).count > 100000 or model(i).count < -100000 then
        counts.add(i, -model(i).count);
        model(i).count := 0;
        model(i).flag := false;
      end if;
      if counts.count(i) /= model(i).count or counts.flag(i) /= model(i).flag
        or counts.tag(i) /= model(i).name(1) or counts.count(j) /= model(j).count then
        bad := bad + 1;
      end if;
    end loop;
    sum := 0;
    for k in model'range loop
      sum := sum + model(k).count;
    end loop;
    if counts.total /= sum then
      bad := bad + 1;
    end if;
    if bad = 0 then
      report "PASS";
    else
      report "FAIL mismatches=" & integer'image(bad) severity error;
    end if;
    wait;
  end process;
end architecture;

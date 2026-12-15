-- fsim: top=bf_nine_valued_arena_elements(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Arrays of std_ulogic values held as variables keep all nine values of
-- each element (IEEE 1076-2008 16.7 std_ulogic; 6.4.2.3 variables): reads,
-- writes and whole-array copies of 'U', weak and don't-care elements, in a
-- process variable and in a protected type's private variable.
library ieee;
use ieee.std_logic_1164.all;

package bf_nine_valued_arena_elements_pkg is
  subtype byte_t is std_logic_vector(7 downto 0);
  type byte_array is array (0 to 7) of byte_t;
  type store is protected
    procedure put(index : natural; value : byte_t);
    impure function get(index : natural) return byte_t;
  end protected;
end package;

package body bf_nine_valued_arena_elements_pkg is
  type store is protected body
    variable bytes : byte_array := (others => (others => 'U'));
    procedure put(index : natural; value : byte_t) is
    begin
      bytes(index) := value;
    end procedure;
    impure function get(index : natural) return byte_t is
    begin
      return bytes(index);
    end function;
  end protected body;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use work.bf_nine_valued_arena_elements_pkg.all;

entity bf_nine_valued_arena_elements is
end entity;

architecture sim of bf_nine_valued_arena_elements is
  type bit_array is array (0 to 15) of std_logic;
  subtype wide_t is std_logic_vector(99 downto 0);
  type wide_array is array (0 to 3) of wide_t;
  shared variable shared_store : store;
  signal start : boolean := false;
begin
  start <= true after 1 ns;

  process
    variable bits : bit_array := (others => 'U');
    variable copy : bit_array;
    variable bytes : byte_array := (others => "UXLHWZ-1");
    variable element : std_logic;
    variable word : std_logic_vector(7 downto 0);
    variable wide : wide_array := (others => (others => 'U'));
    variable wide_word : wide_t;
    variable errors : natural := 0;
    procedure check(condition : boolean; what : natural) is
    begin
      if not condition then
        report "FAIL " & integer'image(what) severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    -- After initialization (IEEE 1076-2008 14.7.5.2): the work runs in a
    -- simulation cycle.
    wait until start;
    -- Initial 'U' elements read back as 'U'.
    for i in bits'range loop
      element := bits(i);
      check(element = 'U', 1);
    end loop;
    -- Each of the nine values written and read back.
    bits(0) := 'U'; bits(1) := 'X'; bits(2) := '0'; bits(3) := '1';
    bits(4) := 'Z'; bits(5) := 'W'; bits(6) := 'L'; bits(7) := 'H';
    bits(8) := '-';
    check(bits(0) = 'U', 2); check(bits(1) = 'X', 3);
    check(bits(2) = '0', 4); check(bits(3) = '1', 5);
    check(bits(4) = 'Z', 6); check(bits(5) = 'W', 7);
    check(bits(6) = 'L', 8); check(bits(7) = 'H', 9);
    check(bits(8) = '-', 10);
    -- A value moved through a variable keeps its kind.
    for i in 0 to 8 loop
      element := bits(i);
      bits(15 - i) := element;
    end loop;
    check(bits(15) = 'U' and bits(14) = 'X' and bits(10) = 'W' and bits(9) = 'L'
      and bits(8) = 'H' and bits(7) = 'H', 11);
    -- A whole-array copy keeps every element.
    copy := bits;
    for i in bits'range loop
      check(copy(i) = bits(i), 12);
    end loop;
    -- Vectors of nine values.
    word := bytes(3);
    check(word = "UXLHWZ-1", 13);
    bytes(5) := "HLWU-Z10";
    word := bytes(5);
    check(word = "HLWU-Z10", 14);
    check(bytes(5)(7) = 'H' and bytes(5)(4) = 'U', 15);
    -- Through a protected type.
    word := shared_store.get(2);
    check(word = "UUUUUUUU", 16);
    shared_store.put(2, "LHUW-XZ0");
    word := shared_store.get(2);
    check(word = "LHUW-XZ0", 17);
    -- Elements of more than 64 bits.
    wide_word := wide(2);
    check(wide_word(99) = 'U' and wide_word(0) = 'U' and wide_word(64) = 'U', 19);
    wide_word := (others => 'H');
    wide_word(70) := 'U';
    wide_word(3) := 'W';
    wide_word(65) := '-';
    wide(1) := wide_word;
    wide_word := (others => '0');
    wide_word := wide(1);
    check(wide_word(70) = 'U' and wide_word(3) = 'W' and wide_word(65) = '-'
      and wide_word(99) = 'H' and wide_word(0) = 'H', 20);
    wide(3)(80) := 'L';
    check(wide(3)(80) = 'L' and wide(3)(79) = 'U', 21);
    -- Strong values computed from weak ones.
    element := to_x01(bits(6));
    check(element = '0', 18);
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

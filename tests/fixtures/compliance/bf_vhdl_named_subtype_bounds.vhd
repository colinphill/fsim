-- SPDX-License-Identifier: Apache-2.0
-- fsim: top=bf_vhdl_named_subtype_bounds std=2008
-- The bounds of a declared array subtype are evaluated when its declaration
-- is elaborated (IEEE 1076-2008 14.4.2.3). Its objects, its aliases and its
-- own attributes have those bounds, whatever the variables named in them hold
-- later.
entity bf_vhdl_named_subtype_bounds is end entity;

architecture test of bf_vhdl_named_subtype_bounds is
  type numbers is array (natural range <>) of integer;

  procedure check(text : string; bits : bit_vector; list : numbers; first : integer) is
    variable n : integer := first;
    subtype text_range is string(n to n + 2);
    subtype bit_range is bit_vector(n + 2 downto n);
    subtype number_range is numbers(n to n + 2);
    alias text_alias : text_range is text;
    alias bit_alias : bit_range is bits;
    alias number_alias : number_range is list;
    variable text_copy : text_range := text;
    constant text_constant : text_range := text;
    variable bit_copy : bit_range := bits;
    variable visited : integer := 0;
  begin
    for step in 1 to 2 loop
      assert text_range'left = first and text_range'right = first + 2
        report "bounds of the string subtype" severity failure;
      assert text_range'length = 3 and text_range'low = first
        report "length of the string subtype" severity failure;
      assert bit_range'left = first + 2 and bit_range'high = first + 2
        and not bit_range'ascending
        report "bounds of the vector subtype" severity failure;
      assert number_range'right = first + 2
        report "bounds of the integer subtype" severity failure;
      assert text_alias(first + 1) = text(text'left + 1) and text_alias'left = first
        report "alias of a string" severity failure;
      assert bit_alias(first) = bits(bits'right) and bit_alias'left = first + 2
        report "alias of a vector" severity failure;
      assert number_alias(first + 2) = list(list'left + 2) and number_alias'left = first
        report "alias of an integer array" severity failure;
      assert text_copy(first + 1) = text(text'left + 1) and text_copy'left = first
        report "string variable" severity failure;
      assert text_constant(first to first + 1) = text(text'left to text'left + 1)
        report "string constant" severity failure;
      assert bit_copy(first) = bits(bits'right) and bit_copy'left = first + 2
        report "vector variable" severity failure;
      visited := 0;
      for i in text_range'range loop
        visited := visited + i;
      end loop;
      assert visited = 3 * first + 3 report "loop over the range" severity failure;
      n := 50;
    end loop;
  end procedure;
begin
  process
  begin
    wait for 1 ns;
    check("abc", "011", (7, 8, 9), 4);
    check("xyz", "100", (1, 2, 3), 11);
    report "PASS";
    wait;
  end process;
end architecture;

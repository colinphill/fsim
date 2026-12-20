-- fsim: top=bf_vhdl_constant_call_values std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A constant of an unconstrained type takes its index range from the value its default expression
-- gives (IEEE 1076-2008 5.3.2.2), and the expression is evaluated once, when the declaration is
-- elaborated (14.4.2.5): the uses of the constant do not call its function again.
package bf_vhdl_constant_call_values_texts is
  function letters(first : natural) return string;
end package;
package body bf_vhdl_constant_call_values_texts is
  function letters(first : natural) return string is
    variable result : string(first to first + 2) := "xyz";
  begin
    return result;
  end function;
end package body;

use work.bf_vhdl_constant_call_values_texts.all;
entity bf_vhdl_constant_call_values_part is
  generic (given : string := letters(5); first : natural);
  port (text : in string);
end entity;
architecture test of bf_vhdl_constant_call_values_part is
  constant joined : string := given & letters(1);
begin
  process
  begin
    assert given'left = first and given'length = 3 and given = "xyz" report "a generic" severity failure;
    assert given(first) = 'x' and given(first + 2) = 'z' report "an element of a generic" severity failure;
    assert given(first + 1 to first + 2) = "yz" report "a slice of a generic" severity failure;
    assert text'left = 4 and text = "xyz" report "a port" severity failure;
    assert joined = "xyzxyz" and joined'length = 6 report "a concatenation" severity failure;
    wait;
  end process;
end architecture;

use work.bf_vhdl_constant_call_values_texts.all;
entity bf_vhdl_constant_call_values is
end entity;
architecture test of bf_vhdl_constant_call_values is
  type counter is protected
    impure function next_value return integer;
  end protected;
  type counter is protected body
    variable count : integer := 0;
    impure function next_value return integer is
    begin
      count := count + 1;
      return count;
    end function;
  end protected body;
  shared variable calls : counter;

  impure function run_text return string is
  begin
    return "run " & integer'image(calls.next_value);
  end function;
  impure function bits return bit_vector is
    variable result : bit_vector(3 to 2 + calls.next_value) := (others => '1');
  begin
    return result;
  end function;
  function between(l, r : natural) return string is
    variable result : string(l to r) := (others => 'x');
  begin
    return result;
  end function;
  function empty return string is
  begin
    return "";
  end function;

  constant once : string := run_text;
  constant vector : bit_vector := bits;
  constant again : string := run_text;
  constant ranged : string := between(2, 4);
  constant copied : string := ranged;
  constant nothing : string := empty;
  constant text : string := letters(ranged'left + 5);
  signal sized : string(ranged'range);
  signal placed : string(4 to 6) := letters(1);
  alias named : string is text;
  alias renamed : string(1 to 3) is text;

  procedure expect_range(value : string; l, r : integer) is
  begin
    assert value'left = l and value'right = r report "an actual's range" severity failure;
  end procedure;
begin
  first : entity work.bf_vhdl_constant_call_values_part generic map (first => 5) port map (placed);
  second : entity work.bf_vhdl_constant_call_values_part generic map (text, 7) port map (text => placed);

  process
    variable steps : integer := 0;
  begin
    assert once = "run 1" and once = "run 1" report once severity failure;
    assert vector'left = 3 and vector'right = 4 and vector = "11" report "bits" severity failure;
    assert again = "run 3" report again severity failure;
    assert ranged'left = 2 and ranged'right = 4 and ranged'length = 3 report "ranged" severity failure;
    assert ranged(4) = 'x' and ranged = "xxx" report "ranged's value" severity failure;
    assert copied'left = 2 and copied = ranged report "copied" severity failure;
    assert nothing'length = 0 and nothing = "" report "nothing" severity failure;
    assert sized'left = 2 and sized'right = 4 report "sized" severity failure;
    assert text'left = 7 and text(8) = 'y' and text(8 to 9) = "yz" report "text" severity failure;
    assert named'left = 7 and named(9) = 'z' report "named" severity failure;
    assert renamed(2) = 'y' report "renamed" severity failure;
    for i in text'reverse_range loop
      assert text(i) = renamed(i - 6) report "an element" severity failure;
      steps := steps + i;
    end loop;
    assert steps = 24 report "the range" severity failure;
    expect_range(text, 7, 9);
    expect_range(ranged, 2, 4);
    expect_range(text(8 to 9), 8, 9);
    assert calls.next_value = 4 report "the functions ran again" severity failure;
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;

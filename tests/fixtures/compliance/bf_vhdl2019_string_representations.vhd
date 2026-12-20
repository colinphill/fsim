-- fsim: top=bf_vhdl2019_string_representations std=2019
-- SPDX-License-Identifier: Apache-2.0
-- TO_STRING and X'IMAGE of composite values: a STRING is its own string representation, an array of
-- character literals is the string of them, and any other array or record lists its elements in
-- parentheses (IEEE 1076-2019 5.7, 16.2.2, 16.3).
entity bf_vhdl2019_string_representations is
end entity;

architecture test of bf_vhdl2019_string_representations is
  type color is (red, green);
  type colors is array (natural range <>) of color;
  type digit is ('0', '1', '2');
  type digits is array (natural range <>) of digit;
  type item is record
    count : integer;
    name  : string(1 to 2);
    flags : boolean_vector(0 to 1);
  end record;

  function shown(v : integer_vector) return string is
  begin
    return to_string(v);
  end function;

  function shown(v : string) return string is
  begin
    return to_string(v) & v'image;
  end function;

  function shown(v : colors) return string is
  begin
    return to_string(v) & v'image;
  end function;

  function shown(v : digits) return string is
  begin
    return to_string(v) & v'image;
  end function;

  procedure check(actual, expected : string) is
  begin
    assert actual = expected report "got " & actual & " expected " & expected severity failure;
  end procedure;
begin
  process
    variable word    : string(1 to 5) := "hello";
    variable quotes  : string(3 to 5) := "a""b";
    variable numbers : integer_vector(1 to 3) := (1, -2, 3);
    variable falling : integer_vector(2 downto 1) := (7, 8);
    variable flags   : boolean_vector(0 to 1) := (true, false);
    variable times   : time_vector(0 to 1) := (5 ns, 0 ns);
    variable tints   : colors(1 to 2) := (green, red);
    variable marks   : digits(1 to 3) := "201";
    variable whole   : item := (4, "xy", (false, true));
    variable count   : natural := 2;
  begin
    for pass in 1 to 2 loop
      check(to_string(word), "hello");
      check(to_string(word(2 to 3)), "el");
      check(to_string(word & "!"), "hello!");
      check(word'image, """hello""");
      check(quotes'image, """a""""b""");
      check(to_string(quotes), "a""b");
      check(to_string(numbers), "(1,-2,3)");
      check(numbers'image, "(1,-2,3)");
      check(to_string(falling), "(7,8)");
      check(to_string(flags), "(true,false)");
      check(to_string(tints), "(green,red)");
      check(to_string(marks), "201");
      check(marks'image, """201""");
      check(to_string(whole), "(4,xy,(false,true))");
      check(whole'image, "(4,""xy"",(false,true))");
      check(shown(numbers), "(1,-2,3)");
      check(shown(numbers(1 to count)), "(1,-2)");
      check(shown(falling), "(7,8)");
      check(shown(numbers(1 to 0)), "()");
      check(shown(quotes), "a""b""a""""b""");
      check(shown(tints), "(green,red)(green,red)");
      check(shown(marks), "201""201""");
      assert times'image'length > 4 report "times " & times'image severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;

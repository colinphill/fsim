-- fsim: top=bf_vhdl_generate_parameter_through_local_constants(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Each iteration of a for generate has its own value of the generate
-- parameter (IEEE 1076-2008 11.8, 14.5.3), and so its own value of every
-- constant, subtype and function result computed from it in a process or
-- a subprogram declared in the body: no iteration takes another's.
entity bf_vhdl_generate_parameter_through_local_constants is end;
architecture sim of bf_vhdl_generate_parameter_through_local_constants is
  signal s : bit_vector(7 downto 0) := "10010110";
  signal by_function, by_literal, by_process, by_subtype, by_nested,
    by_operator : bit_vector(2 to 5);
  signal by_inner : bit_vector(0 to 7);
begin
  gg : for g in 2 to 5 generate
    function at_next(v : bit_vector(7 downto 0)) return bit is
      constant c : integer := g + 1;
    begin
      return v(c);
    end;
    -- An operator symbol designates a function like any name (4.5.2).
    function "-"(l, r : bit) return integer is
    begin
      return g;
    end;
    function width return natural is
      constant w : natural := g - 1;
    begin
      return w;
    end;
  begin
    by_function(g) <= at_next(s);
    by_literal(g) <= at_next("10010110");
    process (s)
      constant c : integer := g + 1;
    begin
      by_process(g) <= s(c);
    end process;
    process (s)
      subtype narrow is integer range 0 to g;
      variable count : natural := 0;
    begin
      count := 0;
      for i in narrow loop
        count := count + 1;
      end loop;
      by_subtype(g) <= '1' when count = g + 1 and narrow'high = g else '0';
    end process;
    process (s)
      function twice return integer is
        constant d : integer := 2 * width;
      begin
        return d;
      end;
    begin
      by_nested(g) <= '1' when twice = 2 * (g - 1) else '0';
    end process;
    process (s)
      constant k : integer := '1' - '0';
    begin
      by_operator(g) <= '1' when k = g else '0';
    end process;
    inner : for h in 0 to 1 generate
      process (s)
        constant c : integer := 2 * (g - 2) + h;
      begin
        by_inner(c) <= s((c + 1) mod 8);
      end process;
    end generate;
  end generate;

  process
  begin
    wait for 1 ns;
    assert by_function = "0100"
      report "by_function " & to_string(by_function) severity failure;
    assert by_literal = "0100"
      report "by_literal " & to_string(by_literal) severity failure;
    assert by_process = "0100"
      report "by_process " & to_string(by_process) severity failure;
    assert by_subtype = "1111"
      report "by_subtype " & to_string(by_subtype) severity failure;
    assert by_nested = "1111"
      report "by_nested " & to_string(by_nested) severity failure;
    assert by_operator = "1111"
      report "by_operator " & to_string(by_operator) severity failure;
    assert by_inner = "11010010"
      report "by_inner " & to_string(by_inner) severity failure;
    report "PASS";
    wait;
  end process;
end;

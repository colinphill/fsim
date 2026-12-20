-- fsim: top=bf_vhdl_constant_call_sensitivity std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The sensitivity set follows the names in an expression, not its value (IEEE 1076-2008 10.2): the actual of a call
-- whose result is a constant counts, and a static slice counts for its own elements only (its longest static prefix).
entity bf_vhdl_constant_call_sensitivity is end entity;
architecture sim of bf_vhdl_constant_call_sensitivity is
  type counts is protected
    impure function hit(i : integer; b : boolean) return bit;
    impure function runs(i : integer) return natural;
  end protected;
  type counts is protected body
    type list is array (0 to 15) of natural;
    variable n : list;
    impure function hit(i : integer; b : boolean) return bit is
    begin
      n(i) := n(i) + 1;
      return '1';
    end function;
    impure function runs(i : integer) return natural is begin return n(i); end function;
  end protected body;
  shared variable c : counts;
  signal clk : bit;
  signal v : bit_vector(3 downto 0);
  signal o : bit_vector(0 to 15);
  function yes(s : bit) return boolean is begin return true; end function;
  function yes(n : integer) return boolean is begin return true; end function;
  function bits(s : bit) return bit_vector is begin return "01"; end function;
  function three(s : bit) return integer is begin return 3; end function;
  function through(s : bit) return integer is begin return three(s); end function;
  function positive_size(n : integer) return boolean is begin return true; end function;
  function ones(s : bit_vector) return boolean is begin return s = "11"; end function;
  function ones_of(signal s : bit_vector) return boolean is begin return s = "11"; end function;
begin
  clk <= '1' after 5 ns, '0' after 10 ns;
  v <= "0010" after 2 ns, "0011" after 4 ns, "0111" after 6 ns, "1111" after 8 ns;
  o(0) <= c.hit(0, yes(clk));
  o(1) <= c.hit(1, yes(v(1)));
  o(2) <= c.hit(2, yes(v'length));
  process (all) begin o(3) <= c.hit(3, yes(clk) and true); end process;
  o(4) <= c.hit(4, bits(clk) = "01");
  process (all) begin o(5) <= c.hit(5, through(clk) = 3); end process;
  o(6) <= c.hit(6, v(1 downto 0) = "11");
  o(7) <= c.hit(7, ones(v(1 downto 0)));
  o(8) <= c.hit(8, ones_of(v(1 downto 0)));
  process (all) begin o(9) <= c.hit(9, ones(v(1 downto 0))); end process;
  with v(3 downto 2) select o(10) <= c.hit(10, true) when "11", c.hit(10, false) when others;
  o(11) <= c.hit(11, v = "1111");
  o(12) <= c.hit(12, yes(clk) and ones(v(3 downto 2)));
  o(13) <= c.hit(13, positive_size(v'length));
  o(14) <= c.hit(14, positive_size(v'length) and yes(v(0)));
  process
    type list is array (0 to 14) of natural;
    constant expected : list := (3, 2, 1, 3, 3, 3, 3, 3, 3, 3, 3, 5, 5, 1, 2);
  begin
    wait for 14 ns;
    for i in expected'range loop
      assert c.runs(i) = expected(i)
        report "statement " & integer'image(i) & " ran " & integer'image(c.runs(i)) & " times, expected "
          & integer'image(expected(i)) severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;

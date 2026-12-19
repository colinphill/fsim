-- fsim: top=bf_vhdl_2019_out_formal_range_names_earlier_formal(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- From VHDL-2019 a formal's subtype may name an earlier formal of its list
-- (IEEE 1076-2019 6.5.6.1). An out variable formal the procedure does not
-- assign copies back its subtype's leftmost value (14.6 b) 5), 6.4.2.3),
-- which each call's formals give.
entity bf_vhdl_2019_out_formal_range_names_earlier_formal is
end entity;

architecture sim of bf_vhdl_2019_out_formal_range_names_earlier_formal is
  type col is (red, green, blue, black, white);
  type iv is array (natural range <>) of integer;
  procedure q1(n : integer; o : out integer range n to 100) is begin end procedure;
  procedure q2(n : integer; o : out integer range n + 1 to 100) is begin end procedure;
  procedure q3(c : col; e : out col range c to white) is begin end procedure;
  procedure q4(a : iv; o : out integer range a'range) is begin end procedure;
  procedure q5(n : integer; o : out integer range 100 downto n) is begin end procedure;
begin
  process
    variable x : integer := -1;
    variable e : col := red;
    variable arr : iv(7 to 9) := (others => 0);
  begin
    q1(5, x);
    assert x = 5 report "q1(5) = " & integer'image(x) severity failure;
    q1(9, x);
    assert x = 9 report "q1(9) = " & integer'image(x) severity failure;
    q2(5, x);
    assert x = 6 report "q2(5) = " & integer'image(x) severity failure;
    q3(blue, e);
    assert e = blue report "q3(blue) = " & col'image(e) severity failure;
    q4(arr, x);
    assert x = 7 report "q4(7 to 9) = " & integer'image(x) severity failure;
    q5(3, x);
    assert x = 100 report "q5(3) = " & integer'image(x) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
-- nvc 1.x --std=2019 (12-19): keeps each actual (-1, red), against 14.6 b) 5).

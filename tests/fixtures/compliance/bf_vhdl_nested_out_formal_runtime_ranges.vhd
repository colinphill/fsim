-- fsim: top=bf_vhdl_nested_out_formal_runtime_ranges std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A scalar out formal starts at the left bound of its subtype in each call
-- (IEEE 1076-2008 6.4.2.3, 14.6 b) 5)): also when the procedure is declared
-- in a function and the range names that function's formal, directly or
-- through 'RANGE of one of its arrays.
entity bf_vhdl_nested_out_formal_runtime_ranges is
end entity;

architecture sim of bf_vhdl_nested_out_formal_runtime_ranges is
  type col is (red, green, blue, black, white);
  type ia is array (bit range <>) of integer;

  function by_formal(c : col) return col is
    variable v : col := white;
    procedure q(o : out col range c to white) is
    begin
    end procedure;
  begin
    q(v);
    return v;
  end function;

  function by_attribute(c : bit) return bit is
    variable la : ia(c to '1');
    procedure np(o : out bit range la'range) is
    begin
    end procedure;
    variable v : bit := '0';
  begin
    np(v);
    return v;
  end function;
begin
  process
    variable c : col := green;
  begin
    assert by_formal(green) = green and by_formal(black) = black
      report "FAIL formal " & col'image(by_formal(green)) severity failure;
    wait for 1 ns;
    c := blue;
    assert by_formal(c) = blue report "FAIL variable" severity failure;
    assert by_attribute('1') = '1' and by_attribute('0') = '0'
      report "FAIL attribute" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=bf_vhdl_numeric_bit_literal_elements std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.2, 9.3.3: a string literal is a value of NUMERIC_BIT's SIGNED and UNSIGNED types in a record or
-- array aggregate, as of any one-dimensional array of BIT.
library ieee;
use ieee.numeric_bit.all;

entity bf_vhdl_numeric_bit_literal_elements is
end entity;

architecture sim of bf_vhdl_numeric_bit_literal_elements is
  type fields is record
    u : unsigned(3 downto 0);
    s : signed(3 downto 0);
    n : integer;
  end record;
  type table is array (natural range <>) of unsigned(3 downto 0);
  constant c : fields := ("1010", "1110", 3);
  constant t : table := ("0001", "0010", x"C");
begin
  process
    variable v : fields;
  begin
    v := (u => "0110", s => "0111", n => 1);
    wait for 1 ns;
    v.u := v.u + 1;
    assert c.u = 10 and c.s = -2 and v.u = 7 and v.s = 7 report "record" severity failure;
    assert t(0) = 1 and t(1) = 2 and t(2) = 12 report "array" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

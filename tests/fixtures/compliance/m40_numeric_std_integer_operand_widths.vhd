-- fsim: top=m40_numeric_std_integer_operand_widths(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- NUMERIC_STD arithmetic with one vector and one integer operand (IEEE
-- 1076-2008 16.8.5.3): "+" and "-" return a vector of L'LENGTH (or
-- R'LENGTH) elements, the integer converted to that length; "*" returns
-- 2*L'LENGTH elements of the integer truncated to L'LENGTH; "/", "rem"
-- and "mod" return the vector operand's length ("/"(INTEGER; SIGNED)
-- divides in MAXIMUM(SIGNED_NUM_BITS(L), R'LENGTH) bits, so -512 / -1
-- with a 10-bit divisor overflows to -512). The result is never as wide
-- as INTEGER.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity m40_numeric_std_integer_operand_widths is end;
architecture a of m40_numeric_std_integer_operand_widths is
  signal u : unsigned(3 downto 0) := "0101";
  signal s : signed(3 downto 0) := "0101";
  signal m : signed(3 downto 0) := "1000";
  signal w : unsigned(19 downto 0) := (others => '1');
  signal n1 : signed(9 downto 0) := (others => '1');
  signal p3 : signed(3 downto 0) := "0011";
begin
  process
    variable ok : boolean := true;
    procedure check(name, got, want : string) is
    begin
      if got /= want then
        report name & " = " & got & ", expected " & want severity warning;
        ok := false;
      end if;
    end procedure;
  begin
    wait for 1 ns;
    check("u+2", to_string(u + 2), "0111");
    check("2+u", to_string(2 + u), "0111");
    check("u-2", to_string(u - 2), "0011");
    check("7-u", to_string(7 - u), "0010");
    check("u*2", to_string(u * 2), "00001010");
    check("u*17", to_string(u * 17), "00000101");
    check("u/2", to_string(u / 2), "0010");
    check("u rem 2", to_string(u rem 2), "0001");
    check("u mod 3", to_string(u mod 3), "0010");
    check("s+2", to_string(s + 2), "0111");
    check("2-s", to_string(2 - s), "1101");
    check("s*2", to_string(s * 2), "00001010");
    check("s/2", to_string(s / 2), "0010");
    check("m/(-1)", to_string(m / (-1)), "1000");
    check("(-512)/n1", to_string((-512) / n1), "1000000000");
    check("-(7/p3)", to_string(-(7 / p3)), "1110");
    check("7/m", to_string(7 / m), "0000");
    check("resize(u+15,8)", to_string(resize(u + 15, 8)), "00000100");
    check("resize(s+4,8)", to_string(resize(s + 4, 8)), "11111001");
    check("(u+12)=1", boolean'image((u + 12) = 1), "true");
    check("w+1", to_string(w + 1), "00000000000000000000");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end;

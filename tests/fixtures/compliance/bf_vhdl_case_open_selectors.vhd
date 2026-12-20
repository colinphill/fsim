-- SPDX-License-Identifier: Apache-2.0
-- fsim: top=bf_vhdl_case_open_selectors std=2008
-- A case expression of an array type whose subtype is not locally static
-- (IEEE 1076-2008 10.9): its choices have one length, and the value's length
-- is compared with it only when the statement runs.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_case_open_selectors_leaf is
  generic (name : string := "fast"; code : bit_vector := "10");
  port (which : out natural; by_code : out natural);
end entity;

architecture rtl of bf_vhdl_case_open_selectors_leaf is
begin
  process
  begin
    case name is
      when "fast" => which <= 1;
      when "slow" => which <= 2;
      when others => which <= 3;
    end case;
    case code is
      when "01" => by_code <= 1;
      when "10" => by_code <= 2;
      when others => by_code <= 3;
    end case;
    wait;
  end process;
end architecture;

entity bf_vhdl_case_open_selectors is end entity;

library ieee;
use ieee.std_logic_1164.all;

architecture test of bf_vhdl_case_open_selectors is
  signal a, b, c, d : natural;

  function of_bits(v : bit_vector) return natural is
  begin
    case v is
      when "01" => return 1;
      when "10" | "11" => return 2;
      when others => return 3;
    end case;
  end function;

  function of_logic(v : std_logic_vector) return natural is
  begin
    case v is
      when "0Z1" => return 1;
      when "1--" => return 2;
      when others => return 3;
    end case;
  end function;

  function of_text(v : string) return natural is
  begin
    case v is
      when "ab" => return 1;
      when "cd" | "ef" => return 2;
      when others => return 3;
    end case;
  end function;

  function any_text(v : string) return natural is
  begin
    case v is
      when others => return v'length;
    end case;
  end function;

  -- A choice list for each width: only the arm that runs has to fit.
  function by_width(v : bit_vector) return natural is
  begin
    if v'length = 2 then
      case v is
        when "11" => return 1;
        when others => return 2;
      end case;
    else
      case v is
        when "111" => return 3;
        when others => return 4;
      end case;
    end if;
  end function;

  function letters(first : natural) return string is
    variable result : string(first to first + 1) := "cd";
  begin
    return result;
  end function;

  function of_call(first : natural) return natural is
  begin
    case letters(first) is
      when "ab" => return 1;
      when "cd" => return 2;
      when others => return 3;
    end case;
  end function;
begin
  defaults : entity work.bf_vhdl_case_open_selectors_leaf port map (a, b);
  given : entity work.bf_vhdl_case_open_selectors_leaf
    generic map ("slow", "01") port map (c, d);

  process
    variable pair : bit_vector(5 downto 4) := "10";
    variable text : string(3 to 4) := "ef";
  begin
    wait for 1 ns;
    assert a = 1 and b = 2 report "default generics" severity failure;
    assert c = 2 and d = 1 report "given generics" severity failure;
    assert of_bits("01") = 1 report "bits 01" severity failure;
    assert of_bits(pair) = 2 report "bits 10" severity failure;
    assert of_bits("00") = 3 report "bits 00" severity failure;
    assert of_logic("0Z1") = 1 report "logic 0Z1" severity failure;
    assert of_logic("1--") = 2 report "logic 1--" severity failure;
    assert of_logic("101") = 3 report "logic 101" severity failure;
    assert of_text("ab") = 1 report "text ab" severity failure;
    assert of_text(text) = 2 report "text ef" severity failure;
    assert of_text("xy") = 3 report "text xy" severity failure;
    assert any_text("") = 0 and any_text("abc") = 3 report "others alone" severity failure;
    assert by_width("11") = 1 and by_width("10") = 2 report "width 2" severity failure;
    assert by_width("111") = 3 and by_width("110") = 4 report "width 3" severity failure;
    assert of_call(7) = 2 report "a call" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.9, 9.4.2 e): a case choice is locally static; a call of
-- the user function F is not, even as an actual of NUMERIC_STD.TO_SIGNED.
library ieee;
use ieee.numeric_std.all;
entity vhdl_case_choice_user_function is
end entity;

architecture a of vhdl_case_choice_user_function is
  function f(x : integer) return integer is
  begin
    return x;
  end function;
  constant amount : integer := 1;
  signal sel : signed(7 downto 0);
begin
  process
  begin
    case sel is
      when to_signed(f(amount), 8) => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;

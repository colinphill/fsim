-- fsim: top=vhdl_to_string_character_literal_array(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.4 and 16.3: in VHDL-2008 TO_STRING is implicitly
-- declared for a one-dimensional array type whose element type is a
-- character type that contains only character literals (BIT_VECTOR), not
-- for STRING (CHARACTER also has identifier literals such as NUL; STANDARD
-- declares no TO_STRING of STRING before 1076-2019). With no other such
-- array type visible, TO_STRING(x"A" & "01") and TO_STRING("0110") have the
-- one interpretation BIT_VECTOR (9.3.2, 12.5). Values confirmed on Vivado
-- xsim 2025.2.1.
entity vhdl_to_string_character_literal_array is
end entity;

architecture sim of vhdl_to_string_character_literal_array is
begin
  process
    variable failures : natural := 0;
  begin
    if to_string(x"A" & "01") /= "101001" then failures := failures + 1; end if;
    if to_string("0110") /= "0110" then failures := failures + 1; end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;

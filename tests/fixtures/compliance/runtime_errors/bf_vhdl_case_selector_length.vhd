-- fsim-expect-run: top=bf_vhdl_case_selector_length std=2008
-- fsim-expect-text: the case expression does not have the length 2 of its choices
-- SPDX-License-Identifier: Apache-2.0
-- It is an error when the value of a case expression whose subtype is not
-- locally static has another length than the choices (IEEE 1076-2008 10.9).
entity bf_vhdl_case_selector_length is end entity;

architecture test of bf_vhdl_case_selector_length is
  function of_text(v : string) return natural is
  begin
    case v is
      when "ab" => return 1;
      when others => return 3;
    end case;
  end function;
begin
  process
    variable text : string(1 to 3) := "abc";
  begin
    wait for 1 ns;
    report integer'image(of_text(text(1 to 2)));
    report integer'image(of_text(text));
    wait;
  end process;
end architecture;

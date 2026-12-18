-- fsim: top=bf_vhdl_control_character_concatenation(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A CHARACTER operand of a concatenation is one element of the result
-- (IEEE 1076-2008 9.2.5), a control character too: `character'val(1)`
-- became its image "soh", so a STRING(1 to 3) initialized from three
-- characters failed its length check.
entity bf_vhdl_control_character_concatenation is
end entity;

architecture sim of bf_vhdl_control_character_concatenation is
  function len(s : string) return natural is
  begin
    return s'length;
  end function;
begin
  process
    variable errors : natural := 0;
    variable h3 : string(1 to 3)
      := character'val(65) & character'val(0) & character'val(66);
    variable k : integer := 1;
    variable c : character := character'val(10);
    variable s : string(1 to 4);

    procedure check(what : string; got, want : integer) is
    begin
      if got /= want then
        report what & ": got " & integer'image(got) & ", expected "
          & integer'image(want) severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    check("h3 1", character'pos(h3(1)), 65);
    check("h3 2", character'pos(h3(2)), 0);
    check("h3 3", character'pos(h3(3)), 66);
    check("run-time code length", len(character'val(65) & character'val(k)), 2);
    s := "[" & character'val(k) & c & "]";
    check("s 2", character'pos(s(2)), 1);
    check("s 3", character'pos(s(3)), 10);
    check("s 4", character'pos(s(4)), character'pos(']'));
    s := "a" & character'val(127) & character'val(159) & "b";
    check("del", character'pos(s(2)), 127);
    check("c159", character'pos(s(3)), 159);
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

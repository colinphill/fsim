-- fsim: top=bf_vhdl_standard_literal_homographs std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An enumeration type may declare literals that also exist in package STANDARD. Both are visible
-- (IEEE 1076-2008 12.4: each overloads the other), and the context decides between them (12.5).
entity bf_vhdl_standard_literal_homographs is
end entity;
architecture test of bf_vhdl_standard_literal_homographs is
  type control is (idle, stx, soh, etx);
  type outcome is (good, error, failure);
  constant frame : string(1 to 2) := (stx, etx);
  constant joined : string := "a" & stx & soh;
  signal filled : string(1 to 2) := (others => etx);

  function code(c : character) return integer is
  begin
    return character'pos(c);
  end function;
  function code(c : control) return integer is
  begin
    return 100 + control'pos(c);
  end function;
  function only_character(c : character) return integer is
  begin
    return character'pos(c);
  end function;
begin
  process
    variable c : character;
    variable state : control;
    variable text : string(1 to 2);
    variable result : outcome;
    variable level : severity_level;
  begin
    assert frame(1) = character'val(2) and frame(2) = character'val(3)
      report "a constant's aggregate" severity error;
    assert joined(2) = character'val(2) and joined(3) = character'val(1)
      report "a concatenation" severity error;
    assert filled(2) = character'val(3) report "a signal's aggregate" severity error;
    text := (stx, etx);
    assert text = frame report "an assigned aggregate" severity error;
    text := stx & soh;
    assert text = joined(2 to 3) report "an assigned concatenation" severity error;
    text(1) := etx;
    c := stx;
    state := stx;
    assert character'pos(text(1)) = 3 and character'pos(c) = 2 report "a character" severity error;
    assert control'pos(state) = 1 report "a control" severity error;
    assert c = stx and state = stx report "both types compared" severity error;
    assert only_character(soh) = 1 report "an actual" severity error;
    assert code(control'(soh)) = 102 and code(character'(soh)) = 1 report "qualified" severity error;
    case c is
      when soh => report "wrong choice" severity error;
      when stx => null;
      when others => report "no choice" severity error;
    end case;
    case state is
      when stx => null;
      when others => report "no choice of control" severity error;
    end case;
    result := error;
    level := error;
    assert outcome'pos(result) = 1 and severity_level'pos(level) = 2 report "levels" severity failure;
    level := failure;
    assert severity_level'pos(level) = 3 and level /= error report "failure" severity failure;
    report "a message of STANDARD's level" severity note;
    report "PASS";
    wait;
  end process;
end architecture;

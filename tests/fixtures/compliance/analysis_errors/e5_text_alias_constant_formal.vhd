-- fsim-expect: FSIM-ELAB-VHFILE-016 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.2, 6.6.3: a formal of a file type is of class file; a
-- constant formal whose type mark is an alias of STD.TEXTIO.TEXT is an
-- error. TEXT is known by the declaration analysis stored for the mark.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-3337).
entity e5_text_alias_constant_formal is
end entity;

architecture a of e5_text_alias_constant_formal is
  alias tx is std.textio.text;
  function f(c : tx) return integer is
  begin
    return 1;
  end function;
begin
end architecture;

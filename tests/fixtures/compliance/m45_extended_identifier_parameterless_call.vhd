-- fsim: top=m45_extended_identifier_parameterless_call(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4, 8.3: `f` and `\f\` are different identifiers, so
-- `f.x` selects element x of the result of the parameterless function f
-- even with a signal \f\ declared (F-K-V162: the parser's classification
-- sets were keyed by the decoded name and took f.x for a selected name of
-- the signal). Verified on Vivado xsim 2025.2.1: call=9 sig=1, PASS.
entity m45_extended_identifier_parameterless_call is
end entity;

architecture a of m45_extended_identifier_parameterless_call is
  type r is record
    x : integer;
  end record;
  function f return r is
  begin
    return (x => 9);
  end function;
  signal \f\ : r := (x => 1);
begin
  process
  begin
    assert f.x = 9 report "f.x = " & integer'image(f.x) severity failure;
    assert \f\.x = 1 report "\f\.x = " & integer'image(\f\.x) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

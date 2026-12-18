-- fsim: top=bf_vhdl_alias_view_bound_elaborated_once(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- The subtype indication of an alias declaration is elaborated once, when
-- the alias is (IEEE 1076-2008 14.4.2.6, 14.4.2.1): an impure function in a
-- bound of its index range is called once per elaboration, also when the
-- alias's length must be checked against its object's (6.6.2 c) 2)) (audit
-- r44 F2: the check evaluated the bounds a second time).
-- 14.4.2.6: the check is of "the subtype associated with the alias" the
-- elaboration of its subtype indication established. nvc 1.16 evaluates
-- the bound a second time for the check ("first call: 2 bound
-- evaluations"); Vivado xsim 2025.2.1 stops with SIGSEGV.
entity bf_vhdl_alias_view_bound_elaborated_once is
end entity;

architecture sim of bf_vhdl_alias_view_bound_elaborated_once is
begin
  process
    variable calls : integer := 0;
    impure function nxt return integer is
    begin
      calls := calls + 1;
      return 0;
    end function;
    procedure view(v : string; c : out character) is
      alias a : string(nxt + 1 to v'length) is v;
    begin
      c := a(a'left);
    end procedure;
    variable s : string(1 to 8) := "abcdefgh";
    variable c : character;
  begin
    view(s, c);
    assert calls = 1 report "first call: " & integer'image(calls) & " bound evaluations"
      severity failure;
    assert c = 'a' report "first call: element" severity failure;
    view(s(3 to 5), c);
    assert calls = 2 report "second call: " & integer'image(calls) & " bound evaluations"
      severity failure;
    assert c = 'c' report "second call: element" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

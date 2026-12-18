-- fsim: top=bf_vhdl_string_slice_of_runtime_slice(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice of a slice is indexed by the inner slice's own index range
-- (IEEE 1076-2008 8.5): `va(k + 1 to 5)(3 to 4)` with k = 1 is "cd". With
-- the inner slice's bounds known only at run time the outer slice was
-- positioned as if the inner slice ran from 1 ("de").
entity bf_vhdl_string_slice_of_runtime_slice is
end entity;

architecture sim of bf_vhdl_string_slice_of_runtime_slice is
begin
  process
    variable errors : natural := 0;
    variable va : string(1 to 6) := "abcdef";
    variable vd : string(6 downto 1) := "abcdef";
    variable k : integer := 1;

    procedure check(what, got, want : string) is
    begin
      if got /= want then
        report what & ": got '" & got & "', expected '" & want & "'"
          severity error;
        errors := errors + 1;
      end if;
    end procedure;
  begin
    check("run-time inner left", va(k + 1 to 5)(3 to 4), "cd");
    check("run-time inner and outer", va(k + 1 to 5)(k + 2 to 4), "cd");
    check("run-time inner right", va(2 to k + 4)(2 to 3), "bc");
    check("descending", vd(5 downto k + 1)(4 downto 3), "cd");
    check("null outer", va(k + 1 to 5)(4 to 3), "");
    check("static inner", va(2 to 5)(3 to 4), "cd");
    k := 2;
    check("after k changes", va(k + 1 to 5)(4 to 5), "de");
    if errors = 0 then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

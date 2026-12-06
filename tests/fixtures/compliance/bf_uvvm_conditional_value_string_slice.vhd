-- fsim: top=bf_uvvm_conditional_value_string_slice(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.3, 8.5: a conditional variable assignment to a slice
-- of run-time bounds of a STRING formal whose bounds come from its actual
-- (`r(nn + 1 to 2 * nn) := "TTTT" when bb else "FFFF"`). It is the
-- assignment of the value its first true condition selects; the
-- selected value's length matches the slice. nvc 1.23.1 PASS; Vivado xsim
-- 2025.2.1 PASS.
entity bf_uvvm_conditional_value_string_slice is
end entity;

architecture t of bf_uvvm_conditional_value_string_slice is
  procedure run(constant n : in natural; constant bb : in boolean; variable r : out string) is
    variable nn : natural := n;
  begin
    r := (r'range => 'x');
    r(nn + 1 to 2 * nn) := "TTTT" when bb else "FFFF";
    r(1 to nn) := "abcd" when not bb else "ab" & "CD" when nn = 4 else "zzzz";
  end procedure;
begin
  process
    variable r : string(1 to 8);
  begin
    run(4, true, r);
    assert r = "abCDTTTT" report "FAIL true: " & r severity failure;
    run(4, false, r);
    assert r = "abcdFFFF" report "FAIL false: " & r severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=be_h6_s11_nested_record_ext(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 8.3, 5.3.3: selected names through extended record
-- element names, nested and under an index, read and assigned (gate BE H6
-- LRM-risk probe s11). Vivado xsim 2025.2.1 prints the same values.
entity be_h6_s11_nested_record_ext is end entity;
architecture t of be_h6_s11_nested_record_ext is
  type inner is record \A.b\ : integer; c : integer; \D\ : integer; end record;
  type outer is record \E.f\ : inner; g : inner; h : integer; end record;
  type arr is array (0 to 1) of outer;
  signal s : outer := (\E.f\ => (\A.b\ => 1, c => 2, \D\ => 3), g => (\A.b\ => 4, c => 5, \D\ => 6), h => 7);
  signal a : arr := (others => ((\A.b\ => 11, c => 12, \D\ => 13), (\A.b\ => 14, c => 15, \D\ => 16), 17));
begin
  process
    variable v : outer;
  begin
    v := s;
    v.\E.f\.c := 22;
    v.g.\A.b\ := 44;
    wait for 1 ns;
    if s.\E.f\.\A.b\ = 1 and s.\E.f\.c = 2 and s.\E.f\.\D\ = 3
       and s.g.\A.b\ = 4 and s.g.c = 5 and s.h = 7
       and a(1).\E.f\.c = 12 and a(0).g.\D\ = 16
       and v.\E.f\.c = 22 and v.g.\A.b\ = 44 and v.\E.f\.\A.b\ = 1 then
      report "PASS";
    else
      report "FAIL: s=" & integer'image(s.\E.f\.\A.b\) & "," & integer'image(s.\E.f\.c)
        & "," & integer'image(s.\E.f\.\D\) & "," & integer'image(s.g.\A.b\)
        & "," & integer'image(s.g.c) & "," & integer'image(s.h)
        & " a=" & integer'image(a(1).\E.f\.c) & "," & integer'image(a(0).g.\D\)
        & " v=" & integer'image(v.\E.f\.c) & "," & integer'image(v.g.\A.b\)
        & "," & integer'image(v.\E.f\.\A.b\);
    end if;
    wait;
  end process;
end architecture;

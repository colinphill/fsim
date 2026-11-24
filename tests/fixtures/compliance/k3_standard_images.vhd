-- fsim: top=k3_standard_images(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.7, 16.2.2: TO_STRING and T'IMAGE of values of the
-- STD.STANDARD types BOOLEAN, CHARACTER, SEVERITY_LEVEL, FILE_OPEN_KIND and
-- TIME. An identifier images in lowercase, a character literal in
-- apostrophes for 'IMAGE and as itself for TO_STRING, a TIME value in the
-- resolution limit (5.2.4.2; 1 fs here). A subtype images as its base
-- type; an alias of a STANDARD TO_STRING or TO_HSTRING (6.6.3) and an
-- expanded name of one call that function.
entity k3_standard_images is
end entity;

architecture a of k3_standard_images is
  signal sb : boolean := true;
  signal sk : file_open_kind := append_mode;
  subtype sev is severity_level;
  alias img is to_string [integer return string];
  alias hx is to_hstring [bit_vector return string];
begin
  process
    variable b  : boolean := false;
    variable c  : character := 'q';
    variable n  : character := nul;
    variable s  : severity_level := error;
    variable k  : file_open_kind := write_mode;
    variable st : file_open_status := name_error;
    variable t  : time := 5 ns;
    variable d  : delay_length := 3 ps;
    variable sv : sev := warning;
    variable bv : bit_vector(7 downto 0) := x"a5";
  begin
    assert boolean'image(b) = "false" report "boolean'image" severity failure;
    assert to_string(b) = "false" report "to_string boolean" severity failure;
    assert boolean'image(sb) = "true" report "boolean'image signal" severity failure;
    assert to_string(sb) = "true" report "to_string boolean signal" severity failure;
    assert character'image(c) = "'q'" report "character'image" severity failure;
    assert to_string(c) = "q" report "to_string character" severity failure;
    assert character'image(n) = "nul" report "character'image nul" severity failure;
    assert severity_level'image(s) = "error" report "severity_level'image" severity failure;
    assert to_string(s) = "error" report "to_string severity_level" severity failure;
    assert file_open_kind'image(k) = "write_mode" report "file_open_kind'image" severity failure;
    assert to_string(k) = "write_mode" report "to_string file_open_kind" severity failure;
    assert to_string(sk) = "append_mode" report "to_string file_open_kind signal" severity failure;
    assert file_open_status'image(st) = "name_error" report "file_open_status'image" severity failure;
    assert time'image(t) = "5000000 fs" report "time'image" severity failure;
    assert to_string(t) = "5000000 fs" report "to_string time" severity failure;
    assert delay_length'image(d) = "3000 fs" report "delay_length'image" severity failure;
    assert to_string(d) = "3000 fs" report "to_string delay_length" severity failure;
    assert sev'image(sv) = "warning" report "subtype sev'image" severity failure;
    assert to_string(sv) = "warning" report "to_string subtype sev" severity failure;
    assert img(42) = "42" report "alias of to_string" severity failure;
    assert hx(bv) = "A5" report "alias of to_hstring" severity failure;
    assert std.standard.to_string(false) = "false"
      report "expanded std.standard.to_string" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

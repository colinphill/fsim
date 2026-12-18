-- fsim: top=bf_vhdl_alias_view_range_attribute_slice(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice of an alias declared with a subtype indication by a range
-- attribute (8.5) selects the elements of the alias's view (6.6.2): the
-- range attribute is a discrete range, not an index.
entity bf_vhdl_alias_view_range_attribute_slice is
end entity;

architecture sim of bf_vhdl_alias_view_range_attribute_slice is
begin
  process
    constant r24 : string(2 to 4) := "XYZ";
    constant r42 : bit_vector(4 downto 2) := "000";
    variable vv : string(1 to 8) := "abcdefgh";
    variable ww : string(11 to 18) := "abcdefgh";
    variable bv : bit_vector(1 to 8) := "10110100";
    variable bd : bit_vector(7 downto 0) := "10110100";
    alias af : string(1 to 8) is vv;
    alias aw : string(1 to 8) is ww;
    alias ab : bit_vector(1 to 8) is bv;
    alias ad : bit_vector(8 downto 1) is bd;
    variable ok : boolean := true;
    procedure check(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got " & got & " want " & want severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check("string view", af(r24'range), "bcd");
    check("offset view", aw(r24'range), "bcd");
    check("offset view left", integer'image(aw(r24'range)'left), "2");
    check("whole view range", af(af'range), "abcdefgh");
    check("bit view", to_string(ab(r24'range)), "011");
    check("bit downto view", to_string(ad(r42'range)), "010");
    check("bit downto view left", integer'image(ad(r42'range)'left), "4");
    check("bit downto view reverse", to_string(ad(r24'reverse_range)), "010");
    af(r24'range) := "PQR";
    check("string target", vv, "aPQRefgh");
    aw(r24'range) := "pqr";
    check("offset target", ww, "apqrefgh");
    ab(r24'range) := "100";
    check("bit target", to_string(bv), "11000100");
    ad(r42'range) := "111";
    check("bit downto target", to_string(bd), "10111110");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

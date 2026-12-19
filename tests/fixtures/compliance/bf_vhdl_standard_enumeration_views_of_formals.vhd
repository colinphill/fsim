-- fsim: top=bf_vhdl_standard_enumeration_views_of_formals(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A view (an alias with a subtype indication, IEEE 1076-2008 6.6.2) of an
-- inout formal or a constant indexed by a STD.STANDARD enumeration type
-- (CHARACTER, SEVERITY_LEVEL) names elements by position, in either
-- direction (8.4). A SEVERITY_LEVEL value known only at run time indexes an
-- inout formal (8.4). The bound of an array indexed by a subtype of BIT is
-- a BIT (16.2.3), and the image of a non-graphic CHARACTER bound is its
-- name (5.7, 16.2.2).
entity bf_vhdl_standard_enumeration_views_of_formals is end;
architecture sim of bf_vhdl_standard_enumeration_views_of_formals is
  type charr is array (character range <>) of integer;
  type sevarr is array (severity_level range <>) of integer;
  subtype sbit is bit;
  type sbarr is array (sbit range <>) of integer;

  constant co : charr('b' to 'd') := (10, 20, 30);
  alias cv : charr('d' downto 'b') is co;

  procedure on_character(w : inout charr; got : out integer) is
    alias aw : charr('c' downto 'b') is w;
  begin
    got := aw('c') * 10 + aw'length;
    aw('b') := 5;
  end;

  procedure on_severity(w : inout sevarr; s : severity_level; got : out integer) is
    alias aw : sevarr(warning to failure) is w;
  begin
    got := aw(s);
    aw(s) := 0;
  end;

  function bounds(w : sbarr) return bit_vector is
  begin
    return w'left & w'right;
  end;

  function high_image(lo : character) return string is
    variable w : charr(lo to character'val(128));
  begin
    return character'image(w'right) & character'image(w'left);
  end;
begin
  process
    variable c : charr('x' to 'y') := (7, 8);
    variable sv : sevarr(note to error) := (1, 2, 3);
    variable sb : sbarr('0' to '1');
    variable got : integer;
  begin
    assert cv('b') = 30 and cv('d') = 10 report "constant view " & integer'image(cv('b'))
      severity failure;
    on_character(c, got);
    assert got = 72 and c = (7, 5) report "on_character " & integer'image(got) severity failure;
    on_severity(sv, failure, got);
    assert got = 3 and sv = (1, 2, 0) report "on_severity " & integer'image(got) severity failure;
    assert bounds(sb) = "01" and bounds(sb)'length = 2
      report "bounds length " & integer'image(bounds(sb)'length) severity failure;
    assert high_image(nul) = "c128nul" report "high_image " & high_image(nul) severity failure;
    report "PASS";
    wait;
  end process;
end;

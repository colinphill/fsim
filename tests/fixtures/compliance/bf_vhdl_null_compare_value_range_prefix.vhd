-- fsim: top=bf_vhdl_null_compare_value_range_prefix(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice compared with a null array (IEEE 1076-2008 9.2.3) whose prefix is
-- a constant of an unconstrained subtype, its range from its value
-- (5.3.2.2), or an alias whose range run time gives.
entity bf_vhdl_null_compare_value_range_prefix is
end entity;

architecture sim of bf_vhdl_null_compare_value_range_prefix is
  subtype T is bit_vector;
  type int_array is array (natural range <>) of integer;
  constant ku : T := bit'('1') & T'("10110100");
  constant ki : int_array := (5, 6, 7, 8, 9);
  constant cn : T(3 to 2) := (others => '1');
  constant cin : int_array(3 to 2) := (others => 1);
  constant c24 : T(2 to 4) := "011";
  function id(v : T) return T is
  begin
    return v;
  end function;
  procedure check(tag : string; got, want : boolean) is
  begin
    assert got = want report tag & ": got " & boolean'image(got) severity failure;
  end procedure;
begin
  process
    procedure u(x : T) is
      alias ax : T(x'range) is x;
    begin
      check("ku(ax'range) = cn", ku(ax'range) = cn, false);
      check("ku(c24'range) /= cn", ku(c24'range) /= cn, true);
      check("ki(ax'range) = cin", ki(ax'range) = cin, false);
      check("ki(c24'range) /= cin", ki(c24'range) /= cin, true);
      check("ax(ax'range) = cn", ax(ax'range) = cn, false);
      check("ku(cn'range) = cn", ku(cn'range) = cn, true);
      check("id(x)(ax'range) /= cn", id(x)(ax'range) /= cn, true);
      check("cn = id(x)(x'range)", cn = id(x)(x'range), false);
    end procedure;
    variable x24 : T(2 to 4) := "101";
  begin
    u(x24);
    report "PASS";
    wait;
  end process;
end architecture;

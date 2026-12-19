-- fsim: top=bf_vhdl_named_aggregate_index_subtype_direction(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A named aggregate with no index constraint from its context has the
-- range from its smallest to its largest choice, in the direction of the
-- index subtype of its base type (IEEE 1076-2008 9.3.3.3): a type indexed
-- by a descending subtype gives a descending range, whatever direction a
-- range choice is written in.
entity bf_vhdl_named_aggregate_index_subtype_direction is
  generic (g : integer := 6);
end entity;

architecture sim of bf_vhdl_named_aggregate_index_subtype_direction is
  subtype dsub is integer range 15 downto 0;
  type dv is array (dsub range <>) of bit;
  type col is (red, green, blue, black, white);
  type cv is array (col range <>) of bit;
  subtype dcol is col range white downto red;
  type dcv is array (dcol range <>) of bit;
  function b(l, r : integer) return string is
  begin
    return integer'image(l) & ":" & integer'image(r) & " ";
  end function;
  function fb(x : bit_vector) return string is begin return b(x'left, x'right); end function;
  function fd(x : dv) return string is begin return b(x'left, x'right); end function;
  function fc(x : cv) return string is
  begin
    return col'image(x'left) & ":" & col'image(x'right) & " ";
  end function;
  function fdc(x : dcv) return string is
  begin
    return col'image(x'left) & ":" & col'image(x'right) & " ";
  end function;
  signal sb : bit_vector(6 downto 3);
  signal sd : dv(6 downto 3);
  signal sdu : dv(3 to 6);
  signal sc : cv(blue downto green);
  signal sdc : dcv(green to blue);
  constant kb : bit_vector := (sb'range => '0');
  constant kd : dv := (sd'range => '0');
  constant kdu : dv := (sdu'range => '0');
  constant kc : cv := (sc'range => '0');
  constant kdc : dcv := (sdc'range => '0');
  constant ld : dv := (6 downto 3 => '0');
  constant ld2 : dv := (3 to 6 => '0');
  constant ld3 : dv := (5 => '1', 3 => '0', 4 => '1');
  constant gd : dv := (3 to g => '0');
  constant ldc : dcv := (green to blue => '0');
begin
  process
  begin
    assert fb(kb) = "3:6 " report "bit_vector: " & fb(kb) severity failure;
    assert fd(kd) & fd(kdu) = "6:3 6:3 " report "dv from 'range: " & fd(kd) & fd(kdu) severity failure;
    assert fc(kc) = "green:blue " report "cv: " & fc(kc) severity failure;
    assert fdc(kdc) = "blue:green " report "dcv: " & fdc(kdc) severity failure;
    assert fd(ld) & fd(ld2) & fd(ld3) & fd(gd) = "6:3 6:3 5:3 6:3 "
      report "dv literal choices: " & fd(ld) & fd(ld2) & fd(ld3) & fd(gd) severity failure;
    assert fdc(ldc) = "blue:green " report "dcv literal: " & fdc(ldc) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

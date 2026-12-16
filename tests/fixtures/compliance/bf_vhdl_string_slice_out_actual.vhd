-- fsim: top=bf_vhdl_string_slice_out_actual(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 8.5: a slice of a STRING variable as the actual
-- of an out or inout STRING formal: the formal is the slice's value and
-- range, and its value goes back to the slice only; the rest of the
-- variable and its length are unchanged.
entity bf_vhdl_string_slice_out_actual is
end entity;

architecture sim of bf_vhdl_string_slice_out_actual is
  procedure setp(v : inout string) is
  begin
    v(v'left to v'left + 3) := "abcd";
  end procedure;
  procedure fill(v : out string) is
  begin
    v := (v'range => 'o');
  end procedure;
  procedure nop(v : inout string) is
  begin
  end procedure;
  procedure bump(v : inout string; seen : out string) is
  begin
    seen := v;
    v := (v'range => 'z');
  end procedure;
begin
  process
    variable s8 : string(1 to 8) := "ssssssss";
    variable d8 : string(8 downto 1) := "dddddddd";
    variable t3 : string(1 to 3);
    variable ok : boolean := true;
  begin
    setp(s8(3 to 8));
    ok := ok and s8 = "ssabcdss" and s8'length = 8;
    fill(d8(6 downto 2));
    ok := ok and d8 = "ddoooood";
    s8 := "12345678";
    bump(s8(4 to 6), t3);
    ok := ok and t3 = "456" and s8 = "123zzz78";
    -- Null slices, also past the end, leave the variable as it is.
    nop(s8(5 to 2));
    nop(s8(20 to 10));
    ok := ok and s8 = "123zzz78";
    if ok then
      report "PASS";
    else
      report "FAIL s8=" & s8 & " d8=" & d8 & " t3=" & t3;
    end if;
    wait;
  end process;
end architecture;

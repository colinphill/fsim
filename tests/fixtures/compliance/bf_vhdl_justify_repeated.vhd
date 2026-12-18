-- fsim: top=bf_vhdl_justify_repeated(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- STD.TEXTIO's JUSTIFY (IEEE 1076-2008 16.4) returns VALUE padded to FIELD
-- characters each time it is evaluated: evaluated again, in a procedure
-- called again or in a loop, it does not keep the text of the evaluation
-- before.
library std;
use std.textio.all;

entity bf_vhdl_justify_repeated is
end entity;

architecture sim of bf_vhdl_justify_repeated is
  function id(s : string) return string is
  begin
    return s;
  end function;
begin
  process
    variable failures : natural := 0;
    procedure expect(tag : string; got, want : string) is
    begin
      if got /= want then
        report tag & ": got '" & got & "', expected '" & want & "'"
          severity error;
        failures := failures + 1;
      end if;
    end procedure;
    procedure right6(tag : string; s : string) is
    begin
      expect(tag & " right", justify(id(s), right, 6), " " & s);
    end procedure;
    procedure left6(tag : string; s : string) is
    begin
      expect(tag & " left", justify(id(s), left, 6), s & " ");
    end procedure;
    procedure into(tag : string; s : string) is
      variable t : string(1 to 6);
    begin
      t := justify(id(s), right, 6);
      expect(tag & " variable", t, " " & s);
    end procedure;
  begin
    for i in 1 to 3 loop
      right6("call " & integer'image(i), "abcde");
      left6("call " & integer'image(i), "vwxyz");
      into("call " & integer'image(i), "fghij");
      expect("loop " & integer'image(i),
        justify(id("klmno"), right, 6), " klmno");
      expect("loop field " & integer'image(i),
        justify(id("pq"), left, 4), "pq  ");
    end loop;
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

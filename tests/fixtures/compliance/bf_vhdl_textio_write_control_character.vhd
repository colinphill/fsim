-- fsim: top=bf_vhdl_textio_write_control_character(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- WRITE of a CHARACTER appends the character itself (IEEE 1076-2008
-- 16.4), a control character too, never its image, justified in FIELD.
library std;
use std.textio.all;

entity bf_vhdl_textio_write_control_character is
end entity;

architecture sim of bf_vhdl_textio_write_control_character is
  function codes(s : string) return string is
    variable l : line;
  begin
    for i in s'range loop
      write(l, character'pos(s(i)));
      write(l, ' ');
    end loop;
    return l.all;
  end function;
  function fc(n : natural) return character is
  begin
    return character'val(n);
  end function;
begin
  process
    variable l : line;
    variable cs : character := character'val(1);
    variable k : natural := 2;
  begin
    write(l, cs);
    write(l, character'val(k));
    write(l, del);
    write(l, fc(128));
    write(l, fc(159));
    write(l, 'a');
    write(l, cs, right, 3);
    write(l, fc(7), left, 2);
    assert codes(l.all) = "1 2 127 128 159 97 32 32 1 7 32 "
      report "codes: " & codes(l.all) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

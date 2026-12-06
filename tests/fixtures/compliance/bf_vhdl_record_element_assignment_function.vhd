-- fsim: top=bf_vhdl_record_element_assignment_function(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.2.1, 6.4.2.3: a variable assignment whose target is
-- an element of a record variable (`r.cs := '1'`) updates that element
-- alone; the other elements keep their values, here their defaults 'U'
-- (6.4.2.3). The record's subtype is constrained by the function's formals
-- (`t_if(addr(aw - 1 downto 0), ...)`), a fully constrained record, and by
-- its declaration. Found in gate BF P2: the elaborator's constant folding
-- of the call took the element assignment for an assignment of the whole
-- variable (addr "000" instead of "UUU").
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package bf_vhdl_record_element_assignment_function_pkg is
  type t_if is record
    cs    : std_logic;
    addr  : unsigned;
    wdata : std_logic_vector;
  end record;
  type t_c is record
    cs    : std_logic;
    addr  : unsigned(2 downto 0);
    wdata : std_logic_vector(8 downto 0);
  end record;
  function init_cs(aw, dw : natural) return t_if;
  function init_bit(aw, dw : natural) return t_if;
  function init_c return t_c;
end package;

package body bf_vhdl_record_element_assignment_function_pkg is
  function init_cs(aw, dw : natural) return t_if is
    variable r : t_if(addr(aw - 1 downto 0), wdata(dw - 1 downto 0));
  begin
    r.cs := '1';
    return r;
  end function;

  function init_bit(aw, dw : natural) return t_if is
    variable r : t_if(addr(aw - 1 downto 0), wdata(dw - 1 downto 0));
  begin
    r.wdata(0) := '1';
    return r;
  end function;

  function init_c return t_c is
    variable r : t_c;
  begin
    r.cs := '1';
    return r;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.bf_vhdl_record_element_assignment_function_pkg.all;

entity bf_vhdl_record_element_assignment_function is
end entity;

architecture t of bf_vhdl_record_element_assignment_function is
begin
  p : process is
    variable x : t_if(addr(2 downto 0), wdata(8 downto 0));
    variable c : t_c;
  begin
    x := init_cs(3, 9);
    assert x.cs = '1' and to_string(x.addr) = "UUU"
      and to_string(x.wdata) = "UUUUUUUUU"
      report "FAIL cs: " & std_logic'image(x.cs) & " " & to_string(x.addr)
        & " " & to_string(x.wdata) severity failure;
    x := init_bit(3, 9);
    assert x.cs = 'U' and to_string(x.addr) = "UUU"
      and to_string(x.wdata) = "UUUUUUUU1"
      report "FAIL bit: " & std_logic'image(x.cs) & " " & to_string(x.addr)
        & " " & to_string(x.wdata) severity failure;
    c := init_c;
    assert c.cs = '1' and to_string(c.addr) = "UUU"
      and to_string(c.wdata) = "UUUUUUUUU"
      report "FAIL constrained: " & std_logic'image(c.cs) & " "
        & to_string(c.addr) & " " & to_string(c.wdata) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=vhdl_protected_method_alias(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.3 and 5.6.2: an alias with a signature of a method of
-- a protected-type object denotes that method; a call through the alias
-- calls the method of that object, as a call `pt.increment` does.
package vhdl_protected_method_alias_pkg is
  type counter is protected
    procedure increment;
    impure function value return integer;
  end protected;
end package;

package body vhdl_protected_method_alias_pkg is
  type counter is protected body
    variable v : integer := 0;
    procedure increment is
    begin
      v := v + 1;
    end procedure;
    impure function value return integer is
    begin
      return v;
    end function;
  end protected body;
end package body;

use work.vhdl_protected_method_alias_pkg.all;

entity vhdl_protected_method_alias is
end entity;

architecture a of vhdl_protected_method_alias is
  shared variable pt : counter;
  alias inc is pt.increment [];
  alias val is pt.value [return integer];
begin
  process
  begin
    inc;
    inc;
    pt.increment;
    if val = 3 and pt.value = 3 then
      report "PASS";
    else
      report "FAIL " & integer'image(val) severity error;
    end if;
    wait;
  end process;
end architecture;

-- fsim: top=be_r5_vhdl_extended_identifier_declarations(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3: an extended identifier is distinct from every basic
-- identifier and keeps its case, so `\K\` and `k` are two constants and a
-- formal `\X\`, a protected method `\Inc\` or a loop parameter `\I\` is
-- found by its own identifier wherever a name or a named association
-- denotes it (gate BE R5: analysis compares the declarations' symbols, not
-- their folded names). Vivado xsim 2025.2.1 and nvc 1.23.1 print PASS.
package be_r5_xid_pkg is
  constant k : integer := 1;
  constant \K\ : integer;
  function f(\X\ : integer; y : integer) return integer;
  function \F\(x : integer) return integer;
end package;

package body be_r5_xid_pkg is
  constant \K\ : integer := 7;
  function f(\X\ : integer; y : integer) return integer is
  begin
    return \X\ * 10 + y;
  end function;
  function \F\(x : integer) return integer is
  begin
    return x + 100;
  end function;
end package body;

use work.be_r5_xid_pkg.all;

entity be_r5_vhdl_extended_identifier_declarations is
end entity;

architecture a of be_r5_vhdl_extended_identifier_declarations is
  type counter is protected
    procedure \Inc\;
    impure function \Get\ return integer;
  end protected;
  type counter is protected body
    variable n : integer := 0;
    procedure \Inc\ is
    begin
      n := n + 1;
    end procedure;
    impure function \Get\ return integer is
    begin
      return n;
    end function;
  end protected body;
  shared variable c : counter;
begin
  process
    variable s : integer := 0;
  begin
    for \I\ in 1 to 3 loop
      s := s + \I\;
      c.\Inc\;
    end loop;
    assert f(\X\ => 4, y => 2) = 42 and s = 6 and c.\Get\ = 3
      and k = 1 and \K\ = 7 and \F\(1) = 101
      report "FAIL f=" & integer'image(f(\X\ => 4, y => 2)) & " s="
        & integer'image(s) & " c=" & integer'image(c.\Get\) & " k="
        & integer'image(k) & " K=" & integer'image(\K\) & " F="
        & integer'image(\F\(1)) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=bf_vhdl_string_function_inout_wide(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.2.2.1: an impure function's inout array parameter
-- (2019 allows inout and out parameters of functions); a function
-- returning STRING passes the formal's final value back to its actual at
-- each call (audit r23 F2: the second call started from a stale frame
-- copy, then failed).
package bf_vhdl_string_function_inout_wide_pkg is
  type iv is array (0 to 9) of integer;
  impure function nm(x : inout iv) return string;
  impure function ni(x : inout iv) return integer;
end package;

package body bf_vhdl_string_function_inout_wide_pkg is
  impure function nm(x : inout iv) return string is
  begin
    x(0) := x(0) + 1; x(9) := x(9) + 5; return "n" & integer'image(x(0));
  end;
  impure function ni(x : inout iv) return integer is
  begin
    x(0) := x(0) + 1; x(9) := x(9) + 5; return x(0);
  end;
end package body;

use work.bf_vhdl_string_function_inout_wide_pkg.all;

entity bf_vhdl_string_function_inout_wide is
end entity;

architecture sim of bf_vhdl_string_function_inout_wide is
  type rec is record a : iv; k : integer; end record;
begin
  process
    variable v : iv := (1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
    variable r : rec := ((others => 4), 2);
    variable n : integer;
  begin
    assert nm(v) = "n2" report "first call" severity failure;
    assert nm(v) = "n3" report "second call" severity failure;
    assert v(0) = 3 and v(9) = 20 report "v after nm" severity failure;
    n := ni(v); n := n + ni(v);
    assert v(0) = 5 and v(9) = 30 and n = 9 report "v after ni" severity failure;
    assert nm(r.a) = "n5" report "record field" severity failure;
    n := ni(r.a);
    assert r.a(0) = 6 and r.a(9) = 14 and n = 6 report "record after" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

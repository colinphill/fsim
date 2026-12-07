-- SPDX-License-Identifier: Apache-2.0
--
-- A nested string function called from the initializers of its enclosing
-- procedure's declarations, before and after a string variable declared
-- after the function, and from the procedure's statements. The nested body
-- names only the enclosing declarations that precede it (IEEE 1076-2008
-- 12.2, 12.3); each initializer runs in order (14.4.2.1, 14.4.1). Values:
-- nvc 1.23.1 and Vivado xsim 2025.2.1.
package nested_window_order_pkg is
  procedure build(n : in integer; total : out integer; code : out integer);
end package;

package body nested_window_order_pkg is
  procedure build(n : in integer; total : out integer; code : out integer) is
    variable base : integer := n * 3;
    variable tag : string(1 to 3) := "abc";
    impure function show(k : integer) return string is
    begin
      return tag(1 to 2) & character'val(48 + (base + k) mod 10);
    end function;
    variable first : string(1 to 3) := show(1);
    variable later : string(1 to 4) := "wxyz";
    variable second : string(1 to 3) := show(2);
    variable third : string(1 to 3);
  begin
    base := base + 5;
    tag := "pqr";
    third := show(4);
    total := base + character'pos(first(3)) + character'pos(second(3))
             + character'pos(third(3)) + character'pos(later(4));
    code := character'pos(first(1)) + character'pos(second(2))
            + character'pos(third(1)) * 2;
  end procedure;
end package body;

use work.nested_window_order_pkg.all;

entity nested_window_order is
end entity;

-- Reports are "ctx <name>=<decimal digits>" (the runner's form).
architecture sim of nested_window_order is
begin
  first : process
    variable total, code : integer;
  begin
    build(2, total, code);
    report "ctx p1total=" & integer'image(total);
    report "ctx p1code=" & integer'image(code);
    wait;
  end process;

  second : process
    variable total, code : integer;
  begin
    build(4, total, code);
    report "ctx p2total=" & integer'image(total);
    report "ctx p2code=" & integer'image(code);
    wait;
  end process;
end architecture;

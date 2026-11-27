-- fsim: top=e5_completion_links(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.1, 4.10, 12.3: each subprogram declaration of an
-- architecture and of a package body is completed by the body of its
-- declarative part whose profile conforms, as analysis links them: two
-- overloads declared ahead of their bodies, the bodies written in the other
-- order. Vivado xsim 2025.2.1 accepts it and prints the same values:
--   q(integer) 7, q(bit) '1', outer 42
package e5_completion_links_pkg is
  function outer return integer;
end package;

package body e5_completion_links_pkg is
  function helper(x : integer) return integer;
  function helper(x : bit) return integer;
  function helper(x : bit) return integer is
  begin
    return 2;
  end function;
  function helper(x : integer) return integer is
  begin
    return x;
  end function;
  function outer return integer is
  begin
    return helper(40) + helper('0');
  end function;
end package body;

entity e5_completion_links is
end entity;

architecture test of e5_completion_links is
  procedure q(x : integer; r : out integer);
  procedure q(x : bit; r : out bit);
  procedure q(x : bit; r : out bit) is
  begin
    r := x;
  end procedure;
  procedure q(x : integer; r : out integer) is
  begin
    r := x + 6;
  end procedure;
begin
  process
    variable i : integer;
    variable b : bit;
  begin
    q(1, i);
    q('1', b);
    report "q(integer) " & integer'image(i);
    report "q(bit) " & bit'image(b);
    report "outer " & integer'image(work.e5_completion_links_pkg.outer);
    assert i = 7 and b = '1' and work.e5_completion_links_pkg.outer = 42
      report "wrong completion" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

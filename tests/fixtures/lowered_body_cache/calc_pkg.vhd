-- SPDX-License-Identifier: Apache-2.0
-- Lowered-body cache fixture (REPLAN R8): package subprograms shared by
-- every call, one reading a package constant, one a package signal.
package calc_pkg is
  constant K : integer := 3;
  signal ticks : integer := 7;
  function scale(x : integer) return integer;
  procedure accumulate(variable total : inout integer; x : in integer);
  function with_ticks(x : integer) return integer;
end package;

package body calc_pkg is
  function scale(x : integer) return integer is
  begin
    return x * K;
  end function;
  procedure accumulate(variable total : inout integer; x : in integer) is
  begin
    total := total + scale(x);
  end procedure;
  function with_ticks(x : integer) return integer is
  begin
    return x + ticks;
  end function;
end package body;

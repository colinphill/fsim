-- fsim-expect-run: top=bf_function_end_without_return std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL function 'bad' completed without executing a return statement
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.13: "It is an error if execution of a function completes
-- by any means other than the execution of a return statement." bad(2)
-- reaches the end of its body after bad(3) returned (F-BF-25). nvc 1.23.1:
-- "function BAD did not return a value"; Vivado xsim 2025.2.1: "Function
-- bad ended without a return value".
package bf_function_end_without_return_p is
  function bad(a : integer) return integer;
end package;

package body bf_function_end_without_return_p is
  function bad(a : integer) return integer is
  begin
    if a > 2 then
      return a;
    end if;
  end function;
end package body;

use work.bf_function_end_without_return_p.all;

entity bf_function_end_without_return is
end entity;

architecture test of bf_function_end_without_return is
begin
  process
  begin
    report "first " & integer'image(bad(3));
    report "second " & integer'image(bad(2));
    report "after";
    wait;
  end process;
end architecture;

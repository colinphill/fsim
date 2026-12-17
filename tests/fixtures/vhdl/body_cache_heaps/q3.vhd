-- SPDX-License-Identifier: Apache-2.0
use work.q1.all; use work.q2.all;
package q3 is
  procedure g(variable a : inout a_p; variable b : inout b_p; n : integer);
end package;
package body q3 is
  procedure g(variable a : inout a_p; variable b : inout b_p; n : integer) is
    variable t : a_p;
  begin
    t := new a_t'(n, n + 1, n + 2);
    if a /= null then t(0) := a(0) + n; deallocate(a); end if;
    a := t;
    if n mod 2 = 0 then
      if b /= null then deallocate(b); end if;
      b := new b_t'(0 => 100 * n, 1 => a(1));
    end if;
  end procedure;
end package body;

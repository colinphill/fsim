-- fsim: top=q07_func_call(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 9.3.4: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): function calls through extended function names. Gate BE H6 LRM-risk probe q07_func_call. Vivado xsim 2025.2.1 passes.
package \Pf.x\ is
  function \Fn.c\(x : integer) return integer;
end package;
package body \Pf.x\ is
  function \Fn.c\(x : integer) return integer is begin return x + 1; end function;
end package body;
entity q07_func_call is end entity;
architecture t of q07_func_call is
  function \Lf.q\(x : integer) return integer is begin return x * 3; end function;
begin
  process begin
    if \Lf.q\(2) = 6 and work.\Pf.x\.\Fn.c\(4) = 5 then report "PASS"; else report "FAIL"; end if; wait;
  end process;
end architecture;

-- fsim: top=s09c_call_formals(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 6.5.7.1: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a named extended formal in a function call. Gate BE H6 LRM-risk probe s09c_call_formals. Vivado xsim 2025.2.1 passes.
entity s09c_call_formals is end entity;
architecture t of s09c_call_formals is
  function \Lf.q\(\A.x\ : integer; y : integer) return integer is begin return \A.x\ * 10 + y; end function;
begin
  process begin
    if \Lf.q\(y => 1, \A.x\ => 2) = 21 then report "PASS"; else report "FAIL"; end if;
    wait;
  end process;
end architecture;

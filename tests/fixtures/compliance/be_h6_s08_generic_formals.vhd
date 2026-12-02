-- fsim: top=s08_generic_formals(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 6.5.7.2, 4.4: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): named generic-map formals of a subprogram instantiation, extended. Gate BE H6 LRM-risk probe s08_generic_formals. Vivado xsim 2025.2.1 cannot simulate subprogram instantiation (XSIM 43-4187); the LRM value is asserted.
entity s08_generic_formals is end entity;
architecture t of s08_generic_formals is
  function \G.f\ generic (constant \K.g\ : integer) parameter (\X.a\ : integer; y : integer) return integer is
  begin
    return \X.a\ * 10 + y + \K.g\;
  end function;
  function inst is new \G.f\ generic map (\K.g\ => 100);
  procedure \P.r\(\O.u\ : out integer; i : in integer) is begin \O.u\ := i + 1; end procedure;
begin
  process
    variable r : integer;
  begin
    \P.r\(\O.u\ => r, i => 4);
    if inst(\X.a\ => 2, y => 3) = 123 and inst(y => 1, \X.a\ => 1) = 111 and r = 5 then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;

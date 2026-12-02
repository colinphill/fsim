-- fsim: top=q05_generic_default(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 6.5.6.2: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a generic subprogram default `is \F.d\`. Gate BE H6 LRM-risk probe q05_generic_default. Vivado xsim 2025.2.1 cannot simulate a package declared in an architecture (XSIM 43-4187); the LRM value is asserted.
entity q05_generic_default is end entity;
architecture t of q05_generic_default is
  function \F.d\ return integer is begin return 11; end function;
  package gp is
    generic (function f return integer is \F.d\);
    function g return integer;
  end package;
  package body gp is function g return integer is begin return f; end function; end package body;
  package ip is new gp;
begin
  process begin if ip.g = 11 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;

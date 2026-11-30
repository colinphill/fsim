-- fsim: top=vhdl_local_package_protected_shared_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.7, 4.8, 5.6.2, 5.6.3: a package declared in an
-- architecture declares a protected type whose body is in the package body
-- declared after it in the same architecture; a shared variable of that
-- type (6.4.2.4) is declared in the architecture. Each method call
-- (4.2.2.2) runs the body of the protected type, so two calls of inc make
-- get return 2. Vivado xsim 2025.2.1 does not
-- simulate a package declared in an architecture body (XSIM 43-4187); the
-- values are those the LRM rules above give, and the same declarations in
-- a library package give 2 on xsim.
entity vhdl_local_package_protected_shared_20261128 is
end entity;

architecture sim of vhdl_local_package_protected_shared_20261128 is
  package lp is
    type pt is protected
      procedure inc;
      impure function get return integer;
    end protected;
  end package;
  package body lp is
    type pt is protected body
      variable c : integer := 0;
      procedure inc is
      begin
        c := c + 1;
      end procedure;
      impure function get return integer is
      begin
        return c;
      end function;
    end protected body;
  end package body;
  shared variable sv : lp.pt;
begin
  process
  begin
    sv.inc;
    sv.inc;
    assert sv.get = 2 report "FAIL: sv.get" severity failure;
    report "sv=" & integer'image(sv.get);
    report "PASS";
    wait;
  end process;
end architecture;

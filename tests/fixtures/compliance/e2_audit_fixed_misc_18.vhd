-- fsim: top=e2_audit_fixed_misc_18(audit) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Package: IEEE.fixed_generic_pkg (via ieee.fixed_pkg), IEEE Std 1076-2019 G.4; audited against the vendored package body
-- (third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl). Family: the matching comparison operators ?= ?/= ?< ?<= ?> ?>=
-- with an INTEGER, NATURAL or REAL operand (body :4150-5002: l OP to_ufixed/to_sfixed (r, l%high, l%low)). Expected values are
-- derived from the body text cited at each check, never from fsim output.
library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity e2_audit_fixed_misc_18 is
end entity;

architecture audit of e2_audit_fixed_misc_18 is
begin
  process
    variable ok : boolean := true;
    variable bv : boolean;
    constant c58_a : sfixed(3 downto -2) := "110100";
    variable c58_u : std_ulogic;
    constant c59_a : sfixed(3 downto -2) := "110100";
    variable c59_u : std_ulogic;
    constant c60_a : sfixed(3 downto -2) := "110100";
    variable c60_u : std_ulogic;
    constant c61_a : sfixed(1 downto -2) := "0111";
    variable c61_u : std_ulogic;
    constant c62_a : sfixed(1 downto -2) := "0111";
    variable c62_u : std_ulogic;
    constant c63_a : sfixed(1 downto -2) := "0111";
    variable c63_u : std_ulogic;
    constant c64_a : sfixed(1 downto -2) := "0111";
    variable c64_u : std_ulogic;
    constant c65_a : sfixed(1 downto -2) := "0111";
    variable c65_u : std_ulogic;
    constant c66_a : sfixed(1 downto -2) := "0111";
    variable c66_u : std_ulogic;
    procedure chk (got, want : boolean; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & boolean'image(got) severity error;
    end procedure;
    procedure chkv (got, want : std_ulogic_vector; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & to_string(got) & " want " & to_string(want) severity error;
    end procedure;
    procedure chki (got, want : integer; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & integer'image(got) severity error;
    end procedure;
    procedure chku (got, want : std_ulogic; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & std_ulogic'image(got) severity error;
    end procedure;
    procedure chks (got, want : string; name : string) is
    begin
      if got /= want then ok := false; end if;
      assert got = want report name & " got " & got severity error;
    end procedure;
  begin
    -- case 58: (-0.5) ?<= a with sfixed(3 downto -2)="110100" = -3 and the other operand = -1/2 -> '0'
    -- body :4941-5002 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-0.5,3,-2) exact, real on the left)
    c58_u := (-0.5) ?<= c58_a;
    chku(c58_u, '0', "case 58 sfixed (-0.5) ?<= a");
    -- case 59: (-0.5) ?> a with sfixed(3 downto -2)="110100" = -3 and the other operand = -1/2 -> '1'
    -- body :4941-5002 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-0.5,3,-2) exact, real on the left)
    c59_u := (-0.5) ?> c59_a;
    chku(c59_u, '1', "case 59 sfixed (-0.5) ?> a");
    -- case 60: (-0.5) ?>= a with sfixed(3 downto -2)="110100" = -3 and the other operand = -1/2 -> '1'
    -- body :4941-5002 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(-0.5,3,-2) exact, real on the left)
    c60_u := (-0.5) ?>= c60_a;
    chku(c60_u, '1', "case 60 sfixed (-0.5) ?>= a");
    -- case 61: a ?= 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c61_u := c61_a ?= 5;
    chku(c61_u, '1', "case 61 sfixed a ?= 5");
    -- case 62: a ?/= 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c62_u := c62_a ?/= 5;
    chku(c62_u, '0', "case 62 sfixed a ?/= 5");
    -- case 63: a ?< 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c63_u := c63_a ?< 5;
    chku(c63_u, '0', "case 63 sfixed a ?< 5");
    -- case 64: a ?<= 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c64_u := c64_a ?<= 5;
    chku(c64_u, '1', "case 64 sfixed a ?<= 5");
    -- case 65: a ?> 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '0'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c65_u := c65_a ?> 5;
    chku(c65_u, '0', "case 65 sfixed a ?> 5");
    -- case 66: a ?>= 5 with sfixed(1 downto -2)="0111" = 7/4 and the other operand = 7/4 -> '1'
    -- body :4602-4663 l OP to_sfixed(r, l%high, l%low) (the numeric_std/fixed operator of the cited family; to_sfixed(5,1,-2) saturates to 1.75 (:2548-2563))
    c66_u := c66_a ?>= 5;
    chku(c66_u, '1', "case 66 sfixed a ?>= 5");
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;

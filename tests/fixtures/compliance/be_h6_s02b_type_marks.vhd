-- fsim: top=s02b_type_marks(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 6.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): extended type and subtype marks in declarations and conversions. Gate BE H6 LRM-risk probe s02b_type_marks. Vivado xsim 2025.2.1 passes.
package \Pk.t\ is
  type \T.y\ is range 0 to 9;
  type \A.r\ is array (natural range <>) of \T.y\;
end package;
use work.\Pk.t\.all;
entity s02b_type_marks is end entity;
architecture t of s02b_type_marks is
  subtype \S.u\ is \T.y\ range 1 to 4;
  type rec is record e : work.\Pk.t\.\T.y\; end record;
  signal a : \A.r\(0 to 2) := (others => 3);
  signal r : rec := (e => 7);
  function f(x : \S.u\) return work.\Pk.t\.\T.y\ is begin return x + 1; end function;
begin
  process
    variable i : integer;
    variable q : \T.y\;
  begin
    wait for 1 ns;
    i := integer(r.e);
    q := \T.y\'(2);
    if \S.u\'high = 4 and \S.u\'low = 1 and a'length = 3 and a(1) = 3 and i = 7 and q = 2
       and f(3) = 4 and \T.y\(i) = 7 then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;

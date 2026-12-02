-- fsim: top=work.\Top.E\(\A.t\) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 14.2: an extended entity name containing '.' is
-- one identifier and names the design root as written, with its library
-- and extended architecture. Gate BE H6
-- LRM-risk probe s03a (found E7, E10: top selection, root alias and the
-- artifact root-alias check). Vivado xsim 2025.2.1 passes.
entity \Top.E\ is
end entity;

architecture \A.t\ of \Top.E\ is
begin
  process
  begin
    report "PASS";
    wait;
  end process;
end architecture;

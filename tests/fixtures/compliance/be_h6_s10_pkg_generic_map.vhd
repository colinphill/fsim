-- fsim: top=s10_pkg_generic_map(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 6.5.7.2: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): named extended formals in a package generic map (whole and individual). Gate BE H6 LRM-risk probe s10_pkg_generic_map. Vivado xsim 2025.2.1 crashes on this design (SIGSEGV); the LRM value is asserted.
package s10_gp is
  generic (\K.g\ : integer; \V.w\ : bit_vector(0 to 1));
  constant k : integer := \K.g\ * 2;
  constant w : bit_vector(0 to 1) := \V.w\;
end package;
package s10_ip is new work.s10_gp generic map (\K.g\ => 5, \V.w\(0) => '1', \V.w\(1) => '0');
entity s10_pkg_generic_map is end entity;
architecture t of s10_pkg_generic_map is
begin
  process begin
    if work.s10_ip.k = 10 and work.s10_ip.w = "10" then report "PASS"; else report "FAIL"; end if; wait;
  end process;
end architecture;

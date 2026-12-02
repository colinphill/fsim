-- fsim: top=q01_proc_call(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 8.3, 10.7: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): a procedure call through an extended procedure name and an expanded name. Gate BE H6 LRM-risk probe q01_proc_call. Vivado xsim 2025.2.1 passes.
entity q01_proc_call is end entity;
architecture t of q01_proc_call is
  procedure \Pr.c\(x : out integer) is begin x := 7; end procedure;
begin
  process variable v : integer; begin \Pr.c\(v); if v = 7 then report "PASS"; else report "FAIL"; end if; wait; end process;
end architecture;

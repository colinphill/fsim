-- fsim-expect-run: top=vhdl_null_range_val_runtime std=2008
-- fsim-expect-text: value outside of the INTEGER subtype range
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.2: T'VAL(X) is an error when its result does not
-- belong to the range T'LOW to T'HIGH; for the null range 5 to 2 ('LOW 5,
-- 'HIGH 2) no value does, so nsub'VAL(3) fails when it is evaluated: at run
-- time, after the report "before" (the argument is a variable). Before, the
-- range check took the bounds' minimum and maximum and accepted 3. The
-- expected failure is from the LRM: Vivado xsim 2025.2.1 performs no T'VAL
-- range check at all (it prints 3 here, and for (1 to 2)'VAL(3) as well).
entity vhdl_null_range_val_runtime is
end entity;

architecture test of vhdl_null_range_val_runtime is
  subtype nsub is integer range 5 to 2;
begin
  process
    variable x : integer := 3;
    variable y : integer;
  begin
    report "before";
    y := nsub'val(x);
    report "after " & integer'image(y);
    wait;
  end process;
end architecture;

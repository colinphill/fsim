-- fsim-expect-run: top=be_r5_vhdl_out_slice_actual_out_of_range_executed std=2008
-- fsim-expect-text: is outside the index range 7 downto 0
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 4.2.2.3: a slice actual of an OUT variable formal whose
-- bounds are known only at run time (`x(k downto k - 1)`, k = 9) is not read
-- by the call, yet its range must belong to the prefix's index range: the
-- call fails at run time and writes nothing (an out-of-range bit is not
-- silently dropped on the copy back). nvc 1.23.1: "index 9 outside of
-- INTEGER range 7 downto 0" at run time; Vivado xsim 2025.2.1 reports it at
-- elaboration (VRFC 10-975), before the statement runs. In range, both write
-- the slice (gate BE R5).
entity be_r5_vhdl_out_slice_actual_out_of_range_executed is
end entity;
architecture a of be_r5_vhdl_out_slice_actual_out_of_range_executed is
  procedure p (variable o : out bit_vector) is
  begin
    for i in o'range loop
      o(i) := '1';
    end loop;
  end procedure;
begin
  process
    variable x : bit_vector(7 downto 0) := (others => '0');
    variable k : integer := 7;
  begin
    p(x(k downto k - 1));
    assert x = "11000000" report "FAIL in range" severity failure;
    k := 9;
    p(x(k downto k - 1));
    report "FAIL out of range slice written";
    wait;
  end process;
end architecture;

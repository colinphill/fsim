-- fsim: top=be_r5_vhdl_large_array_whole_value(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BE R5 (F-BE-R5-WORD-SCRATCH-STACK): whole values of an array of 1M
-- INTEGER elements (an aggregate with others, 9.3.3.3; an assignment of the
-- whole array, 10.6.2.1; elements copied from two halves) are built and
-- copied like those of a small array. FMF s27kl0641 initializes a memory of
-- 8M elements this way; fsim placed the value's scratch words on the stack
-- (128 MiB frame, SIGSEGV), and lowered an `others` value that is a
-- predefined operation or attribute (`-1`, INTEGER'LEFT) once per element.
-- Verified: nvc 1.23.1 PASS, Vivado xsim 2025.2.1 PASS.
entity be_r5_vhdl_large_array_whole_value is
end entity;

architecture a of be_r5_vhdl_large_array_whole_value is
  type mem_t is array (0 to 1048575) of integer;
  type half_t is array (0 to 524287) of integer;
begin
  process
    variable mem : mem_t := (others => -1);
    variable copy : mem_t;
    variable lo, hi : half_t;
    variable lft : half_t := (others => integer'left);
    variable bad : natural := 0;
  begin
    if mem(0) /= -1 or mem(1048575) /= -1 then bad := bad + 1; end if;
    mem := (others => 7);
    mem(1000) := 3;
    copy := mem;
    if copy(0) /= 7 or copy(1000) /= 3 or copy(1048575) /= 7 then
      bad := bad + 1;
    end if;
    lo := (others => 1);
    hi := (others => 2);
    lo(5) := 9;
    for i in mem_t'range loop
      if i < 524288 then mem(i) := lo(i); else mem(i) := hi(i - 524288); end if;
    end loop;
    if mem(5) /= 9 or mem(524287) /= 1 or mem(524288) /= 2 then
      bad := bad + 1;
    end if;
    mem := (others => -1);
    if mem(5) /= -1 or mem(1048575) /= -1 or copy(1000) /= 3 then
      bad := bad + 1;
    end if;
    if lft(0) /= integer'left or lft(524287) /= integer'left then
      bad := bad + 1;
    end if;
    assert bad = 0 report "FAIL " & integer'image(bad) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

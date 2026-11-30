-- fsim: top=m45_loop_guarded_target_index(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 10.10, 14.7.2: a loop parameter is not static, so the
-- longest static prefix of s(k) is s and the index is checked only when the
-- assignment executes; the guard keeps k = 4 from executing it (F-K-V175
-- counterpart). Verified on Vivado xsim 2025.2.1: PASS.
entity m45_loop_guarded_target_index is
end entity;

architecture a of m45_loop_guarded_target_index is
  signal s : bit_vector(3 downto 0);
begin
  process
  begin
    for k in 0 to 4 loop
      if k < 4 then
        s(k) <= '1';
      end if;
    end loop;
    wait;
  end process;

  process
  begin
    wait for 1 ns;
    assert s = "1111" report "s = " & to_string(s) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=be_vhdl_null_allocator_literal(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- `new bit_vector'("")` designates a null array: a string literal of no
-- characters whose context leaves its range open has the index subtype's
-- 'LEFT, NATURAL'LEFT = 0, in its ascending direction (IEEE 1076-2008 9.3.2,
-- 9.3.3.3, 9.3.7), so 'LENGTH is 0. (Vivado xsim 2025.2.1 stops on the
-- read through r instead.)
entity be_vhdl_null_allocator_literal is
end entity;
architecture a of be_vhdl_null_allocator_literal is
begin
  process
    type bp is access bit_vector;
    variable r : bp;
  begin
    r := new bit_vector'("");
    if r'length = 0 and r'left = 0 and r'ascending then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;

-- fsim: top=bf_context_reference_standard_arrays(t) std=2008 before=bf_context_reference_standard_arrays_ctx.vhd.in
-- SPDX-License-Identifier: Apache-2.0
-- A unit whose context clause references a context declaration analyzed in
-- an earlier compile (IEEE 1076-2008 13.4) still sees STD.STANDARD's array
-- types through the implicit `use STD.STANDARD.all` (13.2): access types
-- designating INTEGER_VECTOR and BIT_VECTOR (5.4), allocated with run-time
-- bounds, iterated over 'RANGE and 'REVERSE_RANGE (16.2.3). UVVM ti_protected_types_pkg: `type t_cmd_idx_list_ptr is access
-- integer_vector;` after `context uvvm_util.uvvm_util_context;`.
-- nvc 1.23.1 and Vivado xsim 2025.2.1 pass.
context work.bf_context_reference_standard_arrays_ctx;
package bf_context_reference_standard_arrays_pkg is
  type t_ptr is access integer_vector;
  type t_bits_ptr is access bit_vector;
  impure function total(n : natural) return integer;
  impure function ones(n : natural) return natural;
end package;
package body bf_context_reference_standard_arrays_pkg is
  impure function total(n : natural) return integer is
    variable p : t_ptr := new integer_vector(0 to n - 1);
    variable s : integer := 0;
  begin
    for j in p'range loop
      p(j) := 10 * j;
    end loop;
    for i in p'range loop
      s := s + p(i);
    end loop;
    deallocate(p);
    return s;
  end function;
  impure function ones(n : natural) return natural is
    variable b : t_bits_ptr := new bit_vector(n - 1 downto 0);
    variable c : natural := 0;
  begin
    for i in b'range loop
      if i mod 2 = 0 then
        b(i) := '1';
      end if;
    end loop;
    for i in b'reverse_range loop
      if b(i) = '1' then
        c := c + 1;
      end if;
    end loop;
    return c;
  end function;
end package body;
use work.bf_context_reference_standard_arrays_pkg.all;
entity bf_context_reference_standard_arrays is
end entity;
architecture t of bf_context_reference_standard_arrays is
begin
  process
    variable n : natural := 4;
  begin
    assert total(n) = 60 report "FAIL total " & integer'image(total(n)) severity failure;
    assert ones(n + 1) = 3 report "FAIL ones " & integer'image(ones(n + 1)) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

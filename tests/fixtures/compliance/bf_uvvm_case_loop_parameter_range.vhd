-- fsim: top=bf_uvvm_case_loop_parameter_range(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 10.9, 10.10: a for-loop parameter's subtype is its discrete
-- range's; a case statement on it without OTHERS covers that range, not the
-- whole of INTEGER. UVVM's VVC maintenance testbenches (avalon_mm, axilite,
-- uart, ...) write `for i in 0 to C_NUM_VVC_SIGNALS loop case i is when 0
-- => ... when 5 => ... end case;` with a constant declared in the
-- procedure; fsim reported FSIM-ELAB-VHDLCASE-005.
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
entity bf_uvvm_case_loop_parameter_range is
end entity;

architecture test of bf_uvvm_case_loop_parameter_range is
  constant C_HIGH : natural := 2;
  procedure count(variable n : inout natural) is
    constant C_LAST : natural := 3;
  begin
    -- bound a constant of the procedure
    for i in 0 to C_LAST loop
      case i is
        when 0 => n := n + 1;
        when 1 => n := n + 10;
        when 2 => n := n + 100;
        when 3 => n := n + 1000;
      end case;
    end loop;
    -- descending, a choice range
    for i in C_HIGH downto 0 loop
      case i is
        when 2 => n := n + 10000;
        when 0 to 1 => n := n + 100000;
      end case;
    end loop;
    -- a subtype indication with a range
    for i in natural range 5 to 6 loop
      case i is
        when 5 | 6 => n := n + 1000000;
      end case;
    end loop;
  end procedure;
begin
  process
    variable n : natural := 0;
  begin
    count(n);
    assert n = 2211111 report "FAIL n=" & integer'image(n) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

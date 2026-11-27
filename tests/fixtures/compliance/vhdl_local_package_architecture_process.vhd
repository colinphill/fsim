-- fsim: top=vhdl_local_package_architecture_process(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.7, 4.8: package declarations and package bodies are
-- declarative items of an architecture (3.3.2), a process statement
-- (11.3) and a subprogram body (4.3). Each is a declaration of the region
-- with its own nested region; its declarations are visible by selection
-- and through a use clause written in the region (12.3, 12.4), and it is
-- elaborated in declaration order (14.4.2). A package of a process or
-- subprogram may declare (non-shared) variables (4.7).
entity vhdl_local_package_architecture_process is
end entity;

architecture a of vhdl_local_package_architecture_process is
  package arch_pkg is
    constant base : integer := 10;
    function twice (x : integer) return integer;
  end package;
  package body arch_pkg is
    function twice (x : integer) return integer is
    begin
      return 2 * x;
    end function;
  end package body;
  use arch_pkg.all;
  constant from_arch : integer := twice(base);

  function nested_sum (n : integer) return integer is
    package sub_pkg is
      constant offset : integer := 3;
    end package;
  begin
    return n + sub_pkg.offset;
  end function;
begin
  process
    package proc_pkg is
      constant step : integer := 5;
      function bump (x : integer) return integer;
    end package;
    package body proc_pkg is
      function bump (x : integer) return integer is
      begin
        return x + step;
      end function;
    end package body;
    use proc_pkg.all;
    variable v : integer := bump(1);
  begin
    assert from_arch = 20 report "from_arch /= 20" severity failure;
    assert arch_pkg.twice(4) = 8 report "arch_pkg.twice(4) /= 8" severity failure;
    assert v = 6 report "v /= 6" severity failure;
    assert proc_pkg.bump(step) = 10 report "bump(step) /= 10" severity failure;
    assert nested_sum(4) = 7 report "nested_sum(4) /= 7" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
-- Vivado xsim 2025.2.1 (11-25): analyses, then XSIM 43-4187 "Vhdl 2008 Package Declaration in
-- Architecture Body ... not supported yet for simulation"; expected values are from the LRM.

-- fsim: top=bf_vhdl2019_protected_pool_first_call(test) std=2019 nowarn
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.4.1, 5.6.2: an allocated protected object's private
-- variables take their initial values when its first method runs. Found
-- F-BF-PROTECTED-POOL-INIT-WARNING: that first call tested the object's
-- initialized flag with a read of the missing pool entry, which printed the
-- SystemVerilog nonexistent-entry warning (IEEE 1800-2023 7.8.6) in a VHDL
-- design, once per object. nvc 1.23.1 PASS.
package bf_pool_first_call_pkg is
  type counter_t is protected
    procedure add(n : integer);
    impure function get return integer;
  end protected;
  type counter_ptr is access counter_t;
end package;

package body bf_pool_first_call_pkg is
  type counter_t is protected body
    variable total : integer := 5;
    procedure add(n : integer) is
    begin
      total := total + n;
    end procedure;
    impure function get return integer is
    begin
      return total;
    end function;
  end protected body;
end package body;

use work.bf_pool_first_call_pkg.all;
entity bf_vhdl2019_protected_pool_first_call is
end entity;

architecture test of bf_vhdl2019_protected_pool_first_call is
begin
  process
    variable a, b : counter_ptr;
  begin
    a := new counter_t;
    b := new counter_t;
    a.add(1);
    b.add(2);
    a.add(3);
    assert a.get = 9 report "a.get /= 9" severity failure;
    assert b.get = 7 report "b.get /= 7" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

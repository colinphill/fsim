-- fsim: top=bf_uvvm_sibling_method_from_nested_subprogram(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A subprogram declared in a protected type's method calls a sibling method
-- without a prefix: the call runs on the object the enclosing method runs on
-- (IEEE 1076-2008 5.6.2, 12.1), each shared variable its own object. UVVM generic_sb_pkg check_received -> check_received_instance ->
-- get_pending_count reads the private priv_entered_cnt(instance).
-- nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
package bf_uvvm_sibling_method_pkg is
  constant C_MAX : natural := 4;
  type t_sb is protected
    procedure add(constant instance : in integer);
    procedure check(constant instance : in integer; constant v : in integer);
    impure function get_pending_count(constant instance : in integer) return integer;
    impure function doubled(constant instance : in integer) return integer;
  end protected;
end package;

package body bf_uvvm_sibling_method_pkg is
  type t_sb is protected body
    variable priv_entered_cnt : integer_vector(0 to C_MAX) := (others => -1);
    variable priv_count       : integer_vector(0 to C_MAX) := (others => 0);

    procedure add(constant instance : in integer) is
    begin
      if priv_entered_cnt(instance) = -1 then
        priv_entered_cnt(instance) := 0;
      end if;
      priv_entered_cnt(instance) := priv_entered_cnt(instance) + 1;
      priv_count(instance) := priv_count(instance) + 1;
    end procedure;

    impure function get_pending_count(constant instance : in integer) return integer is
    begin
      if priv_entered_cnt(instance) = -1 then
        return -1;
      else
        return priv_count(instance);
      end if;
    end function;

    procedure check(constant instance : in integer; constant v : in integer) is
      procedure check_instance(constant instance_num : in integer) is
        variable v_matched : boolean := false;
      begin
        for i in 1 to get_pending_count(instance_num) loop
          if i = v then
            v_matched := true;
            priv_count(instance_num) := priv_count(instance_num) - 1;
            exit;
          end if;
        end loop;
        assert v_matched report "FAIL no match" severity failure;
      end procedure;
    begin
      check_instance(instance);
    end procedure;

    impure function doubled(constant instance : in integer) return integer is
      impure function twice return integer is
      begin
        return 2 * get_pending_count(instance);
      end function;
    begin
      return twice;
    end function;
  end protected body;
end package body;

use work.bf_uvvm_sibling_method_pkg.all;
entity bf_uvvm_sibling_method_from_nested_subprogram is
end entity;

architecture t of bf_uvvm_sibling_method_from_nested_subprogram is
  shared variable sb : t_sb;
  shared variable sb2 : t_sb;
begin
  process
  begin
    sb.add(1);
    sb.add(1);
    assert sb.doubled(1) = 4 report "FAIL doubled " & integer'image(sb.doubled(1)) severity failure;
    sb.check(1, 2);
    assert sb.get_pending_count(1) = 1 report "FAIL shared count" severity failure;
    assert sb.get_pending_count(2) = -1 report "FAIL untouched instance" severity failure;
    sb2.add(3);
    sb2.check(3, 1);
    assert sb2.get_pending_count(3) = 0 report "FAIL second count" severity failure;
    assert sb2.doubled(3) = 0 report "FAIL second doubled" severity failure;
    assert sb2.get_pending_count(1) = -1 report "FAIL second object shares state" severity failure;
    assert sb.get_pending_count(3) = -1 report "FAIL objects shared state" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

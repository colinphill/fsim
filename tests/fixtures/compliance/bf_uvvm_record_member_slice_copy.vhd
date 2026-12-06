-- fsim: top=bf_uvvm_record_member_slice_copy(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice of a record element with bounds known only at run time as an
-- assignment target, the target a record out formal (IEEE 1076-2008 8.3,
-- 8.5, 10.6.2.1; UVVM func_cov_pkg copy_bins_in_bin_array).
-- nvc 1.23.1 and xsim 2025.2.1: PASS.
package bf_uvvm_record_member_slice_copy_pkg is
  type t_cov_bin_type is (VAL, RAN, TRN);
  constant C_VALS : positive := 4;
  constant C_NEW : positive := 6;
  type t_new_bin is record
    contains : t_cov_bin_type;
    values : integer_vector(0 to C_VALS - 1);
    num_values : natural range 0 to C_VALS;
  end record;
  type t_new_bin_vector is array (natural range <>) of t_new_bin;
  type t_new_cov_bin is record
    bin_vector : t_new_bin_vector(0 to C_NEW - 1);
    num_bins : natural range 0 to C_NEW;
    proc_call : string(1 to 8);
  end record;
  type t_new_bin_array is array (natural range <>) of t_new_cov_bin;
  procedure copy_bins_in_bin_array(constant bin_array : in t_new_bin_array; variable cov_bin : out t_new_cov_bin);
end package;
package body bf_uvvm_record_member_slice_copy_pkg is
  procedure copy_bins_in_bin_array(constant bin_array : in t_new_bin_array; variable cov_bin : out t_new_cov_bin) is
    variable v_num_bins : natural := 0;
  begin
    for i in bin_array'range loop
      if v_num_bins + bin_array(i).num_bins > C_NEW then
        return;
      end if;
      cov_bin.bin_vector(v_num_bins to v_num_bins + bin_array(i).num_bins - 1) := bin_array(i).bin_vector(0 to bin_array(i).num_bins - 1);
      v_num_bins := v_num_bins + bin_array(i).num_bins;
    end loop;
    cov_bin.num_bins := v_num_bins;
  end procedure;
end package body;
use work.bf_uvvm_record_member_slice_copy_pkg.all;
entity bf_uvvm_record_member_slice_copy is end entity;
architecture t of bf_uvvm_record_member_slice_copy is
begin
  process
    variable a : t_new_bin_array(0 to 1);
    variable r : t_new_cov_bin;
  begin
    a(0).num_bins := 2;
    a(0).bin_vector(0) := (VAL, (1, 2, 3, 4), 4);
    a(0).bin_vector(1) := (RAN, (5, 6, 0, 0), 2);
    a(1).num_bins := 1;
    a(1).bin_vector(0) := (TRN, (7, 8, 9, 0), 3);
    copy_bins_in_bin_array(a, r);
    assert r.num_bins = 3 report "FAIL num" severity failure;
    assert r.bin_vector(0).values = (1, 2, 3, 4) and r.bin_vector(1).contains = RAN
      and r.bin_vector(2).contains = TRN and r.bin_vector(2).values(2) = 9 and r.bin_vector(2).num_values = 3
      report "FAIL bins" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

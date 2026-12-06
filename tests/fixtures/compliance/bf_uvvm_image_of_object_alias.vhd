-- fsim: top=bf_uvvm_image_of_object_alias(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An object alias without a subtype indication denotes the aliased object
-- with its subtype (IEEE 1076-2008 6.6.2), so its image is the object's
-- (16.2.2, 5.7). UVVM adaptations_pkg: alias C_MAX_SB_INSTANCE_IDX is
-- C_MAX_QUEUE_INSTANCE_NUM; generic_sb_pkg: to_string(C_MAX_SB_INSTANCE_IDX).
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 passes without the TIME alias line;
-- with it, xelab stops with SIGSEGV (XSIM 43-3316).
package bf_uvvm_image_of_object_alias_pkg is
  constant C_MAX : positive := 100;
  constant C_STEP : time := 5 ns;
  constant C_FLAG : boolean := true;
  alias C_MAX_ALIAS is C_MAX;
  alias C_ALIAS_OF_ALIAS is C_MAX_ALIAS;
  alias C_STEP_ALIAS is C_STEP;
  alias C_FLAG_ALIAS is C_FLAG;
end package;
use work.bf_uvvm_image_of_object_alias_pkg.all;
entity bf_uvvm_image_of_object_alias is
end entity;
architecture t of bf_uvvm_image_of_object_alias is
  signal s : natural := 7;
  alias s_alias is s;
begin
  process
    constant C_TEXT : string := to_string(C_MAX_ALIAS);
  begin
    assert C_TEXT = "100" report "FAIL to_string " & C_TEXT severity failure;
    assert integer'image(C_ALIAS_OF_ALIAS) = "100" report "FAIL image" severity failure;
    assert to_string(C_STEP_ALIAS) = to_string(C_STEP) report "FAIL time " & to_string(C_STEP_ALIAS) severity failure;
    assert to_string(C_FLAG_ALIAS) = "true" report "FAIL boolean" severity failure;
    assert to_string(s_alias) = "7" report "FAIL signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

-- fsim: top=bf_uvvm_alias_of_multidimensional_element(t) std=2008 compat=legacy-unprotected-shared-variable
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2: an object alias of an element of an object denotes
-- that element, so a name whose prefix is the alias denotes the corresponding
-- part of the element, read or written, and the alias is of the object's
-- class (a variable-class actual through an alias of a variable element,
-- 6.5.7.1). Here the elements are of two-dimensional arrays (8.4) indexed by
-- the instance's generics: the UVVM VVC configuration shape
-- (`alias vvc_config : t_vvc_config is shared_vvc_config(GC_CHANNEL,
-- GC_INSTANCE_IDX)`). nvc 1.23.1 (--relaxed) PASS; Vivado xsim 2025.2.1 PASS.
package bf_uvvm_md_alias_pkg is
  type t_bfm is record
    bits : natural;
    stop : natural;
  end record;
  type t_cfg is record
    bfm : t_bfm;
    delay : natural;
  end record;
  type t_channel is (RX, TX);
  type t_cfg_array is array (t_channel range <>, natural range <>) of t_cfg;
  shared variable cfgs : t_cfg_array(RX to TX, 0 to 2) := (others => (others => ((8, 1), 0)));
  type t_bit_matrix is array (t_channel range <>, natural range <>) of bit;
  signal triggers : t_bit_matrix(RX to TX, 0 to 2) := (others => (others => '0'));
  procedure ctor(variable cfg : inout t_cfg; constant d : natural);
end package;

package body bf_uvvm_md_alias_pkg is
  procedure ctor(variable cfg : inout t_cfg; constant d : natural) is
  begin
    cfg.delay := d;
  end procedure;
end package body;

use work.bf_uvvm_md_alias_pkg.all;
entity bf_uvvm_md_alias_vvc is
  generic (CH : t_channel; IDX : natural);
end entity;

architecture t of bf_uvvm_md_alias_vvc is
  alias cfg : t_cfg is cfgs(CH, IDX);
  alias trigger : bit is triggers(CH, IDX);
begin
  process
  begin
    ctor(cfg, 5 + IDX);
    cfg.bfm.bits := cfg.bfm.stop + 6 + IDX;
    trigger <= '1';
    wait;
  end process;
end architecture;

use work.bf_uvvm_md_alias_pkg.all;
entity bf_uvvm_alias_of_multidimensional_element is
end entity;

architecture t of bf_uvvm_alias_of_multidimensional_element is
begin
  u0 : entity work.bf_uvvm_md_alias_vvc generic map (CH => TX, IDX => 2);
  u1 : entity work.bf_uvvm_md_alias_vvc generic map (CH => RX, IDX => 1);
  process
    type t_int_matrix is array (natural range <>, natural range <>) of integer;
    variable m : t_int_matrix(0 to 1, 0 to 2) := (others => (others => 0));
    alias e : integer is m(1, 2);
    procedure bump(variable v : inout integer) is
    begin
      v := v + 10;
    end procedure;
  begin
    e := 4;
    bump(e);
    assert m(1, 2) = 14 and e = 14 report "FAIL local alias" severity failure;
    assert m(0, 2) = 0 and m(1, 1) = 0 report "FAIL local untouched" severity failure;
    wait for 1 ns;
    assert cfgs(TX, 2).delay = 7 and cfgs(TX, 2).bfm.bits = 9 report "FAIL u0 config" severity failure;
    assert cfgs(RX, 1).delay = 6 and cfgs(RX, 1).bfm.bits = 8 report "FAIL u1 config" severity failure;
    assert cfgs(RX, 0).delay = 0 and cfgs(RX, 0).bfm.bits = 8 report "FAIL untouched config" severity failure;
    assert triggers(TX, 2) = '1' and triggers(RX, 1) = '1' report "FAIL triggers" severity failure;
    assert triggers(RX, 2) = '0' and triggers(TX, 1) = '0' report "FAIL untouched triggers" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
